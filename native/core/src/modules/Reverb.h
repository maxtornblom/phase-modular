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
//  - Mono engine: the stereo convolver output is its (L+R)/2 downmix (SpaceIR.h), so the damp lowpass (linear)
//    runs once on the mono response.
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
};

class ReverbState
{
public:
    explicit ReverbState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;

    // --- audio thread ---
    void adopt(const ReverbParams& p, double now) noexcept;
    void render(const float* in, float* out, int count, const TimeGrid& grid, int64_t f0) noexcept;

private:
    std::shared_ptr<dsp::ConvolverState> active, pending;
    double swapAt = 0;
    dsp::AutomatedParam delayTime { 0 }, dampF { 350 };
    WetDryGains mixG;
    dsp::DelayLine pre { ReverbParams::kMaxPredelay };
    dsp::Biquad damp;
    float lastF = -1;
    double lastSr = 0;
};
} // namespace phase
