#include "phase/dsp/Automation.h"
#include "phase/dsp/Biquad.h"
#include "phase/dsp/Noise.h"
#include "phase/dsp/Osc.h"
#include "phase/dsp/VoicePool.h"
#include "phase/dsp/WaveShaper.h"
#include "phase/SpscRing.h"

#include <doctest/doctest.h>

#include <cmath>
#include <complex>
#include <numbers>
#include <vector>

using namespace phase;
using namespace phase::dsp;
using doctest::Approx;

TEST_CASE("Automation: setValue + exponential/linear ramps follow the Web Audio formulas")
{
    AutomatedParam p(1);
    CHECK(p.valueAt(0.5) == 1); // intrinsic before the first event
    p.setValueAtTime(0.0001, 1.0);
    p.exponentialRampToValueAtTime(0.8, 1.003);
    p.setValueAtTime(0.8, 1.02);
    p.exponentialRampToValueAtTime(0.0001, 1.45);
    CHECK(p.valueAt(1.0) == Approx(0.0001));
    CHECK(p.valueAt(1.0015) == Approx(0.0001 * std::pow(8000.0, 0.5)));
    CHECK(p.valueAt(1.01) == Approx(0.8));
    CHECK(p.valueAt(1.235) == Approx(0.8 * std::pow(0.0001 / 0.8, 0.5)));
    CHECK(p.valueAt(2.0) == Approx(0.0001));

    AutomatedParam l(0);
    l.setValueAtTime(1, 0);
    l.linearRampToValueAtTime(3, 2);
    CHECK(l.valueAt(0.5) == Approx(1.5));
    CHECK(l.valueAt(3) == Approx(3));

    // exponential ramp from a zero start holds V0 until T1 (spec)
    AutomatedParam z(0);
    z.exponentialRampToValueAtTime(1, 1);
    CHECK(z.valueAt(0.5) == 0);
    CHECK(z.valueAt(1) == 1);
    CHECK_FALSE(z.exponentialRampToValueAtTime(0, 2)); // RangeError in Web Audio: ignored
}

TEST_CASE("Automation: same-time events keep insertion order; setTarget; cancelAndHold")
{
    AutomatedParam c(1);
    c.setValueAtTime(0.0001, 1);
    c.setValueAtTime(0.9, 1); // clap: set(EPS,t) then set(vel,t) -> vel
    CHECK(c.valueAt(1) == Approx(0.9));

    AutomatedParam t(1);
    t.setTargetAtTime(0, 1, 0.01);
    CHECK(t.valueAt(1) == Approx(1));
    CHECK(t.valueAt(1.01) == Approx(std::exp(-1.0)));
    CHECK(t.valueAt(1.05) == Approx(std::exp(-5.0)));

    // hold in the middle of an exponential ramp, then fade (closed hat choking an open hat)
    AutomatedParam h(1);
    h.setValueAtTime(0.0001, 0);
    h.exponentialRampToValueAtTime(0.7, 0.002);
    h.exponentialRampToValueAtTime(0.0001, 0.75);
    const double atChoke = h.valueAt(0.1);
    h.cancelAndHoldAtTime(0.1);
    h.setTargetAtTime(0, 0.1, 0.008);
    CHECK(h.valueAt(0.05) == Approx(0.7 * std::pow(0.0001 / 0.7, 0.048 / 0.748))); // unchanged before the hold
    CHECK(h.valueAt(0.1) == Approx(atChoke));
    CHECK(h.valueAt(0.108) == Approx(atChoke * std::exp(-1.0)));
    CHECK(h.valueAt(0.5) < 1e-12);

    AutomatedParam s(2);
    s.setValueAtTime(5, 1);
    s.setValueAtTime(7, 2);
    s.cancelScheduledValues(1.5);
    CHECK(s.valueAt(3) == 5);
}

TEST_CASE("Automation: render() matches valueAt() sample by sample across blocks")
{
    const double sr = 48000, dt = 1 / sr;
    AutomatedParam a(1), b(1);
    for (AutomatedParam* p : { &a, &b })
    {
        p->setValueAtTime(0.0001, 0.001);
        for (int i = 0; i < 3; ++i)
        {
            p->setValueAtTime(0.9, 0.001 + i * 0.011);
            p->exponentialRampToValueAtTime(0.135, 0.001 + i * 0.011 + 0.009);
        }
        p->setValueAtTime(0.81, 0.035);
        p->exponentialRampToValueAtTime(0.0001, 0.301);
        p->setTargetAtTime(0.5, 0.31, 0.02);
        p->linearRampToValueAtTime(0.1, 0.4);
    }
    std::vector<float> buf(128);
    double maxErr = 0;
    for (int blk = 0; blk < 200; ++blk)
    {
        const double t0 = blk * 128 * dt;
        a.render(buf.data(), 128, t0, dt);
        for (int i = 0; i < 128; ++i)
        {
            const double ref = b.valueAt(t0 + i * dt);
            maxErr = std::max(maxErr, std::fabs(buf[(size_t) i] - ref) / std::max(1e-4, std::fabs(ref)));
        }
    }
    CHECK(maxErr < 1e-4);
}

namespace
{
double biquadMag(const Biquad& f, double freq, double sr)
{
    const std::complex<double> z = std::polar(1.0, -2 * std::numbers::pi * freq / sr);
    const auto num = f.b0 + f.b1 * z + f.b2 * z * z;
    const auto den = 1.0 + f.a1 * z + f.a2 * z * z;
    return std::abs(num / den);
}
} // namespace

