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
    set(low, shelf(false, 140, std::clamp(p.a, -18.0, 18.0), sr));
    set(mid, peak(std::clamp(p.c, 60.0, 12000.0), std::clamp(p.b, -18.0, 18.0), 0.9, sr));
    set(high, shelf(true, 6500, std::clamp(p.d, -18.0, 18.0), sr));
    eqFor = p;
    eqSr = sr;
    eqReady = true;
}

void ExtraFxState::process(const ExtraParams& p, float* buf, int n, const TimeGrid& grid, int64_t f0, double bpm, double startTime) noexcept
{
    switch (p.kind)
    {
        case ExtraKind::fold:
        {
            const double drive = std::clamp(p.a, 1.0, 12.0), mix = std::clamp(p.b, 0.0, 1.0);
            for (int i = 0; i < n; ++i)
            {
                const double x = buf[i];
                buf[i] = (float) (x * (1 - mix) + 0.9 * fold(x * drive * 1.5) * mix);
            }
            break;
        }
        case ExtraKind::eq:
        {
            if (!eqReady || eqSr != grid.sr || eqFor.a != p.a || eqFor.b != p.b || eqFor.c != p.c || eqFor.d != p.d) designEq(p, grid.sr);
            for (int i = 0; i < n; ++i) buf[i] = high.run(mid.run(low.run(buf[i])));
            break;
        }
        case ExtraKind::duck:
        {
            // A dip on every `every` beats that recovers over `release`: the pump of a sidechained kick.
            const double depth = std::clamp(p.a, 0.0, 1.0), release = std::clamp(p.b, 0.03, 1.5);
            const double every = std::max(0.125, p.c), beat = 60.0 / std::max(1.0, bpm), cycle = every * beat;
            const double tau = release / (2.5 + 2.5 * (1 - std::clamp(p.d, 0.0, 1.0))); // shape: how sharply it recovers
            constexpr double attack = 0.003;
            for (int i = 0; i < n; ++i)
            {
                double t = std::fmod(grid.at(f0 + i) - startTime, cycle);
                if (t < 0) t += cycle;
                const double dip = t < attack ? t / attack : std::exp(-(t - attack) / tau);
                buf[i] = (float) (buf[i] * (1 - depth * dip));
            }
            break;
        }
        case ExtraKind::ringmod:
        {
            const double hz = std::clamp(p.a, 20.0, 4000.0), mix = std::clamp(p.b, 0.0, 1.0);
            for (int i = 0; i < n; ++i)
            {
                const double x = buf[i], carrier = std::sin(2 * kPi * hz * grid.at(f0 + i));
                buf[i] = (float) (x * (1 - mix) + x * carrier * mix);
            }
            break;
        }
        case ExtraKind::transient:
        {
            // Two envelope followers (fast and slow): where the fast one runs ahead the signal is attacking, where it
            // falls behind it is decaying. The attack and sustain knobs scale those two parts up or down.
            const double atk = std::clamp(p.a, -1.0, 1.0), sus = std::clamp(p.b, -1.0, 1.0);
            const double kf = std::exp(-1.0 / (0.001 * grid.sr)), ks = std::exp(-1.0 / (0.06 * grid.sr));
            for (int i = 0; i < n; ++i)
            {
                const double x = std::abs((double) buf[i]);
                envFast = x > envFast ? x : kf * envFast + (1 - kf) * x;
                envSlow = ks * envSlow + (1 - ks) * x;
                const double r = (envFast + 1e-5) / (envSlow + 1e-5);
                const double g = r >= 1 ? std::pow(r, atk * 0.5) : std::pow(1 / r, sus * 0.5);
                buf[i] = (float) (buf[i] * std::clamp(g, 0.1, 4.0));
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
