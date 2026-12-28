// DynamicsCompressorNode: port of Chromium's DynamicsCompressor (third_party/blink/renderer/platform/audio/
// dynamics_compressor.cc) and DynamicsCompressorHandler::Process (modules/webaudio/dynamics_compressor_handler.cc).
//  - threshold/knee/ratio/attack/release are k-rate: read once per 128-frame render quantum (FinalValue, clamped
//    to the AudioParam nominal ranges). The static curve (knee k) is re-solved only when threshold/knee/ratio change.
//  - Fixed 6 ms look-ahead pre-delay (truncated to whole frames; the first quantum moves it from the 256-frame
//    default and clears the buffer). The detector reads the undelayed input, the gain is applied to the delayed one.
//  - The envelope rate is chosen once per 32-frame division (divisions restart at each quantum): attack from the
//    largest dB gap seen so far, adaptive release from a 4th-order polynomial over the release zones.
//  - Makeup gain (1 / saturate(1))^0.6 is always applied. reduction() = the metering gain in dB after the last
//    completed quantum (instant peaks, 325 ms release; 0 before the first quantum).
// Chromium runs 2 channels with the max-abs detector: process() is the mono case (identical channels),
// processStereo() the linked stereo one (detector on max(|L|, |R|), one gain for both). processStereo(x, x) gives
// L == R == process(x) bit for bit (the same float expressions).
// Float arithmetic as in Chromium. Real-time safe: no allocation after construction.
#pragma once

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <numbers>

namespace phase::dsp
{
/** DynamicsCompressorNode AudioParam values (defaults = Web Audio defaults). */
struct CompressorParams
{
    float threshold = -24, knee = 30, ratio = 12, attack = 0.003f, release = 0.25f;
};

class DynamicsCompressor
{
public:
    static constexpr int kQuantum = 128, kDivision = 32;
    static constexpr int kMaxPreDelayFrames = 1024, kDefaultPreDelayFrames = 256;

    explicit DynamicsCompressor(double sampleRate = 48000) noexcept { setSampleRate(sampleRate); }

    /** A fresh node at `sampleRate` (state, curve cache and quantum phase reset). */
    void setSampleRate(double sampleRate) noexcept
    {
        sr = (float) sampleRate;
        // audio_utilities::DiscreteTimeConstantForSampleRate(0.325, sr)
        meteringReleaseK = (float) (1 - std::exp(-1 / ((double) sr * kMeteringReleaseTimeConstant)));
        dbThreshold = dbKnee = ratio_ = kUninitialized;
        reset();
    }

    void reset() noexcept
    {
        detectorAverage = 0;
        compressorGain = 1;
        meteringGain = 1;
        preDelay.fill(0);
        preDelayR.fill(0);
        readIndex = 0;
        writeIndex = kDefaultPreDelayFrames;
        lastPreDelayFrames = kDefaultPreDelayFrames;
        maxAttackDiffDb = -1;
        reductionDb = 0;
        pos = 0;
    }

    /**
     * Renders `count` frames. Calls may split quanta anywhere: `p` is latched at each quantum start, the envelope
     * rate at each division start, and reduction() updates at each quantum end.
     */
    /** `key`: what the detector hears instead of the input (a sidechain), or nullptr. */
    void process(const float* in, float* out, int count, const CompressorParams& p, const float* key = nullptr) noexcept
    {
        for (int i = 0; i < count; ++i)
        {
            if (pos == 0) beginQuantum(p);
            if (pos % kDivision == 0) beginDivision();
            out[i] = tick(in[i], key ? std::fabs(key[i]) : std::fabs(in[i]));
            if (++pos % kDivision == 0)
            {
                detectorAverage = flushDenormal(detectorAverage);
                compressorGain = flushDenormal(compressorGain);
            }
            if (pos == kQuantum)
            {
                reductionDb = meteringGain;
                pos = 0;
            }
        }
    }

