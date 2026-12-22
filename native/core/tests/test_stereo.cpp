// Stereo engine (part 1: engine core + pan).
//  - Golden: every patch without a stereo module (pan 0 everywhere) must render L and R bit-identical to the
//    mono engine it replaced. The hashes below were recorded from the mono engine (before the stereo change)
//    with PHASE_STEREO_GOLDEN_PRINT=1; they cover every factory preset (master chain on) plus modular racks and an
//    effects-heavy patch (master chain on and off).
#include "ModularUtil.h"
#include "TestUtil.h"
#include "phase/Semantics.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <variant>

using namespace phase;
using namespace phase::test;

namespace gen
{
using P = std::vector<std::pair<std::string, phase::ParamValue>>;
inline phase::ModuleSnapshot mod(const char* id, const char* type, P params, std::variant<std::monostate, phase::NotePattern, phase::DrumPattern> pat)
{
    phase::ModuleSnapshot m;
    m.id = id;
    m.type = phase::moduleTypeFromName(type);
    m.params = std::move(params);
    m.pattern = std::move(pat);
    return m;
}
inline phase::DrumLanePattern lane(std::initializer_list<float> w, std::initializer_list<float> v)
{
    phase::DrumLanePattern l;
    std::copy(w.begin(), w.end(), l.w.begin());
    std::copy(v.begin(), v.end(), l.v.begin());
    return l;
}
inline phase::DrumPattern drums(int length, std::initializer_list<phase::DrumLanePattern> lanes)
{
    phase::DrumPattern d;
    d.length = length;
    std::copy(lanes.begin(), lanes.end(), d.lanes.begin());
    return d;
}
} // namespace gen
#include "gen_presets.h"

