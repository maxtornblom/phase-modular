// Delay / Chorus / Flanger (src/engine/modules/effects.ts) on the native engine.
#include "Denormals.h"
#include "TestUtil.h"
#include "modules/Chorus.h"
#include "modules/Delay.h"
#include "modules/Flanger.h"
#include "phase/Rng.h"
#include "phase/dsp/Biquad.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <memory>
#include <numbers>
#include <vector>

using namespace phase;
using namespace phase::test;

namespace
{
constexpr double kSr = 48000;
constexpr int kQ = dsp::QuantumHistory::kFrames;

bool hasBadSample(const std::vector<float>& x)
{
    for (float v : x)
        if (!std::isfinite(v) || std::fpclassify(v) == FP_SUBNORMAL) return true;
    return false;
}

TimeGrid grid48()
{
    TimeGrid g;
    g.sr = kSr;
    g.invSr = 1 / kSr;
    return g;
}

/** Render `in` through a state in irregular chunks (<= kChunk); `edit(frame)` may re-adopt between chunks. */
template <class State, class Edit>
std::vector<float> runFx(State& st, const std::vector<float>& in, Edit&& edit, int chunkSeed = 0)
{
    DenormalGuard guard;
    const TimeGrid g = grid48();
    std::vector<float> out(in.size());
    static constexpr int kSizes[] = { 128, 37, 1, 100, 64, 128, 7, 128 };
    int k = chunkSeed;
    for (int64_t f = 0; f < (int64_t) in.size();)
    {
        const int n = (int) std::min<int64_t>(kSizes[k++ % 8], (int64_t) in.size() - f);
        edit(f, n);
        st.render(in.data() + f, out.data() + f, n, g, f);
        f += n;
    }
    return out;
}

std::vector<float> impulse(size_t len, size_t at, float v = 1)
{
    std::vector<float> x(len, 0.0f);
    x[at] = v;
    return x;
}

/** The DelayNode delay (frames) for a settled float AudioParam value. */
double frames(double seconds) { return (double) (float) seconds * kSr; }

struct DelayRun
{
    std::vector<float> out;
    size_t at;
};

DelayRun delayImpulse(const DelayParams& p, double bpm, double seconds, double impulseAt = 2.0, int chunkSeed = 0)
{
    auto st = std::make_unique<DelayState>(1);
    st->adopt(p, bpm, 0);
    const size_t at = (size_t) (impulseAt * kSr);
    DelayRun r { runFx(*st, impulse((size_t) (seconds * kSr), at), [](int64_t, int) {}, chunkSeed), at };
    return r;
}

double magAt(const std::vector<float>& x, size_t a, size_t len, double hz)
{
    std::complex<double> acc = 0;
    for (size_t i = 0; i < len; ++i)
        acc += (double) x[a + i] * std::polar(1.0, -2 * std::numbers::pi * hz * (double) i / kSr);
    return std::abs(acc);
}

double biquadMag(const dsp::Biquad& b, double hz)
{
    const std::complex<double> z = std::polar(1.0, -2 * std::numbers::pi * hz / kSr);
    return std::abs((b.b0 + b.b1 * z + b.b2 * z * z) / (1.0 + b.a1 * z + b.a2 * z * z));
}

/** Closed-form LFO phase (cycles) before sample n: frequency glides from 440 Hz (tc 15 ms) to `rate`. */
double lfoPhase(double rate, int64_t n)
{
    const double r = std::exp(-1 / kSr / 0.015);
    return rate * (double) n / kSr + (440 - rate) / kSr * (1 - std::pow(r, (double) n)) / (1 - r);
}
double glided(double from, double to, int64_t n) { return to + (from - to) * std::exp(-(double) n / kSr / 0.015); }

/** Sawtooth ramp of period P frames (value (n % P) / P), so a linearly interpolated read returns its delay. */
constexpr int kRampP = 4096;
std::vector<float> ramp(size_t len)
{
    std::vector<float> x(len);
    for (size_t i = 0; i < len; ++i) x[i] = (float) (i % kRampP) / kRampP;
    return x;
}

ModuleSnapshot fxModule(const std::string& id, ModuleType t, std::vector<std::pair<std::string, ParamValue>> params)
{
    ModuleSnapshot m;
    m.id = id;
    m.type = t;
    for (auto& [k, v] : params) m.params.push_back({ k, v });
    return m;
}

/** drums + lead -> delay, pad -> chorus, bass -> flanger, all -> output. */
PatchSnapshot fxPatch()
{
    PatchSnapshot s = basicPatch(fourOnFloor(), 0.7, 0.2, 0.3);
    s.cables.pop_back(); // drm -> out goes through the delay instead
    NotePattern bp = notePattern({ 0, 0, 7, 0, 3, 0, 5, 7, 0, 0, 10, 0, 3, 5, 0, -2 }, { 0, 0, 0, 0, 0, 0, 0, 1 });
    const float w[16] = { 0, 0, 1, 0.4f, 0, 0, 1, 0.6f, 0, 0, 1, 0.3f, 0, 0.5f, 1, 0.7f };
    for (int i = 0; i < 16; ++i) bp.steps[(size_t) i].w = w[i];
    s.modules.push_back(bassModule(bp, "bas", 0.7, 0.15, 0.3));
    s.modules.push_back(leadModule(notePattern({ 0, 2, 4, 7, 4, 2, 0, -1 }, {}, 0.6f), "led", "melody", 0.6, 0.2, 0.3));
    setParam(s.modules.back(), "level", 0.35);
    ModuleSnapshot pad = fxModule("pad", ModuleType::pad,
                                  { { "movement", std::string("sustain") }, { "voicing", std::string("seventh") },
                                    { "wave", std::string("saw") }, { "octave", 3.0 }, { "detune", 12.0 },
                                    { "attack", 0.8 }, { "release", 1.5 }, { "cutoff", 1400.0 }, { "res", 1.0 },
                                    { "chorus", 0.2 }, { "space", 0.4 }, { "level", 0.3 } });
    s.modules.push_back(pad);
    s.modules.push_back(fxModule("dly", ModuleType::delay,
                                 { { "time", std::string("0.75") }, { "feedback", 0.45 }, { "tone", 3500.0 },
                                   { "pingpong", true }, { "mix", 0.3 } }));
    s.modules.push_back(fxModule("cho", ModuleType::chorus, { { "rate", 0.8 }, { "depth", 0.6 }, { "mix", 0.5 } }));
    s.modules.push_back(fxModule("flg", ModuleType::flanger,
                                 { { "rate", 0.3 }, { "depth", 0.6 }, { "feedback", 0.6 }, { "mix", 0.5 } }));
    for (const char* src : { "bas", "led", "pad" }) s.cables.push_back(cable(std::string("k") + src, "clk", "out", src, "clk"));
    s.cables.push_back(cable("a1", "drm", "out", "dly", "in"));
    s.cables.push_back(cable("a2", "led", "out", "dly", "in"));
    s.cables.push_back(cable("a3", "pad", "out", "cho", "in"));
    s.cables.push_back(cable("a4", "bas", "out", "flg", "in"));
    for (const char* fx : { "dly", "cho", "flg" }) s.cables.push_back(cable(std::string("o") + fx, fx, "out", "out", "in"));
    s.progression = { 0, 5, 3, 4 };
    s.barsPerChord = 2;
    s.groove = 0.4;
    s.master.volume = 0.6;
    return s;
}
} // namespace