    /** Linked stereo: as process(), one detector over max(|L|, |R|) and one gain applied to both channels. */
    void processStereo(const float* inL, const float* inR, float* outL, float* outR, int count,
                       const CompressorParams& p, const float* key = nullptr) noexcept
    {
        for (int i = 0; i < count; ++i)
        {
            if (pos == 0) beginQuantum(p);
            if (pos % kDivision == 0) beginDivision();
            tickStereo(inL[i], inR[i], outL[i], outR[i], key ? std::fabs(key[i]) : std::max(std::fabs(inL[i]), std::fabs(inR[i])));
            if (++pos % kDivision == 0)
            {
                detectorAverage = flushDenormal(detectorAverage);
                compressorGain = flushDenormal(compressorGain);
            }
            if (pos == kQuantum)
            {
                reductionDb = meteringGain;
                pos = 0;
            }
        }
    }

    /** Frames until the next quantum start, where the next `p` is latched: split calls here and evaluate params at it. */
    int framesToQuantumEnd() const noexcept { return kQuantum - pos; }

    /** Gain reduction in dB (DynamicsCompressorNode.reduction): <= 0 while compressing. */
    float reduction() const noexcept { return reductionDb; }
    /** Look-ahead latency in frames (after the first quantum). */
    int latencyFrames() const noexcept { return (int) lastPreDelayFrames; }

    // --- static curve, exposed for tests (valid after the first quantum) ---
    float kneeK() const noexcept { return knee_; }
    /** Steady-state output level for a constant input level `x` (before makeup). */
    float saturate(float x) const noexcept { return saturate(x, knee_); }
    float makeupGain() const noexcept { return linearPostGain; }

private:
    static constexpr float kMeteringReleaseTimeConstant = 0.325f;
    static constexpr float kUninitialized = -1;
    static constexpr float kPreDelay = 0.006f;
    static constexpr float kSatReleaseTime = 0.0025f;
    static constexpr float kPiOverTwo = (float) (std::numbers::pi / 2);
    static constexpr int kMask = kMaxPreDelayFrames - 1;

    // Release zones 0.09, 0.16, 0.42, 0.98 fitted by a 4th-order polynomial through x = 0..3.
    static constexpr float kZ1 = 0.09f, kZ2 = 0.16f, kZ3 = 0.42f, kZ4 = 0.98f;
    static constexpr float kABase = 0.9999999999999998f * kZ1 + 1.8432219684323923e-16f * kZ2
        - 1.9373394351676423e-16f * kZ3 + 8.824516011816245e-18f * kZ4;
    static constexpr float kBBase =
        -1.5788320352845888f * kZ1 + 2.3305837032074286f * kZ2 - 0.9141194204840429f * kZ3 + 0.1623677525612032f * kZ4;
    static constexpr float kCBase =
        0.5334142869106424f * kZ1 - 1.272736789213631f * kZ2 + 0.9258856042207512f * kZ3 - 0.18656310191776226f * kZ4;
    static constexpr float kDBase = 0.08783463138207234f * kZ1 - 0.1694162967925622f * kZ2
        + 0.08588057951595272f * kZ3 - 0.00429891410546283f * kZ4;
    static constexpr float kEBase = -0.042416883008123074f * kZ1 + 0.1115693827987602f * kZ2
        - 0.09764676325265872f * kZ3 + 0.028494263462021576f * kZ4;

    static float dbToLinear(float db) noexcept { return std::pow(10.0f, 0.05f * db); }
    static float linearToDb(float x) noexcept { return 20 * std::log10(x); }
    static float ensureFinite(float x, float fallback) noexcept { return std::isfinite(x) ? x : fallback; }
    static float flushDenormal(float x) noexcept { return std::fabs(x) < FLT_MIN ? 0.0f : x; }

    void beginQuantum(const CompressorParams& p) noexcept
    {
        // AudioParam nominal ranges (FinalValue clamps)
        const float threshold = std::clamp(p.threshold, -100.0f, 0.0f), knee = std::clamp(p.knee, 0.0f, 40.0f);
        const float ratio = std::clamp(p.ratio, 1.0f, 20.0f);
        const float attack = std::clamp(p.attack, 0.0f, 1.0f), release = std::clamp(p.release, 0.0f, 1.0f);

        k = updateStaticCurve(threshold, knee, ratio);
        linearPostGain = std::pow(1 / saturate(1, k), 0.6f);
        attackFrames = std::max(0.001f, attack) * sr;
        const float releaseFrames = sr * release;
        satReleaseFrames = kSatReleaseTime * sr;
        ra = releaseFrames * kABase;
        rb = releaseFrames * kBBase;
        rc = releaseFrames * kCBase;
        rd = releaseFrames * kDBase;
        re = releaseFrames * kEBase;
        setPreDelayTime(kPreDelay);
    }