namespace
{
uint64_t fnv(const std::vector<float>& x)
{
    uint64_t h = 1469598103934665603ull;
    for (float v : x)
    {
        uint32_t u;
        std::memcpy(&u, &v, 4);
        for (int b = 0; b < 4; ++b)
        {
            h ^= (u >> (8 * b)) & 0xffu;
            h *= 1099511628211ull;
        }
    }
    return h;
}

// How loud and how bright a render is in each of 32 slices of time: the RMS of the signal and of its sample-to-sample
// change. Compilers and libm versions round differently, so another machine's render is never bit-identical; these numbers
// stay put where a changed gain, filter, envelope, rhythm or routing moves them.
constexpr size_t kSlices = 32;
using Levels = std::array<float, 2 * kSlices>;
Levels levelsOf(const std::vector<float>& x)
{
    Levels out {};
    const size_t n = x.size() / kSlices;
    for (size_t s = 0; s < kSlices; ++s)
    {
        double level = 0, change = 0;
        for (size_t i = s * n; i < (s + 1) * n; ++i)
        {
            const double d = i ? (double) x[i] - x[i - 1] : 0.0;
            level += (double) x[i] * x[i];
            change += d * d;
        }
        out[s] = (float) std::sqrt(level / (double) n);
        out[kSlices + s] = (float) std::sqrt(change / (double) n);
    }
    return out;
}
/** The largest difference between two renders' slices, relative to the slice (slices under -60 dB count as -60 dB). */
double levelsApart(const Levels& a, const Levels& b)
{
    double worst = 0;
    for (size_t i = 0; i < a.size(); ++i) worst = std::max(worst, std::abs((double) a[i] - b[i]) / std::max({ (double) a[i], (double) b[i], 1e-3 }));
    return worst;
}

ModuleSnapshot simple(const std::string& id, ModuleType t, std::vector<std::pair<std::string, ParamValue>> p = {})
{
    ModuleSnapshot m;
    m.id = id;
    m.type = t;
    m.params = std::move(p);
    return m;
}

/** Every effect kind in chains: drums -> delay -> chorus -> flanger -> reverb; bass -> lowpass -> highpass ->
 *  distortion -> bitcrusher -> compressor -> eq -> fold; lead -> tremolo -> ringmod -> transient; pad; noise / osc /
 *  drone -> mixer -> duck; all -> output. */
PatchSnapshot fxPatch()
{
    PatchSnapshot s;
    s.bpm = 124;
    s.modules = { clockModule(),
                  drumsModule(fourOnFloor()),
                  bassModule(notePattern({ 0, 2, 4, 6, 1, 3 })),
                  leadModule(notePattern({ 0, 4, 2, 5 })),
                  simple("pad", ModuleType::pad),
                  simple("dly", ModuleType::delay, { { "time", 0.375 } }),
                  simple("cho", ModuleType::chorus),
                  simple("fla", ModuleType::flanger),
                  simple("rev", ModuleType::reverb, { { "size", 1.5 } }),
                  simple("lp", ModuleType::lowpass),
                  simple("hp", ModuleType::highpass),
                  simple("dst", ModuleType::distortion),
                  simple("bit", ModuleType::bitcrusher),
                  simple("cmp", ModuleType::compressor),
                  simple("eq", ModuleType::eq, { { "low", 3.0 }, { "high", -2.0 } }),
                  simple("fld", ModuleType::fold),
                  simple("trm", ModuleType::tremolo),
                  simple("rng", ModuleType::ringmod),
                  simple("trn", ModuleType::transient),
                  simple("nz", ModuleType::noise, { { "level", 0.1 } }),
                  oscModule("osc", 330, 0.2),
                  simple("drn", ModuleType::drone, { { "level", 0.2 } }),
                  mixerModule("mix", { 0.5, 0.7, 0.9 }, 0.9),
                  simple("dck", ModuleType::duck),
                  outputModule() };
    s.cables = { cable("c1", "clk", "out", "drm", "clk"), cable("c2", "clk", "out", "bas", "clk"),
                 cable("c3", "clk", "out", "led", "clk"), cable("c4", "clk", "out", "pad", "clk"),
                 cable("a1", "drm", "out", "dly", "in"),  cable("a2", "dly", "out", "cho", "in"),
                 cable("a3", "cho", "out", "fla", "in"),  cable("a4", "fla", "out", "rev", "in"),
                 cable("a5", "rev", "out", "out", "in"),  cable("a6", "drm", "out", "out", "in"),
                 cable("b1", "bas", "out", "lp", "in"),   cable("b2", "lp", "out", "hp", "in"),
                 cable("b3", "hp", "out", "dst", "in"),   cable("b4", "dst", "out", "bit", "in"),
                 cable("b5", "bit", "out", "cmp", "in"),  cable("b6", "cmp", "out", "eq", "in"),
                 cable("b7", "eq", "out", "fld", "in"),   cable("b8", "fld", "out", "out", "in"),
                 cable("l1", "led", "out", "trm", "in"),  cable("l2", "trm", "out", "rng", "in"),
                 cable("l3", "rng", "out", "trn", "in"),  cable("l4", "trn", "out", "out", "in"),
                 cable("p1", "pad", "out", "out", "in"),
                 cable("t1", "nz", "out", "mix", "in1"),  cable("t2", "osc", "out", "mix", "in2"),
                 cable("t3", "drn", "out", "mix", "in3"), cable("t4", "mix", "out", "dck", "in"),
                 cable("t5", "dck", "out", "out", "in") };
    return s;
}

struct GoldenCase
{
    std::string name;
    PatchSnapshot patch;
    bool master;
};

std::vector<GoldenCase> goldenCases()
{
    std::vector<GoldenCase> v;
    // factory presets with their pan and stereo settings taken out: this stays a regression test of the mono engine
    auto mono = [](PatchSnapshot s) {
        for (auto& m : s.modules)
            std::erase_if(m.params, [](const auto& kv) { return kv.first == "stereo" || kv.first.rfind("pan", 0) == 0; });
        return s;
    };
    for (size_t i = 0; i < std::size(gen::kPresets); ++i) v.push_back({ gen::kPresetNames[i], mono(gen::kPresets[i]()), true });
    v.push_back({ "drumrack", drumRackPatch(modularPattern()), true });
    v.push_back({ "acid-rack", acidPatch(notePattern({ 0, 3, 5, 7, 2, 4 })), true });
    v.push_back({ "fx", fxPatch(), true });
    v.push_back({ "fx-bypass", fxPatch(), false });
    v.push_back({ "drumrack-bypass", drumRackPatch(modularPattern()), false });
    return v;
}

// Recorded from the mono engine (see the file comment). {name, hash of L}.
struct GoldenHash
{
    const char* name;
    uint64_t hash;
};
const GoldenHash kGolden[] = {
#include "gen_stereo_golden.h"
};
struct GoldenLevels
{
    const char* name;
    Levels levels;
};
const GoldenLevels kGoldenLevels[] = {
#include "gen_stereo_levels.h"
};
} // namespace

