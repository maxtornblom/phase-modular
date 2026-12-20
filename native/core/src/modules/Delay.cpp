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
    drive = std::clamp(p.drive, 0.0, 1.0);
    wow = std::clamp(p.wow, 0.0, 1.0);
}

double DelayState::wobble(double d, double t) const noexcept
{
    if (wow <= 0) return d;
    constexpr double kTwoPi = 6.283185307179586;
    return d * (1 + wow * (0.004 * std::sin(kTwoPi * 0.6 * t) + 0.0015 * std::sin(kTwoPi * 5.5 * t)));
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

void DelayState::render(const float* in, float* out, int count, const TimeGrid& grid, int64_t f0, const float* timeCv) noexcept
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
        const double d = wobble(std::clamp((double) dtb[i] * (timeCv ? std::exp2(std::clamp((double) timeCv[i], -3.0, 3.0)) : 1.0), 0.0, kMaxDelay) * sr, T(i));
        float hl, hr;
        if (!ping)
        {
            hl = toneL.process(dl.process(x + g * sat(staleL.stale()), d));
            hr = toneR.process(dr.process(x + g * sat(staleR.stale()), d));
        }
        else
        {
            hr = toneR.process(dr.process(g * sat(staleL.stale()), d));
            hl = toneL.process(dl.process(x + g * sat(hr), d));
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

void DelayState::renderStereo(float* l, float* r, int count, const TimeGrid& grid, int64_t f0, bool stereoIn, const float* timeCv) noexcept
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
        const double d = wobble(std::clamp((double) dtb[i] * (timeCv ? std::exp2(std::clamp((double) timeCv[i], -3.0, 3.0)) : 1.0), 0.0, kMaxDelay) * sr, T(i));
        float hl, hr;
        if (!ping)
        {
            hl = toneL.process(dl.process(xl + g * sat(staleL.stale()), d));
            hr = toneR.process(dr.process(xr + g * sat(staleR.stale()), d));
        }
        else
        {
            hr = toneR.process(dr.process(stereoIn ? xr + g * sat(staleL.stale()) : g * sat(staleL.stale()), d));
            hl = toneL.process(dl.process(xl + g * sat(hr), d));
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
