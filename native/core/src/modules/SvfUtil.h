// Small DSP helpers shared by the native filters (modules/Shapers.cpp, modules/Filters2.cpp).
#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>

namespace phase::svf
{
/** One TPT state-variable filter step (Zavalishin): writes low, band and high; g = tan(pi fc / sr), k = 1 / Q. */
inline void step(double x, double g, double k, double& ic1, double& ic2, double& lo, double& bp, double& hi) noexcept
{
    const double a1 = 1 / (1 + g * (g + k)), a2 = g * a1, a3 = g * a2;
    const double v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
    ic1 = 2 * v1 - ic1, ic2 = 2 * v2 - ic2;
    lo = v2, bp = v1, hi = x - k * v1 - v2;
}
inline double gOf(double hz, double sr) noexcept { return std::tan(std::numbers::pi * std::clamp(hz, 10.0, sr * 0.45) / sr); }
inline double triFold(double v) noexcept { return 4 * std::abs(0.25 * v + 0.25 - std::floor(0.25 * v + 0.75)) - 1; }
/** A filter state: two integrators. */
struct State
{
    double ic1 = 0, ic2 = 0;
    void guard() noexcept
    {
        if (!std::isfinite(ic1) || !std::isfinite(ic2)) ic1 = ic2 = 0;
    }
};
} // namespace phase::svf
