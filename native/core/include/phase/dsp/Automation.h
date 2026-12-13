// Web Audio AudioParam automation (setValueAtTime, linear/exponential ramps, setTargetAtTime,
// cancelScheduledValues, cancelAndHoldAtTime) evaluated at absolute engine times.
// Fixed capacity, no allocation; real-time safe. Events that lie in the past are folded into a base state.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace phase::dsp
{
class AutomatedParam
{
public:
    static constexpr int kMaxEvents = 16;

    AutomatedParam() noexcept { reset(0); }
    explicit AutomatedParam(double intrinsic) noexcept { reset(intrinsic); }

    /** Drop every event and hold `v` (the param's intrinsic value). */
    void reset(double v) noexcept
    {
        n = 0;
        base = Base {};
        base.holdV = v;
        segValid = false;
    }

    bool setValueAtTime(double v, double t) noexcept { return insert({ t, v, 0, Kind::set }); }
    bool linearRampToValueAtTime(double v, double t) noexcept { return insert({ t, v, 0, Kind::linear }); }
    /** Web Audio throws for v == 0; such calls are ignored (returns false). */
    bool exponentialRampToValueAtTime(double v, double t) noexcept
    {
        if (v == 0 || !std::isfinite(v)) return false;
        return insert({ t, v, 0, Kind::exp });
    }
    bool setTargetAtTime(double target, double t, double tc) noexcept
    {
        if (!(tc >= 0)) return false;
        if (tc == 0) return setValueAtTime(target, t); // spec: tc 0 jumps to the target
        return insert({ t, target, tc, Kind::target });
    }

    /** Remove events whose time is >= t. */
    void cancelScheduledValues(double t) noexcept
    {
        int k = 0;
        while (k < n && ev[(size_t) k].time < t) ++k;
        n = k;
        segValid = false;
    }

    /** Hold the automation value that time t would have had; drop everything after it. */
    void cancelAndHoldAtTime(double t) noexcept
    {
        const double v = valueAt(t);
        int k = 0;
        while (k < n && ev[(size_t) k].time < t) ++k;
        // a ramp ending after t that is already running at t is truncated to end at t with value v
        Kind truncated = Kind::set;
        if (k < n && (ev[(size_t) k].kind == Kind::linear || ev[(size_t) k].kind == Kind::exp)) truncated = ev[(size_t) k].kind;
        n = k;
        if (truncated == Kind::exp && v == 0) truncated = Kind::set;
        // the curve up to t is unchanged: keep the running segment, end it at t
        const bool keep = segValid;
        const double until = std::min(segUntil, t);
        insert({ t, v, 0, truncated });
        if (keep)
        {
            segValid = true;
            segUntil = until;
        }
    }

    /** Value at time t (does not change state; t must be >= the last folded event time). */
    double valueAt(double t) const noexcept
    {
        Base b = base;
        int k = 0;
        while (k < n && ev[(size_t) k].time <= t) apply(b, ev[(size_t) k++]);
        return evalAt(b, k < n ? &ev[(size_t) k] : nullptr, t);
    }

    /** k-rate read: folds the events at or before t (frees their slots), then returns valueAt(t). */
    double foldValueAt(double t) noexcept
    {
        fold(t);
        segValid = false;
        return valueAt(t);
    }

    /**
     * Render values at times time(i), i in [0, count); time(i) must be strictly increasing and never go
     * backwards across calls. The incremental segment state persists across calls and is re-derived
     * (closed form) only at event boundaries or after a structural edit, so the output does not depend on
     * how the timeline is cut into blocks.
     */
    template <class TimeFn>
    void renderAt(float* out, int count, TimeFn&& time, double dt) noexcept
    {
        for (int i = 0; i < count; ++i)
        {
            const double t = time(i);
            if (!segValid || t >= segUntil) recompute(t, dt);
            out[i] = (float) segV;
            switch (segKind)
            {
                case 1: segV += segStep; break;
                case 2: segV *= segStep; break;
                case 3: segV = segTarget + (segV - segTarget) * segStep; break;
                default: break;
            }
        }
    }

    /** Convenience: times t0 + i*dt. */
    void render(float* out, int count, double t0, double dt) noexcept
    {
        renderAt(out, count, [=](int i) { return t0 + i * dt; }, dt);
    }

    int eventCount() const noexcept { return n; }

private:
    enum class Kind : uint8_t { set, linear, exp, target };
    enum class BaseKind : uint8_t { hold, target };
    struct Ev
    {
        double time;
        double value;
        double tc;
        Kind kind;
    };
    struct Base
    {
        BaseKind kind = BaseKind::hold;
        double holdV = 0;
        double tgtT = 0, tgtV0 = 0, target = 0, tc = 1;
        double lastTime = 0; // time of the last folded event (start of a following ramp)
    };

    static double baseValue(const Base& b, double t) noexcept
    {
        if (b.kind == BaseKind::hold) return b.holdV;
        return b.target + (b.tgtV0 - b.target) * std::exp(-(t - b.tgtT) / b.tc);
    }

    static void apply(Base& b, const Ev& e) noexcept
    {
        if (e.kind == Kind::target)
        {
            const double v0 = baseValue(b, e.time);
            b.kind = BaseKind::target;
            b.tgtT = e.time;
            b.tgtV0 = v0;
            b.target = e.value;
            b.tc = e.tc;
        }
        else
        {
            b.kind = BaseKind::hold;
            b.holdV = e.value;
        }
        b.lastTime = e.time;
    }

    // Value at t given the folded base and the first future event (t < next->time).
    static double evalAt(const Base& b, const Ev* next, double t) noexcept
    {
        if (next && (next->kind == Kind::linear || next->kind == Kind::exp))
        {
            // ramps start at the previous event; if that was a SetTarget, from the value just before it
            const double T0 = b.lastTime;
            const double V0 = b.kind == BaseKind::target ? b.tgtV0 : b.holdV;
            const double T1 = next->time, V1 = next->value;
            if (T1 <= T0 || t < T0) return baseValue(b, t);
            const double f = (t - T0) / (T1 - T0);
            if (next->kind == Kind::linear) return V0 + (V1 - V0) * f;
            if (V0 * V1 <= 0) return V0; // opposite signs / zero start: hold V0 until T1
            return V0 * std::pow(V1 / V0, f);
        }
        return baseValue(b, t);
    }

    void recompute(double t, double dt) noexcept
    {
        fold(t);
        const Ev* nx = n > 0 ? &ev[0] : nullptr;
        segUntil = nx ? nx->time : std::numeric_limits<double>::infinity();
        segV = evalAt(base, nx, t);
        segKind = 0;
        segStep = 0;
        if (nx && (nx->kind == Kind::linear || nx->kind == Kind::exp))
        {
            const double T0 = base.lastTime, V0 = base.kind == BaseKind::target ? base.tgtV0 : base.holdV;
            if (nx->time > T0 && t >= T0)
            {
                if (nx->kind == Kind::linear)
                {
                    segKind = 1;
                    segStep = (nx->value - V0) * dt / (nx->time - T0);
                }
                else if (V0 * nx->value > 0)
                {
                    segKind = 2;
                    segStep = std::pow(nx->value / V0, dt / (nx->time - T0));
                }
            }
        }
        else if (base.kind == BaseKind::target)
        {
            segKind = 3;
            segTarget = base.target;
            segStep = std::exp(-dt / base.tc);
        }
        segValid = true;
    }

    void fold(double t) noexcept
    {
        int k = 0;
        while (k < n && ev[(size_t) k].time <= t) apply(base, ev[(size_t) k++]);
        if (k == 0) return;
        for (int j = k; j < n; ++j) ev[(size_t) (j - k)] = ev[(size_t) j];
        n -= k;
    }

    bool insert(const Ev& e) noexcept
    {
        if (!std::isfinite(e.time) || !std::isfinite(e.value)) return false;
        if (n >= kMaxEvents) return false;
        int k = n;
        while (k > 0 && ev[(size_t) (k - 1)].time > e.time) --k; // after events with the same time
        for (int j = n; j > k; --j) ev[(size_t) j] = ev[(size_t) (j - 1)];
        ev[(size_t) k] = e;
        ++n;
        // A future set/target only shortens the current segment; a ramp that becomes the next event
        // redefines it.
        if (segValid && e.time < segUntil)
        {
            if (e.kind == Kind::linear || e.kind == Kind::exp) segValid = false;
            else segUntil = e.time;
        }
        return true;
    }

    std::array<Ev, kMaxEvents> ev {};
    int n = 0;
    Base base;
    // incremental segment state (valid until segUntil)
    bool segValid = false;
    int segKind = 0; // 0 const, 1 add, 2 mul, 3 target
    double segV = 0, segStep = 0, segTarget = 0;
    double segUntil = 0;
};
} // namespace phase::dsp
