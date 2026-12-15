// Extra effects (wavefolder, EQ, duck, tremolo): no Web Audio counterpart, so these check the behaviour, not parity.
#include "modules/ExtraFx.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

using namespace phase;

namespace
{
constexpr double kSr = 48000;

TimeGrid grid() { TimeGrid g; g.sr = kSr; g.invSr = 1 / kSr; return g; }

std::vector<float> sine(double hz, double amp, int n)
{
    std::vector<float> v((size_t) n);
    for (int i = 0; i < n; ++i) v[(size_t) i] = (float) (amp * std::sin(2 * std::numbers::pi * hz * i / kSr));
    return v;
}

double rms(const std::vector<float>& v, size_t from = 0)
{
    double s = 0;
    for (size_t i = from; i < v.size(); ++i) s += (double) v[i] * v[i];
    return std::sqrt(s / (double) (v.size() - from));
}

std::vector<float> run(ExtraParams p, std::vector<float> in, double bpm = 120)
{
    ExtraFxState st(1);
    const TimeGrid g = grid();
    for (size_t i = 0; i < in.size(); i += 128)
        st.process(p, in.data() + i, (int) std::min<size_t>(128, in.size() - i), g, (int64_t) i, bpm, 0.0);
    return in;
}
} // namespace

TEST_CASE("fold: output stays inside +-0.9 and gains harmonics")
{
    const auto in = sine(220, 0.8, 9600);
    const auto out = run({ ExtraKind::fold, 8, 1, 0, 0 }, in);
    float peak = 0;
    for (float x : out) peak = std::max(peak, std::abs(x));
    CHECK(peak <= 0.91f);
    CHECK(rms(out) > 0.3); // folded, not silenced
    double diff = 0;
    for (size_t i = 0; i < in.size(); ++i) diff += std::abs(out[i] - in[i]);
    CHECK(diff / (double) in.size() > 0.05);
    CHECK(rms(run({ ExtraKind::fold, 8, 0, 0, 0 }, in)) == doctest::Approx(rms(in)).epsilon(0.001)); // mix 0 = dry
}

TEST_CASE("eq: shelves and the mid band move the level where they should")
{
    const auto low = sine(60, 0.2, 24000), high = sine(12000, 0.2, 24000), mid = sine(1000, 0.2, 24000);
    CHECK(rms(run({ ExtraKind::eq, 12, 0, 1000, 0 }, low), 12000) > 2.5 * rms(low, 12000));
    CHECK(rms(run({ ExtraKind::eq, 0, 0, 1000, -12 }, high), 12000) < 0.4 * rms(high, 12000));
    CHECK(rms(run({ ExtraKind::eq, 0, 9, 1000, 0 }, mid), 12000) > 2.0 * rms(mid, 12000));
    CHECK(rms(run({ ExtraKind::eq, 0, 0, 1000, 0 }, mid), 12000) == doctest::Approx(rms(mid, 12000)).epsilon(0.01)); // flat = transparent
}

TEST_CASE("duck: dips on the beat and has recovered before the next one")
{
    const std::vector<float> ones(48000, 1.0f); // 1 s of constant level, 120 bpm = a beat every 0.5 s
    const auto out = run({ ExtraKind::duck, 0.8, 0.25, 1, 0.5 }, ones);
    const auto at = [&](double s) { return out[(size_t) (s * kSr)]; };
    CHECK(at(0.0) == doctest::Approx(1.0).epsilon(0.01));    // the dip starts from full level
    CHECK(at(0.0035) < 0.3f);                                // deep right after the beat
    CHECK(at(0.45) > 0.98f);                                 // recovered before the next beat
    CHECK(at(0.5035) < 0.3f);                                // and again on the second beat
    CHECK(rms(run({ ExtraKind::duck, 0, 0.25, 1, 0.5 }, ones)) == doctest::Approx(1.0).epsilon(0.001)); // depth 0 = off
}

TEST_CASE("tremolo: full depth swings between silence and full level")
{
    const std::vector<float> ones(48000, 1.0f);
    const auto out = run({ ExtraKind::tremolo, 5, 1, 0, 0 }, ones);
    const auto [lo, hi] = std::minmax_element(out.begin(), out.end());
    CHECK(*lo < 0.01f);
    CHECK(*hi > 0.99f);
    CHECK(rms(run({ ExtraKind::tremolo, 5, 0, 0, 0 }, ones)) == doctest::Approx(1.0).epsilon(0.001));
}

