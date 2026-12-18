// Flanger (port of FlangerModule in src/engine/modules/effects.ts); state is audio-thread only.
// TS graph: in -> dry -> out; in -> delay (createDelay(0.03), delayTime 0.003) -> wet -> out; delay -> fb -> delay;
// lfo (sine, rate) -> lfoGain -> delay.delayTime.
//  - LFO starts at creation (phase 0), frequency glides from 440 Hz, lfoGain from 1 to depth * 0.0025 s,
//    fb gain from 1 to feedback * 0.9 (all 15 ms). delayTime = 0.003 + lfo * gain, clamped [0, 0.03].
//  - The fb cycle as Chromium renders it (see Delay.h): `wet` pulls the delay, whose fb input re-enters it
//    and reads its previous-quantum output, so  w[n] = x[n] + g[n] * y[n - 128],  y[n] = w(n - d(n)).
//    The feed-forward delay is d; the comb's loop delay is d + 128 frames (spec/Firefox: max(d, 128)).
//    |g| <= 0.95 * 0.9 and linear interpolation never amplifies, so the loop is stable (|y| <= 6.9 max|x|).
//  - Stereo (`stereo` = 'stereo', renderStereo): the comb runs as in mono on the input's mid (y). A second read
//    tap yB of the same line follows the LFO half a cycle later (delay 0.003 - lfo * gain) and makes the side
//    s = (yB - y) / 2: wet L = y + s, wet R = y - s, the dry keeps the input's L / R. The mid of the output is
//    therefore exactly the mono output (up to float rounding), while L / R sweep in opposite directions.
#pragma once

#include "Tick.h"
#include "TimeFx.h"
#include "phase/dsp/DelayLine.h"
#include "phase/dsp/Osc.h"

#include <cstdint>

namespace phase
{
struct FlangerParams
{
    double rate = 0.3, depth = 0.5, feedback = 0.6, mix = 0.5;
};

class FlangerState
{
public:
    static constexpr double kMaxDelay = 0.03, kBase = 0.003, kDepth = 0.0025, kFeedback = 0.9;

    explicit FlangerState(uint32_t handle_) : handle(handle_) { lfo.reset(dsp::Osc::Wave::sine); }
    const uint32_t handle;

    // --- audio thread ---
    void adopt(const FlangerParams& p, double now) noexcept;
    void render(const float* in, float* out, int count, const TimeGrid& grid, int64_t f0) noexcept;
    /** Stereo mode, in place on l / r. */
    void renderStereo(float* l, float* r, int count, const TimeGrid& grid, int64_t f0) noexcept;

private:
    dsp::AutomatedParam freq { 440 }, lfoGain { 1 }, fb { 1 };
    WetDryGains mixG;
    dsp::Osc lfo;
    dsp::DelayLine line { kMaxDelay };
    dsp::QuantumHistory stale;
};
} // namespace phase
