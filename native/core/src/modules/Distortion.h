// Distortion effect (port of DistortionModule + the WetDry base in src/engine/modules/effects.ts).
// DistortionParams is compiled on the message thread and immutable; DistortionState is the persistent DSP
// state (audio thread only).
//
// TS graph: in -> dry GainNode -> out GainNode; in -> WaveShaperNode(shaperCurve(drive, mode)) -> tone
// BiquadFilterNode (lowpass, Q 1) -> wet GainNode -> out GainNode.
//  - apply(): curve replaced when drive / mode changed; glideTo(tone.frequency, tone); setMix(mix):
//    equal-power glideTo(dry, cos(mix*pi/2)), glideTo(wet, sin(mix*pi/2)); glideTo(out.gain, level * 1.3).
//    All glides tc 15 ms from the node defaults (gains 1, frequency 350).
//  - Deviation: the shaper oversamples 2x (dsp::Oversampler2x, plan §C) where TS asks for '4x', but is padded to
//    Chromium's 192-frame '4x' latency so the dry + shaped sum combs as in Web Audio.
#pragma once

#include "Tick.h"
#include "phase/dsp/Automation.h"
#include "phase/dsp/Biquad.h"
#include "phase/dsp/WaveShaper.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace phase
{
struct DistortionParams
{
    int mode = 0; // 0 soft, 1 hard, 2 fold (shaperCurve's ShapeMode)
    double drive = 0.4, tone = 5000, mix = 0.7, level = 0.7;
    std::shared_ptr<const std::vector<float>> curve; // shaperCurve(drive, mode)

    /** ShapeMode by name; anything else takes shaperCurve's soft (tanh) branch. */
    static int modeOf(const std::string& name) noexcept { return name == "hard" ? 1 : name == "fold" ? 2 : 0; }
};

class DistortionState
{
public:
    explicit DistortionState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;

    // --- audio thread ---
    void adopt(const DistortionParams& p, double now) noexcept;
    /** Process `buf` (the summed input) in place for frames [f0, f0 + count). */
    void process(const DistortionParams& p, float* buf, int count, const TimeGrid& grid, int64_t f0) noexcept;

private:
    bool applied = false;
    double lastMode = -1, lastDrive = 0, lastTone = 0, lastMix = 0, lastLevel = 0;
    dsp::AutomatedParam toneF { 350 }, dry { 1 }, wet { 1 }, out { 1 };
    dsp::Biquad tone;
    float lastF = -1;
    dsp::Oversampler2x shaper { dsp::Oversampler2x::kChromium4x }; // TS: oversample '4x' (192 frames)
};
} // namespace phase
