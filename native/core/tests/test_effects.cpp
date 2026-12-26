// Effects part 1: lowpass / highpass (FilterModule), distortion (DistortionModule + WetDry), bitcrusher
// (BitcrusherModule + worklets/bitcrusher.js). kShaperCases / kCrushCases in gen_ts_tables.h are recorded from
// the TS shaperCurve and the real worklet process().
#include "TestUtil.h"
#include "gen_ts_tables.h"
#include "modules/Bitcrusher.h"
#include "modules/Distortion.h"
#include "modules/Filter.h"

#include <doctest/doctest.h>

#include <cfloat>
#include <cmath>
#include <complex>
#include <cstring>
#include <numbers>
#include <string>

using namespace phase;
using namespace phase::test;

namespace
{
constexpr double kSr = 48000;

TimeGrid grid48()
{
    TimeGrid g;
    g.sr = kSr;
    g.invSr = 1.0 / kSr;
    return g;
}

/** Runs `proc(buf, n, f0)` chunk by chunk over `in`, returns the output. */
template <class Proc>
std::vector<float> runChunks(const std::vector<float>& in, Proc&& proc, int chunk = kChunk)
{
    std::vector<float> out(in);
    for (size_t f = 0; f < out.size(); f += (size_t) chunk)
    {
        const int n = (int) std::min<size_t>((size_t) chunk, out.size() - f);
        proc(out.data() + f, n, (int64_t) f);
    }
    return out;
}

std::vector<float> sine(double hz, double seconds, double amp = 0.5)
{
    std::vector<float> x((size_t) (seconds * kSr));
    for (size_t i = 0; i < x.size(); ++i) x[i] = (float) (amp * std::sin(2 * std::numbers::pi * hz * (double) i / kSr));
    return x;
}

/** Amplitude of the `hz` component of x[a, end). */
double amplitude(const std::vector<float>& x, size_t a, double hz)
{
    double s = 0, c = 0;
    for (size_t i = a; i < x.size(); ++i)
    {
        const double ph = 2 * std::numbers::pi * hz * (double) i / kSr;
        s += x[i] * std::sin(ph);
        c += x[i] * std::cos(ph);
    }
    return 2 * std::hypot(s, c) / (double) (x.size() - a);
}

/** |H| of the Web Audio spec lowpass / highpass biquad (Q in dB), written out independently. */
double specMagnitude(bool hp, double fc, double qDb, double f)
{
    const double w0 = 2 * std::numbers::pi * fc / kSr, alpha = std::sin(w0) / (2 * std::pow(10.0, qDb / 20));
    const double cw = std::cos(w0);
    const double b0 = hp ? (1 + cw) / 2 : (1 - cw) / 2, b1 = hp ? -(1 + cw) : 1 - cw, b2 = b0;
    const double a0 = 1 + alpha, a1 = -2 * cw, a2 = 1 - alpha;
    const std::complex<double> z1 = std::polar(1.0, -2 * std::numbers::pi * f / kSr), z2 = z1 * z1;
    return std::abs((b0 + b1 * z1 + b2 * z2) / (a0 + a1 * z1 + a2 * z2));
}

bool finiteNormal(const std::vector<float>& x)
{
    for (float v : x)
        if (!std::isfinite(v) || (v != 0 && std::fabs(v) < FLT_MIN)) return false;
    return true;
}

ModuleSnapshot fxModule(ModuleType type, const std::string& id, std::vector<std::pair<std::string, ParamValue>> params)
{
    ModuleSnapshot m;
    m.id = id;
    m.type = type;
    m.params = std::move(params);
    return m;
}

ModuleSnapshot lfoModule(const std::string& shape, const std::string& rate, double depth, const std::string& id = "lfo")
{
    return fxModule(ModuleType::lfo, id, { { "shape", shape }, { "rate", rate }, { "depth", depth } });
}

/** clock -> drums -> fx -> output (and direct drums -> output when fx is empty). */
PatchSnapshot drumsThrough(const std::vector<ModuleSnapshot>& chain)
{
    PatchSnapshot s = basicPatch(fourOnFloor());
    s.cables = { cable("c1", "clk", "out", "drm", "clk") };
    std::string prev = "drm";
    for (size_t i = 0; i < chain.size(); ++i)
    {
        s.modules.push_back(chain[i]);
        s.cables.push_back(cable("f" + std::to_string(i), prev, "out", chain[i].id, "in"));
        prev = chain[i].id;
    }
    s.cables.push_back(cable("fo", prev, "out", "out", "in"));
    return s;
}

bool sameBits(const Render& x, const Render& y)
{
    const size_t m = std::min(x.left.size(), y.left.size());
    return std::memcmp(x.left.data(), y.left.data(), m * sizeof(float)) == 0;
}

/** drums + bass -> distortion -> lowpass (LFO on cut) -> out; lead -> bitcrusher -> out. */
PatchSnapshot effectsSong()
{
    NotePattern bp = notePattern({ 0, 0, 7, 0, 3, 0, 5, 0, 0, 0, 7, 0, 10, 0, 5, 3 }, { 0, 0, 0, 1, 0, 0, 0, 1 });
    PatchSnapshot s = basicPatch(fourOnFloor());
    s.progression = { 0, 5, 3, 4 };
    s.barsPerChord = 2;
    ModuleSnapshot bass = bassModule(bp);
    setParam(bass, "level", 0.6);
    s.modules.push_back(bass);
    s.modules.push_back(leadModule(notePattern({ 0, 2, 4, 7, 4, 2, 0, -1 }, {}, 0.8f), "led", "arp"));
    setParam(s.modules.back(), "level", 0.25);
    s.modules.push_back(fxModule(ModuleType::distortion, "dst",
                                 { { "mode", std::string("soft") }, { "drive", 0.45 }, { "tone", 4500.0 }, { "mix", 0.6 }, { "level", 0.3 } }));
    s.modules.push_back(fxModule(ModuleType::lowpass, "lpf", { { "cutoff", 1800.0 }, { "res", 6.0 } }));
    s.modules.push_back(fxModule(ModuleType::bitcrusher, "bit", { { "bits", 6.0 }, { "rate", 3.0 }, { "mix", 0.7 } }));
    s.modules.push_back(lfoModule("triangle", "16", 0.6));
    s.cables = { cable("c1", "clk", "out", "drm", "clk"), cable("c2", "clk", "out", "bas", "clk"), cable("c3", "clk", "out", "led", "clk"),
                 cable("a1", "drm", "out", "dst", "in"),  cable("a2", "bas", "out", "dst", "in"),  cable("a3", "dst", "out", "lpf", "in"),
                 cable("a4", "lpf", "out", "out", "in"),  cable("a5", "led", "out", "bit", "in"),  cable("a6", "bit", "out", "out", "in"),
                 cable("m1", "lfo", "out", "lpf", "cut") };
    return s;
}
} // namespace

