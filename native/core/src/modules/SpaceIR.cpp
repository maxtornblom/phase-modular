#include "SpaceIR.h"

#include "phase/Rng.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace phase
{
std::shared_ptr<const dsp::ConvolverIR> makeSpaceIR(double sr, double seconds, double damp, uint32_t seed, int channel)
{
    const int len = std::max(1, (int) std::floor(sr * seconds));
    std::vector<float> ch[2] = { std::vector<float>((size_t) len), std::vector<float>((size_t) len) };
    Rng rnd(seed);
    for (int c = 0; c < 2; ++c)
    {
        double lp = 0; // JS number state; samples stored as Float32
        for (int i = 0; i < len; ++i)
        {
            const double t = (double) i / len;
            const double env = std::pow(1 - t, 2.2) * std::exp(-t * 3);
            const double a = 0.9 - damp * 0.85 * t;
            lp = lp + a * (rnd.next() * 2 - 1 - lp);
            ch[c][(size_t) i] = (float) (lp * env);
        }
    }
    // ConvolverNode normalize = true (Web Audio spec "calculateNormalizationScale")
    double power = 0;
    for (const auto& v : ch)
        for (float x : v) power += (double) x * x;
    power = std::sqrt(power / (2.0 * len));
    if (!std::isfinite(power) || power < 0.000125) power = 0.000125;
    const double scale = 1 / power * std::pow(10.0, -58 * 0.05) * (44100.0 / sr);
    if (channel == 0 || channel == 1) // one channel of the stereo response (stereo reverb: its L or R wet)
    {
        std::vector<float> one((size_t) len);
        for (int i = 0; i < len; ++i) one[(size_t) i] = (float) ((double) ch[channel][(size_t) i] * scale);
        return dsp::ConvolverIR::make(one);
    }
    // stereo response, mono engine: (L*IR0 + R*IR1)/2 with L == R == mono mix -> mono * (IR0 + IR1)/2
    std::vector<float> mono((size_t) len);
    for (int i = 0; i < len; ++i) mono[(size_t) i] = (float) (0.5 * ((double) ch[0][(size_t) i] + ch[1][(size_t) i]) * scale);
    return dsp::ConvolverIR::make(mono);
}
} // namespace phase