TEST_CASE("Delay: echo times are exact for tempo-synced settings (Chromium cycle = +1 render quantum per loop)")
{
    struct Case { double bpm; double time; };
    // float-exact delay times: 0.125, 0.3125, 0.1875, 1.5, 1.0 s
    for (const Case c : { Case { 120, 0.25 }, Case { 96, 0.5 }, Case { 80, 0.25 }, Case { 60, 1.5 }, Case { 120, 2 } })
        for (const bool ping : { false, true })
        {
            CAPTURE(c.bpm);
            CAPTURE(c.time);
            CAPTURE(ping);
            DelayParams p;
            p.time = c.time;
            p.feedback = 0.5;
            p.tone = 30000; // above Nyquist: the lowpass is the identity, echoes stay single samples
            p.pingpong = ping;
            p.mix = 1;
            const double secs = p.delaySeconds(c.bpm);
            const int64_t D = (int64_t) frames(secs);
            REQUIRE((double) D == frames(secs));
            const int echoes = 4;
            const DelayRun r = delayImpulse(p, c.bpm, 2.0 + echoes * secs + 0.2);
            std::vector<std::pair<int64_t, float>> got;
            for (size_t i = r.at + 1; i < r.out.size(); ++i)
                if (std::fabs(r.out[i]) > 1e-9f) got.push_back({ (int64_t) (i - r.at), r.out[i] });
            REQUIRE(got.size() >= (size_t) echoes);
            for (int k = 1; k <= echoes; ++k)
            {
                const int64_t lag = k * D + (ping ? k / 2 : k - 1) * kQ;
                CHECK(got[(size_t) k - 1].first == lag);
                // mono (L+R)/2: normal mode has every echo in both channels, ping-pong in one
                CHECK(got[(size_t) k - 1].second == doctest::Approx((ping ? 0.5 : 1.0) * std::pow(0.5, k - 1)).epsilon(1e-6));
            }
        }
}

