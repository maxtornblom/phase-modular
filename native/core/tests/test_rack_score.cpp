// Random's auditions: the mix measurements and the penalty (RackScore).
#include "phase/RackScore.h"

#include <doctest/doctest.h>

#include <cmath>
#include <numbers>
#include <vector>

using namespace phase;

namespace
{
constexpr double kSr = 44100;
/** `hits` short tones a second at `hz`, right channel scaled by `right`. */
std::vector<float> beeps(double hits, double hz, double gain)
{
    std::vector<float> x((size_t) (kSr * 8));
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double t = i / kSr, age = std::fmod(t, 1 / hits);
        x[i] = (float) (gain * std::exp(-age * 40) * std::sin(2 * std::numbers::pi * hz * t));
    }
    return x;
}
RackFeatures of(const std::vector<float>& l, const std::vector<float>& r) { return rackFeatures(l.data(), r.data(), (int) l.size(), kSr); }
} // namespace

TEST_CASE("RackScore: width, bands and hits are read from the audio")
{
    const auto a = beeps(4, 60, 0.8), b = beeps(4, 8000, 0.8);
    std::vector<float> half(a.size()), silent(a.size());
    for (size_t i = 0; i < a.size(); ++i) half[i] = a[i] * 0.5f;
    CHECK(of(a, a).width < -100);                                    // the same on both sides: mono
    CHECK(of(a, half).width == doctest::Approx(-9.54).epsilon(0.01)); // side / mid = (1 - .5) / (1 + .5)
    CHECK(of(a, a).band[0] > -1);
    CHECK(of(b, b).band[4] > -1);
    CHECK(of(b, b).band[0] < -30);
    CHECK(of(a, a).hits == doctest::Approx(4).epsilon(0.1));
    CHECK(of(silent, silent).level < -100);
}

TEST_CASE("RackScore: the penalty is smallest inside the reference range and grows outside it")
{
    RackFeatures good;
    good.level = -14.5; good.crest = 12; good.width = -17; good.hits = 7.5; good.dip = 0;
    const double bands[5] = { -2.2, -7, -11, -15.5, -20 };
    for (int i = 0; i < 5; ++i) good.band[i] = bands[i];
    CHECK(rackPenalty(good) == doctest::Approx(0));
    RackFeatures mono = good, dull = good, sparse = good, gap = good;
    mono.width = -60;
    dull.band[4] = -36;
    sparse.hits = 1.5;
    gap.dip = -30;
    for (const RackFeatures& f : { mono, dull, sparse, gap }) CHECK(rackPenalty(f) > 1);
    CHECK(rackPenalty(RackFeatures {}) > 5); // nothing rendered
}