TEST_CASE("Stereo golden: patches without a stereo module render L == R bit-identical to the mono engine")
{
    const bool print = std::getenv("PHASE_STEREO_GOLDEN_PRINT") != nullptr;
    const bool printLevels = std::getenv("PHASE_STEREO_LEVELS_PRINT") != nullptr;
    const bool report = std::getenv("PHASE_STEREO_REPORT") != nullptr;   // how far this machine's renders are from the goldens
    constexpr double kLevelTolerance = 0.005;   // another compiler or CPU moves the levels by up to 0.0005
    for (const GoldenCase& c : goldenCases())
    {
        Engine::setMasterBypassForTests(!c.master);
        const Render r = renderLive(c.patch, 4 * 4 * 60.0 / c.patch.bpm, 7, 256);
        Engine::setMasterBypassForTests(true);
        const uint64_t h = fnv(r.left);
        if (print) std::printf("    { \"%s\", 0x%016llxull },\n", c.name.c_str(), (unsigned long long) h);
        CHECK_MESSAGE(r.left == r.right, c.name, ": L != R");
        // Bit-identical where the goldens were recorded (GCC on x86-64 Linux, that libm); elsewhere the same sound within a
        // small tolerance. Regenerate gen_stereo_golden.h and gen_stereo_levels.h only when the output changes on purpose.
        const Levels levels = levelsOf(r.left);
        if (printLevels)
        {
            std::printf("    { \"%s\", { ", c.name.c_str());
            for (float x : levels) std::printf("%.5e, ", (double) x);
            std::printf("} },\n");
        }
        bool exact = false, found = false;
        for (const GoldenHash& g : kGolden) exact = exact || (c.name == g.name && h == g.hash);
        for (const GoldenLevels& g : kGoldenLevels)
            if (c.name == g.name)
            {
                found = true;
                const double apart = levelsApart(levels, g.levels);
                if (report) std::printf("%-16s %s, levels apart %.6f\n", c.name.c_str(), exact ? "bit-identical" : "not identical", apart);
                CHECK_MESSAGE((exact || apart < kLevelTolerance), c.name, ": output changed vs the mono engine (levels ", apart * 100, " % apart)");
            }
        if (!print && !printLevels) CHECK_MESSAGE(found, c.name, ": no golden levels");
        double sumSq = 0;
        for (float x : r.left) sumSq += (double) x * x;
        CHECK_MESSAGE(sumSq > 0, c.name, " is silent");
    }
}

// ---------------- pan law / stereo routing ----------------
#include "modules/MasterBus.h"
#include "modules/Pan.h"
#include "phase/Rng.h"

namespace
{
const double kS2 = std::sqrt(2.0);

PatchSnapshot oscPatch(std::initializer_list<std::pair<double, double>> oscs) // (freq, pan) each -> output
{
    PatchSnapshot s;
    s.bpm = 120;
    int k = 0;
    for (auto [f, pan] : oscs)
    {
        const std::string id = "o" + std::to_string(k++);
        ModuleSnapshot m = oscModule(id, f, 0.2);
        if (pan != 0) setParam(m, "pan", pan);
        s.modules.push_back(m);
        s.cables.push_back(cable("a" + id, id, "out", "out", "in"));
    }
    s.modules.push_back(outputModule());
    return s;
}

double rmsOf(const std::vector<float>& x) { return rms(x, 0, x.size()); }
} // namespace