TEST_CASE("Delay: fractional delay times interpolate linearly; feedback decay ratio")
{
    DelayParams p;
    p.time = 1.5; // 140 BPM: 0.642857 s = 30857.14 frames
    p.feedback = 0.7;
    p.tone = 30000;
    p.pingpong = false;
    p.mix = 1;
    const double D = frames(p.delaySeconds(140));
    const DelayRun r = delayImpulse(p, 140, 2.0 + 0.7);
    const double fr = D - std::floor(D);
    CHECK(r.out[r.at + (size_t) std::floor(D)] == doctest::Approx(1 - fr).epsilon(1e-5));
    CHECK(r.out[r.at + (size_t) std::ceil(D)] == doctest::Approx(fr).epsilon(1e-5));
    // echo energy (sum of the spread samples) falls by `feedback` per repeat
    DelayParams q = p;
    q.time = 1;
    const DelayRun e = delayImpulse(q, 120, 2.0 + 4 * 0.5 + 0.1);
    for (int k = 1; k < 4; ++k)
    {
        const size_t a = e.at + (size_t) (k * 24000 + (k - 1) * kQ), b = a + 24000 + kQ;
        CHECK(e.out[b] / e.out[a] == doctest::Approx(0.7).epsilon(1e-6));
    }
}

TEST_CASE("Delay: tone lowpass in the loop - each repeat is filtered once more (normal and ping-pong)")
{
    for (const bool ping : { false, true })
    {
        DelayParams p;
        p.time = 0.75; // 120 BPM: 0.375 s = 18000 frames
        p.feedback = 0.7;
        p.tone = 1000;
        p.pingpong = ping;
        p.mix = 1;
        const DelayRun r = delayImpulse(p, 120, 2.0 + 3 * 0.375 + 0.1);
        dsp::Biquad ref;
        ref.setLowpass(1000, kSr, 1);
        const size_t D = 18000, W = 16000;
        const size_t e1 = r.at + D, e2 = r.at + 2 * D + kQ; // both modes: echo 2 is one quantum late
        for (const double hz : { 200.0, 1000.0, 2500.0 })
        {
            CAPTURE(ping);
            CAPTURE(hz);
            const double m1 = magAt(r.out, e1, W, hz), m2 = magAt(r.out, e2, W, hz);
            CHECK(m1 == doctest::Approx((ping ? 0.5 : 1.0) * biquadMag(ref, hz)).epsilon(1e-3));
            CHECK(m2 / m1 == doctest::Approx(0.7 * biquadMag(ref, hz)).epsilon(1e-3));
        }
    }
}

TEST_CASE("Delay: BPM / time change glides delayTime (tc 50 ms) like DelayModule.onGlobal")
{
    DelayParams p;
    p.time = 1;
    p.tone = 30000;
    p.feedback = 0;
    p.pingpong = false;
    p.mix = 1;
    auto st = std::make_unique<DelayState>(1);
    st->adopt(p, 120, 0); // from the DelayNode default 0
    CHECK(st->delayTimeParam().valueAt(0.1) == doctest::Approx(0.5 * (1 - std::exp(-2.0))).epsilon(1e-9));
    const size_t at = 4 * (size_t) kSr;
    const auto out = runFx(*st, impulse(5 * (size_t) kSr, at), [&](int64_t f, int n) {
        if (f <= 2 * (int64_t) kSr && f + n > 2 * (int64_t) kSr) st->adopt(p, 90, (double) f / kSr); // BPM 120 -> 90
    });
    const double t1 = st->delayTimeParam().valueAt(100); // settled
    CHECK(t1 == doctest::Approx(60.0 / 90).epsilon(1e-7));
    // echo lands at the new time (fractional: two interpolated samples)
    const double D = frames(60.0 / 90);
    CHECK(out[at + (size_t) std::floor(D)] + out[at + (size_t) std::ceil(D)] == doctest::Approx(1).epsilon(1e-5));
    // min(3.9, ...) cap and NaN time (Number('bogus')) leave the delay untouched
    DelayParams slow = p;
    slow.time = 2;
    CHECK(slow.delaySeconds(20) == 3.9);
    slow.time = std::nan("");
    auto s2 = std::make_unique<DelayState>(2);
    s2->adopt(slow, 120, 0);
    CHECK(s2->delayTimeParam().valueAt(1) == 0);
}