TEST_CASE("Filters: steady-state magnitude matches the Web Audio biquad formulas (cutoff / res / detune)")
{
    const TimeGrid g = grid48();
    for (bool hp : { false, true })
        for (double fc : { 200.0, 1000.0, 4000.0, 12000.0 })
            for (double res : { 0.0, 6.0, 20.0 })
                for (double ratio : { 0.5, 1.0, 2.0 })
                    for (double cents : { 0.0, 1200.0 })
                    {
                        const double f = fc * ratio, fEff = fc * std::exp2(cents / 1200);
                        if (f > 0.45 * kSr || fEff > 0.45 * kSr) continue;
                        CAPTURE(hp);
                        CAPTURE(fc);
                        CAPTURE(res);
                        CAPTURE(f);
                        CAPTURE(cents);
                        FilterState st(1);
                        const FilterParams p { hp, fc, res };
                        st.adopt(p, 0);
                        std::vector<float> mod((size_t) kChunk, (float) cents);
                        std::vector<float> x = sine(f, 0.6);
                        std::fill(x.begin(), x.begin() + (size_t) (0.2 * kSr), 0.0f); // glide from 350 Hz settles
                        const auto y = runChunks(x, [&](float* b, int n, int64_t f0) {
                            st.process(p, b, n, g, f0, cents != 0 ? mod.data() : nullptr);
                        });
                        const double got = amplitude(y, (size_t) (0.35 * kSr), f) / 0.5;
                        const double want = specMagnitude(hp, fEff, res, f);
                        CHECK(std::fabs(20 * std::log10(got / want)) < 0.01); // dB
                        CHECK(finiteNormal(y));
                    }
}