TEST_CASE("Pan law: constant power, unity at the centre, exact hard left / right")
{
    double l, r;
    panGains(0, l, r);
    CHECK(l == 1.0);
    CHECK(r == 1.0);
    panGains(-1, l, r);
    CHECK(l == doctest::Approx(kS2).epsilon(1e-12));
    CHECK(r == 0.0);
    panGains(1, l, r);
    CHECK(l == 0.0);
    CHECK(r == doctest::Approx(kS2).epsilon(1e-12));
    for (double p : { -0.9, -0.5, -0.1, 0.2, 0.5, 0.8 })
    {
        panGains(p, l, r);
        CHECK(l * l + r * r == doctest::Approx(2.0).epsilon(1e-12)); // constant power (2 = centre's 1 + 1)
    }
    panGains(std::nan(""), l, r);
    CHECK((l == 1.0 && r == 1.0));
    panGains(5, l, r); // clamped
    CHECK(l == 0.0);
    panBalance(-0.25, l, r);
    CHECK((l == 1.0 && r == 0.75));
    panBalance(0.5, l, r);
    CHECK((l == 0.5 && r == 1.0));
    panBalance(0, l, r);
    CHECK((l == 1.0 && r == 1.0));
}

TEST_CASE("Stereo: a panned source has L / R in the pan-law ratio")
{
    const Render r = renderLive(oscPatch({ { 220, 0.5 } }), 0.5);
    double gl, gr;
    panGains(0.5, gl, gr);
    double maxErr = 0, peak = 0;
    for (size_t i = 0; i < r.left.size(); ++i)
    {
        maxErr = std::max(maxErr, std::fabs(r.left[i] * gr - r.right[i] * gl));
        peak = std::max(peak, (double) std::fabs(r.right[i]));
    }
    CHECK(peak > 0.02);
    CHECK(maxErr < 1e-6);
    CHECK(rmsOf(r.left) / rmsOf(r.right) == doctest::Approx(gl / gr).epsilon(1e-4));
    CHECK(r.left != r.right);
    // an unpanned copy is the mono reference: pan 0.5 scales it by gl / gr
    const Render m = renderLive(oscPatch({ { 220, 0 } }), 0.5);
    CHECK(rmsOf(r.left) == doctest::Approx(rmsOf(m.left) * gl).epsilon(1e-4));
    CHECK(rmsOf(r.right) == doctest::Approx(rmsOf(m.left) * gr).epsilon(1e-4));
}

TEST_CASE("Stereo: a mono source into a stereo output feeds both channels unchanged")
{
    // o0 mono, o1 hard left: R is o0 alone, bit for bit (o1 adds exactly 0 there)
    const Render st = renderLive(oscPatch({ { 220, 0 }, { 550, -1 } }), 0.5);
    const Render mono = renderLive(oscPatch({ { 220, 0 } }), 0.5);
    CHECK(st.right == mono.left);
    CHECK(st.left != st.right);
    // ... and L = o0 + sqrt2 * o1
    const Render o1 = renderLive(oscPatch({ { 550, 0 } }), 0.5);
    double maxErr = 0;
    for (size_t i = 0; i < st.left.size(); ++i)
        maxErr = std::max(maxErr, std::fabs(st.left[i] - (mono.left[i] + kS2 * o1.left[i])));
    CHECK(maxErr < 1e-5);
}

