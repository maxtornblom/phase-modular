#include "MasterBus.h"

#include "TimeFx.h"

#include <algorithm>
#include <cmath>

namespace phase
{
void MasterBusState::adopt(const MasterParams& p, double now) noexcept
{
    if (p.curve) curve = p.curve; // TS replaces the curve only when drive changed
    fxGlide(lowF, p.lowcut, now);
    fxGlide(highF, p.highcut, now);
    fxGlide(wetG, p.drive * 0.8, now);
    fxGlide(dryG, 1 - p.drive * 0.6, now);
    const int quantumElapsed = (dsp::DynamicsCompressor::kQuantum - glue.framesToQuantumEnd()) % dsp::DynamicsCompressor::kQuantum;
    const double at = sr > 0 ? now - quantumElapsed / sr : now; // k-rate: the curve starts at the containing quantum
    if (std::isfinite(p.glue))
    {
        glueThr.setTargetAtTime(-6 - p.glue * 24, at, 0.05);
        glueRatio.setTargetAtTime(1.5 + p.glue * 4, at, 0.05);
    }
    applied = true;
}

void MasterBusState::process(float* buf, int count, const TimeGrid& grid, int64_t f0) noexcept
{
    if (sr != grid.sr)
    {
        sr = grid.sr;
        glue.setSampleRate(sr);
        limiter.setSampleRate(sr);
    }
    auto T = [&](int i) { return grid.at(f0 + i); };
    float lf[kChunk], hf[kChunk], wg[kChunk], dg[kChunk];
    lowF.renderAt(lf, count, T, grid.invSr);
    highF.renderAt(hf, count, T, grid.invSr);
    wetG.renderAt(wg, count, T, grid.invSr);
    dryG.renderAt(dg, count, T, grid.invSr);
    const float* cv = curve ? curve->data() : nullptr;
    const int cn = curve ? (int) curve->size() : 0;
    for (int i = 0; i < count; ++i)
    {
        if (lf[i] != lastLow)
        {
            lastLow = lf[i];
            low.setHighpass(lastLow, sr, 0.7);
        }
        if (hf[i] != lastHigh)
        {
            lastHigh = hf[i];
            high.setLowpass(lastHigh, sr, 0.5);
        }
        float x = buf[i];
        if (!std::isfinite(x)) x = 0; // native guard: NaN would poison the filter state
        x = high.process(low.process(x));
        const float shaped = shaper.process(x, x, cv, cn);
        buf[i] = dg[i] * x + wg[i] * shaped;
    }
    for (int done = 0; done < count;)
    {
        if (glue.framesToQuantumEnd() == dsp::DynamicsCompressor::kQuantum)
        {
            const double t = T(done);
            glueQ = { (float) glueThr.foldValueAt(t), 30.0f, (float) glueRatio.foldValueAt(t), 0.02f, 0.25f };
        }
        const int n = std::min(count - done, glue.framesToQuantumEnd());
        glue.process(buf + done, buf + done, n, glueQ);
        limiter.process(buf + done, buf + done, n, limiterQ);
        done += n;
    }
    reductionDb.store(glue.reduction() + limiter.reduction(), std::memory_order_relaxed);
}
void MasterBusState::processStereo(float* bufL, float* bufR, int count, const TimeGrid& grid, int64_t f0) noexcept
{
    if (sr != grid.sr)
    {
        sr = grid.sr;
        glue.setSampleRate(sr);
        limiter.setSampleRate(sr);
    }
    auto T = [&](int i) { return grid.at(f0 + i); };
    float lf[kChunk], hf[kChunk], wg[kChunk], dg[kChunk];
    lowF.renderAt(lf, count, T, grid.invSr);
    highF.renderAt(hf, count, T, grid.invSr);
    wetG.renderAt(wg, count, T, grid.invSr);
    dryG.renderAt(dg, count, T, grid.invSr);
    const float* cv = curve ? curve->data() : nullptr;
    const int cn = curve ? (int) curve->size() : 0;
    for (int i = 0; i < count; ++i)
    {
        if (lf[i] != lastLow)
        {
            lastLow = lf[i];
            low.setHighpass(lastLow, sr, 0.7);
            lowR.setHighpass(lastLow, sr, 0.7);
        }
        if (hf[i] != lastHigh)
        {
            lastHigh = hf[i];
            high.setLowpass(lastHigh, sr, 0.5);
            highR.setLowpass(lastHigh, sr, 0.5);
        }
        float x = bufL[i];
        if (!std::isfinite(x)) x = 0; // native guard: NaN would poison the filter state
        x = high.process(low.process(x));
        const float shaped = shaper.process(x, x, cv, cn);
        bufL[i] = dg[i] * x + wg[i] * shaped;
        float xr = bufR[i];
        if (!std::isfinite(xr)) xr = 0;
        xr = highR.process(lowR.process(xr));
        const float shapedR = shaperR.process(xr, xr, cv, cn);
        bufR[i] = dg[i] * xr + wg[i] * shapedR;
    }
    for (int done = 0; done < count;)
    {
        if (glue.framesToQuantumEnd() == dsp::DynamicsCompressor::kQuantum)
        {
            const double t = T(done);
            glueQ = { (float) glueThr.foldValueAt(t), 30.0f, (float) glueRatio.foldValueAt(t), 0.02f, 0.25f };
        }
        const int n = std::min(count - done, glue.framesToQuantumEnd());
        glue.processStereo(bufL + done, bufR + done, bufL + done, bufR + done, n, glueQ);
        limiter.processStereo(bufL + done, bufR + done, bufL + done, bufR + done, n, limiterQ);
        done += n;
    }
    reductionDb.store(glue.reduction() + limiter.reduction(), std::memory_order_relaxed);
}
} // namespace phase
