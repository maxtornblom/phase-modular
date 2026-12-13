#include "Distortion.h"

#include <cmath>
#include <numbers>

namespace phase
{
namespace
{
void glideTo(dsp::AutomatedParam& a, double v, double now) noexcept
{
    if (!std::isfinite(v)) return;
    a.cancelScheduledValues(now);
    a.setTargetAtTime(v, now, 0.015);
}
} // namespace

void DistortionState::adopt(const DistortionParams& p, double now) noexcept
{
    // TS update(): params unchanged -> no apply (the curve itself is read from p in process())
    if (applied && p.mode == lastMode && p.drive == lastDrive && p.tone == lastTone && p.mix == lastMix && p.level == lastLevel)
        return;
    applied = true;
    lastMode = p.mode;
    lastDrive = p.drive;
    lastTone = p.tone;
    lastMix = p.mix;
    lastLevel = p.level;
    glideTo(toneF, p.tone, now);
    const double a = p.mix * std::numbers::pi / 2; // WetDry.setMix: eqPower, wetBoost 1
    glideTo(dry, std::cos(a), now);
    glideTo(wet, std::sin(a), now);
    glideTo(out, p.level * 1.3, now);
}

void DistortionState::process(const DistortionParams& p, float* buf, int count, const TimeGrid& grid, int64_t f0) noexcept
{
    const double dt = grid.invSr;
    auto T = [&](int i) { return grid.at(f0 + i); };
    float fb[kChunk], db[kChunk], wb[kChunk], ob[kChunk];
    toneF.renderAt(fb, count, T, dt);
    dry.renderAt(db, count, T, dt);
    wet.renderAt(wb, count, T, dt);
    out.renderAt(ob, count, T, dt);
    const float* curve = p.curve ? p.curve->data() : nullptr;
    const int curveN = p.curve ? (int) p.curve->size() : 0;
    for (int i = 0; i < count; ++i)
    {
        if (fb[i] != lastF)
        {
            lastF = fb[i];
            tone.setLowpass(lastF, grid.sr, 1); // Q default 1 (dB)
        }
        const float x = buf[i];
        const float w = tone.process(shaper.process(x, curve, curveN));
        // dry and wet GainNodes sum into the output GainNode
        buf[i] = (float) (((double) x * db[i] + (double) w * wb[i]) * ob[i]);
    }
}
} // namespace phase
