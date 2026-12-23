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
    good.level = -15.5; good.crest = 14.5; good.width = -16; good.move = 1.6; good.hits = 7.5; good.dip = 0;
    const double bands[5] = { -2.4, -6, -10.5, -15, -16.5 };
    for (int i = 0; i < 5; ++i) good.band[i] = bands[i];
    CHECK(rackPenalty(good) == doctest::Approx(0));
    RackFeatures mono = good, flat = good, still = good, dull = good, sparse = good, gap = good;
    mono.width = -60;
    dull.band[4] = -36;
    sparse.hits = 1.5;
    gap.dip = -30;
    flat.crest = 9;
    still.move = 0;
    for (const RackFeatures& f : { mono, dull, flat, sparse, gap }) CHECK(rackPenalty(f) > 1);
    CHECK(rackPenalty(still) > 0.1);
    CHECK(rackPenalty(RackFeatures {}) > 5); // nothing rendered
}

TEST_CASE("RackScore: loudness follows BS.1770")
{
    // a 997 Hz sine at full scale in one channel reads -3.01 LUFS, in both 0; 20 dB down is 20 LU less; gaps do not count
    std::vector<float> tone((size_t) (kSr * 6)), none(tone.size()), half = tone;
    for (size_t i = 0; i < tone.size(); ++i) tone[i] = (float) std::sin(2 * std::numbers::pi * 997 * i / kSr);
    const int n = (int) tone.size();
    CHECK(loudness(tone.data(), none.data(), n, kSr) == doctest::Approx(-3.01).epsilon(0.02));
    CHECK(std::fabs(loudness(tone.data(), tone.data(), n, kSr)) < 0.06);
    for (size_t i = 0; i < tone.size() / 2; ++i) half[i] = tone[i] * 0.1f;
    CHECK(loudness(half.data(), none.data(), n, kSr) == doctest::Approx(-23.01).epsilon(0.02));
    CHECK(loudness(none.data(), none.data(), n, kSr) == -120);
}

TEST_CASE("RackScore: a filter opening and closing counts as movement")
{
    const std::vector<float> low = beeps(4, 400, 0.4), high = beeps(8, 2500, 0.2);
    std::vector<float> steady(low.size()), moving(low.size());
    for (size_t i = 0; i < low.size(); ++i)
    {
        const double t = i / kSr;
        steady[i] = low[i] + high[i];
        moving[i] = low[i] + high[i] * (float) (0.6 + 0.4 * std::sin(2 * std::numbers::pi * t / 4));
    }
    CHECK(of(steady, steady).move < 0.2);
    CHECK(of(moving, moving).move > 1);
}
