// Stereo pan laws (engine part 1). Constant-power with unity at the centre:
//   theta = (p + 1) * pi / 4, gL = sqrt2 * cos(theta), gR = sqrt2 * sin(theta)
// so p = 0 gives exactly 1 / 1 (a centred source is untouched), p = -1 gives sqrt2 / 0 and p = +1 gives 0 / sqrt2.
// Balance (for an input that already carries stereo) attenuates the far side only: p < 0 scales R by 1 + p,
// p > 0 scales L by 1 - p. Gains are smoothed by the caller with the 15 ms one-pole the level knobs use.
#pragma once

#include "Tick.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace phase
{
/** NaN / inf -> 0 (centre), else clamped to -1..1. */
inline double panClamp(double p) noexcept { return std::isfinite(p) ? std::clamp(p, -1.0, 1.0) : 0.0; }

inline void panGains(double p, double& gL, double& gR) noexcept
{
    p = panClamp(p);
    if (p == 0)
    {
        gL = gR = 1.0;
        return;
    }
    const double theta = (p + 1) * (std::numbers::pi / 4);
    gL = std::numbers::sqrt2 * std::cos(theta);
    gR = std::numbers::sqrt2 * std::sin(theta);
    if (std::fabs(gL) < 1e-12) gL = 0; // cos(pi / 2) is ~6e-17, not 0
    if (std::fabs(gR) < 1e-12) gR = 0;
}

inline void panBalance(double p, double& gL, double& gR) noexcept
{
    p = panClamp(p);
    gL = p > 0 ? 1 - p : 1.0;
    gR = p < 0 ? 1 + p : 1.0;
}

/** Smoothed pan of a mono source module (shared by every graph of the patch, like the module's DSP state). */
struct PanState
{
    bool init = false;
    double gL = 1, gR = 1;

    /** Splits the mono `buf` into L (in place) and R (`bufR`) with the gains gliding toward panGains(p). */
    void apply(double p, float* buf, float* bufR, int count, const TimeGrid& grid) noexcept
    {
        double tL, tR;
        panGains(p, tL, tR);
        if (!init)
        {
            init = true;
            gL = tL;
            gR = tR;
        }
        const double c = std::exp(-grid.invSr / 0.015);
        for (int i = 0; i < count; ++i)
        {
            gL = tL + (gL - tL) * c;
            gR = tR + (gR - tR) * c;
            const float x = buf[i];
            bufR[i] = (float) (x * gR);
            buf[i] = (float) (x * gL);
        }
    }
};
} // namespace phase
