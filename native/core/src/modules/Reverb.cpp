#include "Reverb.h"

#include <algorithm>
#include <cmath>

namespace phase
{
void ReverbState::adopt(const ReverbParams& p, double now) noexcept
{
    if (p.conv && p.conv != active && p.conv != pending)
    {
        if (!active) active = p.conv; // first apply: built at once
        else
        {
            pending = p.conv; // size changed: (re)start the debounce
            swapAt = now + ReverbParams::kRebuildDelay;
        }
    }
    else if (p.conv && p.conv == active) pending.reset(); // size changed back before the timer fired
    fxGlide(dampF, 16000 * std::pow(0.06, p.damp), now);
    fxGlide(delayTime, p.predelay, now);
    mixG.setMix(p.mix, now, 1.4);
}

void ReverbState::render(const float* in, float* out, int count, const TimeGrid& grid, int64_t f0) noexcept
{
    const double dt = grid.invSr, sr = grid.sr;
    auto T = [&](int i) { return grid.at(f0 + i); };
    if (pending && T(0) >= swapAt)
    {
        active = std::move(pending); // the previous convolver stays referenced by the message thread's list
        pending.reset();
    }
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
} // namespace phase
