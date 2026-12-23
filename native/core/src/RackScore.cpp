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
    std::vector<double> flux((size_t) hops), power((size_t) hops), bright, body;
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
        if (h % 100 == 0) bright.push_back(1e-9), body.push_back(1e-9);
        bright.back() += e[3] + e[4];
        body.back() += e[1] + e[2];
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
    if (hops % 100) bright.pop_back(), body.pop_back(); // (a last, broken second)
    double tiltMean = 0, tiltVar = 0;
    for (size_t k = 0; k < bright.size(); ++k) tiltMean += db(bright[k] / body[k]) / (double) bright.size();
    for (size_t k = 0; k < bright.size(); ++k) tiltVar += std::pow(db(bright[k] / body[k]) - tiltMean, 2) / (double) bright.size();
    f.move = std::sqrt(tiltVar);
    return f;
}

double loudness(const float* left, const float* right, int frames, double sampleRate)
{
    struct Stage
    {
        double b0, b1, b2, a1, a2, z1 = 0, z2 = 0;
        double operator()(double x)
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };
    // the two filters of BS.1770 for any sample rate: a shelf for the head, then a low cut
    const double k1 = std::tan(std::numbers::pi * 1681.974450955533 / sampleRate), q1 = 0.7071752369554196;
    const double vh = std::pow(10, 3.999843853973347 / 20), vb = std::pow(vh, 0.4996667741545416), n1 = 1 + k1 / q1 + k1 * k1;
    const Stage shelf { (vh + vb * k1 / q1 + k1 * k1) / n1, 2 * (k1 * k1 - vh) / n1, (vh - vb * k1 / q1 + k1 * k1) / n1, 2 * (k1 * k1 - 1) / n1, (1 - k1 / q1 + k1 * k1) / n1 };
    const double k2 = std::tan(std::numbers::pi * 38.13547087602444 / sampleRate), q2 = 0.5003270373238773, n2 = 1 + k2 / q2 + k2 * k2;
    const Stage cut { 1, -2, 1, 2 * (k2 * k2 - 1) / n2, (1 - k2 / q2 + k2 * k2) / n2 };
    Stage s[4] { shelf, cut, shelf, cut };
    const int hop = std::max(1, (int) (sampleRate * 0.1));
    std::vector<double> hops((size_t) (frames / hop));
    for (size_t h = 0; h < hops.size(); ++h)
        for (int i = (int) h * hop; i < ((int) h + 1) * hop; ++i)
        {
            const double l = s[1](s[0](left[i])), r = s[3](s[2](right[i]));
            hops[h] += (l * l + r * r) / hop;
        }
    std::vector<double> blocks; // 400 ms, three quarters overlapped
    for (size_t h = 0; h + 4 <= hops.size(); ++h) blocks.push_back((hops[h] + hops[h + 1] + hops[h + 2] + hops[h + 3]) / 4);
    const auto over = [&](double gate) {
        double sum = 0;
        int n = 0;
        for (double b : blocks)
            if (b > gate) sum += b, ++n;
        return n ? sum / n : 0.0;
    };
    const double first = over(std::pow(10, (-70 + 0.691) / 10));
    const double level = first > 0 ? over(first * 0.1) : 0;
    return level > 0 ? -0.691 + 10 * std::log10(level) : -120;
}

double rackPenalty(const RackFeatures& f)
{
    // the range of the reference tracks as centre and half width: a little for being off centre, a lot for leaving it. The level counts
    // least: the auto-mix sets it afterwards
    auto off = [](double x, double centre, double half, double weight) {
        const double d = std::fabs(x - centre) / half;
        return weight * (0.2 * std::min(d, 1.0) + std::min(3.0, std::max(0.0, d - 1)));
    };
    return off(f.level, -15.5, 3, 0.5) + off(f.crest, 14.5, 2.5, 1.5) + off(f.width, -16, 7, 1.5) + off(f.band[0], -2.4, 3, 1) + off(f.band[2], -10.5, 4, 1)
           + off(f.band[3], -15, 5, 1) + off(f.band[4], -16.5, 4, 1.5) + off(f.hits, 7.5, 3, 1.5) + off(std::min(f.dip, 0.0), 0, 8, 1)
           + off(std::min(f.move, 1.6), 1.6, 1.4, 0.8);
}
} // namespace phase