TEST_CASE("ringmod: mix 0 is dry, full mix turns a sine into sum and difference tones")
{
    const auto in = sine(440, 0.5, 24000);
    CHECK(rms(run({ ExtraKind::ringmod, 200, 0, 0, 0 }, in)) == doctest::Approx(rms(in)).epsilon(0.001));
    const auto out = run({ ExtraKind::ringmod, 100, 1, 0, 0 }, in);
    CHECK(rms(out) < 0.8 * rms(in)); // x * sin: the energy is split between 340 Hz and 540 Hz and halves
    CHECK(rms(out) > 0.3 * rms(in));
}

TEST_CASE("transient: attack up makes a click louder, attack down quieter, flat leaves it alone")
{
    std::vector<float> click(9600, 0.0f);
    for (int i = 0; i < 960; ++i) click[(size_t) (4800 + i)] = 0.8f * std::exp(-i / 200.0f); // a decaying hit after silence
    auto peak = [](const std::vector<float>& v) { float m = 0; for (float x : v) m = std::max(m, std::abs(x)); return m; };
    CHECK(peak(run({ ExtraKind::transient, 1, 0, 0, 0 }, click)) > 1.2f * peak(click));
    CHECK(peak(run({ ExtraKind::transient, -1, 0, 0, 0 }, click)) < 0.8f * peak(click));
    CHECK(peak(run({ ExtraKind::transient, 0, 0, 0, 0 }, click)) == doctest::Approx(peak(click)).epsilon(0.01));
}

#include "modules/ToneGen.h"

namespace
{
std::vector<float> tone(const ToneParams& p, int n, int key = 9, const float* cut = nullptr, const float* pitch = nullptr)
{
    ToneGenState st(7);
    const TimeGrid g = grid();
    std::vector<float> out((size_t) n);
    for (int i = 0; i < n; i += 128) st.render(p, out.data() + i, std::min(128, n - i), g, i, key, cut ? cut + i : nullptr, pitch ? pitch + i : nullptr);
    return out;
}
int crossings(const std::vector<float>& v)
{
    int c = 0;
    for (size_t i = 1; i < v.size(); ++i) c += (v[i - 1] < 0) != (v[i] < 0);
    return c;
}
} // namespace

TEST_CASE("noise: makes sound, brown has less treble than white, level 0 is silent")
{
    ToneParams white; white.kind = ToneKind::noise; white.a = 0; white.b = 16000; white.c = 0.5;
    ToneParams brown = white; brown.a = 2;
    const auto w = tone(white, 24000), b = tone(brown, 24000);
    CHECK(rms(w) > 0.05);
    CHECK(crossings(b) < crossings(w) / 2); // smoother: fewer zero crossings
    ToneParams off = white; off.c = 0;
    CHECK(rms(tone(off, 4800)) == doctest::Approx(0.0).epsilon(1e-6));
}

TEST_CASE("osc: sits at its frequency and a +1200 cent pitch input doubles it")
{
    ToneParams o; o.kind = ToneKind::osc; o.wave = dsp::Osc::Wave::sine; o.a = 200; o.b = 0; o.c = 0.5;
    CHECK(crossings(tone(o, 48000)) == doctest::Approx(400).epsilon(0.02)); // 200 Hz = 400 crossings per second
    std::vector<float> up(48000, 1200.0f);
    CHECK(crossings(tone(o, 48000, 9, nullptr, up.data())) == doctest::Approx(800).epsilon(0.02));
}

TEST_CASE("drone: holds the key note, and the key moves it")
{
    ToneParams d; d.kind = ToneKind::drone; d.wave = dsp::Osc::Wave::sine; d.a = 0; d.b = 0; d.c = 0; d.d = 6000; d.e = 0.5;
    CHECK(crossings(tone(d, 48000, 9)) == doctest::Approx(220).epsilon(0.03));   // key A: 36 + 9 = MIDI 45 = 110 Hz
    CHECK(crossings(tone(d, 48000, 2)) == doctest::Approx(147.7).epsilon(0.03)); // key D: MIDI 38 = 73.4 Hz
    d.a = 12;
    CHECK(crossings(tone(d, 48000, 9)) == doctest::Approx(440).epsilon(0.03));   // an octave up
}
