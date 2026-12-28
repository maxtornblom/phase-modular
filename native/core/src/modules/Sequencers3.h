// RANDMEM (native only, no Web Audio counterpart): a random gate + voltage generator with a looping memory, built on
// CHANCESEQ (modules/Sequencers.h) with a free-running clock and more ways to share the beats.
//  - T side: every T CLK tick (or, with T CLK unpatched, every RATE step of the master 16th grid) gives 1/4, 1 or 4
//    gate slots (T RANGE). T MODE decides which of T1 / T2 / T3 fire in a slot (coin, cluster, drums, indep, divider,
//    three states, Markov), leaning towards T1 or T3 with T BIAS. JITTER delays a slot by up to half a slot, WIDTH sets
//    the gate length.
//  - MEMORY: a 16-entry ring of LENGTH slots (gate bits, three note deviates, jitter). Each slot rewrites its entry
//    with p = |2 MEMORY - 1|^2: 0 = always new, 0.5 = a locked loop, 1 = new again.
//  - X side: three notes, drawn on each X CLK tick (their own LENGTH ring) or, with X CLK unpatched, on each slot
//    that fires a gate. v = X BIAS + (avg of two uniforms - 0.5) * SPREAD, scaled to X RANGE (0..2 V, 0..5 V,
//    -5..+5 V); X MODE relates X1..X3. STEPS blends the raw voltage into the nearest SCALE note. X1..X3 are note
//    outs (MIDI 48 + 12 V, or 60 + 12 V for +-5 V); XM1..XM3 are mod taps of the same voltage (1 unit = 1 octave
//    above C4) that glide over (1 - STEPS) of a slot. RY: a smooth random of its own (+-1, new target every 4 slots).
//  - CV inputs (RATE, BIAS, SPREAD, STEPS, MEMORY) are latched once per render chunk and read at the next tick.
// HARMONY (native only): a chord progression generator and melody harmoniser. It counts clock 16ths from reset /
// start; every HBARS bars (HPUSH 16ths early) the next of HLEN chords (a scale degree per slot, HD1..HD8) sounds on
// ROOT / 3RD / 5TH / 7TH (HCOLOR picks the four chord tones; with HLEAD each output takes the octave / voice that moves
// least from its last note), BASS is the root an octave down and CHANGE a short trigger. Notes on IN 1-4 are snapped
// to the scale, then moved along it to the nearest tone of the chord sounding at their time (IN k = HBASSIN: the chord
// root nearest the input) and re-emitted on OUT 1-4. With CLK unpatched it counts the master 16ths itself.
// MULTISEQ (native only): four 16-step note tracks A-D. A track advances every DIV clock ticks. NOTES plays its own
//  notes, ARP takes the step's note as a chord-tone index (root from another track, the CHORD input or the patch
//  progression), FOLLOW plays its own notes on every hit of its SRC. Steps: velocity (off / 0.7 / accent 1), note,
//  octave, SLD (slide into the step), TIE, RAT. The pattern is 64 steps, track t at steps[16t .. 16t + 15].
// Audio thread only; nothing allocates after construction.
#pragma once

#include "NoteEvent.h"
#include "Sequencers.h" // KeyIn
#include "Tick.h"
#include "Track.h"
#include "phase/Rng.h"
#include "phase/Theory.h"

#include <cstdint>

namespace phase
{
struct Harmony;

struct RandMemParams
{
    enum TMode : uint8_t { coin, cluster, drums, indep, divider, three, markov };
    int rate = 1; // 0..4 = 1/16, 1/8, 1/4, 1/2, 1 bar (self clock only)
    double tbias = 0.5, jitter = 0, memory = 0.35, spread = 0.5, xbias = 0.5, steps = 1, gwidth = 0.5;
    int length = 8;
    uint8_t tmode = coin;
    uint8_t trange = 1; // 0 quarter, 1 same, 2 x4
    uint8_t xrange = 0; // 0 = 0..2 V, 1 = 0..5 V, 2 = -5..+5 V
    uint8_t xmode = 0;  // 0 same, 1 mid, 2 tilt
    int scale = -1;     // -1 = the patch scale, else an index into RandMemState::kScaleIds
    bool tclkPatched = false, xclkPatched = false; // (set when the cables compile)
};

class RandMemState
{
public:
    explicit RandMemState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    bool seen = false;
    static constexpr int kCv = 5; // RATE, BIAS, SPREAD, STEPS, MEMORY
    static constexpr int kScaleCount = 6;
    static const char* const kScaleIds[kScaleCount]; // major minor pent pelog raga1 raga2

