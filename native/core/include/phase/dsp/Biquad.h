// BiquadFilterNode with the Web Audio spec coefficient formulas (Audio EQ Cookbook variant):
// lowpass/highpass take Q in dB, bandpass takes linear Q. Static coefficients, double precision state.
#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>

namespace phase::dsp
{
class Biquad
{
public:
    /** Web Audio default Q is 1 (dB for lowpass/highpass). */
    void setLowpass(double freq, double sampleRate, double qDb = 1) noexcept { design(Type::lowpass, freq, sampleRate, qDb); }
    void setHighpass(double freq, double sampleRate, double qDb = 1) noexcept { design(Type::highpass, freq, sampleRate, qDb); }
    void setBandpass(double freq, double sampleRate, double q = 1) noexcept { design(Type::bandpass, freq, sampleRate, q); }

    void reset() noexcept { x1 = x2 = y1 = y2 = 0; }

    float process(float in) noexcept
    {
        const double x = in;
        const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1;
        x1 = x;
        y2 = y1;
        y1 = y;
        return (float) y;
    }

    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;

private:
    enum class Type { lowpass, highpass, bandpass };

    void design(Type type, double freq, double sr, double q) noexcept
    {
        const double nyq = sr * 0.5;
        const double f = std::clamp(freq, 0.0, nyq) / nyq; // normalised 0..1 as in the spec
        if (type == Type::bandpass)
        {
            if (f <= 0 || f >= 1) { setCoeffs(0, 0, 0, 1, 0, 0); return; }
            if (q <= 0) { setCoeffs(1, 0, 0, 1, 0, 0); return; }
        }
        else
        {
            if (f >= 1) { type == Type::lowpass ? setCoeffs(1, 0, 0, 1, 0, 0) : setCoeffs(0, 0, 0, 1, 0, 0); return; }
            if (f <= 0) { type == Type::lowpass ? setCoeffs(0, 0, 0, 1, 0, 0) : setCoeffs(1, 0, 0, 1, 0, 0); return; }
        }
        const double w0 = std::numbers::pi * f;
        const double cw = std::cos(w0), sw = std::sin(w0);
        switch (type)
        {
            case Type::lowpass:
            {
                const double alpha = sw / (2 * std::pow(10.0, q / 20));
                setCoeffs((1 - cw) / 2, 1 - cw, (1 - cw) / 2, 1 + alpha, -2 * cw, 1 - alpha);
                break;
            }
            case Type::highpass:
            {
                const double alpha = sw / (2 * std::pow(10.0, q / 20));
                setCoeffs((1 + cw) / 2, -(1 + cw), (1 + cw) / 2, 1 + alpha, -2 * cw, 1 - alpha);
                break;
            }
            case Type::bandpass:
            {
                const double alpha = sw / (2 * q);
                setCoeffs(alpha, 0, -alpha, 1 + alpha, -2 * cw, 1 - alpha);
                break;
            }
        }
    }

    void setCoeffs(double nb0, double nb1, double nb2, double na0, double na1, double na2) noexcept
    {
        b0 = nb0 / na0;
        b1 = nb1 / na0;
        b2 = nb2 / na0;
        a1 = na1 / na0;
        a2 = na2 / na0;
    }

    double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
};
} // namespace phase::dsp
