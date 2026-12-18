#include "Delay.h"

#include <algorithm>
#include <cmath>

namespace phase
{
void DelayState::adopt(const DelayParams& p, double bpm, double now) noexcept
{
    if (!wired || p.pingpong != ping) // wire(): only on a change; the delay lines keep their contents
    {
        wired = true;
        ping = p.pingpong;
    }
    fxGlide(delayTime, p.delaySeconds(bpm), now, 0.05);
    fxGlide(fb, std::min(p.feedback, DelayParams::kMaxFeedback), now); // NaN passes through as before
    fxGlide(toneF, p.tone, now);
    mixG.setMix(p.mix, now);
}

void DelayState::clearState() noexcept
{
    dl.clear();
    dr.clear();
    toneL.reset();
    toneR.reset();
    staleL.clear();
    staleR.clear();
}

void DelayState::render(const float* in, float* out, int count, const TimeGrid& grid, int64_t f0) noexcept
{
    const double dt = grid.invSr, sr = grid.sr;
    auto T = [&](int i) { return grid.at(f0 + i); };
    float dtb[kChunk], gb[kChunk], fq[kChunk], db[kChunk], wb[kChunk];
    delayTime.renderAt(dtb, count, T, dt);
    fb.renderAt(gb, count, T, dt);
    toneF.renderAt(fq, count, T, dt);
    mixG.dry.renderAt(db, count, T, dt);
    mixG.wet.renderAt(wb, count, T, dt);
    for (int i = 0; i < count; ++i)
    {
        if (fq[i] != lastF || sr != lastSr) // BiquadFilterNode: per-sample coefficients while automated
        {
            lastF = fq[i];
            lastSr = sr;
            toneL.setLowpass(lastF, sr, 1);
            toneR.setLowpass(lastF, sr, 1);
        }
        const float x = in[i], g = gb[i];
        const double d = std::clamp((double) dtb[i], 0.0, kMaxDelay) * sr;
        float hl, hr;
        if (!ping)
        {
            hl = toneL.process(dl.process(x + g * staleL.stale(), d));
            hr = toneR.process(dr.process(x + g * staleR.stale(), d));
        }
        else
        {
            hr = toneR.process(dr.process(g * staleL.stale(), d));
            hl = toneL.process(dl.process(x + g * hr, d));
        }
        staleL.push(hl);
        staleR.push(hr);
        float wet = 0.5f * (hl + hr);
        if (!std::isfinite(wet)) // native guard (TS has none): a NaN input or runaway loop clears the lines
        {
            clearState();
            wet = 0;
        }
        out[i] = db[i] * x + wb[i] * wet;
    }
}

void DelayState::renderStereo(float* l, float* r, int count, const TimeGrid& grid, int64_t f0, bool stereoIn) noexcept
{
    const double dt = grid.invSr, sr = grid.sr;
    auto T = [&](int i) { return grid.at(f0 + i); };
    float dtb[kChunk], gb[kChunk], fq[kChunk], db[kChunk], wb[kChunk];
    delayTime.renderAt(dtb, count, T, dt);
    fb.renderAt(gb, count, T, dt);
    toneF.renderAt(fq, count, T, dt);
    mixG.dry.renderAt(db, count, T, dt);
    mixG.wet.renderAt(wb, count, T, dt);
    for (int i = 0; i < count; ++i)
    {
        if (fq[i] != lastF || sr != lastSr)
        {
            lastF = fq[i];
            lastSr = sr;
            toneL.setLowpass(lastF, sr, 1);
            toneR.setLowpass(lastF, sr, 1);
        }
        const float xl = l[i], xr = r[i], g = gb[i];
        const double d = std::clamp((double) dtb[i], 0.0, kMaxDelay) * sr;
        float hl, hr;
        if (!ping)
        {
            hl = toneL.process(dl.process(xl + g * staleL.stale(), d));
            hr = toneR.process(dr.process(xr + g * staleR.stale(), d));
        }
        else
        {
            hr = toneR.process(dr.process(stereoIn ? xr + g * staleL.stale() : g * staleL.stale(), d));
            hl = toneL.process(dl.process(xl + g * hr, d));
        }
        staleL.push(hl);
        staleR.push(hr);
        if (!std::isfinite(hl) || !std::isfinite(hr))
        {
            clearState();
            hl = hr = 0;
        }
        l[i] = db[i] * xl + wb[i] * hl;
        r[i] = db[i] * xr + wb[i] * hr;
    }
}
} // namespace phase
