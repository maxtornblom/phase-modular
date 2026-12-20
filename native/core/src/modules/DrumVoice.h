// Procedural drum voices: exact port of src/engine/synth/drumVoices.ts (kick/snare/clap/hat/perc).
// Every AudioParam schedule is reproduced on dsp::AutomatedParam at absolute engine times.
#pragma once

#include "Tick.h"
#include "phase/dsp/Automation.h"
#include "phase/dsp/Biquad.h"
#include "phase/dsp/Noise.h"
#include "phase/dsp/Osc.h"

#include <algorithm>
#include <cstdint>

namespace phase
{
constexpr double kEps = 0.0001;
constexpr double kHatRatios[6] = { 2, 3, 4.16, 5.43, 6.79, 8.21 };

struct DrumVoice
{
    // pool bookkeeping
    bool active = false;
    uint64_t serial = 0;

    int lane = 0; // DrumLane index
    double start = 0;
    double oscStop = 0;   // tonal sources stop (Web Audio: osc.stop)
    double noiseStop = 0; // noise source stop
    double end() const noexcept { return std::max(oscStop, noiseStop); }

    dsp::AutomatedParam gain;  // the Hit.gain node (stop/choke target)
    dsp::AutomatedParam aux1;  // kick click gain | snare osc gain | perc mod depth
    dsp::AutomatedParam aux2;  // snare noise gain
    dsp::AutomatedParam freq;  // kick/snare/perc carrier frequency
    dsp::Osc osc[6];
    dsp::WhiteNoise noise;
    dsp::Biquad f1, f2;
    double fixedFreq[6] {}; // hat squares | perc modulator
    bool hasNoise = false;
    bool kickLp = false;    // kick TONE below full: f2 low-passes the kick
    float hatNoise = 0.5f;  // hat NOISE: share of white noise under the metal

    // ---- triggers (noiseSeed drawn by the caller where TS draws Math.random for the noise offset) ----

    /** `sweep` = start pitch / TUNE, `ptime` = pitch drop time, `click` = click level, `toneHz` = low-pass (0: off). */
    void kick(double t, double vel, double tune, double decay, uint32_t noiseSeed, double sr, double sweep = 6, double ptime = 0.11, double click = 0.35,
              double toneHz = 0) noexcept
    {
        begin(0, t);
        sweep = std::max(1.0, sweep), ptime = std::max(0.005, ptime);
        freq.reset(440);
        freq.setValueAtTime(tune * sweep, t);
        // (the classic kick, sweep 6 / ptime 0.11, keeps its exact 1.7x at 25 ms)
        const double midRatio = sweep == 6 ? 1.7 : 1 + (sweep - 1) * 0.14, midT = ptime == 0.11 ? 0.025 : ptime * (0.025 / 0.11);
        freq.exponentialRampToValueAtTime(tune * midRatio, t + midT);
        freq.exponentialRampToValueAtTime(tune, t + ptime);
        gain.reset(1);
        gain.setValueAtTime(kEps, t);
        gain.exponentialRampToValueAtTime(vel, t + 0.003);
        gain.setValueAtTime(vel, t + 0.02);
        gain.exponentialRampToValueAtTime(kEps, t + decay);
        osc[0].reset(dsp::Osc::Wave::sine);
        oscStop = t + decay + 0.02;
        // transient click: noise -> highpass 2500 -> cg
        startNoise(noiseSeed, t + 0.02);
        f1.setHighpass(2500, sr);
        aux1.reset(1);
        aux1.setValueAtTime(vel * click, t);
        aux1.exponentialRampToValueAtTime(kEps, t + 0.012);
        kickLp = toneHz > 0;
        if (kickLp) f2.setLowpass(toneHz, sr);
    }