TEST_CASE("Biquad: Web Audio highpass (Q dB) and bandpass (Q linear) responses")
{
    const double sr = 48000;
    Biquad hp;
    hp.setHighpass(2500, sr); // default Q = 1 dB -> resonance peak just above 1
    CHECK(biquadMag(hp, 1, sr) < 1e-5);
    CHECK(biquadMag(hp, 20000, sr) == Approx(1).epsilon(0.02));
    CHECK(biquadMag(hp, 2500, sr) == Approx(std::pow(10.0, 1.0 / 20)).epsilon(0.01)); // |H(f0)| = Q_lin
    Biquad bp;
    bp.setBandpass(1150, sr, 1.2);
    CHECK(biquadMag(bp, 1150, sr) == Approx(1).epsilon(1e-6)); // constant 0 dB peak gain
    CHECK(biquadMag(bp, 50, sr) < 0.05);
    // time-domain: impulse response energy finite, no NaN
    Biquad x;
    x.setBandpass(12000, 44100, 0.8);
    double e = 0;
    for (int i = 0; i < 4096; ++i)
    {
        const float y = x.process(i == 0 ? 1.0f : 0.0f);
        CHECK(std::isfinite(y));
        e += y * y;
    }
    CHECK(e > 0);
}

TEST_CASE("Osc: start phase 0, frequency, PolyBLEP square, negative frequency wraps")
{
    const double sr = 48000, dt = 1 / sr;
    Osc s;
    s.reset(Osc::Wave::sine);
    CHECK(s.tick(1000, dt) == 0.0f);
    int crossings = 0;
    float prev = 0;
    for (int i = 0; i < 48000; ++i)
    {
        const float v = s.tick(1000, dt);
        if (prev < 0 && v >= 0) ++crossings;
        prev = v;
    }
    CHECK(crossings == doctest::Approx(1000).epsilon(0.002));

    Osc q;
    q.reset(Osc::Wave::square);
    double mean = 0;
    float mx = -2, mn = 2;
    for (int i = 0; i < 48000; ++i)
    {
        const float v = q.tick(460, dt);
        mean += v;
        mx = std::max(mx, v);
        mn = std::min(mn, v);
    }
    CHECK(std::fabs(mean / 48000) < 0.01);
    CHECK(mx <= 1.0001f);
    CHECK(mn >= -1.0001f);

    Osc t;
    t.reset(Osc::Wave::triangle);
    CHECK(t.tick(100, dt) == 0.0f);
    Osc neg;
    neg.reset(Osc::Wave::sine);
    for (int i = 0; i < 1000; ++i)
    {
        neg.tick(-3000, dt);
        CHECK(neg.phase >= 0);
        CHECK(neg.phase < 1);
    }
}

TEST_CASE("WaveShaper: shaperCurve values match TS (Float32) and the spec lookup")
{
    const auto c = shaperCurve(0.12, 0); // kickDrive 0.2 * 0.6
    REQUIRE(c.size() == 2048);
    CHECK(c[0] == Approx(-1.0).epsilon(1e-7));
    CHECK(c[100] == Approx(-0.999705672).epsilon(1e-7));
    CHECK(c[1023] == Approx(-0.00224764133).epsilon(1e-6));
    CHECK(c[1024] == Approx(0.00224764133).epsilon(1e-6));
    CHECK(c[1500] == Approx(0.972973883).epsilon(1e-7));
    CHECK(c[2047] == Approx(1.0).epsilon(1e-7));
    CHECK(applyCurve(c.data(), 2048, 5.0f) == c[2047]);
    CHECK(applyCurve(c.data(), 2048, -5.0f) == c[0]);
    CHECK(applyCurve(c.data(), 2048, 0.0f) == Approx(0.0).epsilon(1e-6));

    // identity curve through the 2x oversampler: a delayed copy of the input (DC passes exactly)
    std::vector<float> ident = { -1.0f, 1.0f };
    Oversampler2x os;
    float y = 0;
    for (int i = 0; i < 200; ++i) y = os.process(0.5f, ident.data(), 2);
    CHECK(y == Approx(0.5).epsilon(1e-5));
    Oversampler2x os2;
    int firstNonZero = -1;
    for (int i = 0; i < 64; ++i)
        if (std::fabs(os2.process(i == 0 ? 1.0f : 0.0f, ident.data(), 2)) > 0.1f && firstNonZero < 0) firstNonZero = i;
    CHECK(firstNonZero >= Oversampler2x::latencySamples() - 2);
    CHECK(firstNonZero <= Oversampler2x::latencySamples() + 1);
}

TEST_CASE("Noise, VoicePool, SpscRing")
{
    WhiteNoise n;
    n.seed(5);
    double mean = 0, sq = 0;
    for (int i = 0; i < 100000; ++i)
    {
        const float v = n.next();
        CHECK(v >= -1.0f);
        CHECK(v < 1.0f);
        mean += v;
        sq += v * v;
    }
    CHECK(std::fabs(mean / 100000) < 0.01);
    CHECK(sq / 100000 == Approx(1.0 / 3).epsilon(0.02));

    struct V
    {
        bool active = false;
        uint64_t serial = 0;
        int id = 0;
    };
    VoicePool<V, 4> pool;
    for (int i = 0; i < 4; ++i) pool.allocate().id = i;
    CHECK(pool.activeCount() == 4);
    V& stolen = pool.allocate(); // oldest (id 0) is stolen
    CHECK(stolen.id == 0);
    CHECK(pool.stolen == 1);

    SpscRing<int, 4> ring;
    for (int i = 0; i < 4; ++i) CHECK(ring.push(i));
    CHECK_FALSE(ring.push(9));
    int v = -1;
    CHECK(ring.pop(v));
    CHECK(v == 0);
    CHECK(ring.push(4));
    for (int e = 1; e <= 4; ++e)
    {
        CHECK(ring.pop(v));
        CHECK(v == e);
    }
    CHECK_FALSE(ring.pop(v));
}
