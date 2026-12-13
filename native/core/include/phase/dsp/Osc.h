// Phase-accumulator oscillators matching OscillatorNode start phase (0 at the start frame).
// Square uses PolyBLEP (Web Audio's square is band-limited; naive squares alias badly at high harmonics).
// Triangle is naive (Web Audio's triangle harmonics fall as 1/n^2, aliasing is negligible at drum pitches).
#pragma once

#include <cmath>
#include <numbers>

namespace phase::dsp
{
class Osc
{
public:
    enum class Wave { sine, triangle, square, saw };

    void reset(Wave w) noexcept
    {
        wave = w;
        phase = 0;
    }

    /** Current sample, then advance by freq (Hz, may be negative) at the given sample period. */
    float tick(double freq, double dt) noexcept
    {
        const double inc = freq * dt;
        float out = 0;
        switch (wave)
        {
            case Wave::sine: out = (float) std::sin(2 * std::numbers::pi * phase); break;
            case Wave::triangle:
                out = (float) (phase < 0.25 ? 4 * phase : phase < 0.75 ? 2 - 4 * phase : 4 * phase - 4);
                break;
            case Wave::square:
            {
                const double d = std::fabs(inc);
                double v = phase < 0.5 ? 1.0 : -1.0;
                v += blep(phase, d);
                double p2 = phase + 0.5;
                if (p2 >= 1) p2 -= 1;
                v -= blep(p2, d);
                out = (float) v;
                break;
            }
            case Wave::saw:
            {
                // Web Audio sawtooth: 0 at phase 0, rising to +1, wrapping to -1 at phase 0.5.
                double p2 = phase + 0.5;
                if (p2 >= 1) p2 -= 1;
                out = (float) (2 * p2 - 1 - blep(p2, std::fabs(inc)));
                break;
            }
        }
        phase += inc;
        phase -= std::floor(phase); // wraps both directions
        return out;
    }

    double phase = 0;
    Wave wave = Wave::sine;

private:
    static double blep(double t, double dt) noexcept
    {
        if (dt <= 0 || dt >= 0.5) return 0;
        if (t < dt)
        {
            t /= dt;
            return t + t - t * t - 1;
        }
        if (t > 1 - dt)
        {
            t = (t - 1) / dt;
            return t * t + t + t + 1;
        }
        return 0;
    }
};
} // namespace phase::dsp
