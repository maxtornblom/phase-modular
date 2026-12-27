// More sequencers (native only, no Web Audio counterpart), all clocked by a CLOCK cable, with RESET:
//  - STEPSEQ: a 16-step note line (pattern: deg = semitone 0..12, oct +-1, w > 0 = the step plays, acc = accent,
//    slide = ratchet: two hits in the step). LENGTH, GATE LEN, HUMAN (velocities wander), CHANCE, SWING (odd steps
//    late), NUDGE (all late), PUSH (all early), OCT. Outs: CV, GATE, ACC (gate), VEL (a mod out, the step's velocity).
//    SEQ16 is the same line without the velocity / ratchet / timing extras.
//  - SLIDERSEQ: 8 sliders (pitch per step, snapped to semitones over OCT octaves) and 8 gates; FWD / RND / PEN order.
//  - METROSEQ: 8 stages, each with a pitch, PULSE count (clock pulses it lasts), gate MODE (hold, repeat, single,
//    rest), SLD and SKP; STAGES of them play. Outs: CV, GATE, STAGE (a pulse on each new stage).
//  - QUANTIZER: CV (a mod signal: 1 unit = 1 octave above C4) or NOTE in -> the nearest note of SCALE / ROOT, + OCT.
//    With TRIG patched the CV is only read on each trigger. Outs: CV (notes), CHANGE (a pulse on each new note).
//  - COIN: each TRIG goes to A or (with PROB) to B.
//  - TWINDRUM: two channels, each a bass drum, snare, hat, FM drum, envelope or LFO (MODE) with four knobs (1 pitch /
//    attack / rate, 2..4 by mode). TRIG fires a drum / gates the envelope / restarts the LFO; CV adds to knob 1. Drums
//    play on OUT A / OUT B (audio), envelope and LFO on MOD A / MOD B (mod): PHASE jacks have one signal type each.
// Audio thread only; nothing allocates after construction.
#pragma once

#include "NoteEvent.h"
#include "Tick.h"
#include "Track.h"
#include "phase/PatchSnapshot.h"
#include "phase/Rng.h"

#include <cstdint>

