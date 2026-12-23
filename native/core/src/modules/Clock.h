// Clock distributor (port of ClockModule.onStep, src/engine/modules/control.ts).
#pragma once

#include "Tick.h"
#include "phase/Semantics.h"

#include <algorithm>
#include <cmath>

namespace phase
{
struct ClockParams
{
    double rate = 1; // Number(params.rate) — the select stores "0.25" | "0.5" | "1" | "2"
    bool run = true;
    int64_t resetEvery = 0; // `rst` pulses at transport start and every resetEvery bars (0 = start only)
};

/** Clock output ids: index of the port in the clock's PortDef list (Semantics.cpp pClock). */
enum ClockOut : uint8_t
{
    kClockOut = 0, // legacy `out` (rate / run), clockOnStep
    kClockS16, kClockS8, kClockS4, kClockBar, kClockBar2, kClockBar4, kClockT8, kClockT16,
    kClockRst,
    kClockOuts
};

/**
 * `rst`: a pulse on master step 0 (transport start) and on every resetEvery-th bar line. Returns true and fills
 * `out` (index = number of the reset since the start) when the clock resets at this step.
 */
inline bool clockResetAt(const ClockParams& p, const Tick& tick, Tick& out) noexcept
{
    if (!p.run) return false;
    const int64_t g = tick.globalStep;
    const int64_t every = p.resetEvery > 0 ? 16 * p.resetEvery : 0;
    if (g != 0 && !(every > 0 && g > 0 && g % every == 0)) return false;
    out = Tick { every > 0 ? g / every : 0, g, tick.time, every > 0 ? tick.dur * (double) every : tick.dur };
    return true;
}

/**
 * The fixed-interval outputs s16 .. t16 (not `out`, not `rst`), for the outputs whose bit is set in `mask`.
 * emit(ClockOut, const Tick&). Straight outputs fire on their master step (swung time, Tick.index = g / every);
 * triplets t8 (every 4/3 steps) and t16 (every 2/3 steps) emit the ticks that fall in [g, g + 1), timed from
 * the step's unswung time `unswung`, Tick.index = triplet counter since step 0.
 */
template <class Emit>
inline void clockOnStepOuts(const ClockParams& p, const Tick& tick, double unswung, uint32_t mask, Emit&& emit) noexcept
{
    if (!p.run || tick.globalStep < 0) return;
    const int64_t g = tick.globalStep;
    const double dur = tick.dur;
    struct Straight { ClockOut out; int64_t every; };
    static constexpr Straight kStraight[] = { { kClockS16, 1 }, { kClockS8, 2 }, { kClockS4, 4 },
                                              { kClockBar, 16 }, { kClockBar2, 32 }, { kClockBar4, 64 } };
    for (const Straight& s : kStraight)
        if ((mask & (1u << s.out)) && g % s.every == 0)
            emit(s.out, Tick { g / s.every, g, tick.time, dur * (double) s.every });
    if (mask & (1u << kClockT8)) // tick k at 4k/3 steps
        for (int64_t k = (3 * g + 3) / 4; 4 * k < 3 * g + 3; ++k)
            emit(kClockT8, Tick { k, g, unswung + (double) (4 * k - 3 * g) / 3.0 * dur, dur * 4.0 / 3.0 });
    if (mask & (1u << kClockT16)) // tick k at 2k/3 steps
        for (int64_t k = (3 * g + 1) / 2; 2 * k < 3 * g + 3; ++k)
            emit(kClockT16, Tick { k, g, unswung + (double) (2 * k - 3 * g) / 3.0 * dur, dur * 2.0 / 3.0 });
}

/**
 * Seconds from pulse `t` of output `out` to the next one on that output, with the swing of both (t.dur is the even spacing).
 * `step` is the master step the pulse was made on, `unswung` that step's time without swing.
 */
inline double clockPulseGap(uint8_t out, const Tick& t, const Tick& step, double unswung, double swing) noexcept
{
    if (out == kClockT8 || out == kClockT16) return t.dur;    // triplets do not swing
    if (t.dur < step.dur && t.index % 2 == 0) return t.dur;   // rate 2: the other half of this step
    const int64_t every = std::max<int64_t>(1, std::llround(t.dur / step.dur));
    return unswung + (double) every * step.dur + swingOffset(step.globalStep + every, swing, step.dur) - t.time;
}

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