    void setPreDelayTime(float seconds) noexcept
    {
        unsigned frames = (unsigned) (seconds * sr);
        frames = std::min(frames, (unsigned) kMaxPreDelayFrames - 1);
        if (lastPreDelayFrames != frames)
        {
            lastPreDelayFrames = frames;
            preDelay.fill(0);
            preDelayR.fill(0);
            readIndex = 0;
            writeIndex = (int) frames;
        }
    }

    void beginDivision() noexcept
    {
        detectorAverage = ensureFinite(detectorAverage, 1);
        // Pre-warp so the sin() warp below lands on the detector's desired gain.
        scaledDesiredGain = std::asin(detectorAverage) / kPiOverTwo;
        const bool releasing = scaledDesiredGain > compressorGain;
        float diffDb = scaledDesiredGain == 0 ? (releasing ? -1.0f : 1.0f) : linearToDb(compressorGain / scaledDesiredGain);
        if (releasing)
        {
            maxAttackDiffDb = -1;
            diffDb = ensureFinite(diffDb, -1);
            // Adaptive release: -12..0 dB -> x 0..3; more compression releases faster.
            const float x = 0.25f * (std::clamp(diffDb, -12.0f, 0.0f) + 12);
            const float x2 = x * x, x3 = x2 * x, x4 = x2 * x2;
            const float releaseFrames = ra + rb * x + rc * x2 + rd * x3 + re * x4;
            constexpr float kDbSpacing = 5;
            envelopeRate = dbToLinear(kDbSpacing / releaseFrames);
        }
        else
        {
            diffDb = ensureFinite(diffDb, 1);
            if (maxAttackDiffDb == -1 || maxAttackDiffDb < diffDb) maxAttackDiffDb = diffDb;
            const float effDiffDb = std::max(0.5f, maxAttackDiffDb);
            envelopeRate = 1 - std::pow(0.25f / effDiffDb, 1 / attackFrames);
        }
    }

    float tick(float x, float absIn) noexcept
    {
        preDelay[(size_t) writeIndex] = x;
        const float shaped = saturate(absIn, k);
        const float attenuation = absIn <= 0.0001f ? 1 : shaped / absIn;
        const float attenuationDb = std::max(2.0f, -linearToDb(attenuation));
        const float satReleaseRate = dbToLinear(attenuationDb / satReleaseFrames) - 1;
        const float rate = attenuation > detectorAverage ? satReleaseRate : 1;
        detectorAverage += (attenuation - detectorAverage) * rate;
        detectorAverage = ensureFinite(std::min(1.0f, detectorAverage), 1);

        if (envelopeRate < 1) compressorGain += (scaledDesiredGain - compressorGain) * envelopeRate; // attack
        else compressorGain = std::min(1.0f, compressorGain * envelopeRate);                         // release

        // Warp the gain to smooth out the sharp exponential transition points.
        const float warped = (float) std::sin((double) (kPiOverTwo * compressorGain));
        const float realGainDb = linearToDb(warped);
        if (realGainDb < meteringGain) meteringGain = realGainDb;
        else meteringGain += (realGainDb - meteringGain) * meteringReleaseK;

        const float y = preDelay[(size_t) readIndex] * (linearPostGain * warped);
        readIndex = (readIndex + 1) & kMask;
        writeIndex = (writeIndex + 1) & kMask;
        return y;
    }

