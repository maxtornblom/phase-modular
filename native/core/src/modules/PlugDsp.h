// DSP helpers that the plug modules (Plug.h) share.
#pragma once
#include "Plug.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace phase::plugdsp
{
constexpr double kTau = 2 * std::numbers::pi;

inline double blep(double t, double dt) noexcept // the residual that rounds a hard edge
{
    if (t < dt) { t /= dt; return t + t - t * t - 1; }
    if (t > 1 - dt) { t = (t - 1) / dt; return t * t + t + t + 1; }
    return 0;
}
inline double wrap(double x) noexcept { return x - std::floor(x); }
inline double hz(double midi) noexcept { return 440 * std::exp2((midi - 69) / 12); }
inline float cvAt(const PlugIo& io, int k, int i) noexcept { return io.cv[(size_t) k] ? io.cv[(size_t) k][i] : 0.0f; }
inline double clamp01(double x) noexcept { return std::clamp(x, 0.0, 1.0); }

/** State variable filter (topology preserving), set once per block. */
struct Svf
{
    double g = 0, k = 1, a1 = 0, a2 = 0, a3 = 0, s1 = 0, s2 = 0;
    void set(double f, double q, double sr) noexcept
    {
        g = std::tan(std::numbers::pi * std::min(f, sr * 0.45) / sr);
        k = 1 / q;
        a1 = 1 / (1 + g * (g + k)), a2 = g * a1, a3 = g * a2;
    }
    double band = 0;
    double low(double x) noexcept
    {
        const double v3 = x - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3;
        s1 = 2 * v1 - s1, s2 = 2 * v2 - s2;
        band = v1;
        return v2;
    }
};

/** The slow wander of an old oscillator, in cents: a fixed offset and two drifts, different for each `seed`. */
inline double ageCents(uint32_t seed, double t, double age) noexcept
{
    if (age <= 0) return 0;
    uint32_t h = seed * 2654435761u ^ 0x5bd1e995u;
    h ^= h >> 15;
    const double a = (h & 0xffff) / 65535.0, b = ((h >> 16) & 0xff) / 255.0, c = (h >> 24) / 255.0;
    return age * ((a * 2 - 1) * 9 + 6 * std::sin(kTau * (0.13 * t + b)) + 3 * std::sin(kTau * (0.31 * t + c)));
}

/** A pitch that follows note events; silent until the first one when a cable is there. */
struct Pitch
{
    double midi = 60;
    bool started = false;
};
} // namespace phase::plugdsp
