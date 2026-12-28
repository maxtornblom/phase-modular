#include "Reverb.h"

#include <algorithm>
#include <cmath>

namespace phase
{
void ReverbState::adopt(const ReverbParams& p, double now) noexcept
{
    // mono <-> stereo: the other convolver set is used at once (only a size change is debounced)
    const bool modeChange = active && (p.convR != nullptr) != (activeR != nullptr);
    if (p.conv && p.conv != active && p.conv != pending)
    {
        if (!active || modeChange) // first apply: built at once
        {
            active = p.conv;
            activeR = p.convR;
            pending.reset();
            pendingR.reset();
        }
        else
        {
            pending = p.conv; // size changed: (re)start the debounce
            pendingR = p.convR;
            swapAt = now + ReverbParams::kRebuildDelay;
        }
    }
    else if (p.conv && p.conv == active)
    {
        pending.reset(); // size changed back before the timer fired
        pendingR.reset();
    }
    fxGlide(dampF, 16000 * std::pow(0.06, p.damp), now);
    fxGlide(delayTime, p.predelay, now);
    mixG.setMix(p.mix, now, 1.4);
}

void ReverbState::swapPending(double t0) noexcept
{
    if (pending && t0 >= swapAt)
    {
        active = std::move(pending); // the previous convolvers stay referenced by the message thread's lists
        pending.reset();
        activeR = std::move(pendingR);
        pendingR.reset();
    }
}

void ReverbState::render(const float* in, float* out, int count, const TimeGrid& grid, int64_t f0) noexcept
{
    const double dt = grid.invSr, sr = grid.sr;
    auto T = [&](int i) { return grid.at(f0 + i); };
    swapPending(T(0));
    float dtb[kChunk], fq[kChunk], db[kChunk], wb[kChunk];
    delayTime.renderAt(dtb, count, T, dt);
    dampF.renderAt(fq, count, T, dt);
    mixG.dry.renderAt(db, count, T, dt);
    mixG.wet.renderAt(wb, count, T, dt);
    dsp::ConvolverState* conv = active.get();
    for (int i = 0; i < count; ++i)
    {
        if (fq[i] != lastF || sr != lastSr)
        {
            lastF = fq[i];
            lastSr = sr;
            damp.setLowpass(lastF, sr, 1);
        }
        float x = in[i];
        if (!std::isfinite(x)) x = 0; // native guard: a NaN would poison the convolver history for good
        const double d = std::clamp((double) dtb[i], 0.0, ReverbParams::kMaxPredelay) * sr;
        const float p = pre.process(x, d);
        const float wet = conv ? damp.process(conv->process(p)) : 0.0f;
        out[i] = db[i] * x + wb[i] * wet;
    }
}

void ReverbState::renderStereo(float* l, float* r, int count, const TimeGrid& grid, int64_t f0) noexcept
{
    const double dt = grid.invSr, sr = grid.sr;
    auto T = [&](int i) { return grid.at(f0 + i); };
    swapPending(T(0));
    float dtb[kChunk], fq[kChunk], db[kChunk], wb[kChunk];
    delayTime.renderAt(dtb, count, T, dt);
    dampF.renderAt(fq, count, T, dt);
    mixG.dry.renderAt(db, count, T, dt);
    mixG.wet.renderAt(wb, count, T, dt);
    dsp::ConvolverState* convL = active.get();
    dsp::ConvolverState* convR = activeR.get(); // null while a mono convolver is still active: both sides get it
    const bool pair = convL && convR && convL->pairsWith(*convR);
    for (int i = 0; i < count; ++i)
    {
        if (fq[i] != lastF || sr != lastSr)
        {
            lastF = fq[i];
            lastSr = sr;
            damp.setLowpass(lastF, sr, 1);
        }
        if (fq[i] != lastFR || sr != lastSrR) // own tracking: the mono path designs only `damp`
        {
            lastFR = fq[i];
            lastSrR = sr;
            dampR.setLowpass(lastFR, sr, 1);
        }
        float xl = l[i], xr = r[i];
        if (!std::isfinite(xl)) xl = 0; // native guard: a NaN would poison the convolver history for good
        if (!std::isfinite(xr)) xr = 0;
        const float x = 0.5f * (xl + xr);
        const double d = std::clamp((double) dtb[i], 0.0, ReverbParams::kMaxPredelay) * sr;
        const float p = pre.process(x, d);
        float cl = 0, cr = 0;
        if (pair) convL->processPair(*convR, p, cl, cr);
        else
        {
            if (convL) cl = convL->process(p);
            if (convR) cr = convR->process(p);
        }
        const float wetL = convL ? damp.process(cl) : 0.0f;
        const float wetR = convR ? dampR.process(cr) : wetL;
        l[i] = db[i] * xl + wb[i] * wetL;
        r[i] = db[i] * xr + wb[i] * wetR;
    }
}
} // namespace phase