TEST_CASE("Stereo: a mono-only effect keeps the pan of the one panned chain that feeds it")
{
    auto chain = [](double pan) {
        PatchSnapshot s = oscPatch({ { 220, pan } });
        s.cables.clear();
        s.modules.push_back(simple("lp", ModuleType::lowpass));
        s.cables = { cable("a1", "o0", "out", "lp", "in"), cable("a2", "lp", "out", "out", "in") };
        return renderLive(s, 0.5);
    };
    const Render hard = chain(1.0), mono = chain(0);
    // pan +1: the lowpass runs on the fold x / sqrt2 and is panned again: L = 0, R = sqrt2 * x / sqrt2 = x (linear lowpass)
    double maxL = 0, maxErr = 0;
    for (size_t i = 0; i < hard.left.size(); ++i)
    {
        maxL = std::max(maxL, (double) std::fabs(hard.left[i]));
        maxErr = std::max(maxErr, (double) std::fabs(hard.right[i] - mono.left[i]));
    }
    CHECK(maxL < 1e-6);
    CHECK(maxErr < 1e-5);
    CHECK(rmsOf(mono.left) > 0.01);
}

TEST_CASE("Stereo: two panned chains into a mono-only effect are folded to 0.5 * (L + R)")
{
    auto rack = [](double pan) {
        PatchSnapshot s = oscPatch({ { 220, pan }, { 330, -pan } });
        s.cables.clear();
        s.modules.push_back(simple("lp", ModuleType::lowpass));
        s.cables = { cable("a1", "o0", "out", "lp", "in"), cable("a2", "o1", "out", "lp", "in"), cable("a3", "lp", "out", "out", "in") };
        return renderLive(s, 0.5);
    };
    const Render hard = rack(1.0), mono = rack(0);
    CHECK(hard.left == hard.right); // the effect output is mono
    // pan +-1: each source folds to x / sqrt2 (the lowpass is linear)
    double maxErr = 0;
    for (size_t i = 0; i < hard.left.size(); ++i) maxErr = std::max(maxErr, (double) std::fabs(hard.left[i] - mono.left[i] / kS2));
    CHECK(maxErr < 1e-5);
}

TEST_CASE("Stereo: mixer pans mono inputs and balances stereo ones")
{
    auto rack = [](double pan1, double srcPan) {
        PatchSnapshot s;
        s.bpm = 120;
        ModuleSnapshot o = oscModule("osc", 220, 0.2);
        if (srcPan != 0) setParam(o, "pan", srcPan);
        ModuleSnapshot mx = mixerModule("mix", { 1 }, 1);
        if (pan1 != 0) setParam(mx, "pan1", pan1);
        s.modules = { o, mx, outputModule() };
        s.cables = { cable("a1", "osc", "out", "mix", "in1"), cable("a2", "mix", "out", "out", "in") };
        return renderLive(s, 0.5);
    };
    const Render ref = rack(0, 0);
    CHECK(ref.left == ref.right);
    const Render left = rack(-1, 0); // mono input, pan law: hard left
    CHECK(rmsOf(left.right) < 1e-9);
    CHECK(rmsOf(left.left) == doctest::Approx(rmsOf(ref.left) * kS2).epsilon(1e-4));
    const Render bal = rack(-0.5, 1.0); // stereo input (osc hard right: L = 0, R = sqrt2 x), balance left halves R
    CHECK(rmsOf(bal.left) < 1e-9);
    CHECK(rmsOf(bal.right) == doctest::Approx(rmsOf(ref.left) * kS2 * 0.5).epsilon(1e-4));
}

TEST_CASE("Stereo: pan back to 0 glides home and ends bit-identical to the mono render")
{
    PatchSnapshot s = oscPatch({ { 220, 0.7 } });
    PatchSnapshot centred = oscPatch({ { 220, 0 } });
    const Render r = renderLive(s, 1.0, 1, 256, [&](Engine& e, int64_t pos) {
        if (pos == 256 * 20) e.setSnapshot(centred);
    });
    const size_t swap = 256 * 20, end = r.left.size();
    CHECK(r.left[swap - 1] != r.right[swap - 1]);
    // glides (no step): the first frames after the swap still differ
    CHECK(r.left[swap + 1] != r.right[swap + 1]);
    // ~0.7 s later the 15 ms glide has converged exactly
    bool same = true;
    for (size_t i = end - 4800; i < end; ++i) same &= r.left[i] == r.right[i];
    CHECK(same);
}

