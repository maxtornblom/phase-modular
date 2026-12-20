// Low-pass / high-pass filter effects (port of FilterModule in src/engine/modules/effects.ts). FilterParams is
// compiled on the message thread and immutable; FilterState is the persistent DSP state (audio thread only).
//
// TS graph: in -> BiquadFilterNode(type) -> out; `cut` input: GainNode(2400) -> filter.detune.
//  - apply() (on every param change): glideTo(frequency, cutoff) and glideTo(Q, res), tc 15 ms, from the
//    BiquadFilterNode defaults (frequency 350, Q 1) on creation.
//  - a-rate frequency / Q / detune: coefficients follow per sample; computedFrequency = f * 2^(detune/1200).
#pragma once

#include "Tick.h"
#include "phase/dsp/Automation.h"
#include "phase/dsp/Biquad.h"

#include <cstdint>

namespace phase
{
struct FilterParams
{
    bool highpass = false;
    double cutoff = 4000, res = 2; // Hz, Q in dB
    bool bands = false;            // native: the BP / HP outs are cabled (band-pass and high-pass run beside the low-pass)
    double cvAmt = 1;              // native: CV AMT, how far CUT / CV 2 / CV 3 move the cutoff (negative inverts)

    bool operator==(const FilterParams&) const = default;
};

class FilterState
{
public:
    explicit FilterState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;

    // --- audio thread ---
    /** EngineModule.update -> apply for a newly adopted graph (`now` = engine time at adoption). */
    void adopt(const FilterParams& p, double now) noexcept;
    /** Filter `buf` in place for frames [f0, f0 + count); cutCents: summed `cut` modulation or nullptr. */
    void process(const FilterParams& p, float* buf, int count, const TimeGrid& grid, int64_t f0,
                 const float* cutCents = nullptr) noexcept;
    /** With FilterParams::bands: the last process()'s band-pass (0) and high-pass (1) of the input. */
    const float* band(int k) const noexcept { return bandBuf[k]; }

private:
    bool applied = false;
    FilterParams last;
    dsp::AutomatedParam freq { 350 }; // BiquadFilterNode.frequency default
    dsp::AutomatedParam q { 1 };      // BiquadFilterNode.Q default
    dsp::Biquad bq, bp, hp;
    float lastF = -1, lastQ = -1, lastDet = 0;
    float bandBuf[2][kChunk] {};
};
} // namespace phase
