// Drum sequencer (modular workflow): the drum machine's pattern stepping (vary / density / prob / groove, same
// RNG draw order as DrumsState::onClock) without the voices. Every fired lane is emitted as a gate event on its
// own out port (bd sd cp ch oh pc = srcPort 0..5, NoteRouting.h) to the cabled drum voice modules. No audio.
#pragma once

#include "Tick.h"
#include "Track.h"
#include "phase/PatchSnapshot.h"
#include "phase/Rng.h"

#include <cstdint>

namespace phase
{
struct DrumSeqParams
{
    double density = 0.6, prob = 0.2, variation = 0.3;
    bool hasPattern = false;
    DrumPattern pattern; // length clamped to 1..kMaxSteps
    uint32_t patternRev = 0;
};

class DrumSeqState
{
public:
    explicit DrumSeqState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    bool seen = false; // set once the audio thread has adopted (and seeded) this state

    // --- audio thread ---
    void seed(uint32_t s) noexcept { rng = Rng(s); }
    void adopt(const DrumSeqParams& p) noexcept
    {
        if (p.patternRev != runtimeRev)
        {
            runtimeRev = p.patternRev;
            hasRuntime = false;
        }
    }
    void onClock(const DrumSeqParams& p, const Tick& tick, double groove, ModuleHost& host) noexcept;
    /** `rst` input: the next `clk` tick plays step 0 (of bar 0 of the variation cycle). */
    void onReset(const Tick&) noexcept { resetPending = true; }
    /** Fresh play (not resume): forget an earlier reset, step 0 is tick 0 again. */
    void onStart() noexcept
    {
        stepBase = 0;
        resetPending = false;
    }
    /** BD VEL .. PC VEL outs (mod, 0..1): the velocity of each lane's last hit, held. */
    void renderVel(int lane, float* out, int count, const TimeGrid& grid, int64_t f0) noexcept;

private:
    struct Hit { double time, vel; };
    static constexpr int kHits = 16;
    Hit hits[kDrumLanes][kHits] {};
    int nHits[kDrumLanes] {};
    double held[kDrumLanes] {};
    bool accent = false;
    void vary(const DrumSeqParams& p, int64_t bar) noexcept;

    Rng rng;
    DrumPattern runtime;
    bool hasRuntime = false;
    uint32_t runtimeRev = 0;
    int64_t stepBase = 0; // clk tick index that plays step 0
    bool resetPending = false;
};
} // namespace phase
