// Convolution reverb (port of ReverbModule in src/engine/modules/effects.ts). ReverbParams is compiled on the
// message thread and immutable; ReverbState is the persistent DSP state (audio thread only).
//
// TS graph: in -> dry -> out; in -> pre (DelayNode(1)) -> ConvolverNode -> damp (lowpass) -> wet -> out.
//  - IR = makeImpulse(ctx, size, 0.5) (cached per size at 0.1 s steps); assigned immediately on the first apply,
//    120 ms after the last size change otherwise (knob-drag debounce). A new buffer restarts the convolver's
//    history. Natively the message thread builds the IR *and* a fresh ConvolverState (ReverbParams::conv); the
//    audio thread only switches to it, so nothing allocates there.
//  - damp frequency = 16000 * 0.06^damp (Q 1 dB, default 350 Hz before the first glide), predelay = delayTime;
//    both glide 15 ms. mix: equal-power dry/wet with the wet side boosted 1.4x.
//  - Mono (default): the stereo convolver output is its (L+R)/2 downmix (SpaceIR.h), so the damp lowpass (linear)
//    runs once on the mono response.
//  - Stereo (`stereo` = 'stereo', renderStereo): the wet keeps both IR channels: the input's mid M = (L+R)/2 feeds
//    the predelay, then one convolver per IR channel (conv: IR0, convR: IR1) and one damp filter each; the dry
//    keeps the input's L / R. So the mid of the output is the mono output (M * (IR0+IR1)/2, up to float rounding)
//    and L / R are decorrelated. Switching mono <-> stereo swaps the convolvers at once (no size debounce).
#pragma once

#include "Tick.h"
#include "TimeFx.h"
#include "phase/dsp/Biquad.h"
#include "phase/dsp/Convolver.h"
#include "phase/dsp/DelayLine.h"

#include <cstdint>
#include <memory>

namespace phase
{
struct ReverbParams
{
    static constexpr double kRebuildDelay = 0.12; // s, TS debounce
    static constexpr double kMaxPredelay = 1;     // createDelay(1)

    double size = 3, damp = 0.4, predelay = 0.02, mix = 0.35;
    /** The convolver for this size (built on the message thread, shared by every graph until the size changes). */
    std::shared_ptr<dsp::ConvolverState> conv;
    /** Stereo: the IR1 (R) convolver; conv then holds IR0 (L). Null in mono. */
    std::shared_ptr<dsp::ConvolverState> convR;
};

class ReverbState
{
public:
    explicit ReverbState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;

    // --- audio thread ---
    void adopt(const ReverbParams& p, double now) noexcept;
    void render(const float* in, float* out, int count, const TimeGrid& grid, int64_t f0) noexcept;
    /** Stereo mode, in place on the stereo pair l / r. */
    void renderStereo(float* l, float* r, int count, const TimeGrid& grid, int64_t f0) noexcept;

private:
    void swapPending(double t0) noexcept;

    std::shared_ptr<dsp::ConvolverState> active, pending, activeR, pendingR;
    double swapAt = 0;
    dsp::AutomatedParam delayTime { 0 }, dampF { 350 };
    WetDryGains mixG;
    dsp::DelayLine pre { ReverbParams::kMaxPredelay };
    dsp::Biquad damp, dampR;
    float lastF = -1, lastFR = -1;
    double lastSr = 0, lastSrR = 0;
};
} // namespace phase
