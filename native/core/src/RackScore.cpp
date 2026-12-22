#include "phase/RackScore.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace phase
{
namespace
{
/** Butterworth 2-pole low or high pass (RBJ). */
struct Biquad
{
    double b0, b1, b2, a1, a2, z1 = 0, z2 = 0;
    Biquad(bool high, double hz, double sr)
    {
        const double w = 2 * std::numbers::pi * std::min(hz, sr * 0.45) / sr, c = std::cos(w), al = std::sin(w) / std::numbers::sqrt2;
        const double k = high ? 1 + c : 1 - c, a0 = 1 + al;
        b0 = b2 = k / 2 / a0;
        b1 = (high ? -k : k) / a0;
        a1 = -2 * c / a0;
        a2 = (1 - al) / a0;
    }
    double operator()(double x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

double db(double power) { return 10 * std::log10(power + 1e-12); }
} // namespace

RackFeatures rackFeatures(const float* left, const float* right, int frames, double sampleRate)
{
    RackFeatures f;
    const int hop = std::max(1, (int) (sampleRate * 0.01));
    const int hops = frames / hop;
    if (hops < 100) return f; // under a second: nothing to judge
    static constexpr double kEdge[6] = { 20, 100, 300, 1000, 4000, 16000 };
    std::vector<Biquad> hp, lp;
    for (int b = 0; b < 5; ++b)
    {
        hp.emplace_back(true, kEdge[b], sampleRate);
        lp.emplace_back(false, kEdge[b + 1], sampleRate);
    }
    double mid = 0, side = 0, both = 0, peak = 0, total[5] {}, last[5] {};
    std::vector<double> flux((size_t) hops), power((size_t) hops);
    for (int h = 0; h < hops; ++h)
    {
        double e[5] {};
        for (int i = h * hop; i < (h + 1) * hop; ++i)
        {
            const double l = left[i], r = right[i], m = (l + r) / 2, s = (l - r) / 2;
            mid += m * m;
            side += s * s;
            both += (l * l + r * r) / 2;
            power[(size_t) h] += m * m;
            peak = std::max({ peak, std::fabs(l), std::fabs(r) });
            for (int b = 0; b < 5; ++b)
            {
                const double y = lp[(size_t) b](hp[(size_t) b](m));
                e[b] += y * y;
            }
        }
        for (int b = 0; b < 5; ++b)
        {
            total[b] += e[b];
            const double lv = std::log10(e[b] / hop + 1e-7);
            if (h > 0) flux[(size_t) h] += std::max(0.0, lv - last[b]);
            last[b] = lv;
        }
    }
    const double n = (double) hops * hop, sum = total[0] + total[1] + total[2] + total[3] + total[4] + 1e-12;
    f.level = db(mid / n);
    f.crest = db(peak * peak) - db(both / n);
    f.width = db(side / n) - db(mid / n);
    for (int b = 0; b < 5; ++b) f.band[b] = db(total[b] / sum);
    double mean = 0, var = 0;
    for (double x : flux) mean += x / hops;
    for (double x : flux) var += (x - mean) * (x - mean) / hops;
    const double thr = mean + std::sqrt(var);
    int on = 0;
    for (size_t h = 1; h + 1 < flux.size(); ++h)
        if (flux[h] > thr && flux[h] >= flux[h - 1] && flux[h] > flux[h + 1]) ++on;
    f.hits = on / (n / sampleRate);
    double low = 1e9;
    for (int h = 0; h + 100 <= hops; h += 50)
    {
        double p = 0;
        for (int k = 0; k < 100; ++k) p += power[(size_t) (h + k)];
        low = std::min(low, p / (100.0 * hop));
    }
    f.dip = db(low) - f.level;
    return f;
}

double rackPenalty(const RackFeatures& f)
{
    // the range of the reference tracks as centre and half width: a little for being off centre, a lot for leaving it
    auto off = [](double x, double centre, double half, double weight) {
        const double d = std::fabs(x - centre) / half;
        return weight * (0.2 * std::min(d, 1.0) + std::min(3.0, std::max(0.0, d - 1)));
    };
    return off(f.level, -14.5, 2.5, 1) + off(f.crest, 12, 3, 1) + off(f.width, -17, 8, 1.5) + off(f.band[0], -2.2, 3, 1) + off(f.band[2], -11, 5, 1)
           + off(f.band[3], -15.5, 6, 1) + off(f.band[4], -20, 5, 1) + off(f.hits, 7.5, 3, 1.5) + off(std::min(f.dip, 0.0), 0, 8, 1);
}
} // namespace phase
