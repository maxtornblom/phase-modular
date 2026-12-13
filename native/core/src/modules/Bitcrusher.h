// Bitcrusher effect (port of BitcrusherModule in src/engine/modules/effects.ts and the AudioWorklet
// src/engine/worklets/bitcrusher.js). BitcrusherParams is compiled on the message thread and immutable;
// BitcrusherState is the persistent DSP state (audio thread only).
//
//  - The worklet's AudioParams are k-rate: bits / down / mix are latched once per 128-frame render quantum,
//    on absolute frame boundaries (block-size independent), as float32, clamped to the descriptor ranges
//    (bits 1..16, down 1..64, mix 0..1).
//  - apply(): bits.setValueAtTime(bits, now), down.setValueAtTime(rate, now), mix.setTargetAtTime(mix, now,
//    0.02) (no cancel; starts from the descriptor default 0.5).
//  - Mono engine buffers: the TS output channels are copies of the (mono) input, so one hold value suffices.
#pragma once

#include "Tick.h"
#include "phase/dsp/Automation.h"

#include <cstdint>

namespace phase
{
struct BitcrusherParams
{
    double bits = 8, rate = 4, mix = 0.5;

    bool operator==(const BitcrusherParams&) const = default;
};

class BitcrusherState
{
public:
    static constexpr int kQuantum = 128; // Web Audio render quantum

    explicit BitcrusherState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;

    // --- audio thread ---
    void adopt(const BitcrusherParams& p, double now) noexcept;
    /** Process `buf` (the summed input) in place for frames [f0, f0 + count). */
    void process(float* buf, int count, const TimeGrid& grid, int64_t f0) noexcept;

    /** PhaseBitcrusher.process() over `n` frames with fixed (k-rate) param values; `in` may alias `out`. */
    void crush(const float* in, float* out, int n, float bits, float down, float mix) noexcept;

private:
    bool applied = false;
    BitcrusherParams last;
    double bitsV = 8, downV = 4; // AudioParam values (descriptor defaults until the first apply)
    dsp::AutomatedParam mixP { 0.5 };
    bool latched = false;
    float kBits = 8, kDown = 4, kMix = 0.5; // values of the current render quantum
    double hold = 0;
    int count = 0;
};
} // namespace phase
