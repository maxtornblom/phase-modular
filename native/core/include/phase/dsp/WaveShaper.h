// WaveShaperNode: curve lookup with linear interpolation (Web Audio spec mapping) and optional 2x
// oversampling (zero-stuff -> half-band FIR -> shape -> half-band FIR -> decimate).
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <vector>

namespace phase::dsp
{
/** shaperCurve from src/engine/synth/util.ts. Not real-time (allocates). mode: 0 soft, 1 hard, 2 fold. */
inline std::vector<float> shaperCurve(double drive, int mode = 0, int n = 2048)
{
    std::vector<float> c((size_t) n);
    const double k = 1 + drive * 30;
    for (int i = 0; i < n; ++i)
    {
        const double x = ((double) i / (n - 1)) * 2 - 1;
        double y;
        if (mode == 1) y = std::fmax(-1.0, std::fmin(1.0, x * k * 0.5)) * 0.9;
        else if (mode == 2) y = std::sin(x * (1 + drive * 6) * std::numbers::pi * 0.5) * 0.9;
        else y = std::tanh(x * k) / std::tanh(k);
        c[(size_t) i] = (float) y; // Float32Array storage
    }
    return c;
}

/** Spec curve mapping: v = (N-1)/2 * (x + 1), linear interpolation, clamped at the ends. */
inline float applyCurve(const float* curve, int n, float x) noexcept
{
    if (!curve || n <= 0) return x;
    if (n == 1) return curve[0];
    const double v = (n - 1) * 0.5 * ((double) x + 1);
    if (!(v > 0)) return curve[0];
    if (v >= n - 1) return curve[n - 1];
    const int k = (int) v;
    const double f = v - k;
    return (float) ((1 - f) * curve[k] + f * curve[k + 1]);
}

class Oversampler2x
{
public:
    static constexpr int kTaps = 31;
    /** (Kick and bass only, which are all driven. What blends dry and driven sound uses DrivenBlend below.) Chromium's WaveShaperNode delays the oversampled signal by 128 frames (oversample '2x') or 192 ('4x'); the shorter
     *  FIR here is padded with a plain delay to `totalLatency` so a dry + shaped parallel sum combs exactly as in
     *  the Web Audio engine. 0 = no padding (just the filter latency). */
    static constexpr int kChromium2x = 128, kChromium4x = 192;

    explicit Oversampler2x(int totalLatency = 0) : pad(std::max(0, totalLatency - (kTaps - 1) / 2))
    {
        if (pad > 0) padLine.assign((size_t) pad, 0.0f);
        // Blackman-windowed sinc, cutoff at the base-rate Nyquist (quarter of the 2x rate), unity DC gain.
        const int m = kTaps - 1;
        double sum = 0;
        for (int i = 0; i < kTaps; ++i)
        {
            const double x = i - m / 2.0;
            const double s = x == 0 ? 0.5 : std::sin(std::numbers::pi * 0.5 * x) / (std::numbers::pi * x);
            const double w = 0.42 - 0.5 * std::cos(2 * std::numbers::pi * i / m) + 0.08 * std::cos(4 * std::numbers::pi * i / m);
            h[(size_t) i] = s * w;
            sum += h[(size_t) i];
        }
        for (auto& v : h) v /= sum;
        reset();
    }

    void reset() noexcept
    {
        up.fill(0);
        down.fill(0);
        upPos = downPos = 0;
        std::fill(padLine.begin(), padLine.end(), 0.0f);
        padPos = 0;
    }

    /** One base-rate sample through curve at 2x. */
    float process(float x, const float* curve, int n) noexcept
    {
        float y = 0;
        for (int phaseIdx = 0; phaseIdx < 2; ++phaseIdx)
        {
            push(up, upPos, phaseIdx == 0 ? 2.0 * x : 0.0); // zero-stuffing halves the gain; x2 restores it
            const double u = fir(up, upPos);
            push(down, downPos, applyCurve(curve, n, (float) u));
            const double d = fir(down, downPos);
            if (phaseIdx == 1) y = (float) d; // decimate
        }
        if (pad > 0)
        {
            const float out = padLine[(size_t) padPos];
            padLine[(size_t) padPos] = y;
            padPos = padPos + 1 == pad ? 0 : padPos + 1;
            return out;
        }
        return y;
    }

    static constexpr int latencySamples() { return (kTaps - 1) / 2; } // at the base rate (2 filters at 2x)

private:
    using Line = std::array<double, kTaps>;
    static void push(Line& l, int& pos, double v) noexcept
    {
        pos = pos == 0 ? kTaps - 1 : pos - 1;
        l[(size_t) pos] = v;
    }
    double fir(const Line& l, int pos) const noexcept
    {
        double acc = 0;
        for (int i = 0; i < kTaps; ++i)
        {
            int j = pos + i;
            if (j >= kTaps) j -= kTaps;
            acc += h[(size_t) i] * l[(size_t) j];
        }
        return acc;
    }

    int pad = 0, padPos = 0;
    std::vector<float> padLine;
    std::array<double, kTaps> h {};
    Line up {}, down {};
    int upPos = 0, downPos = 0;
};

/** A driven sound to be mixed with the dry one: process() gives the driven sample and turns `x` into the dry one of the same moment. The
 *  oversampling filters come out 15 frames late; without the same delay the two would cancel at some frequencies (this used to be 128 or
 *  192 frames, as in a browser: a hole at 190 or 125 Hz, in the middle of kicks and basses). */
class DrivenBlend
{
public:
    float process(float& x, float in, const float* curve, int n) noexcept
    {
        const float y = shaper.process(in, curve, n);
        const float late = line[(size_t) at];
        line[(size_t) at] = x;
        at = at + 1 == kLate ? 0 : at + 1;
        x = late;
        return y;
    }

private:
    static constexpr int kLate = Oversampler2x::latencySamples();
    Oversampler2x shaper;
    std::array<float, (size_t) kLate> line {};
    int at = 0;
};
} // namespace phase::dsp