namespace phase
{
struct Harmony;

struct StepSeqParams
{
    int length = 16;
    double gateLen = 0.5, human = 0, chance = 1, swing = 0, nudge = 0, push = 0, octave = 3;
    bool simple = false; // SEQ16: no velocity / ratchet / timing extras
    Step steps[kMaxSteps] {};
    int count = 0;
};

class StepSeqState
{
public:
    explicit StepSeqState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    bool seen = false; // seeded once the audio thread has adopted it
    void seed(uint32_t s) noexcept { rng = Rng(s); }
    void onClock(const StepSeqParams& p, const Harmony& h, const Tick& tick, ModuleHost& host) noexcept;
    void onReset(const Tick&) noexcept { resetPending = true; }
    void onStart() noexcept { stepBase = 0, resetPending = false; }
    /** VEL out (mod, 0..1): the velocity of the last step that played, held. */
    void renderVel(float* out, int count, const TimeGrid& grid, int64_t f0) noexcept;

private:
    Rng rng;
    int64_t stepBase = 0;
    bool resetPending = false;
    struct Hit { double time, vel; };
    Hit hits[16] {};
    int nHits = 0;
    double held = 0;
};

struct SliderSeqParams
{
    double slider[8] { 0, 0.25, 0.5, 0.25, 0.75, 0.5, 0.25, 1 };
    bool gate[8] { true, true, true, true, true, true, true, true };
    int oct = 1, length = 8, order = 0; // order: 0 forward, 1 random, 2 pendulum
    double octave = 3;
};

class SliderSeqState
{
public:
    explicit SliderSeqState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    bool seen = false; // seeded once the audio thread has adopted it
    void seed(uint32_t s) noexcept { rng = Rng(s); }
    void onClock(const SliderSeqParams& p, const Harmony& h, const Tick& tick, ModuleHost& host) noexcept;
    void onReset(const Tick&) noexcept { pos = -1, dir = 1; }
    void onStart() noexcept { pos = -1, dir = 1; }

private:
    Rng rng;
    int pos = -1, dir = 1;
};

struct MetroSeqParams
{
    double pitch[8] {}; // semitones
    int pulses[8] { 1, 1, 1, 1, 1, 1, 1, 1 };
    int mode[8] {};     // 0 hold, 1 repeat, 2 single, 3 rest
    bool slide[8] {}, skip[8] {};
    int stages = 8;
    double gateLen = 0.5, octave = 3;
};

class MetroSeqState
{
public:
    explicit MetroSeqState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    void onClock(const MetroSeqParams& p, const Harmony& h, const Tick& tick, ModuleHost& host) noexcept;
    void onReset(const Tick&) noexcept { stage = -1, pulse = 0; }
    void onStart() noexcept { stage = -1, pulse = 0; }

private:
    int stage = -1, pulse = 0;
};

struct QuantizerParams
{
    int scale = 0, root = 0, oct = 0; // scale: chromatic, major, minor, dorian, phrygian, minor pent, major pent, harmonic minor, blues
    bool trigCabled = false;
};

class QuantizerState
{
public:
    explicit QuantizerState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    /** NOTE in: quantized and sent on at once. */
    void onNote(const QuantizerParams& p, const NoteEvent& ev, ModuleHost& host) noexcept;
    /** TRIG: the CV is read at `time`. */
    void trigger(double time) noexcept;
    /** The CV input (a mod signal, nullptr = unpatched): new notes as it moves (or on each TRIG). */
    void render(const QuantizerParams& p, const float* cv, int count, const TimeGrid& grid, int64_t f0, ModuleHost& host) noexcept;
    static double quantize(const QuantizerParams& p, double midi) noexcept;
    /** For the display, after render(): the note sent out at each sample, 0 = none. A note from the CV lasts until the next. */
    const float* melody(bool cvCabled, int count, const TimeGrid& grid, int64_t f0) noexcept;

private:
    struct Shown { double time = 0, midi = 0, end = 0; };
    void show(double time, double midi, double end) noexcept;
    Shown coming[16] {}, now {};
    int nComing = 0;
    float line[kChunk] {};
    void send(double time, double midi, ModuleHost& host) noexcept;
    double trigs[16] {};
    int nTrig = 0;
    double last = -1e9;
};

struct CoinParams
{
    double prob = 0.5;
};

class CoinState
{
public:
    explicit CoinState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    bool seen = false; // seeded once the audio thread has adopted it
    void seed(uint32_t s) noexcept { rng = Rng(s); }
    void onTrig(double prob, const NoteEvent& ev, ModuleHost& host) noexcept;

private:
    Rng rng;
};

struct TwinDrumParams
{
    int mode[2] {}; // 0 bass drum, 1 snare, 2 hat, 3 FM drum, 4 envelope, 5 LFO
    double k[2][4] { { 0.4, 0.5, 0.3, 0.5 }, { 0.5, 0.5, 0.5, 0.4 } };
};

class TwinDrumState
{
public:
    explicit TwinDrumState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    void trigger(int ch, const NoteEvent& ev) noexcept;
    /** OUT A into `outA`; OUT B / MOD A / MOD B: out(0) / mod(0) / mod(1). `cvA` / `cvB` add to knob 1. */
    void render(const TwinDrumParams& p, float* outA, int count, const TimeGrid& grid, int64_t f0, const float* cvA, const float* cvB) noexcept;
    const float* outB() const noexcept { return bufB; }
    const float* mod(int ch) const noexcept { return modBuf[ch]; }
    void stop() noexcept { nq[0] = nq[1] = 0; }

private:
    struct Hit { double time, vel, dur; };
    struct Chan
    {
        double t = 1e9, vel = 0, gateUntil = -1; // time since the hit (drums), gate end (envelope)
        double ph = 0, ph2 = 0, lp = 0, bp1 = 0, bp2 = 0, env = 0;
        int stage = 0; // envelope: 0 idle, 1 attack, 2 decay / sustain, 3 release
        uint32_t nz = 0x1234567u;
        double hat[6] {};
    };
    Hit queue[2][16] {};
    int nq[2] {};
    Chan ch[2];
    float bufB[kChunk] {};
    float modBuf[2][kChunk] {};
};
} // namespace phase
