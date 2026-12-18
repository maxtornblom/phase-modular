#include "Width.h"

#include <algorithm>
#include <cmath>

namespace phase
{
void WidthState::adopt(const WidthParams& p, double now) noexcept
{
    const double w = std::clamp(p.width, 0.0, 2.0), h = std::clamp(p.haas, 0.0, WidthParams::kMaxHaas) / 1000;
    if (!applied) // a new module starts at its knob values (no glide in from the defaults)
    {
        applied = true;
        if (std::isfinite(w)) width.reset(w);
        if (std::isfinite(h)) haas.reset(h);
        return adoptBass(p);
    }
    fxGlide(width, w, now);
    fxGlide(haas, h, now);
    adoptBass(p);
}

void WidthState::adoptBass(const WidthParams& p) noexcept
{
    if (std::isfinite(p.bassHz)) bassHz = std::clamp(p.bassHz, 20.0, 2000.0);
}

void WidthState::process(float* l, float* r, int count, const TimeGrid& grid, int64_t f0) noexcept
{
    const double dt = grid.invSr, sr = grid.sr;
    auto T = [&](int i) { return grid.at(f0 + i); };
    if (bassHz != hpHz || sr != hpSr)
    {
        hpHz = bassHz;
        hpSr = sr;
        hp.setHighpass(hpHz, sr, -3.0103); // Q 1/sqrt(2) (in dB): Butterworth
    }
    float wb[kChunk], hb[kChunk];
    width.renderAt(wb, count, T, dt);
    haas.renderAt(hb, count, T, dt);
    for (int i = 0; i < count; ++i)
    {
        const float xl = l[i], xr = r[i];
        const float s = 0.5f * (xl - xr);
        float high = hp.process(std::isfinite(s) ? s : 0.0f); // always runs: the filter stays warm across width changes
        if (!std::isfinite(high))
        {
            hp.reset();
            high = 0;
        }
        const float w = wb[i];
        float yl = xl, yr = xr;
        if (w != 1.0f)
        {
            const float m = 0.5f * (xl + xr);
            const float s2 = std::min(w, 1.0f) * s + std::max(w - 1.0f, 0.0f) * high;
            yl = m + s2;
            yr = m - s2;
        }
        const double d = std::clamp((double) hb[i], 0.0, WidthParams::kMaxHaas / 1000) * sr;
        const float delayed = line.process(std::isfinite(yr) ? yr : 0.0f, d);
        l[i] = yl;
        r[i] = d > 0 ? delayed : yr;
    }
}
} // namespace phase