TEST_CASE("Delay: feedback is capped below unity loop gain; native finite-guard")
{
    // Q 1 dB lowpass peaks at ~+2 dB: feedback 0.95 x peak > 1 would let echoes grow, so feedback is capped at
    // kMaxFeedback (TS DELAY_MAX_FEEDBACK) where the worst-case loop gain stays below 1.
    dsp::Biquad b;
    b.setLowpass(3500, kSr, 1);
    double peak = 0, peakHz = 0;
    for (double hz = 100; hz < 10000; hz += 5)
        if (const double m = biquadMag(b, hz); m > peak) peak = m, peakHz = hz;
    MESSAGE("delay tone 3500 Hz peak |H| = " << peak << " at " << peakHz << " Hz, capped loop gain = "
                                             << DelayParams::kMaxFeedback * peak);
    CHECK(0.95 * peak > 1);
    CHECK(DelayParams::kMaxFeedback * peak < 0.96);
    DelayParams p;
    p.feedback = 0.95; // knob max: runs at the cap
    p.pingpong = false;
    p.mix = 1;
    auto st = std::make_unique<DelayState>(1);
    st->adopt(p, 128, 0);
    std::vector<float> x((size_t) (40 * kSr), 0.0f);
    x[1000] = std::nanf("");
    const size_t stop = (size_t) (20 * kSr); // sustained input at the loop's peak frequency, then silence
    for (size_t i = 2000; i < stop; ++i) x[i] = (float) std::sin(2 * std::numbers::pi * peakHz * (double) i / kSr) * 0.3f;
    const auto y = runFx(*st, x, [](int64_t, int) {});
    CHECK_FALSE(hasBadSample(std::vector<float>(y.begin() + 1001, y.end())));
    auto maxAbs = [&](double t0, double t1) {
        float m = 0;
        for (size_t n = (size_t) (t0 * kSr); n < (size_t) (t1 * kSr); ++n) m = std::max(m, std::fabs(y[n]));
        return m;
    };
    const float settled = maxAbs(16, 20);
    MESSAGE("sustained level " << settled << ", 20 s tail " << maxAbs(38, 40));
    CHECK(settled < 0.3f / (1 - DelayParams::kMaxFeedback * peak) + 0.3f); // bounded steady state
    CHECK(maxAbs(18, 20) <= maxAbs(14, 16) * 1.01f);                          // no longer growing
    CHECK(maxAbs(38, 40) < settled * 0.1f);                                   // and the tail decays
}

TEST_CASE("Chorus: delay modulation follows 8 ms + sin * depth * 6 ms with LFOs at rate and rate * 0.98")
{
    ChorusParams p;
    p.rate = 2;
    p.depth = 0.7;
    p.mix = 1;
    auto st = std::make_unique<ChorusState>(1);
    st->adopt(p, 0);
    const size_t len = 4 * (size_t) kSr;
    const auto y = runFx(*st, ramp(len), [](int64_t, int) {});
    double worst = 0, span = 0;
    for (size_t n = (size_t) (0.3 * kSr); n < len; ++n) // LFO gain (from the default 1) has settled
    {
        if ((int) (n % kRampP) < 0.014 * kSr + 2) continue; // a tap still reads the previous ramp period
        const double measured = (double) (n % kRampP) - (double) y[n] * kRampP; // (dL + dR) / 2 in frames
        const double g = glided(1, 0.7 * 0.006, (int64_t) n);
        double expect = 0;
        for (const double rate : { 2.0, 2.0 * 0.98 })
            expect += std::clamp(0.008 + std::sin(2 * std::numbers::pi * lfoPhase(rate, (int64_t) n)) * g, 0.0, 0.05) * kSr / 2;
        worst = std::max(worst, std::fabs(measured - expect));
        span = std::max(span, std::fabs(expect - 0.008 * kSr));
    }
    CHECK(worst < 0.02);
    CHECK(span > 0.9 * 0.7 * 0.006 * kSr); // the taps reach (nearly) the full depth while in phase
}

