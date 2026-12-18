// Stereo chorus (port of ChorusModule in src/engine/modules/effects.ts); state is audio-thread only.
// TS graph: in -> dry -> out; in -> delayL / delayR (createDelay(0.05), delayTime 0.008) -> merger -> wet -> out;
// lfoL (sine, rate) -> lfoGainL -> delayL.delayTime, lfoR (sine, rate * 0.98) -> lfoGainR -> delayR.delayTime.
//  - LFOs start at creation (phase 0); frequencies glide (15 ms) from the OscillatorNode default 440 Hz,
//    LFO gains from the GainNode default 1 to depth * 0.006 s. delayTime = 0.008 + lfo * gain, clamped [0, 0.05].
//  - mix: equal-power dry/wet. No feedback cycle. Both lines carry the same input, so one buffer serves both
//    read taps (bit-identical to two lines). Mono (default): output = dry * x + wet * (L + R) / 2.
//  - Stereo (`stereo` = 'stereo', renderStereo): the input's mid feeds the line, tap L goes to L and tap R to R,
//    the dry keeps the input's L / R: the mid of the output is the mono output (up to float rounding).
#pragma once

#include "Tick.h"
#include "TimeFx.h"
#include "phase/dsp/DelayLine.h"
#include "phase/dsp/Osc.h"

#include <cstdint>

namespace phase
{
struct ChorusParams
{
    double rate = 0.8, depth = 0.5, mix = 0.5;
};

class ChorusState
{
public:
    static constexpr double kMaxDelay = 0.05, kBase = 0.008, kDepth = 0.006, kRateR = 0.98;

    explicit ChorusState(uint32_t handle_) : handle(handle_)
    {
        lfo[0].reset(dsp::Osc::Wave::sine);
        lfo[1].reset(dsp::Osc::Wave::sine);
    }
    const uint32_t handle;

    // --- audio thread ---
    void adopt(const ChorusParams& p, double now) noexcept;
    void render(const float* in, float* out, int count, const TimeGrid& grid, int64_t f0) noexcept;
    /** Stereo mode, in place on l / r. */
    void renderStereo(float* l, float* r, int count, const TimeGrid& grid, int64_t f0) noexcept;

private:
    dsp::AutomatedParam freq[2] { dsp::AutomatedParam { 440 }, dsp::AutomatedParam { 440 } };
    dsp::AutomatedParam lfoGain { 1 };
    WetDryGains mixG;
    dsp::Osc lfo[2];
    dsp::DelayLine line { kMaxDelay };
};
} // namespace phase