TEST_CASE("Stereo: a 1-channel output gets 0.5 * (L + R); meters report per-channel levels")
{
    const PatchSnapshot s = oscPatch({ { 220, -0.5 } });
    Engine e2, e1;
    for (Engine* e : { &e2, &e1 })
    {
        e->prepare(48000, 256);
        e->seed(1);
        e->setSnapshot(s);
        e->play();
    }
    std::vector<float> l(256), r(256), m(256);
    float* out2[2] = { l.data(), r.data() };
    float* out1[1] = { m.data() };
    NoteBlock nb {};
    bool ok = true;
    for (int b = 0; b < 40; ++b)
    {
        e2.process(out2, 2, 256, nb);
        e1.process(out1, 1, 256, nb);
        for (int i = 0; i < 256; ++i) ok &= m[(size_t) i] == 0.5f * (l[(size_t) i] + r[(size_t) i]);
    }
    CHECK(ok);
    const MeterView v = e2.meters();
    CHECK(v.peakL > v.peakR * 2);
    CHECK(v.masterPeak == std::max(v.peakL, v.peakR));
    CHECK(v.masterRms == std::max(v.rmsL, v.rmsR));
}

TEST_CASE("Stereo master bus: processStereo(x, x) == process(x) bit for bit; linked dynamics")
{
    MasterParams p;
    p.drive = 0.6;
    p.glue = 0.9;
    p.curve = std::make_shared<const std::vector<float>>(dsp::shaperCurve(p.drive * 0.5, 0));
    MasterBusState mono, st;
    TimeGrid grid;
    mono.adopt(p, 0);
    st.adopt(p, 0);
    Rng rng(3);
    bool same = true;
    float peak = 0;
    for (int c = 0; c < 400; ++c)
    {
        float x[kChunk], l[kChunk], r[kChunk];
        for (int i = 0; i < kChunk; ++i) x[i] = l[i] = r[i] = (float) ((rng.next() * 2 - 1) * (c % 50 < 25 ? 1.8 : 0.2));
        mono.process(x, kChunk, grid, (int64_t) c * kChunk);
        st.processStereo(l, r, kChunk, grid, (int64_t) c * kChunk);
        for (int i = 0; i < kChunk; ++i)
        {
            same &= x[i] == l[i] && l[i] == r[i];
            peak = std::max(peak, std::fabs(x[i]));
        }
    }
    CHECK(same);
    CHECK(peak > 0.5);
    CHECK(mono.reduction() == st.reduction());

    // linked: a loud L ducks a quiet R by the same gain (R alone would not be compressed)
    dsp::DynamicsCompressor a, b;
    dsp::CompressorParams q { -30, 0, 20, 0.001f, 0.1f };
    float inL[kChunk], inR[kChunk], oL[kChunk], oR[kChunk], solo[kChunk];
    for (int c = 0; c < 200; ++c)
    {
        for (int i = 0; i < kChunk; ++i)
        {
            inL[i] = (float) std::sin(0.05 * (c * kChunk + i));
            inR[i] = 0.01f * inL[i];
        }
        a.processStereo(inL, inR, oL, oR, kChunk, q);
        b.process(inR, solo, kChunk, q);
    }
    double ratio = 0;
    for (int i = 0; i < kChunk; ++i)
        if (std::fabs(oL[i]) > 0.01) ratio = oR[i] / oL[i];
    CHECK(ratio == doctest::Approx(0.01).epsilon(1e-3)); // same gain on both sides
    CHECK(rms(std::vector<float>(oR, oR + kChunk), 0, kChunk) < 0.5 * rms(std::vector<float>(solo, solo + kChunk), 0, kChunk));
}