    void seed(uint32_t s) noexcept;
    /** T CLK tick (or a self-clock tick): 1/4, 1 or 4 gate slots. */
    void onClock(const RandMemParams& p, const Harmony& h, const Tick& tick, ModuleHost& host) noexcept;
    /** X CLK tick: new X1..X3. */
    void onXClock(const RandMemParams& p, const Harmony& h, const Tick& tick, ModuleHost& host) noexcept;
    void onStart() noexcept { slots = 0, xticks = 0, divCount = 0, dirty = false; }
    void stop() noexcept;
    /** Master 16ths per self-clock tick (RATE + RATE CV). */
    int selfSteps(const RandMemParams& p) const noexcept;
    /** Latch knob CV `k` (the last sample of this chunk; nullptr = unpatched). */
    void latchCv(int k, const float* buf, int count) noexcept { cv[k] = buf && count > 0 ? buf[count - 1] : 0.0f; }
    /** XM1..XM3 and RY for this chunk (read with tap()). */
    void render(int count, const TimeGrid& grid, int64_t f0) noexcept;
    const float* tap(int k) const noexcept { return out[k < 0 || k > 3 ? 3 : k]; }

private:
    static constexpr int kSteps = 16, kQueue = 32;
    struct Entry
    {
        bool valid = false;
        uint8_t gates = 0;
        double d[3] {}; // note deviates, -0.5..0.5
        double jit = 0;
    };
    /** A timestamped target: the value glides (linear or cosine) from where it is to `value` over `glide` s. */
    struct Glide
    {
        struct Pt { double time, value, glide; };
        Pt q[kQueue] {};
        int n = 0;
        double from = 0, to = 0, start = 0, len = 0;
        bool cosine = false;
        void push(double time, double value, double glide) noexcept;
        double value(double t) const noexcept;
        double at(double t) noexcept;
    };

    void slot(const RandMemParams& p, const Harmony& h, double time, double dur, ModuleHost& host) noexcept;
    uint8_t drawGates(const RandMemParams& p, double bias) noexcept;
    void emitX(const RandMemParams& p, const Harmony& h, double at, double dur, const double d[3], ModuleHost& host) noexcept;
    void drawMarkov() noexcept;
    double pNew(const RandMemParams& p) const noexcept;

    Rng rng, ryRng;
    Entry mem[kSteps] {}, xmem[kSteps] {};
    int64_t slots = 0, xticks = 0, divCount = 0;
    int last = 0, state3 = 0;
    bool dirty = false;
    double mk[3][3] {};
    float cv[kCv] {};
    Glide xq[3], yq;
    float out[4][kChunk] {};
};

struct HarmonyModParams
{
    int key = -1;   // -1 = the patch key, else 0..11
    int scale = -1; // -1 = the patch scale, else an index into kScales
    int bars = 2, len = 4, push = 0;
    int deg[8] = { 0, 5, 2, 6, 0, 5, 2, 6 }; // scale degree per slot (i VI III VII i VI III VII)
    uint8_t color = 0;                       // 0 7th, 1 triad, 2 9th, 3 sus4, 4 add2, 5 11th
    bool lead = true;
    int bassIn = -1;                         // -1 = off, else the IN (0..3) that follows the chord root
    bool clkPatched = false;                 // (set when the cables compile)
};

class HarmonyModState
{
public:
    explicit HarmonyModState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    /** Out ports (NoteRoute::srcPort): BASS 0, CHANGE 1, OUT 1-4 2..5, ROOT 6, 3RD 7, 5TH 8, 7TH 9. */
    enum Out : uint8_t { outBass = 0, outChange = 1, outIn = 2, outRoot = 6 };
    static constexpr int kQueue = 8;

    /** A clock tick (every 16th): counts, and on a chord change emits the chord. */
    void onClock(const HarmonyModParams& p, const Harmony& h, const Tick& tick, ModuleHost& host) noexcept;
    void onReset(const Tick&) noexcept { resetPending = true; }
    void onStart() noexcept { stepBase = 0, resetPending = false, block = -1, nq = 0, havePrev = false; }
    /** A note on IN `input` (0..3): harmonised against the chord sounding at its time, sent on OUT input + 1. */
    void onNote(const HarmonyModParams& p, int input, const NoteEvent& ev, ModuleHost& host) noexcept;
    /** The four chord tones of COLOR as scale-degree offsets from the chord root. */
    static void tones(int color, int out[4]) noexcept;

private:
    struct Chord
    {
        double time = 0;
        int key = 0;
        const Scale* sc = &kScales[0];
        int degs[4] {};
        int rootPc = 0;
    };
    const Chord* chordAt(double t) const noexcept;

