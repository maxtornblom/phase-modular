#include "Flanger.h"

#include <algorithm>
#include <cmath>

namespace phase
{
void FlangerState::adopt(const FlangerParams& p, double now) noexcept
{
    fxGlide(freq, p.rate, now);
    fxGlide(lfoGain, p.depth * kDepth, now);
    fxGlide(fb, p.feedback * kFeedback, now);
    mixG.setMix(p.mix, now);
}

void FlangerState::render(const float* in, float* out, int count, const TimeGrid& grid, int64_t f0) noexcept
{
    const double dt = grid.invSr, sr = grid.sr;
    auto T = [&](int i) { return grid.at(f0 + i); };
    float fb_[kChunk], gb[kChunk], kb[kChunk], db[kChunk], wb[kChunk];
    freq.renderAt(fb_, count, T, dt);
    lfoGain.renderAt(gb, count, T, dt);
    fb.renderAt(kb, count, T, dt);
    mixG.dry.renderAt(db, count, T, dt);
    mixG.wet.renderAt(wb, count, T, dt);
    for (int i = 0; i < count; ++i)
    {
        const float x = in[i];
        const float m = lfo.tick(fb_[i], dt) * gb[i];
        const double d = std::clamp(kBase + (double) m, 0.0, kMaxDelay) * sr;
        float y = line.process(x + kb[i] * stale.stale(), d);
        if (!std::isfinite(y)) // native guard against a NaN input (TS has none)
        {
            line.clear();
            stale.clear();
            y = 0;
        }
        stale.push(y);
        out[i] = db[i] * x + wb[i] * y;
    }
}

void FlangerState::renderStereo(float* l, float* r, int count, const TimeGrid& grid, int64_t f0) noexcept
{
    const double dt = grid.invSr, sr = grid.sr;
    auto T = [&](int i) { return grid.at(f0 + i); };
    float fb_[kChunk], gb[kChunk], kb[kChunk], db[kChunk], wb[kChunk];
    freq.renderAt(fb_, count, T, dt);
    lfoGain.renderAt(gb, count, T, dt);
    fb.renderAt(kb, count, T, dt);
    mixG.dry.renderAt(db, count, T, dt);
    mixG.wet.renderAt(wb, count, T, dt);
    for (int i = 0; i < count; ++i)
    {
        const float xl = l[i], xr = r[i], x = 0.5f * (xl + xr);
        const float m = lfo.tick(fb_[i], dt) * gb[i];
        const double d = std::clamp(kBase + (double) m, 0.0, kMaxDelay) * sr;
        const double dB = std::clamp(kBase - (double) m, 0.0, kMaxDelay) * sr; // LFO half a cycle on
        float y = line.process(x + kb[i] * stale.stale(), d);
        float yB = line.readBack(dB);
        if (!std::isfinite(y) || !std::isfinite(yB))
        {
            line.clear();
            stale.clear();
            y = yB = 0;
        }
        stale.push(y);
        const float side = 0.5f * (yB - y);
        l[i] = db[i] * xl + wb[i] * (y + side);
        r[i] = db[i] * xr + wb[i] * (y - side);
    }
}
} // namespace phase