TEST_CASE("Distortion: shaperCurve per mode matches TS (kShaperCases); unknown mode is soft")
{
    for (const auto& c : gen::kShaperCases)
    {
        CAPTURE(c.mode);
        CAPTURE(c.drive);
        CHECK(DistortionParams::modeOf(c.mode) == c.modeId);
        const auto curve = dsp::shaperCurve(c.drive, c.modeId);
        REQUIRE(curve.size() == 2048);
        for (int k = 0; k < 33; ++k) CHECK(curve[(size_t) std::min(64 * k, 2047)] == doctest::Approx(c.c[k]).epsilon(1e-6));
    }
}

TEST_CASE("Distortion: DC through the module = level*1.3*(cos*x + sin*curve(x)) per mode (WetDry mix law)")
{
    const TimeGrid g = grid48();
    for (int mode : { 0, 1, 2 })
        for (double mix : { 0.0, 0.3, 0.7, 1.0 })
            for (double x : { -0.8, -0.3, 0.1, 0.5, 0.9 })
            {
                CAPTURE(mode);
                CAPTURE(mix);
                CAPTURE(x);
                DistortionParams p;
                p.mode = mode;
                p.drive = 0.4;
                p.tone = 12000;
                p.mix = mix;
                p.level = 0.7;
                p.curve = std::make_shared<const std::vector<float>>(dsp::shaperCurve(p.drive, mode));
                DistortionState st(1);
                st.adopt(p, 0);
                const auto y = runChunks(std::vector<float>((size_t) (0.4 * kSr), (float) x),
                                         [&](float* b, int n, int64_t f0) { st.process(p, b, n, g, f0); });
                const double a = mix * std::numbers::pi / 2;
                const double want = 0.7 * 1.3 * (std::cos(a) * (float) x + std::sin(a) * dsp::applyCurve(p.curve->data(), 2048, (float) x));
                CHECK(std::fabs(y.back() - want) < 2e-3);
            }
}

TEST_CASE("Distortion: out(mix) = cos*out(0) + sin*out(1) for audio (equal-power WetDry)")
{
    const TimeGrid g = grid48();
    const auto x = sine(220, 0.5, 0.8);
    auto run = [&](double mix, int mode) {
        DistortionParams p;
        p.mode = mode;
        p.drive = 0.6;
        p.tone = 3000;
        p.mix = mix;
        p.level = 0.5;
        p.curve = std::make_shared<const std::vector<float>>(dsp::shaperCurve(p.drive, mode));
        DistortionState st(1);
        st.adopt(p, 0);
        return runChunks(x, [&](float* b, int n, int64_t f0) { st.process(p, b, n, g, f0); });
    };
    for (int mode : { 0, 1, 2 })
    {
        const auto d = run(0, mode), w = run(1, mode);
        for (double mix : { 0.25, 0.5, 0.9 })
        {
            const auto y = run(mix, mode);
            const double a = mix * std::numbers::pi / 2;
            double err = 0;
            for (size_t i = (size_t) (0.25 * kSr); i < y.size(); ++i)
                err = std::max(err, std::fabs(y[i] - (std::cos(a) * d[i] + std::sin(a) * w[i])));
            CHECK(err < 1e-5);
            CHECK(finiteNormal(y));
        }
        CHECK(rms(w, 12000, w.size()) > 0.1);
    }
}

TEST_CASE("Bitcrusher: crush() matches the TS worklet process() (kCrushCases)")
{
    for (const auto& c : gen::kCrushCases)
    {
        BitcrusherState st(1);
        float in[640], out[640];
        for (int i = 0; i < 640; ++i) in[i] = (float) gen::kCrushIn[i];
        for (int k = 0; k < 5; ++k)
            st.crush(in + 128 * k, out + 128 * k, 128, (float) c.q[k][0], (float) c.q[k][1], (float) c.q[k][2]);
        int bad = 0;
        for (int i = 0; i < 640; ++i)
            if (std::fabs(out[i] - c.out[i]) > 2e-7f) ++bad;
        CAPTURE(c.q[0][0]);
        CAPTURE(c.q[0][1]);
        CHECK(bad == 0);
    }
}

