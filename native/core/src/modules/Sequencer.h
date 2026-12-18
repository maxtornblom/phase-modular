// Evolving step sequencer (port of SequencerModule in src/engine/modules/control.ts). It makes no sound:
// each fired step is emitted over its NOTE out (ModuleHost::emitNote, plus NoteOut for routed plugins).
// The length / range params and the rhythmic mode only shape the generated pattern (TS side).
#pragma once

#include "Bass.h" // Harmony
#include "NoteRuntime.h"
#include "Tick.h"
#include "Track.h"

namespace phase
{
struct SequencerParams
{
    bool drums = false; // mode == 'drums' (melodic / rhythmic share the pitch path)
    double density = 0.55, prob = 0.25, evolve = 0.3, octave = 3, gate = 0.6;
    StepPattern pattern;
    uint32_t patternRev = 0;
};

class SequencerState
{
public:
    explicit SequencerState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    bool seen = false; // set once the audio thread has adopted (and seeded) this state

    // --- audio thread ---
    void seed(uint32_t s) noexcept { rng = Rng(s); }
    void adopt(const SequencerParams& p) noexcept
    {
        if (p.patternRev != runtimeRev)
        {
            runtimeRev = p.patternRev;
            rt.reset(p.pattern);
        }
    }
    void onClock(const SequencerParams& p, const Harmony& h, const Tick& tick, double groove, ModuleHost& host) noexcept;
    /** `rst` input: the next `clk` tick plays step 0. */
    void onReset(const Tick&) noexcept { resetPending = true; }
    /** Fresh play (not resume): forget an earlier reset, step 0 is tick 0 again. */
    void onStart() noexcept
    {
        stepBase = 0;
        resetPending = false;
    }
    const NoteRuntime& runtime() const noexcept { return rt; }

private:
    int64_t stepBase = 0;     // clk tick index that plays step 0 (moved by `rst`)
    bool resetPending = false;
    Rng rng;
    NoteRuntime rt;
    uint32_t runtimeRev = 0;
};
} // namespace phase
