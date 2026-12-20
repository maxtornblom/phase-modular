#include "ExtraFx.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace phase
{
namespace
{
constexpr double kPi = std::numbers::pi;

/** Triangle wavefolder: reflects the signal back at +-1 however far it is pushed. */
inline double fold(double v) noexcept { return 4 * std::abs(0.25 * v + 0.25 - std::floor(0.25 * v + 0.75)) - 1; }

// RBJ audio EQ cookbook biquads (a0 normalised to 1).
struct Coef { double b0, b1, b2, a1, a2; };

Coef shelf(bool high, double hz, double dB, double sr) noexcept
{
    const double A = std::pow(10.0, dB / 40), w = 2 * kPi * std::clamp(hz, 20.0, sr * 0.45) / sr;
    const double cw = std::cos(w), alpha = std::sin(w) / 2 * std::sqrt(2.0), t = 2 * std::sqrt(A) * alpha;
    double b0, b1, b2, a0, a1, a2;
    if (!high)
    {
        b0 = A * ((A + 1) - (A - 1) * cw + t);
        b1 = 2 * A * ((A - 1) - (A + 1) * cw);
        b2 = A * ((A + 1) - (A - 1) * cw - t);
        a0 = (A + 1) + (A - 1) * cw + t;
        a1 = -2 * ((A - 1) + (A + 1) * cw);
        a2 = (A + 1) + (A - 1) * cw - t;
    }
    else
    {
        b0 = A * ((A + 1) + (A - 1) * cw + t);
        b1 = -2 * A * ((A - 1) + (A + 1) * cw);
        b2 = A * ((A + 1) + (A - 1) * cw - t);
        a0 = (A + 1) - (A - 1) * cw + t;
        a1 = 2 * ((A - 1) - (A + 1) * cw);
        a2 = (A + 1) - (A - 1) * cw - t;
    }
    return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
}

/** RBJ 2-pole high-pass / low-pass (Butterworth Q). */
Coef pass(bool high, double hz, double sr) noexcept
{
    const double w = 2 * kPi * std::clamp(hz, 10.0, sr * 0.45) / sr, cw = std::cos(w), alpha = std::sin(w) / (2 * std::sqrt(0.5));
    const double a0 = 1 + alpha, b1 = high ? -(1 + cw) : 1 - cw, b0 = high ? (1 + cw) / 2 : (1 - cw) / 2;
    return { b0 / a0, b1 / a0, b0 / a0, -2 * cw / a0, (1 - alpha) / a0 };
}

Coef peak(double hz, double dB, double q, double sr) noexcept
{
    const double A = std::pow(10.0, dB / 40), w = 2 * kPi * std::clamp(hz, 20.0, sr * 0.45) / sr;
    const double cw = std::cos(w), alpha = std::sin(w) / (2 * q);
    const double a0 = 1 + alpha / A;
    return { (1 + alpha * A) / a0, -2 * cw / a0, (1 - alpha * A) / a0, -2 * cw / a0, (1 - alpha / A) / a0 };
}
} // namespace

void ExtraFxState::designEq(const ExtraParams& p, double sr) noexcept
{
    auto set = [](Biquad& f, const Coef& c) { f.b0 = c.b0; f.b1 = c.b1; f.b2 = c.b2; f.a1 = c.a1; f.a2 = c.a2; };
    set(low, shelf(false, std::clamp(p.lowHz, 20.0, 1000.0), std::clamp(p.a, -18.0, 18.0), sr));
    set(mid, peak(std::clamp(p.c, 60.0, 12000.0), std::clamp(p.b, -18.0, 18.0), std::clamp(p.midQ, 0.2, 10.0), sr));
    set(high, shelf(true, std::clamp(p.highHz, 500.0, 20000.0), std::clamp(p.d, -18.0, 18.0), sr));
    if (p.lowCut > 0) set(cutLo, pass(true, p.lowCut, sr));
    if (p.highCut > 0) set(cutHi, pass(false, p.highCut, sr));
    eqFor = p;
    eqSr = sr;
    eqReady = true;
}

void ExtraFxState::trigger(double t) noexcept
{
    if (nTrig == kTrigQueue) return;
    int k = nTrig++;
    while (k > 0 && trigs[k - 1] > t) trigs[k] = trigs[k - 1], --k; // keep them in time order
    trigs[k] = t;
}

void ExtraFxState::process(const ExtraParams& p, float* buf, int n, const TimeGrid& grid, int64_t f0, double bpm, double startTime,
                           const float* side, const float* cv) noexcept
{
    switch (p.kind)
    {
        case ExtraKind::fold:
        {
            const double drive = std::clamp(p.a, 1.0, 12.0), mix = std::clamp(p.b, 0.0, 1.0);
            // SYMM offsets the signal before the folder (even harmonics); the folded offset is taken off again (no DC in silence)
            const double off = std::clamp(p.c, -1.0, 1.0) * 1.2, rest = fold(off);
            const bool analog = p.d > 0.5;
            const double k = 1 - std::exp(-2 * std::numbers::pi * 7000 / grid.sr); // ANALOG: soft saturation + a 7 kHz smoothing pole
            for (int i = 0; i < n; ++i)
            {
                const double x = buf[i];
                const double d = cv ? std::clamp(drive + cv[i] * 6.0, 1.0, 12.0) : drive; // CV: fold depth (+-6 per unit)
                double y = fold(x * d * 1.5 + off) - rest;
                if (analog)
                {
                    y = std::tanh(1.6 * y) / std::tanh(1.6);
                    foldLp += (y - foldLp) * k;
                    y = foldLp;
                }
                buf[i] = (float) (x * (1 - mix) + 0.9 * y * mix);
            }
            break;
        }
        case ExtraKind::eq:
        {
            if (!eqReady || eqSr != grid.sr || eqFor.a != p.a || eqFor.b != p.b || eqFor.c != p.c || eqFor.d != p.d || eqFor.lowCut != p.lowCut
                || eqFor.highCut != p.highCut || eqFor.midQ != p.midQ || eqFor.lowHz != p.lowHz || eqFor.highHz != p.highHz)
                designEq(p, grid.sr);
            for (int i = 0; i < n; ++i) buf[i] = high.run(mid.run(low.run(buf[i])));
            if (p.lowCut > 0)
                for (int i = 0; i < n; ++i) buf[i] = cutLo.run(buf[i]);
            if (p.highCut > 0)
                for (int i = 0; i < n; ++i) buf[i] = cutHi.run(buf[i]);
            break;
        }
        case ExtraKind::duck:
        {
            // A dip on every `every` beats that recovers over `release`: the pump of a sidechained kick.
            const double depth = std::clamp(p.a, 0.0, 1.0), release = std::clamp(p.b, 0.03, 1.5);
            const double every = std::max(0.125, p.c), beat = 60.0 / std::max(1.0, bpm), cycle = every * beat;
            const double tau = release / (2.5 + 2.5 * (1 - std::clamp(p.d, 0.0, 1.0))); // shape: how sharply it recovers
            constexpr double attack = 0.003;
            const double thr = std::pow(10.0, std::clamp(p.thresh, -60.0, 0.0) / 20), kEnv = std::exp(-1.0 / (0.01 * grid.sr));
            for (int i = 0; i < n; ++i)
            {
                double t;
                if (!p.duckEvents)
                {
                    t = std::fmod(grid.at(f0 + i) - startTime, cycle);
                    if (t < 0) t += cycle;
                }
                else // a dip per TRIG event and per rising crossing of THRESH by the SC signal
                {
                    const double now = grid.at(f0 + i);
                    while (nTrig > 0 && trigs[0] <= now)
                    {
                        dipStart = trigs[0];
                        std::move(trigs + 1, trigs + nTrig, trigs);
                        --nTrig;
                    }
                    if (side)
                    {
                        const double a = std::fabs((double) side[i]);
                        scEnv = a > scEnv ? a : kEnv * scEnv + (1 - kEnv) * a;
                        if (!scAbove && scEnv > thr) dipStart = now;
                        scAbove = scEnv > thr * (scAbove ? 0.7 : 1.0); // (a little hysteresis)
                    }
                    t = now - dipStart;
                }
                const double dip = t < attack ? t / attack : std::exp(-(t - attack) / tau);
                tapBuf[i] = (float) (depth * dip);
                buf[i] = (float) (buf[i] * (1 - depth * dip));
            }
            break;
        }
        case ExtraKind::ringmod:
        {
            const double hz = std::clamp(p.a, 20.0, 4000.0), mix = std::clamp(p.b, 0.0, 1.0);
            for (int i = 0; i < n; ++i) // Y (when patched) is the carrier instead of the FREQ sine; RECT is |X|
            {
                const double x = buf[i], carrier = side ? (double) side[i] : std::sin(2 * kPi * hz * grid.at(f0 + i));
                tapBuf[i] = (float) std::fabs(x);
                buf[i] = (float) (x * (1 - mix) + x * carrier * mix);
            }
            break;
        }
        case ExtraKind::transient:
        {
            // Two envelope followers (fast and slow): where the fast one runs ahead the signal is attacking, where it
            // falls behind it is decaying. The attack and sustain knobs scale those two parts up or down.
            const double atk = std::clamp(p.a, -1.0, 1.0), sus = std::clamp(p.b, -1.0, 1.0);
            const double kf = std::exp(-1.0 / (0.001 * grid.sr)), ks = std::exp(-1.0 / (std::clamp(p.speed, 0.005, 0.5) * grid.sr));
            const double out = p.outDb == 0 ? 1.0 : std::pow(10.0, std::clamp(p.outDb, -24.0, 24.0) / 20);
            for (int i = 0; i < n; ++i)
            {
                const double x = std::abs((double) buf[i]);
                envFast = x > envFast ? x : kf * envFast + (1 - kf) * x;
                envSlow = ks * envSlow + (1 - ks) * x;
                const double r = (envFast + 1e-5) / (envSlow + 1e-5);
                const double g = r >= 1 ? std::pow(r, atk * 0.5) : std::pow(1 / r, sus * 0.5);
                buf[i] = (float) (buf[i] * std::clamp(g, 0.1, 4.0) * out);
            }
            break;
        }
        case ExtraKind::tremolo:
        {
            const double rate = std::clamp(p.a, 0.1, 30.0), depth = std::clamp(p.b, 0.0, 1.0);
            for (int i = 0; i < n; ++i)
            {
                const double lfo = 0.5 + 0.5 * std::sin(2 * kPi * rate * grid.at(f0 + i));
                buf[i] = (float) (buf[i] * (1 - depth * (1 - lfo)));
            }
            break;
        }
    }
}

void ExtraFxState::autoPan(const ExtraParams& p, float* l, float* r, int n, const TimeGrid& grid, int64_t f0) noexcept
{
    const double rate = std::clamp(p.a, 0.1, 30.0), depth = std::clamp(p.b, 0.0, 1.0);
    for (int i = 0; i < n; ++i)
    {
        const double lfo = 0.5 + 0.5 * std::sin(2 * kPi * rate * grid.at(f0 + i));
        l[i] = (float) (l[i] * (1 - depth * (1 - lfo)));
        r[i] = (float) (r[i] * (1 - depth * lfo));
    }
}
} // namespace phase
