#include "Filter.h"

#include <cmath>

namespace phase
{
void FilterState::adopt(const FilterParams& p, double now) noexcept
{
    if (applied && p == last) return; // TS update(): params unchanged -> no apply
    applied = true;
    last = p;
    // glideTo: ignore non-finite, cancelScheduledValues(now), setTargetAtTime(v, now, 0.015)
    if (std::isfinite(p.cutoff))
    {
        freq.cancelScheduledValues(now);
        freq.setTargetAtTime(p.cutoff, now, 0.015);
    }
    if (std::isfinite(p.res))
    {
        q.cancelScheduledValues(now);
        q.setTargetAtTime(p.res, now, 0.015);
    }
}

void FilterState::process(const FilterParams& p, float* buf, int count, const TimeGrid& grid, int64_t f0,
                          const float* cutCents) noexcept
{
    const double dt = grid.invSr;
    auto T = [&](int i) { return grid.at(f0 + i); };
    float fb[kChunk], qb[kChunk];
    freq.renderAt(fb, count, T, dt);
    q.renderAt(qb, count, T, dt);
    for (int i = 0; i < count; ++i)
    {
        const float det = cutCents ? (p.cvAmt == 1 ? cutCents[i] : (float) (cutCents[i] * p.cvAmt)) : 0.0f;
        if (fb[i] != lastF || qb[i] != lastQ || det != lastDet)
        {
            lastF = fb[i];
            lastQ = qb[i];
            lastDet = det;
            const double f = lastF * std::exp2(lastDet / 1200.0);
            if (p.highpass) bq.setHighpass(f, grid.sr, lastQ);
            else bq.setLowpass(f, grid.sr, lastQ);
            if (p.bands)
            {
                bp.setBandpass(f, grid.sr, std::pow(10.0, lastQ / 20)); // (Q in dB -> linear)
                hp.setHighpass(f, grid.sr, lastQ);
            }
        }
        if (p.bands)
        {
            bandBuf[0][i] = bp.process(buf[i]);
            bandBuf[1][i] = hp.process(buf[i]);
        }
        buf[i] = bq.process(buf[i]);
    }
}
} // namespace phase
