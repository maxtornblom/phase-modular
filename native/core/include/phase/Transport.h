// Step clock (port of src/engine/Transport.ts without the stall-recovery / adaptive-horizon path:
// scheduling runs inside the audio callback, so there are no late steps).
#pragma once

#include "Semantics.h"

#include <cstdint>

namespace phase
{
struct Transport
{
    bool playing = false;
    int64_t globalStep = 0;
    double nextTime = 0;  // unswung time of the next step to schedule
    double startTime = 0;

    void start(double at) noexcept
    {
        playing = true;
        globalStep = 0;
        startTime = at;
        nextTime = at;
    }
    void stop() noexcept { playing = false; }

    /** Time of the next bar line that has not yet been scheduled. */
    double nextBarTime(double bpm) const noexcept
    {
        const int64_t rem = (16 - (globalStep % 16)) % 16;
        return nextTime + (double) rem * stepDur(bpm);
    }

    /**
     * Schedule every step whose unswung time is < horizon. bpm()/swing() are re-read per step, so a
     * tempo change lands on the next step. onStep(globalStep, swungTime, dur) is called with nextTime
     * still at the step's unswung time (as in TS, where nextTime advances after onStep).
     * maxSteps bounds the work per call.
     */
    template <class Bpm, class Swing, class OnStep>
    int schedule(double horizon, Bpm&& bpm, Swing&& swing, OnStep&& onStep, int maxSteps = 256) noexcept
    {
        int k = 0;
        while (playing && nextTime < horizon && k < maxSteps)
        {
            const double dur = stepDur(bpm());
            const double sw = swingOffset(globalStep, swing(), dur);
            onStep(globalStep, nextTime + sw, dur);
            nextTime += dur;
            ++globalStep;
            ++k;
        }
        return k;
    }
};
} // namespace phase