TEST_CASE("Bitcrusher: k-rate params latch on absolute 128-frame quanta (chunking does not matter)")
{
    const TimeGrid g = grid48();
    const auto x = sine(333, 0.3, 0.9);
    auto run = [&](int chunk) {
        BitcrusherState st(1);
        st.adopt({ 3, 5, 0.9 }, 0);
        return runChunks(x, [&](float* b, int n, int64_t f0) { st.process(b, n, g, f0); }, chunk);
    };
    const auto a = run(128), b = run(37), c = run(100);
    CHECK(std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0);
    CHECK(std::memcmp(a.data(), c.data(), a.size() * sizeof(float)) == 0);
    CHECK(finiteNormal(a));
    // once the mix glide (0.5 -> 0.9, tc 20 ms) has settled, process() == one uninterrupted crush()
    BitcrusherState ref(1);
    std::vector<float> r(x.size());
    ref.crush(x.data(), r.data(), (int) x.size(), 3, 5, 0.9f);
    double err = 0;
    for (size_t i = (size_t) (0.25 * kSr); i < x.size(); ++i) err = std::max(err, (double) std::fabs(a[i] - r[i]));
    CHECK(err < 1e-4); // settled mix
}

TEST_CASE("Bypass equivalence where TS is transparent")
{
    SUBCASE("lowpass whose cutoff reaches Nyquist is an identity")
    {
        const double sr = 32000;
        const Render direct = renderLive(basicPatch(fourOnFloor()), 2.0, 4, 256, sr);
        const Render via = renderLive(drumsThrough({ fxModule(ModuleType::lowpass, "lpf", { { "cutoff", 18000.0 }, { "res", 2.0 } }) }), 2.0, 4, 256, sr);
        REQUIRE(via.left.size() == direct.left.size());
        const size_t from = (size_t) (0.1 * sr);
        CHECK(std::memcmp(via.left.data() + from, direct.left.data() + from, (via.left.size() - from) * sizeof(float)) == 0);
        CHECK(rms(direct.left, 0, direct.left.size()) > 0.05);
    }
    SUBCASE("bitcrusher at mix 0 and distortion at mix 0 / level 1/1.3 pass the input")
    {
        const Render direct = renderLive(basicPatch(fourOnFloor()), 2.0, 4);
        const Render bit = renderLive(drumsThrough({ fxModule(ModuleType::bitcrusher, "bit", { { "bits", 2.0 }, { "rate", 9.0 }, { "mix", 0.0 } }) }), 2.0, 4);
        const Render dst = renderLive(drumsThrough({ fxModule(ModuleType::distortion, "dst",
                                                              { { "mode", std::string("fold") }, { "drive", 1.0 }, { "tone", 5000.0 }, { "mix", 0.0 }, { "level", 1 / 1.3 } }) }),
                                      2.0, 4);
        double eb = 0, ed = 0;
        for (size_t i = (size_t) (0.6 * 48000); i < direct.left.size(); ++i)
        {
            eb = std::max(eb, (double) std::fabs(bit.left[i] - direct.left[i]));
            ed = std::max(ed, (double) std::fabs(dst.left[i] - direct.left[i - 15])); // (as late as its driven sound would be)
        }
        CHECK(eb < 1e-6);
        CHECK(ed < 1e-5);
    }
}

TEST_CASE("LFO into lowpass / highpass `cut` changes the output; nothing patched = unmodulated path")
{
    for (ModuleType t : { ModuleType::lowpass, ModuleType::highpass })
    {
        CAPTURE((int) t);
        const ModuleSnapshot f = fxModule(t, "flt", { { "cutoff", 900.0 }, { "res", 8.0 } });
        PatchSnapshot plain = drumsThrough({ f }), patched = plain, depth0 = plain;
        patched.modules.push_back(lfoModule("sine", "4", 1.0));
        patched.cables.push_back(cable("m1", "lfo", "out", "flt", "cut"));
        depth0.modules.push_back(lfoModule("sine", "4", 0.0));
        depth0.cables.push_back(cable("m1", "lfo", "out", "flt", "cut"));
        const Render a = renderLive(plain, 3.0, 4), b = renderLive(patched, 3.0, 4), c = renderLive(depth0, 3.0, 4);
        double diff = 0;
        for (size_t i = 0; i < a.left.size(); ++i) diff += std::pow(a.left[i] - b.left[i], 2);
        CHECK(std::sqrt(diff / (double) a.left.size()) > 0.2 * rms(a.left, 0, a.left.size()));
        // depth 0: the LFO output glides 1 -> 0 (30 ms), then the filter sees 0 cents (bit-identical output)
        const size_t from = (size_t) (1.0 * 48000);
        CHECK(std::memcmp(a.left.data() + from, c.left.data() + from, (a.left.size() - from) * sizeof(float)) == 0);
        CHECK(sameBits(b, renderLive(patched, 3.0, 4, 333)));
    }
}

