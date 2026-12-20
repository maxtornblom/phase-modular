#include "Distortion.h"

#include <algorithm>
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

void DistortionState::process(const DistortionParams& p, float* buf, int count, const TimeGrid& grid, int64_t f0, const float* driveCv) noexcept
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
        if (fb[i] != lastF || p.rez != lastRez)
        {
            lastF = fb[i];
            lastRez = p.rez;
            tone.setLowpass(lastF, grid.sr, p.rez); // Q default 1 (dB): REZ
        }
        const float x = buf[i];
        float s = shaper.process(driveCv ? (float) (x * std::exp2(std::clamp(driveCv[i] * 2.0, -4.0, 4.0))) : x, curve, curveN);
        if (p.dcBlock()) // one pole at ~10 Hz
        {
            const double y = s - dcX + 0.9987 * dcY;
            dcX = s, dcY = y;
            s = (float) y;
        }
        if (p.bits < 16) // BITS
        {
            const double q = std::pow(2.0, std::clamp(p.bits, 1.0, 16.0) - 1);
            s = (float) (std::round(s * q) / q);
        }
        if (p.srHz > 0) // SR: sample and hold at srHz
        {
            holdPh += p.srHz * dt;
            if (holdPh >= 1)
            {
                holdPh -= std::floor(holdPh);
                held = s;
            }
            s = (float) held;
        }
        float w = tone.process(s);
        if (p.agc) w *= (float) p.agcGain;
        if (p.drop > 0) // DROP: every 10 ms a chance that the wet signal drops out
        {
            if (dropLeft <= 0)
            {
                dropRng ^= dropRng << 13, dropRng ^= dropRng >> 17, dropRng ^= dropRng << 5;
                dropped = (double) dropRng / 4294967296.0 < std::clamp(p.drop, 0.0, 1.0) * 0.5;
                dropLeft = (int) (0.01 * grid.sr);
            }
            --dropLeft;
            if (dropped) w = 0;
        }
        // dry and wet GainNodes sum into the output GainNode
        buf[i] = (float) (((double) x * db[i] + (double) w * wb[i]) * ob[i]);
    }
}
std::vector<float> DistortionParams::distCurve(const DistortionParams& p)
{
    if (p.plainCurve()) return dsp::shaperCurve(p.drive, p.mode);
    const double bias = std::clamp(p.bias, -1.0, 1.0), drive = p.drive, shp = std::clamp(p.shape, 0.0, 1.0);
    const int mode = p.mode;
    const double k = 1 + drive * 30;
    auto f = [&](double u) {
        if (p.split) u *= u >= 0 ? std::clamp(p.upper, 0.0, 4.0) : std::clamp(p.lower, 0.0, 4.0);
        double y;
        switch (mode)
        {
            case 1: y = std::clamp(u * k * 0.5, -1.0, 1.0) * 0.9; break;
            case 2: y = std::sin(u * (1 + drive * 6) * std::numbers::pi * 0.5) * 0.9; break;
            case 3: y = (u < 0 ? -1.0 : 1.0) * (1 - std::exp(-std::fabs(u) * k * 0.6)) * 0.95; break; // fuzz: square-ish
            case 4: y = std::fabs(std::tanh(u * k)) / std::tanh(k) * 1.8 - 0.9; break;                // rectify: octave up
            case 5: y = u >= 0 ? std::tanh(u * k) / std::tanh(k) : std::tanh(u * k * 0.5) / std::tanh(k * 0.5) * 0.7; break; // tube
            default: y = std::tanh(u * k) / std::tanh(k); break;
        }
        // SHAPE: toward a hard edge (the curve pushed into a clip)
        return shp > 0 ? (1 - shp) * y + shp * std::clamp(y * (1 + shp * 4), -0.95, 0.95) : y;
    };
    constexpr int n = 2048;
    std::vector<float> c((size_t) n);
    const double rest = f(bias * 0.6); // (the bias's own output is taken off; the DC blocker handles the rest)
    for (int i = 0; i < n; ++i)
    {
        const double x = ((double) i / (n - 1)) * 2 - 1;
        c[(size_t) i] = (float) std::clamp(f(x + bias * 0.6) - rest, -1.0, 1.0);
    }
    return c;
}

double DistortionParams::agcOf(const std::vector<float>& curve)
{
    double in = 0, out = 0;
    constexpr int n = 512;
    for (int i = 0; i < n; ++i)
    {
        const float x = (float) (0.5 * std::sin(2 * std::numbers::pi * i / n));
        const float y = dsp::applyCurve(curve.data(), (int) curve.size(), x);
        in += (double) x * x, out += (double) y * y;
    }
    return out > 1e-9 ? std::clamp(std::sqrt(in / out), 0.05, 4.0) : 1.0;
}

} // namespace phase
