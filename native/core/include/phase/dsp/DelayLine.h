// DelayNode delay line with Chromium's sample-accurate semantics (platform/audio/delay.cc):
// the input sample is written first, then the output is read `delayFrames` behind the write position
// with linear interpolation (float interpolation factor). The caller clamps the delay time to
// [0, maxDelayTime] (AudioParam nominal range). Storage is allocated once, off the audio thread.
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace phase::dsp
{
/** The largest sample rate the preallocated effect delay lines are sized for. */
constexpr double kMaxEffectSampleRate = 192000;

class DelayLine
{
public:
    /** Message thread: room for `maxSeconds` at kMaxEffectSampleRate (plus interpolation headroom). */
    explicit DelayLine(double maxSeconds)
        : buf((size_t) std::ceil(maxSeconds * kMaxEffectSampleRate) + 256, 0.0f), len((int) buf.size())
    {
    }

    void clear() noexcept
    {
        std::fill(buf.begin(), buf.end(), 0.0f);
        w = last = 0;
    }

    /** Largest delay (frames) this line can read; sample rates above kMaxEffectSampleRate clamp to it. */
    double maxFrames() const noexcept { return (double) (len - 2); }

    /** Write one input sample, then read it back `delayFrames` (>= 0) later. */
    float process(float in, double delayFrames) noexcept
    {
        buf[(size_t) w] = in;
        last = w;
        w = w + 1 == len ? 0 : w + 1;
        return readBack(delayFrames);
    }

    /** Another read tap relative to the sample written by the last process() call. */
    float readBack(double delayFrames) const noexcept
    {
        delayFrames = std::min(delayFrames, maxFrames());
        double rp = (double) last + len - delayFrames;
        if (rp >= len) rp -= len;
        const int i1 = (int) rp;
        const int i2 = i1 + 1 == len ? 0 : i1 + 1;
        const float f = (float) (rp - i1);
        const float s1 = buf[(size_t) i1], s2 = buf[(size_t) i2];
        return s1 + f * (s2 - s1);
    }

private:
    std::vector<float> buf;
    int len;
    int w = 0, last = 0;
};

/** One render quantum (128 frames) of history: the stale output bus Chromium hands a feedback cycle. */
class QuantumHistory
{
public:
    static constexpr int kFrames = 128;
    /** Value pushed kFrames samples ago (0 before that). */
    float stale() const noexcept { return h[pos]; }
    void push(float v) noexcept
    {
        h[pos] = v;
        pos = pos + 1 == kFrames ? 0 : pos + 1;
    }
    void clear() noexcept
    {
        std::fill(std::begin(h), std::end(h), 0.0f);
        pos = 0;
    }

private:
    float h[kFrames] {};
    int pos = 0;
};
} // namespace phase::dsp
