// Pattern sequencers (native only, no Web Audio counterpart), clocked from `clk` like the drum sequencer:
//  - ACIDSEQ: 16 steps of note (0-12 semitones over the key root), octave up / down, accent, slide and rest, stored
//    as the module's note pattern (deg = semitone, oct = -1 / 0 / 1, w = 0 for a rest). CV carries every note with
//    its slide / accent flags (so it plays an Acid Synth directly), GATE a gate half a step long (held into the next
//    step on a slide), ACC a gate on accented steps, SLIDE a gate while a slide step is held.
//  - CHORDARP: arpeggios over the patch's own chord progression. A 6-row grid (the module's drum pattern: rows R, 3,
//    5, ^R, ^3, ^5 in lane order) picks the chord note of each step, the highest lit row playing; an empty column
//    rests. The chord moves on after EVERY loops of ARP LEN steps. CV / GATE are the arpeggio, C1-C4 the chord notes
//    and ROOT its root (sent on each chord change), C GATE a gate for the chord.
//  - CHANCESEQ: a looping random memory with three rhythm outputs (T1-T3, leaning towards T1 or T3 with T BIAS) and
//    three note outputs (X1-X3, around X BIAS, SPREAD wide, in the patch scale or chromatic). LOOP is the chance a
//    step is kept when it comes round (1 = locked loop). JITTER delays the T triggers a little.
// No audio. Audio thread only; nothing allocates after construction.
#pragma once

#include "Bass.h"
#include "Tick.h"
#include "Track.h"
#include "phase/PatchSnapshot.h"
#include "phase/Rng.h"

#include <algorithm>
#include <cstdint>

namespace phase
{
struct AcidSeqParams
{
    int length = 16, transpose = 0;
    double octave = 2;
    Step steps[kMaxSteps] {};
    int count = 0; // steps in the pattern (0 = none yet: silent)
};

/** KEY input: a note here transposes the pitch outputs by its distance from C4 (from its time on). */
struct KeyIn
{
    static constexpr int kQueue = 8;
    struct Pending { double time, semis; };
    Pending queue[kQueue] {};
    int n = 0;
    double semis = 0, from = -1e300; // the transposition in force and the time of its note
    void on(const NoteEvent& ev) noexcept
    {
        if (ev.time < from) return; // (a later note has been read already: a step looks 20 ms ahead)
        if (n == kQueue) std::move(queue + 1, queue + kQueue, queue), --n;
        queueInsert(queue, n, { ev.time, ev.midi - 60 }, &Pending::time);
    }
    /** The transposition for a step at time `t`. */
    double at(double t) noexcept
    {
        while (n > 0 && queue[0].time <= t + 1e-9)
        {
            semis = queue[0].semis, from = queue[0].time;
            std::move(queue + 1, queue + n, queue);
            --n;
        }
        return semis;
    }
};

class AcidSeqState
{
public:
    explicit AcidSeqState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    void onClock(const AcidSeqParams& p, const Harmony& h, const Tick& tick, ModuleHost& host) noexcept;
    void onReset(const Tick&) noexcept { resetPending = true; }
    void onKey(const NoteEvent& ev) noexcept { key.on(ev); }
    void onStart() noexcept { stepBase = 0, resetPending = false; }

private:
    KeyIn key;
    int64_t stepBase = 0;
    bool resetPending = false;
};

struct ChordArpParams
{
    enum class Type : uint8_t { triad, seventh, ninth, sus, power };
    Type type = Type::triad;
    int arpLen = 8, every = 1, oct = 0;
    double gate = 0.5;
    DrumPattern grid; // rows R 3 5 ^R ^3 ^5 = lanes 0..5
    bool hasGrid = false;
};

class ChordArpState
{
public:
    explicit ChordArpState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    void onClock(const ChordArpParams& p, const Harmony& h, const Tick& tick, ModuleHost& host) noexcept;
    void onReset(const Tick&) noexcept { resetPending = true; }
    void onKey(const NoteEvent& ev) noexcept { key.on(ev); }
    void onStart() noexcept { stepBase = 0, resetPending = false; }
    /** Chord tones of `type` as scale-degree offsets (4 notes: the 4th repeats the root an octave up for triads). */
    static void tones(ChordArpParams::Type type, int out[4]) noexcept;

private:
    KeyIn key;
    int64_t stepBase = 0;
    bool resetPending = false;
};

struct ChanceSeqParams
{
    double loop = 0.5, tbias = 0.5, spread = 0.5, xbias = 0.5, jitter = 0;
    int length = 8;
    int scale = -1; // index into kScales, -1 = the patch scale, -2 = chromatic
};

class ChanceSeqState
{
public:
    explicit ChanceSeqState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    bool seen = false;
    void seed(uint32_t s) noexcept;
    void onClock(const ChanceSeqParams& p, const Harmony& h, const Tick& tick, ModuleHost& host) noexcept;
    void onReset(const Tick&) noexcept { resetPending = true; }
    void onStart() noexcept { stepBase = 0, resetPending = false; }

private:
    static constexpr int kSteps = 16;
    Rng rng;
    double t[kSteps][3] {}, x[kSteps][3] {}, jit[kSteps] {};
    int64_t stepBase = 0;
    bool resetPending = false;
};
} // namespace phase