TEST_CASE("Flanger: delay modulation follows 3 ms + sin * depth * 2.5 ms")
{
    FlangerParams p;
    p.rate = 1.3;
    p.depth = 1;
    p.feedback = 0;
    p.mix = 1;
    auto st = std::make_unique<FlangerState>(1);
    st->adopt(p, 0);
    const size_t len = 3 * (size_t) kSr;
    const auto y = runFx(*st, ramp(len), [](int64_t, int) {});
    double worst = 0, lo = 1e9, hi = 0;
    for (size_t n = 30000; n < len; ++n) // feedback (from the gain default 1) has decayed below 1e-15
    {
        if ((int) (n % kRampP) < 0.006 * kSr + 2) continue;
        const double measured = (double) (n % kRampP) - (double) y[n] * kRampP;
        const double g = glided(1, 0.0025, (int64_t) n);
        const double expect = std::clamp(0.003 + std::sin(2 * std::numbers::pi * lfoPhase(1.3, (int64_t) n)) * g, 0.0, 0.03) * kSr;
        worst = std::max(worst, std::fabs(measured - expect));
        lo = std::min(lo, measured);
        hi = std::max(hi, measured);
    }
    CHECK(worst < 0.02);
    CHECK(lo == doctest::Approx(0.0005 * kSr).epsilon(0.01));
    CHECK(hi == doctest::Approx(0.0055 * kSr).epsilon(0.01));
}

TEST_CASE("Flanger: feedback comb loop is d + 128 frames (Chromium); stable at max settings")
{
    {
        FlangerParams p;
        p.depth = 0;
        p.feedback = 1; // fb gain 0.9
        p.mix = 1;
        auto st = std::make_unique<FlangerState>(1);
        st->adopt(p, 0);
        const size_t at = 2 * (size_t) kSr;
        const auto y = runFx(*st, impulse(at + 4000, at), [](int64_t, int) {});
        for (int k = 0; k < 8; ++k)
        {
            CAPTURE(k);
            CHECK(y[at + 144 + (size_t) k * (144 + kQ)] == doctest::Approx(std::pow(0.9f, k)).epsilon(1e-5));
            CHECK(std::fabs(y[at + 144 + (size_t) k * (144 + kQ) + 1]) < 1e-9);
        }
    }
    FlangerParams p;
    p.rate = 3;
    p.depth = 1;
    p.feedback = 0.95;
    p.mix = 1;
    auto st = std::make_unique<FlangerState>(1);
    st->adopt(p, 0);
    Rng rn(4);
    std::vector<float> x((size_t) (20 * kSr));
    for (float& v : x) v = (float) (rn.next() - 0.5);
    const auto y = runFx(*st, x, [](int64_t, int) {});
    CHECK_FALSE(hasBadSample(y));
    float peak = 0;
    for (size_t i = (size_t) kSr; i < y.size(); ++i) peak = std::max(peak, std::fabs(y[i]));
    CHECK(peak <= 0.5f / (1 - 0.95f * 0.9f) + 1e-3f); // |y| <= max|x| / (1 - g): linear interpolation never amplifies
    const double a = rms(y, (size_t) (5 * kSr), (size_t) (10 * kSr)), b = rms(y, (size_t) (15 * kSr), y.size());
    CHECK(b / a == doctest::Approx(1).epsilon(0.1));
}

