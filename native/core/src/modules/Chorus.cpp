#include "Chorus.h"

#include <algorithm>

namespace phase
{
void ChorusState::adopt(const ChorusParams& p, double now) noexcept
{
    fxGlide(freq[0], p.rate, now);
    fxGlide(freq[1], p.rate * kRateR, now);
    fxGlide(lfoGain, p.depth * kDepth, now); // both LFO gains get the same value
    mixG.setMix(p.mix, now);
}

void ChorusState::render(const float* in, float* out, int count, const TimeGrid& grid, int64_t f0) noexcept
{
    const double dt = grid.invSr, sr = grid.sr;
    auto T = [&](int i) { return grid.at(f0 + i); };
    float f0b[kChunk], f1b[kChunk], gb[kChunk], db[kChunk], wb[kChunk];
    freq[0].renderAt(f0b, count, T, dt);
    freq[1].renderAt(f1b, count, T, dt);
    lfoGain.renderAt(gb, count, T, dt);
    mixG.dry.renderAt(db, count, T, dt);
    mixG.wet.renderAt(wb, count, T, dt);
    for (int i = 0; i < count; ++i)
    {
        const float x = in[i];
        const float m0 = lfo[0].tick(f0b[i], dt) * gb[i], m1 = lfo[1].tick(f1b[i], dt) * gb[i];
        const double d0 = std::clamp(kBase + (double) m0, 0.0, kMaxDelay) * sr;
        const double d1 = std::clamp(kBase + (double) m1, 0.0, kMaxDelay) * sr;
        const float yl = line.process(x, d0);
        const float yr = line.readBack(d1);
        out[i] = db[i] * x + wb[i] * 0.5f * (yl + yr);
    }
}

void ChorusState::renderStereo(float* l, float* r, int count, const TimeGrid& grid, int64_t f0) noexcept
{
    const double dt = grid.invSr, sr = grid.sr;
    auto T = [&](int i) { return grid.at(f0 + i); };
    float f0b[kChunk], f1b[kChunk], gb[kChunk], db[kChunk], wb[kChunk];
    freq[0].renderAt(f0b, count, T, dt);
    freq[1].renderAt(f1b, count, T, dt);
    lfoGain.renderAt(gb, count, T, dt);
    mixG.dry.renderAt(db, count, T, dt);
    mixG.wet.renderAt(wb, count, T, dt);
    for (int i = 0; i < count; ++i)
    {
        const float xl = l[i], xr = r[i], x = 0.5f * (xl + xr);
        const float m0 = lfo[0].tick(f0b[i], dt) * gb[i], m1 = lfo[1].tick(f1b[i], dt) * gb[i];
        const double d0 = std::clamp(kBase + (double) m0, 0.0, kMaxDelay) * sr;
        const double d1 = std::clamp(kBase + (double) m1, 0.0, kMaxDelay) * sr;
        const float yl = line.process(x, d0);
        const float yr = line.readBack(d1);
        l[i] = db[i] * xl + wb[i] * yl;
        r[i] = db[i] * xr + wb[i] * yr;
    }
}
} // namespace phase
