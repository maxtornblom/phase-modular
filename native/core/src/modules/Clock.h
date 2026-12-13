// Clock distributor (port of ClockModule.onStep, src/engine/modules/control.ts).
#pragma once

#include "Tick.h"

#include <cmath>

namespace phase
{
struct ClockParams
{
    double rate = 1; // Number(params.rate) — the select stores "0.25" | "0.5" | "1" | "2"
    bool run = true;
};

/**
 * emit(const Tick&) for every clock tick; activity(time, value) every 4 master steps.
 * Rate 2: two sub-ticks (second at tick.time + dur/2, measured from the already-swung time).
 * Rate >= 1: passthrough. Rate < 1: every round(1/rate) steps with index g/every.
 */
template <class Emit, class Activity>
inline void clockOnStep(const ClockParams& p, const Tick& tick, Emit&& emit, Activity&& activity) noexcept
{
    if (!p.run) return;
    const int64_t g = tick.globalStep;
    const double rate = p.rate;
    if (rate == 2)
    {
        emit(Tick { g * 2, g, tick.time, tick.dur / 2 });
        emit(Tick { g * 2 + 1, g, tick.time + tick.dur / 2, tick.dur / 2 });
    }
    else if (rate >= 1)
    {
        emit(Tick { g, g, tick.time, tick.dur });
    }
    else if (rate > 0 && std::isfinite(rate)) // TS: NaN / <= 0 never emit (g % NaN, g % Infinity edge cases)
    {
        const double everyD = std::floor(1 / rate + 0.5); // Math.round
        if (everyD >= 1 && everyD < 1e9)
        {
            const int64_t every = (int64_t) everyD;
            if (g % every == 0) emit(Tick { g / every, g, tick.time, tick.dur * (double) every });
        }
    }
    if (g % 4 == 0) activity(tick.time, (double) ((g / 4) % 4));
}
} // namespace phase
