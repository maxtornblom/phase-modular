// Tempo-synced delay (port of DelayModule in src/engine/modules/effects.ts). DelayParams is compiled on the
// message thread and immutable; DelayState is the persistent per-module DSP state (audio thread only).
//
// TS graph: in -> dry -> out; in -> dl (+ dr unless ping-pong); dl -> toneL -> fbL, dr -> toneR -> fbR;
// normal: fbL -> dl, fbR -> dr; ping-pong: fbL -> dr, fbR -> dl; [toneL, toneR] -> merger -> wet -> out.
//  - delayTime = min(3.9, 60 / bpm * Number(time)) glided (tc 0.05) on every apply and on BPM change;
//    DelayNode(4) a-rate: clamped to [0, 4] s, linear interpolation. Starts from the default 0.
//  - feedback (both fb gains, default 1; capped at kMaxFeedback) and tone (lowpass frequency, default 350 Hz,
//    Q 1 dB) glide 15 ms;
//    mix: equal-power dry/wet (15 ms). Ping-pong re-wires only when the flag changes (lines keep ringing).
//
// Feedback cycles as Chromium (Electron) renders them: a node marks itself processed *before* pulling its
// inputs (AudioHandler::ProcessIfNecessary), so the cycle re-enters an in-progress node and reads its output
// bus from the previous render quantum. The merger pulls toneL first (then toneR), so:
//  - normal:    dl_in = x + g * toneL_out[n - 128]   (same for R)   -> echo k at k*d + (k-1)*128 frames
//  - ping-pong: dr_in = g * toneL_out[n - 128] (stale), dl_in = x + g * toneR_out[n] (fresh)
//                                                                     -> echo k at k*d + floor(k/2)*128 frames
// The Web Audio spec instead clamps a cycled DelayNode to >= 128 frames (Firefox); Chromium has no clamp.
// Mono (default): the stereo wet is reproduced as (L + R) / 2, so normal-mode echoes (L == R) come through at
// full level and ping-pong echoes (each in one channel) at half level.
// Stereo (`stereo` = 'stereo', renderStereo): toneL / toneR go to L / R unfolded, the dry keeps the input's L / R.
// Normal mode: L feeds dl, R feeds dr. Ping-pong: a mono input feeds dl only (the TS wiring above, so echoes
// alternate L, R, L ... and the mid is the mono output); a stereo input feeds L into dl and R into dr (true
// ping-pong: each side bounces across). Same stale-quantum feedback as the mono path.
#pragma once

#include "Tick.h"
#include "TimeFx.h"
#include "phase/dsp/Biquad.h"
#include "phase/dsp/DelayLine.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace phase
{
struct DelayParams
{
    // The Q 1 dB tone lowpass peaks at |H| = 1.2533 for any cutoff, so feedback above 0.798 gives loop gain > 1
    // and the echoes grow. Capped (same as the TS DelayModule) for a worst-case loop gain of 0.953.
    static constexpr double kMaxFeedback = 0.76;

    double time = 0.75; // Number(time) in quarter notes (NaN for a bogus string)
    double feedback = 0.45, tone = 3500, mix = 0.3;
    double drive = 0, wow = 0; // DRIVE: tape saturation in the feedback loop, WOW: wow and flutter of the repeats (0..1)
    bool pingpong = true;

    /** onGlobal(): the DelayNode delayTime target in seconds (NaN -> not applied). */
    double delaySeconds(double bpm) const noexcept
    {
        const double t = 60 / bpm * time;
        return std::isnan(t) ? t : std::min(3.9, t); // Math.min propagates NaN
    }
};

class DelayState
{
public:
    static constexpr double kMaxDelay = 4; // createDelay(4)

    explicit DelayState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;

    // --- audio thread ---
    /** apply() + onGlobal() for a newly adopted graph (`now` = engine time at adoption). */
    void adopt(const DelayParams& p, double bpm, double now) noexcept;
    /** `timeCv`: the TIME input (nullptr = unpatched): the delay time x 2^cv. */
    void render(const float* in, float* out, int count, const TimeGrid& grid, int64_t f0, const float* timeCv = nullptr) noexcept;
    /** Stereo mode, in place on l / r; stereoIn: the input is a stereo signal (else l == r is the mono input). */
    void renderStereo(float* l, float* r, int count, const TimeGrid& grid, int64_t f0, bool stereoIn, const float* timeCv = nullptr) noexcept;

    const dsp::AutomatedParam& delayTimeParam() const noexcept { return delayTime; } // tests

private:
    void clearState() noexcept;

    bool wired = false, ping = false;
    dsp::AutomatedParam delayTime { 0 }, fb { 1 }, toneF { 350 };
    WetDryGains mixG;
    dsp::DelayLine dl { kMaxDelay }, dr { kMaxDelay };
    dsp::Biquad toneL, toneR;
    dsp::QuantumHistory staleL, staleR;
    float lastF = -1;
    double lastSr = 0;
    double drive = 0, wow = 0;
    /** The repeat fed back into the line: tape saturation with DRIVE (unity for small signals). */
    float sat(float v) const noexcept { return drive > 0 ? (float) (std::tanh(v * (1 + drive * 4)) / (1 + drive * 4)) : v; }
    /** The delay in samples, wobbling with WOW (a slow wow and a faster flutter). */
    double wobble(double d, double t) const noexcept;
};
} // namespace phase