    // tick() with a second delay line and the max-abs detector (Chromium's multi-channel path).
    void tickStereo(float xL, float xR, float& yL, float& yR, float absIn) noexcept
    {
        preDelay[(size_t) writeIndex] = xL;
        preDelayR[(size_t) writeIndex] = xR;
        const float shaped = saturate(absIn, k);
        const float attenuation = absIn <= 0.0001f ? 1 : shaped / absIn;
        const float attenuationDb = std::max(2.0f, -linearToDb(attenuation));
        const float satReleaseRate = dbToLinear(attenuationDb / satReleaseFrames) - 1;
        const float rate = attenuation > detectorAverage ? satReleaseRate : 1;
        detectorAverage += (attenuation - detectorAverage) * rate;
        detectorAverage = ensureFinite(std::min(1.0f, detectorAverage), 1);

        if (envelopeRate < 1) compressorGain += (scaledDesiredGain - compressorGain) * envelopeRate; // attack
        else compressorGain = std::min(1.0f, compressorGain * envelopeRate);                         // release

        const float warped = (float) std::sin((double) (kPiOverTwo * compressorGain));
        const float realGainDb = linearToDb(warped);
        if (realGainDb < meteringGain) meteringGain = realGainDb;
        else meteringGain += (realGainDb - meteringGain) * meteringReleaseK;

        const float gain = linearPostGain * warped;
        yL = preDelay[(size_t) readIndex] * gain;
        yR = preDelayR[(size_t) readIndex] * gain;
        readIndex = (readIndex + 1) & kMask;
        writeIndex = (writeIndex + 1) & kMask;
    }

    // Exponential knee: 1st-derivative matched at the threshold, approaching linearThreshold + 1 / k.
    float kneeCurve(float x, float kk) const noexcept
    {
        if (x < linearThreshold) return x;
        return linearThreshold + (1 - (float) std::exp((double) (-kk * (x - linearThreshold)))) / kk;
    }

    // Full curve: knee, then a constant ratio above the knee.
    float saturate(float x, float kk) const noexcept
    {
        if (x < kneeThreshold) return kneeCurve(x, kk);
        const float yDb = dbYKneeThreshold + slope * (linearToDb(x) - dbKneeThreshold);
        return dbToLinear(yDb);
    }

    // Bisection (geometric) for the k whose dB slope at the knee end equals 1 / ratio.
    float kAtSlope(float desiredSlope) const noexcept
    {
        const float dbX = dbThreshold + dbKnee;
        const float x = dbToLinear(dbX);
        float x2 = 1, dbX2 = 0;
        if (!(x < linearThreshold))
        {
            x2 = (float) (x * 1.001);
            dbX2 = linearToDb(x2);
        }
        float minK = 0.1f, maxK = 10000, kk = 5, s = 1;
        for (int i = 0; i < 15; ++i)
        {
            if (!(x < linearThreshold))
                s = (linearToDb(kneeCurve(x2, kk)) - linearToDb(kneeCurve(x, kk))) / (dbX2 - dbX);
            if (s < desiredSlope) maxK = kk; // k too high
            else minK = kk;                  // k too low
            kk = std::sqrt(minK * maxK);
        }
        return kk;
    }

    float updateStaticCurve(float threshold, float knee, float ratio) noexcept
    {
        if (threshold != dbThreshold || knee != dbKnee || ratio != ratio_)
        {
            dbThreshold = threshold;
            linearThreshold = dbToLinear(threshold);
            dbKnee = knee;
            ratio_ = ratio;
            slope = 1 / ratio;
            const float kk = kAtSlope(1 / ratio);
            dbKneeThreshold = threshold + knee;
            kneeThreshold = dbToLinear(dbKneeThreshold);
            dbYKneeThreshold = linearToDb(kneeCurve(kneeThreshold, kk));
            knee_ = kk;
        }
        return knee_;
    }

    float sr = 48000, meteringReleaseK = 0;
    // static curve cache
    float dbThreshold = kUninitialized, dbKnee = kUninitialized, ratio_ = kUninitialized;
    float linearThreshold = 0, slope = 1, kneeThreshold = 0, dbKneeThreshold = 0, dbYKneeThreshold = 0, knee_ = 0;
    // per quantum
    float k = 0, linearPostGain = 1, attackFrames = 1, satReleaseFrames = 1, ra = 0, rb = 0, rc = 0, rd = 0, re = 0;
    // per division
    float scaledDesiredGain = 0, envelopeRate = 0;
    // state
    float detectorAverage = 0, compressorGain = 1, meteringGain = 1, maxAttackDiffDb = -1, reductionDb = 0;
    std::array<float, kMaxPreDelayFrames> preDelay {}, preDelayR {}; // L (mono) / R look-ahead lines
    int readIndex = 0, writeIndex = kDefaultPreDelayFrames;
    unsigned lastPreDelayFrames = kDefaultPreDelayFrames;
    int pos = 0; // frame within the current render quantum
};
} // namespace phase::dsp