TEST_CASE("Delay / Chorus / Flanger: equal-power wet/dry law")
{
    for (const double mix : { 0.0, 0.3, 0.5, 0.8, 1.0 })
    {
        CAPTURE(mix);
        const double dry = std::cos(mix * std::numbers::pi / 2), wet = std::sin(mix * std::numbers::pi / 2);
        const size_t at = 2 * (size_t) kSr;
        DelayParams dp;
        dp.time = 0.25;
        dp.tone = 30000;
        dp.pingpong = false;
        dp.mix = mix;
        const DelayRun d = delayImpulse(dp, 120, 2.2);
        CHECK(d.out[at] == doctest::Approx(dry).epsilon(1e-6));
        CHECK(d.out[at + 6000] == doctest::Approx(wet).epsilon(1e-6));

        ChorusParams cp;
        cp.depth = 0; // taps at exactly 8 ms = 384 frames
        cp.mix = mix;
        auto ch = std::make_unique<ChorusState>(1);
        ch->adopt(cp, 0);
        const auto c = runFx(*ch, impulse(at + 1000, at), [](int64_t, int) {});
        CHECK(c[at] == doctest::Approx(dry).epsilon(1e-6));
        CHECK(c[at + 384] == doctest::Approx(wet).epsilon(1e-6));

        FlangerParams fp;
        fp.depth = 0;
        fp.feedback = 0;
        fp.mix = mix;
        auto fl = std::make_unique<FlangerState>(1);
        fl->adopt(fp, 0);
        const auto f = runFx(*fl, impulse(at + 1000, at), [](int64_t, int) {});
        CHECK(f[at] == doctest::Approx(dry).epsilon(1e-6));
        CHECK(f[at + 144] == doctest::Approx(wet).epsilon(1e-6));
    }
}

TEST_CASE("Delay / Chorus / Flanger: chunking independence of the state renders")
{
    Rng rn(9);
    std::vector<float> x((size_t) (3 * kSr));
    for (float& v : x) v = (float) (rn.next() - 0.5) * 0.5f;
    DelayParams dp;
    dp.feedback = 0.7;
    ChorusParams cp;
    FlangerParams fp;
    fp.feedback = 0.95;
    auto run = [&](int seed) {
        auto d = std::make_unique<DelayState>(1);
        auto c = std::make_unique<ChorusState>(1);
        auto f = std::make_unique<FlangerState>(1);
        auto edits = [&](auto& st, auto& params) {
            return [&](int64_t fr, int) {
                if (fr == 0) st->adopt(params, 0);
            };
        };
        std::vector<float> a = runFx(*d, x, [&](int64_t fr, int) {
            if (fr == 0) d->adopt(dp, 128, 0);
        }, seed);
        const auto b = runFx(*c, a, edits(c, cp), seed);
        return runFx(*f, b, edits(f, fp), seed);
    };
    const auto a = run(0), b = run(3);
    CHECK(a == b);
    CHECK_FALSE(hasBadSample(a));
}

TEST_CASE("Delay / Chorus / Flanger: engine render - block-size independent, deterministic, no NaN/denormals; WAV")
{
    const PatchSnapshot s = fxPatch();
    const double bar = 4 * 60.0 / s.bpm;
    const Render a = renderLive(s, 8 * bar + 2, 7, 256);
    const Render b = renderLive(s, 8 * bar + 2, 7, 37);
    const Render c = renderLive(s, 8 * bar + 2, 7, 480);
    const auto common = (long) std::min({ a.left.size(), b.left.size(), c.left.size() });
    CHECK(std::equal(a.left.begin(), a.left.begin() + common, b.left.begin()));
    CHECK(std::equal(a.left.begin(), a.left.begin() + common, c.left.begin()));
    CHECK_FALSE(hasBadSample(a.left));
    CHECK(rms(a.left, 0, a.left.size()) > 0.02);
    float peak = 0;
    for (float v : a.left) peak = std::max(peak, std::fabs(v));
    MESSAGE("drums + lead -> delay, pad -> chorus, bass -> flanger: peak " << peak);
    CHECK(peak < 1.0f);

    // the effects are live (not bypass wires): mix 0 everywhere changes the render
    PatchSnapshot dryP = s;
    for (auto& m : dryP.modules)
        if (m.id == "dly" || m.id == "cho" || m.id == "flg") setParam(m, "mix", 0.0);
    const Render d = renderLive(dryP, 4, 7, 256);
    double diff = 0;
    for (size_t i = 0; i < d.left.size(); ++i) diff += std::fabs(d.left[i] - a.left[i]);
    CHECK(diff / (double) d.left.size() > 1e-3);

    // delay tail rings on after stop (effects are not song-gated / stopped)
    bool stopped = false;
    const Render t = renderLive(s, 5, 7, 256, [&](Engine& e, int64_t pos) {
        if (!stopped && pos >= (int64_t) (3 * kSr)) e.stop(), stopped = true;
    });
    CHECK(rms(t.left, (size_t) (3.3 * kSr), (size_t) (3.6 * kSr)) > 1e-4);
    CHECK(writeWav16(outPath("time_fx_8bars.wav"), a.left, a.right, 48000));
}