    void snare(double t, double vel, double tone, uint32_t noiseSeed, double sr) noexcept
    {
        begin(1, t);
        gain.reset(1); // `out` gain node, value 1
        osc[0].reset(dsp::Osc::Wave::triangle);
        freq.reset(440);
        freq.setValueAtTime(190 + tone * 90, t);
        freq.exponentialRampToValueAtTime(150 + tone * 40, t + 0.05);
        aux1.reset(1);
        aux1.setValueAtTime(vel * 0.7, t);
        aux1.exponentialRampToValueAtTime(kEps, t + 0.09);
        const double nlen = 0.12 + tone * 0.14;
        startNoise(noiseSeed, t + nlen + 0.02);
        f1.setHighpass(900 + tone * 2200, sr);
        aux2.reset(1);
        aux2.setValueAtTime(vel * 0.8, t);
        aux2.exponentialRampToValueAtTime(kEps, t + nlen);
        oscStop = t + 0.1;
    }

    void clap(double t, double vel, uint32_t noiseSeed, double sr) noexcept
    {
        begin(2, t);
        startNoise(noiseSeed, t + 0.35);
        f1.setBandpass(1150, sr, 1.2);
        gain.reset(1);
        gain.setValueAtTime(kEps, t);
        for (int i = 0; i < 3; ++i)
        {
            const double s = t + i * 0.011;
            gain.setValueAtTime(vel, s);
            gain.exponentialRampToValueAtTime(vel * 0.15, s + 0.009);
        }
        gain.setValueAtTime(vel * 0.9, t + 0.034);
        gain.exponentialRampToValueAtTime(kEps, t + 0.3);
        oscStop = t;
    }

    /** `tune` scales the metal's pitch, `noiseAmt` the white noise under it. */
    void hat(int laneIdx, double t, double vel, double decay, double tone, uint32_t noiseSeed, double sr, double tune = 1, double noiseAmt = 0.5) noexcept
    {
        begin(laneIdx, t);
        hatNoise = (float) std::clamp(noiseAmt, 0.0, 1.0);
        const double base = 40 * (0.8 + tone * 0.6) * tune;
        f1.setBandpass(9000 + tone * 3000, sr, 0.8);
        f2.setHighpass(6500, sr);
        gain.reset(1);
        gain.setValueAtTime(kEps, t);
        gain.exponentialRampToValueAtTime(vel, t + 0.002);
        gain.exponentialRampToValueAtTime(kEps, t + decay);
        for (int i = 0; i < 6; ++i)
        {
            osc[i].reset(dsp::Osc::Wave::square);
            fixedFreq[i] = base * kHatRatios[i];
        }
        oscStop = t + decay + 0.02;
        startNoise(noiseSeed, t + decay + 0.02);
    }

    void perc(double t, double vel, double tune) noexcept
    {
        begin(5, t);
        const double f = 160 + tune * 700;
        osc[0].reset(dsp::Osc::Wave::sine); // carrier
        freq.reset(440);
        freq.setValueAtTime(f * 1.5, t);
        freq.exponentialRampToValueAtTime(f, t + 0.03);
        osc[1].reset(dsp::Osc::Wave::sine); // modulator
        fixedFreq[1] = f * 1.41;
        aux1.reset(1); // modulation depth (Hz)
        aux1.setValueAtTime(f * 2.5, t);
        aux1.exponentialRampToValueAtTime(1, t + 0.06);
        const double dec = 0.08 + (1 - tune) * 0.15;
        gain.reset(1);
        gain.setValueAtTime(kEps, t);
        gain.exponentialRampToValueAtTime(vel * 0.8, t + 0.002);
        gain.exponentialRampToValueAtTime(kEps, t + dec);
        oscStop = t + dec + 0.02;
    }

    /** Engine stop (EngineModule.onStop): hold, 20 ms fade, sources stop 150 ms later. */
    void release(double now) noexcept
    {
        gain.cancelAndHoldAtTime(now);
        gain.setTargetAtTime(0, now, 0.02);
        oscStop = std::min(oscStop, now + 0.15);
        noiseStop = std::min(noiseStop, now + 0.15);
    }