TEST_CASE("Effects: deterministic, block-size independent, no NaN / denormals (incl. a resonant tail into silence)")
{
    const PatchSnapshot s = effectsSong();
    const Render a = renderLive(s, 4, 7, 256), b = renderLive(s, 4, 7, 333), c = renderLive(s, 4, 7, 64);
    CHECK(rms(a.left, 0, a.left.size()) > 0.03);
    CHECK(sameBits(a, b));
    CHECK(sameBits(a, c));
    CHECK(sameBits(a, renderLive(s, 4, 7, 256)));
    CHECK(finiteNormal(a.left));

    // resonant lowpass + highpass + crusher, stopped after 1 s: the tails decay into exact zeros
    PatchSnapshot t = drumsThrough({ fxModule(ModuleType::lowpass, "lpf", { { "cutoff", 120.0 }, { "res", 20.0 } }),
                                     fxModule(ModuleType::highpass, "hpf", { { "cutoff", 60.0 }, { "res", 20.0 } }),
                                     fxModule(ModuleType::distortion, "dst", { { "mode", std::string("hard") }, { "drive", 1.0 }, { "tone", 300.0 }, { "mix", 1.0 }, { "level", 1.0 } }),
                                     fxModule(ModuleType::bitcrusher, "bit", { { "bits", 1.0 }, { "rate", 40.0 }, { "mix", 1.0 } }) });
    const Render r = renderLive(t, 12.0, 4, 256, [](Engine& e, int64_t pos) {
        if (pos >= 48000 && e.transport().playing) e.stop();
    });
    CHECK(rms(r.left, 0, 48000) > 0.01);
    CHECK(finiteNormal(r.left));
}

TEST_CASE("WAV: drums + bass through distortion and an LFO-swept lowpass, lead through the bitcrusher, 8 bars")
{
    const Render r = renderLive(effectsSong(), 8 * 4 * 60.0 / 128 + 0.5, 5);
    CHECK(rms(r.left, 0, r.left.size()) > 0.03);
    CHECK(finiteNormal(r.left));
    CHECK(writeWav16(outPath("effects1_dist_lpf_bitcrush_8bars.wav"), r.left, r.right, 48000));
}

TEST_CASE("Distortion MIX takes no frequency out (dry and driven sound arrive together)")
{
    const auto level = [](double hz, double mix) {
        PatchSnapshot s;
        s.bpm = 120;
        const ModuleSnapshot osc { "osc", ModuleType::osc, { { "wave", std::string("sine") }, { "freq", hz }, { "level", 0.01 } }, {} };
        s.modules = { osc, fxModule(ModuleType::distortion, "dst", { { "drive", 0.3 }, { "tone", 12000.0 }, { "mix", mix }, { "level", 0.7 } }), outputModule() };
        s.cables = { cable("a", "osc", "out", "dst", "in"), cable("b", "dst", "out", "out", "in") };
        const Render r = renderLive(s, 1.0, 1);
        return rms(r.left, 24000, 48000);
    };
    for (double mix : { 0.25, 0.5, 0.75 })
    {
        CAPTURE(mix);
        const double at500 = level(500, mix) / level(500, 0);
        CHECK(at500 > 0.9);
        for (double hz : { 60.0, 125.0, 190.0, 375.0, 625.0 })
        {
            CAPTURE(hz);
            CHECK(level(hz, mix) / level(hz, 0) == doctest::Approx(at500).epsilon(0.03));
        }
    }
}
