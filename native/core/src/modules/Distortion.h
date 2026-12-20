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
    int mode = 0; // 0 soft, 1 hard, 2 fold (shaperCurve's ShapeMode); native only: 3 fuzz, 4 rectify (octave up), 5 tube
    double drive = 0.4, tone = 5000, mix = 0.7, level = 0.7;
    double bias = 0; // BIAS: offsets the signal before the curve (asymmetric, broken); the curve is built with it
    // curve shaping (built into the curve): SHAPE (0 the chosen curve .. 1 a hard edge), SPLIT with UPPER X / LOWER X
    // (separate drive of the positive / negative half)
    double shape = 0, upper = 1, lower = 1;
    bool split = false;
    // after the curve: BITS (16 = off), SR (sample-rate reduction, Hz; 0 = off), REZ (Q of the CUTOFF low-pass, dB),
    // DROP (chance of a random drop-out per 10 ms), AGC (the wet level is kept at the loudness of the dry signal)
    double bits = 16, srHz = 0, rez = 1, drop = 0;
    bool agc = false;
    double agcGain = 1; // AGC: computed with the curve (a sine at half scale through it keeps its RMS)
    std::shared_ptr<const std::vector<float>> curve; // distCurve(*this)

    /** A DC blocker after the shaper (the rectifier, the tube and any bias leave DC). */
    bool dcBlock() const noexcept { return mode >= 3 || bias != 0 || (split && upper != lower); }
    /** True when the curve is just shaperCurve(drive, mode) (the TS modes, nothing native on top). */
    bool plainCurve() const noexcept { return mode <= 2 && bias == 0 && shape == 0 && !split; }
    /** ShapeMode by name; anything else takes shaperCurve's soft (tanh) branch. */
    static int modeOf(const std::string& name) noexcept
    {
        return name == "hard" ? 1 : name == "fold" ? 2 : name == "fuzz" ? 3 : name == "rectify" ? 4 : name == "tube" ? 5 : 0;
    }
    /** shaperCurve for a plainCurve() (identical); the native modes, BIAS, SHAPE and SPLIT build their own. Allocates. */
    static std::vector<float> distCurve(const DistortionParams& p);
    /** AGC gain of a curve: RMS of a half-scale sine over the RMS of it through the curve. */
    static double agcOf(const std::vector<float>& curve);
};

class DistortionState
{
public:
    explicit DistortionState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;

    // --- audio thread ---
    void adopt(const DistortionParams& p, double now) noexcept;
    /** Process `buf` (the summed input) in place for frames [f0, f0 + count). */
    /** `driveCv`: the CV input (nullptr = unpatched), a pre-gain of 2^(2 cv) into the curve. */
    void process(const DistortionParams& p, float* buf, int count, const TimeGrid& grid, int64_t f0, const float* driveCv = nullptr) noexcept;

private:
    bool applied = false;
    double lastMode = -1, lastDrive = 0, lastTone = 0, lastMix = 0, lastLevel = 0;
    dsp::AutomatedParam toneF { 350 }, dry { 1 }, wet { 1 }, out { 1 };
    dsp::Biquad tone;
    float lastF = -1;
    double dcX = 0, dcY = 0; // DC blocker state
    double holdPh = 1, held = 0; // SR: sample and hold
    uint32_t dropRng = 0x2545f491u;
    int dropLeft = 0;            // samples left in the current 10 ms DROP window
    bool dropped = false;
    double lastRez = 1;
    dsp::Oversampler2x shaper { dsp::Oversampler2x::kChromium4x }; // TS: oversample '4x' (192 frames)
};
} // namespace phase
