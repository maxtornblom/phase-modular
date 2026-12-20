// Compressor effect (port of CompressorModule in src/engine/modules/effects.ts). CompressorParams is compiled on
// the message thread and immutable; CompressorState is the persistent DSP state (audio thread only).
//
// TS graph: in -> DynamicsCompressorNode (knee 6) -> makeup GainNode -> out.
//  - apply() (on every param change): threshold / ratio / attack / release setTargetAtTime(v, now, 0.02) with no
//    cancel (events stack), from the node defaults (-24, 12, 0.003, 0.25); glideTo(makeup.gain, 10^(makeup/20))
//    (tc 15 ms, cancels) from 1. setTargetAtTime throws on a non-finite value, so apply() stops there.
//  - The compressor params are k-rate (dsp::DynamicsCompressor.h): read at each 128-frame quantum start, and an
//    event's curve starts at the quantum that contains it (snapped down). makeup gain is a-rate.
//  - meter() = DynamicsCompressorNode.reduction (dB, <= 0), published through an atomic for the UI.
#pragma once

#include "Tick.h"
#include "phase/dsp/Automation.h"
#include "phase/dsp/DynamicsCompressor.h"

#include <atomic>
#include <cstdint>

namespace phase
{
struct CompressorParams
{
    double threshold = -18, ratio = 4, attack = 0.01, release = 0.2, makeup = 4; // moduleSpecs defaults (dB, s)
    double knee = 6, mix = 1; // KNEE (dB), MIX (dry / compressed: parallel compression below 1)

    bool operator==(const CompressorParams&) const = default;
};

class CompressorState
{
public:
    static constexpr float kKnee = 6;

    explicit CompressorState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;

    // --- audio thread ---
    void adopt(const CompressorParams& p, double now) noexcept;
    /** Process `buf` (the summed input) in place for frames [f0, f0 + count). */
    void process(float* buf, int count, const TimeGrid& grid, int64_t f0) noexcept;
    /** Stereo mode: linked detection (DynamicsCompressor::processStereo, max(|L|, |R|)), one gain on both sides.
     *  L == R == process() bit for bit for a mono input. */
    void processStereo(float* l, float* r, int count, const TimeGrid& grid, int64_t f0) noexcept;

    // --- any thread ---
    float reduction() const noexcept { return reductionDb.load(std::memory_order_relaxed); }

private:
    bool applied = false;
    CompressorParams last;
    double sr = 0;
    dsp::DynamicsCompressor comp;
    dsp::AutomatedParam threshold { -24 }, ratio { 12 }, attack { 0.003 }, release { 0.25 }, makeup { 1 };
    dsp::CompressorParams quantum; // k-rate values latched at the current quantum start
    std::atomic<float> reductionDb { 0 };
};
} // namespace phase