    Chord q[kQueue] {};
    int nq = 0;
    int64_t stepBase = 0, block = -1;
    bool resetPending = false, havePrev = false;
    double prev[4] {};
};

struct MultiSeqTrack
{
    enum Mode : uint8_t { notes, arp, follow };
    enum Type : uint8_t { triad, seventh, ninth, sus, power };
    uint8_t mode = notes;
    uint8_t src = 0; // 0 = CHORD input, 1..4 = track A..D
    uint8_t type = triad;
    int div = 1, len = 16, oct = 0, ahead = 0, seed = 0;
    double gateLen = 0.5, chance = 1, swing = 0, human = 0, evolve = 0;
};

struct MultiSeqParams
{
    static constexpr int kTracks = 4, kSteps = 32, kBar = 16; // a line has up to two bars
    MultiSeqTrack track[kTracks];
    int mroot = 0;
    int scale = -1; // -1 = the patch scale, else an index into kScales
    bool transPatched = false, chordPatched = false; // (set when the cables compile)
    Step steps[kTracks * kSteps] {}; // line t from kSteps * t
    int count = 0;
    /** A pattern as it is saved: the first bars of the four lines, then (when it is longer) the second bars. Without them a second bar
     *  is the first one again. */
    void setSteps(const Step* saved, int n) noexcept
    {
        count = n;
        for (int t = 0; t < kTracks; ++t)
            for (int s = 0; s < kSteps; ++s)
            {
                const int bar = n > kTracks * kBar ? s / kBar : 0, at = bar * kTracks * kBar + t * kBar + s % kBar;
                steps[t * kSteps + s] = at < n ? saved[at] : Step { .w = 0 };
            }
    }
};

class MultiSeqState
{
public:
    explicit MultiSeqState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    bool seen = false; // seeded once the audio thread has adopted it
    void seed(uint32_t s) noexcept { moduleSeed = s; for (Track& t : tr) t.workLoop = -1; }
    /** A CLK tick: advances the tracks and sends the hits that start before the next tick. */
    void onClock(const MultiSeqParams& p, const Harmony& h, const Tick& tick, ModuleHost& host) noexcept;
    /** A note on TRANS (input 0) or CHORD (input 1). */
    void onNote(const MultiSeqParams& p, const Harmony& h, int input, const NoteEvent& ev, ModuleHost& host) noexcept;
    void onReset(const Tick&) noexcept { resetPending = true; }
    void onStart() noexcept;
    /** The song mutes the module: what is queued is dropped and CHORD notes play nothing until the next tick. */
    void mute() noexcept;
    void stop() noexcept;
    /** A VEL .. D VEL (mod, 0..1): the velocity of the track's last hit, held. */
    void renderVel(int track, float* out, int count, const TimeGrid& grid, int64_t f0) noexcept;

private:
    static constexpr int kQueue = 64, kVel = 32;
    struct Hit
    {
        double time, midi, vel, dur;
        bool slide, acc;
    };
    struct Vel { double time, vel; };
    struct Track
    {
        Step work[MultiSeqParams::kSteps] {}, home[MultiSeqParams::kSteps] {}; // EVOLVE: this loop's copy and its source
        int64_t workLoop = -1;
        int workLen = 0, workSeed = 0;
        double workEvolve = 0;
        int64_t hitsIn = 0; // FOLLOW: source hits so far
        int pos = 0;
        double note = 0; // the last note played
        bool hasNote = false;
        Hit queue[kQueue] {};
        int n = 0;
        Vel vel[kVel] {};
        int nVel = 0;
        double held = 0;
    };

    const Step* pattern(const MultiSeqParams& p, int t, int len, int64_t loop) noexcept;
    bool passes(const MultiSeqTrack& tp, int t, int64_t n) const noexcept;
    /** Step `n` of track `t` at `time`, `dur` long (and the FOLLOW tracks it drives). */
    void advance(const MultiSeqParams& p, const Harmony& h, int t, int64_t n, double time, double dur, int64_t globalStep, int depth = 0) noexcept;
    /** Sends the queued hits of the tracks in `mask` that start before `before`. */
    void flush(double before, unsigned mask, ModuleHost& host) noexcept;
    /** Everything counts from step 0 again (a reset, or play). */
    void restart() noexcept;
    void activity(double time, ModuleHost& host) noexcept;

    Track tr[MultiSeqParams::kTracks];
    KeyIn trans, chordIn;
    double chordFrom = 0; // time of the first CHORD note
    bool hasChord = false, resetPending = false, moved = false, muted = false;
    double tickEnd = 0; // end of the last clock tick (0 = none yet)
    int64_t stepBase = 0, lastStep = 0;
    uint32_t epoch = 0; // resets since play: CHANCE and HUMAN draw anew after each
    uint32_t moduleSeed = 0;
};
} // namespace phase
