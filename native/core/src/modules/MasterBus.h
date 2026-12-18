// Master chain (port of src/engine/MasterBus.ts), run on the summed module mix before the volume stage:
// lowcut -> highcut -> (dry + 2x-oversampled soft shaper) -> glue compressor -> limiter.
//  - lowcut: highpass Q 0.7 dB, highcut: lowpass Q 0.5 dB (frequency glides 15 ms from the default 350 Hz).
//  - drive: shaperCurve(drive * 0.5, soft), wet gain drive * 0.8, dry gain 1 - drive * 0.6 (glide 15 ms from 1).
//  - glue: knee 30, attack 0.02, release 0.25, ratio 3 initially; threshold -6 - glue * 24 and ratio
//    1.5 + glue * 4 follow with setTargetAtTime(tc 0.05, no cancel) from the node defaults (-24, 3).
//  - limiter: threshold -1.5, knee 0, ratio 20, attack 0.001, release 0.08 (all fixed).
//  - reduction() = glue + limiter reduction (dB). The volume / monitor stages stay in Engine.
// Compressor parameters are k-rate (see Compressor.h): folded once per 128-frame quantum.
// Stereo: processStereo() runs L through the same state as process() and R through copies of the filters / shaper;
// glue and limiter are linked (one detector over both channels). processStereo(x, x) == process(x) bit for bit.
// The engine always calls processStereo(); process() is the mono reference.
#pragma once

#include "Tick.h"
#include "phase/dsp/Automation.h"
#include "phase/dsp/Biquad.h"
#include "phase/dsp/DynamicsCompressor.h"
#include "phase/dsp/WaveShaper.h"

#include <atomic>
#include <memory>
#include <vector>

namespace phase
{
struct MasterParams
{
    double lowcut = 25, highcut = 18000, drive = 0.1, glue = 0.4;
    std::shared_ptr<const std::vector<float>> curve; // shaperCurve(drive * 0.5, soft)
};

class MasterBusState
{
public:
    /** MasterBus.update(): called for every newly adopted graph (audio thread). */
    void adopt(const MasterParams& p, double now) noexcept;
    /** Process `buf` in place for frames [f0, f0 + count). */
    void process(float* buf, int count, const TimeGrid& grid, int64_t f0) noexcept;
    /** Process the L / R pair in place for frames [f0, f0 + count). */
    void processStereo(float* bufL, float* bufR, int count, const TimeGrid& grid, int64_t f0) noexcept;

    float reduction() const noexcept { return reductionDb.load(std::memory_order_relaxed); }

private:
    bool applied = false;
    double lastDrive = -1, sr = 0;
    std::shared_ptr<const std::vector<float>> curve;
    dsp::AutomatedParam lowF { 350 }, highF { 350 }, wetG { 1 }, dryG { 1 };
    dsp::AutomatedParam glueThr { -24 }, glueRatio { 3 };
    dsp::Biquad low, high, lowR, highR;
    float lastLow = -1, lastHigh = -1;
    dsp::Oversampler2x shaper { dsp::Oversampler2x::kChromium2x }, shaperR { dsp::Oversampler2x::kChromium2x };
    dsp::DynamicsCompressor glue, limiter;
    dsp::CompressorParams glueQ, limiterQ { -1.5f, 0.0f, 20.0f, 0.001f, 0.08f };
    std::atomic<float> reductionDb { 0 };
};
} // namespace phase