    /** Choke (closed hat cutting the open hat): holdAt(t) + setTargetAtTime(0, t, 0.008). */
    void choke(double t) noexcept
    {
        gain.cancelAndHoldAtTime(t);
        gain.setTargetAtTime(0, t, 0.008);
    }

    /** Accumulate `count` samples starting at time t0 into out. Returns false once the voice has ended. */
    bool render(float* out, int count, const TimeGrid& grid, int64_t f0) noexcept
    {
        float g[kChunk], a1[kChunk], a2[kChunk], fr[kChunk];
        const double dt = grid.invSr;
        auto T = [&](int i) { return grid.at(f0 + i); };
        const double endT = end(); // nothing (not even filter ringing) after the last source stops
        gain.renderAt(g, count, T, dt);
        switch (lane)
        {
            case 0: // kick
                freq.renderAt(fr, count, T, dt);
                aux1.renderAt(a1, count, T, dt);
                for (int i = 0; i < count; ++i)
                {
                    const double t = T(i);
                    if (t < start || t >= endT) continue;
                    float s = 0;
                    if (t < oscStop) s += osc[0].tick(fr[i], dt) * g[i];
                    const float n = t < noiseStop ? noise.next() : 0.0f;
                    s += f1.process(n) * a1[i];
                    out[i] += kickLp ? f2.process(s) : s;
                }
                break;
            case 1: // snare
                freq.renderAt(fr, count, T, dt);
                aux1.renderAt(a1, count, T, dt);
                aux2.renderAt(a2, count, T, dt);
                for (int i = 0; i < count; ++i)
                {
                    const double t = T(i);
                    if (t < start || t >= endT) continue;
                    float s = 0;
                    if (t < oscStop) s += osc[0].tick(fr[i], dt) * a1[i];
                    const float n = t < noiseStop ? noise.next() : 0.0f;
                    s += f1.process(n) * a2[i];
                    out[i] += s * g[i];
                }
                break;
            case 2: // clap
                for (int i = 0; i < count; ++i)
                {
                    const double t = T(i);
                    if (t < start || t >= endT) continue;
                    const float n = t < noiseStop ? noise.next() : 0.0f;
                    out[i] += f1.process(n) * g[i];
                }
                break;
            case 3:
            case 4: // hats
                for (int i = 0; i < count; ++i)
                {
                    const double t = T(i);
                    if (t < start || t >= endT) continue;
                    float metal = 0;
                    if (t < oscStop)
                    {
                        for (int k = 0; k < 6; ++k) metal += osc[k].tick(fixedFreq[k], dt);
                        metal *= 0.25f;
                    }
                    const float n = t < noiseStop ? noise.next() * hatNoise : 0.0f;
                    out[i] += f2.process(f1.process(metal + n)) * g[i];
                }
                break;
            default: // perc: modulator -> depth -> carrier.frequency
                freq.renderAt(fr, count, T, dt);
                aux1.renderAt(a1, count, T, dt);
                for (int i = 0; i < count; ++i)
                {
                    const double t = T(i);
                    if (t < start || t >= endT) continue;
                    const float m = osc[1].tick(fixedFreq[1], dt);
                    const double cf = (double) fr[i] + (double) m * a1[i];
                    out[i] += osc[0].tick(cf, dt) * g[i];
                }
                break;
        }
        return grid.at(f0 + count) < end();
    }

private:
    void begin(int laneIdx, double t) noexcept
    {
        lane = laneIdx;
        start = t;
        hasNoise = false;
        kickLp = false;
        hatNoise = 0.5f;
        noiseStop = t;
        oscStop = t;
        f1.reset();
        f2.reset();
        f1.setBandpass(1000, 48000, 1); // overwritten by the trigger when used
        f2.setHighpass(1000, 48000, 1);
        aux2.reset(1);
    }
    void startNoise(uint32_t seed, double stop) noexcept
    {
        hasNoise = true;
        noise.seed(seed);
        noiseStop = stop;
    }
};
} // namespace phase
