// Clocked event generators (native only, no Web Audio counterpart), played from `clk` like the drum sequencer:
//  - EUCLID: PULSES hits spread as evenly as possible over STEPS, shifted by ROTATE; each hit plays with PROB.
//    A gate on TRIG (out port 0) for every hit that plays, on INV (port 1) for every step without a hit.
//  - RANDOM: a looping 16-step memory of random notes and gates; CHANGE is the chance a step is rewritten when it
//    comes round, so a line can stay fixed, slowly mutate or be fully random. CV (port 0) carries the note,
//    GATE (port 1) a gate half a step long. QUANT plays in the patch key and scale (else chromatic).
// No audio. Audio thread only; nothing allocates after construction.
#pragma once

#include "Bass.h"
#include "Tick.h"
#include "Track.h"
#include "phase/Rng.h"

#include <cstdint>

namespace phase
{
struct EuclidParams
{
    int steps = 8, pulses = 3, rotate = 0;
    double prob = 1;
};

class EuclidState
{
public:
    explicit EuclidState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    bool seen = false; // set once the audio thread has adopted (and seeded) this state

    // --- audio thread ---
    void seed(uint32_t s) noexcept { rng = Rng(s); }
    void onClock(const EuclidParams& p, const Tick& tick, ModuleHost& host) noexcept;
    void onReset(const Tick&) noexcept { resetPending = true; }
    void onStart() noexcept
    {
        stepBase = 0;
        resetPending = false;
    }
    /** Is step `i` (0..steps-1) a hit? Bresenham spread, then rotated. */
    static bool hit(const EuclidParams& p, int64_t i) noexcept;

private:
    Rng rng;
    int64_t stepBase = 0;
    bool resetPending = false;
};

struct RandomParams
{
    double change = 0.2, range = 0.5, gate = 0.7, octave = 3;
    int length = 16;
    bool quant = true;
};

class RandomState
{
public:
    explicit RandomState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    bool seen = false;

    // --- audio thread ---
    /** Seeds the generator and fills the memory (the first loop is already a fixed line). */
    void seed(uint32_t s) noexcept;
    void onClock(const RandomParams& p, const Harmony& h, const Tick& tick, ModuleHost& host) noexcept;
    void onReset(const Tick&) noexcept { resetPending = true; }
    void onStart() noexcept
    {
        stepBase = 0;
        resetPending = false;
    }
    /** SMTH out (a mod signal, -1..1): glides to each step's value over the step (an S-curve). */
    void renderSmooth(float* out, int count, const TimeGrid& grid, int64_t f0) noexcept;

private:
    static constexpr int kSteps = 16;
    Rng rng;
    double value[kSteps] {}, roll[kSteps] {};
    struct Glide { double time, dur, to; };
    static constexpr int kGlides = 16;
    Glide glides[kGlides] {};
    int nGlides = 0;
    double smFrom = 0, smTo = 0, smT0 = 0, smDur = 1;
    int64_t stepBase = 0;
    bool resetPending = false;
};
} // namespace phase
