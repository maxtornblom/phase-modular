// Stereo part 2: stereo effects (`stereo` = 'stereo' on reverb / delay / chorus / flanger / tremolo / compressor)
// and the width module. The mid 0.5 * (L + R) of a stereo-mode effect equals its mono output (the reference the
// presets are compared with), mono mode is untouched (golden: test_stereo.cpp).
#include "ModularUtil.h"
#include "TestUtil.h"
#include "phase/Semantics.h"

#include <doctest/doctest.h>

#include <cmath>
#include <string>

using namespace phase;
using namespace phase::test;

namespace
{
ModuleSnapshot fx(const std::string& id, ModuleType t, std::vector<std::pair<std::string, ParamValue>> p = {})
{
    ModuleSnapshot m;
    m.id = id;
    m.type = t;
    m.params = std::move(p);
    return m;
}

ModuleSnapshot pannedOsc(const std::string& id, double freq, double level, double pan)
{
    ModuleSnapshot m = oscModule(id, freq, level);
    if (pan != 0) setParam(m, "pan", pan);
    return m;
}

/** sources -> `effect` -> output; `stereo` sets the effect's stereo mode. */
PatchSnapshot chain(std::vector<ModuleSnapshot> sources, ModuleSnapshot effect, bool stereo)
{
    PatchSnapshot s;
    s.bpm = 120;
    if (stereo) setParam(effect, "stereo", std::string("stereo"));
    for (const ModuleSnapshot& m : sources)
    {
        s.modules.push_back(m);
        s.cables.push_back(cable("a" + m.id, m.id, "out", effect.id, "in"));
    }
    s.modules.push_back(effect);
    s.modules.push_back(outputModule());
    s.cables.push_back(cable("fo", effect.id, "out", "out", "in"));
    return s;
}

double maxMidErr(const Render& st, const Render& mono, size_t from = 0)
{
    double e = 0;
    for (size_t i = from; i < st.left.size(); ++i)
        e = std::max(e, std::fabs(0.5 * ((double) st.left[i] + st.right[i]) - mono.left[i]));
    return e;
}

/** max |mid(a) - mid(b)| */
double maxMidDiff(const Render& a, const Render& b)
{
    double e = 0;
    for (size_t i = 0; i < a.left.size(); ++i)
        e = std::max(e, std::fabs(0.5 * ((double) a.left[i] + a.right[i]) - 0.5 * ((double) b.left[i] + b.right[i])));
    return e;
}

double peakOf(const std::vector<float>& x)
{
    double p = 0;
    for (float v : x) p = std::max(p, (double) std::fabs(v));
    return p;
}

double corr(const std::vector<float>& a, const std::vector<float>& b, size_t from)
{
    double ab = 0, aa = 0, bb = 0;
    for (size_t i = from; i < a.size(); ++i)
    {
        ab += (double) a[i] * b[i];
        aa += (double) a[i] * a[i];
        bb += (double) b[i] * b[i];
    }
    return ab / std::sqrt(aa * bb + 1e-30);
}

/** One kick at the start of a long pattern (an isolated transient for timing tests). */
PatchSnapshot kickInto(ModuleSnapshot effect, bool stereo)
{
    PatchSnapshot s;
    s.bpm = 120;
    if (stereo) setParam(effect, "stereo", std::string("stereo"));
    ModuleSnapshot drm = drumsModule(pattern(64, { { 0, { 0 } } }));
    setParam(drm, "kickDecay", 0.1); // short: echoes do not overlap
    s.modules = { clockModule(), drm, effect, outputModule() };
    s.cables = { cable("c", "clk", "out", "drm", "clk"), cable("a", "drm", "out", effect.id, "in"),
                 cable("b", effect.id, "out", "out", "in") };
    return s;
}

size_t onset(const std::vector<float>& x, double thr, size_t from = 0)
{
    for (size_t i = from; i < x.size(); ++i)
        if (std::fabs(x[i]) > thr) return i;
    return x.size();
}
} // namespace

TEST_CASE("Stereo fx: mono mode (default and explicit) is unchanged and stays mono")
{
    for (ModuleType t : { ModuleType::reverb, ModuleType::delay, ModuleType::chorus, ModuleType::flanger, ModuleType::tremolo,
                          ModuleType::compressor })
    {
        CAPTURE((int) t);
        const Render def = renderLive(chain({ oscModule("o", 220, 0.3) }, fx("fx", t), false), 0.4);
        const Render expl = renderLive(chain({ oscModule("o", 220, 0.3) }, fx("fx", t, { { "stereo", std::string("mono") } }), false), 0.4);
        CHECK(def.left == expl.left);
        CHECK(def.left == def.right);
    }
}

TEST_CASE("Stereo fx: the mid of every stereo-mode effect equals its mono output (mono input)")
{
    struct Case
    {
        ModuleType t;
        std::vector<std::pair<std::string, ParamValue>> p;
        double tol;
    };
    const Case cases[] = {
        { ModuleType::reverb, { { "size", 1.2 }, { "mix", 0.6 } }, 2e-5 },
        { ModuleType::delay, { { "time", std::string("0.25") }, { "mix", 0.5 } }, 2e-6 },
        { ModuleType::delay, { { "time", std::string("0.25") }, { "mix", 0.5 }, { "pingpong", false } }, 2e-6 },
        { ModuleType::chorus, { { "depth", 0.8 } }, 2e-6 },
        { ModuleType::flanger, { { "depth", 0.8 }, { "feedback", 0.8 } }, 2e-6 },
        { ModuleType::compressor, { { "threshold", -30.0 } }, 0 },
    };
    for (const Case& c : cases)
    {
        CAPTURE((int) c.t);
        const Render mono = renderLive(chain({ oscModule("o", 330, 0.3) }, fx("fx", c.t, c.p), false), 1.2);
        const Render st = renderLive(chain({ oscModule("o", 330, 0.3) }, fx("fx", c.t, c.p), true), 1.2);
        CHECK(peakOf(mono.left) > 0.05);
        CHECK(maxMidErr(st, mono) <= c.tol);
        if (c.t == ModuleType::compressor)
        {
            CHECK(st.left == mono.left); // linked detection on L == R: bit for bit the mono compressor
            CHECK(st.right == mono.left);
        }
        else if (!(c.t == ModuleType::delay && c.p.size() == 3)) // normal-mode delay of a mono input: L == R
            CHECK(st.left != st.right);
    }
}

TEST_CASE("Stereo fx: reverb keeps both IR channels: decorrelated L / R wet, mid == mono")
{
    const auto p = std::vector<std::pair<std::string, ParamValue>> { { "size", 2.0 }, { "mix", 1.0 }, { "predelay", 0.0 } };
    const Render mono = renderLive(kickInto(fx("rev", ModuleType::reverb, p), false), 1.5);
    const Render st = renderLive(kickInto(fx("rev", ModuleType::reverb, p), true), 1.5);
    const size_t from = 4800; // the tail, 100 ms on
    CHECK(rms(st.left, from, st.left.size()) > 1e-3);
    CHECK(rms(st.right, from, st.right.size()) > 1e-3);
    CHECK(std::fabs(corr(st.left, st.right, from)) < 0.3);
    CHECK(maxMidErr(st, mono) < 1e-5);
    CHECK(mono.left == mono.right);
}

TEST_CASE("Stereo fx: ping-pong delay echoes alternate L, R with the Chromium stale-quantum timing")
{
    // time 0.75 (3/16 at 120 bpm) = 0.375 s = 18000 frames; mix 1 = echoes only
    const auto p = std::vector<std::pair<std::string, ParamValue>> { { "mix", 1.0 }, { "feedback", 0.6 }, { "tone", 12000.0 } };
    const Render dry = renderLive(kickInto(fx("dly", ModuleType::delay, { { "mix", 0.0 } }), false), 1.5);
    const Render st = renderLive(kickInto(fx("dly", ModuleType::delay, p), true), 1.5);
    const Render mono = renderLive(kickInto(fx("dly", ModuleType::delay, p), false), 1.5);
    const double thr = 0.02;
    const size_t t0 = onset(dry.left, thr);
    REQUIRE(t0 < 4800);
    const size_t l1 = onset(st.left, thr), r1 = onset(st.right, thr);
    const double d = 18000;
    CHECK(std::fabs((double) (l1 - t0) - d) < 40);             // echo 1: L at d
    CHECK(std::fabs((double) (r1 - t0) - (2 * d + 128)) < 40); // echo 2: R at 2d + one stale quantum
    // echo 1 is in L only: R silent until echo 2
    // (from 0.25 s on: before that the dry gain's 15 ms glide from 1 to cos(pi / 2) lets a trace of the kick through)
    CHECK(rms(st.right, 12000, r1 - 100) < 1e-6);
    // echo 3 back in L at 3d + 128
    const size_t l3 = onset(st.left, thr, (size_t) ((double) t0 + 2.5 * d));
    CHECK(std::fabs((double) (l3 - t0) - (3 * d + 128)) < 40);
    CHECK(maxMidErr(st, mono) < 2e-6);
}

TEST_CASE("Stereo fx: ping-pong with a stereo input feeds L into dl and R into dr")
{
    // a hard-right source: true ping-pong starts its first echo on the right
    const auto p = std::vector<std::pair<std::string, ParamValue>> { { "mix", 1.0 }, { "time", std::string("0.5") } };
    PatchSnapshot s = chain({ pannedOsc("o", 440, 0.3, 1.0) }, fx("dly", ModuleType::delay, p), true);
    const Render r = renderLive(s, 0.7);
    const double d = 0.25 * 48000;
    // R echoes at d (R -> dr), crosses to L at 2d (dr -> dl is the fresh path): nothing reaches L before 2d
    // (the first echo comes a little early while the delay time still glides up from 0: margin of 50 ms)
    CHECK(rms(r.left, 0, (size_t) (2 * d - 2400)) < 1e-6);
    CHECK(rms(r.left, (size_t) (2 * d + 2400), r.left.size()) > 0.01);
    CHECK(rms(r.right, (size_t) (d + 2000), (size_t) (2 * d)) > 0.05);
}

TEST_CASE("Stereo fx: chorus and flanger: L / R differ, the mid is the mono output, also for a stereo input")
{
    for (ModuleType t : { ModuleType::chorus, ModuleType::flanger })
    {
        CAPTURE((int) t);
        auto srcs = [] { return std::vector<ModuleSnapshot> { pannedOsc("a", 220, 0.25, -0.6), pannedOsc("b", 330, 0.25, 0.4) }; };
        const Render mono = renderLive(chain(srcs(), fx("fx", t, { { "depth", 0.9 } }), false), 1.0);
        const Render st = renderLive(chain(srcs(), fx("fx", t, { { "depth", 0.9 } }), true), 1.0);
        CHECK(maxMidErr(st, mono) < 2e-6);
        CHECK(rms(st.left, 0, st.left.size()) != doctest::Approx(rms(st.right, 0, st.right.size())).epsilon(1e-3));
        // the side carries the modulation (not only the panned dry): it differs from the dry side
        const Render dry = renderLive(chain(srcs(), fx("fx", t, { { "mix", 0.0 } }), true), 1.0);
        double sideDiff = 0;
        for (size_t i = 4800; i < st.left.size(); ++i)
            sideDiff = std::max(sideDiff, std::fabs((double) (st.left[i] - st.right[i]) - (dry.left[i] - dry.right[i]) * std::cos(0.5 * 3.14159265358979 / 2)));
        CHECK(sideDiff > 1e-3);
    }
}

TEST_CASE("Stereo fx: tremolo in stereo mode is an auto-pan (inverted LFO on R)")
{
    const Render dry = renderLive(chain({ oscModule("o", 220, 0.3) }, fx("trm", ModuleType::tremolo, { { "depth", 0.0 } }), false), 0.6);
    const Render st = renderLive(chain({ oscModule("o", 220, 0.3) }, fx("trm", ModuleType::tremolo, { { "depth", 1.0 }, { "rate", 4.0 } }), true), 0.6);
    // depth 1: gL = lfo, gR = 1 - lfo -> L + R == the dry input
    double e = 0;
    for (size_t i = 0; i < st.left.size(); ++i) e = std::max(e, std::fabs((double) st.left[i] + st.right[i] - dry.left[i]));
    CHECK(e < 1e-5);
    // and the level moves between the sides: quarter cycles 1/16 s, both sides take turns being louder
    const size_t q = 48000 / 16;
    CHECK(rms(st.left, 0, q) > 2 * rms(st.right, 0, q));
    CHECK(rms(st.right, 2 * q, 3 * q) > 2 * rms(st.left, 2 * q, 3 * q));
}

TEST_CASE("Stereo fx: stereo compressor uses linked detection")
{
    const auto p = std::vector<std::pair<std::string, ParamValue>> { { "threshold", -30.0 }, { "ratio", 20.0 }, { "attack", 0.001 }, { "makeup", 0.0 } };
    // loud L, quiet R: R gets L's gain reduction
    const Render both = renderLive(chain({ pannedOsc("l", 220, 0.6, -1), pannedOsc("r", 330, 0.02, 1) }, fx("cmp", ModuleType::compressor, p), true), 0.6);
    const Render quiet = renderLive(chain({ pannedOsc("r", 330, 0.02, 1) }, fx("cmp", ModuleType::compressor, p), true), 0.6);
    const size_t a = 9600, b = both.right.size();
    CHECK(rms(both.right, a, b) < 0.5 * rms(quiet.right, a, b));
    CHECK(rms(both.left, a, b) > 10 * rms(both.right, a, b)); // still stereo (not folded)
    CHECK(rms(quiet.left, a, b) < 1e-9);
}

TEST_CASE("Width module: type, ports and cable rules")
{
    CHECK(moduleTypeFromName("width") == ModuleType::width);
    CHECK(std::string(moduleTypeName(ModuleType::width)) == "width");
    CHECK((int) ModuleType::width == (int) ModuleType::acid + 1);
    CHECK((int) ModuleType::unknown == (int) ModuleType::strip + 1);
    CHECK((int) ModuleType::strip == (int) ModuleType::sendsteps + 1); // (the synth drums and VCO / VCA / ADSR come after width)
    const PortList l = modulePorts(ModuleType::width);
    REQUIRE(l.count == 4); // in, out, and the L / R outs
    CHECK(std::string(l.ports[2].id) == "l");
    CHECK(std::string(l.ports[3].id) == "r");
    CHECK(std::string(l.ports[0].id) == "in");
    CHECK(l.ports[0].dir == PortDir::in);
    CHECK(l.ports[0].type == SignalType::audio);
    CHECK(std::string(l.ports[1].id) == "out");
    CHECK(l.ports[1].dir == PortDir::out);
    CHECK(cableIsValid(ModuleType::osc, "out", ModuleType::width, "in"));
    CHECK(cableIsValid(ModuleType::width, "out", ModuleType::output, "in"));
    CHECK(cableIsValid(ModuleType::width, "out", ModuleType::reverb, "in"));
    CHECK(cableIsValid(ModuleType::width, "out", ModuleType::mixer, "in3"));
    CHECK_FALSE(cableIsValid(ModuleType::lfo, "out", ModuleType::width, "in"));
    CHECK_FALSE(cableIsValid(ModuleType::clock, "out", ModuleType::width, "in"));
    CHECK_FALSE(cableIsValid(ModuleType::width, "out", ModuleType::width, "cut"));
}

TEST_CASE("Width module: width 1 is the identity, 0 is mono, 2 widens the side above bassHz; the mid never changes")
{
    auto src = [] { return std::vector<ModuleSnapshot> { pannedOsc("a", 2000, 0.2, -0.7), pannedOsc("b", 50, 0.2, 0.8) }; };
    auto direct = [&] {
        PatchSnapshot s;
        s.bpm = 120;
        for (const ModuleSnapshot& m : src())
        {
            s.modules.push_back(m);
            s.cables.push_back(cable("a" + m.id, m.id, "out", "out", "in"));
        }
        s.modules.push_back(outputModule());
        return renderLive(s, 0.8);
    };
    auto widthR = [&](double w) { return renderLive(chain(src(), fx("wid", ModuleType::width, { { "width", w } }), false), 0.8); };
    const Render in = direct();
    const Render w1 = widthR(1), w0 = widthR(0), w2 = widthR(2), wh = widthR(0.5);
    CHECK(w1.left == in.left); // bit for bit
    CHECK(w1.right == in.right);
    CHECK(w0.left == w0.right); // mono
    for (const Render* r : { &w0, &w2, &wh }) CHECK(maxMidDiff(*r, in) < 1e-6); // mid / side roundtrip keeps the mid
    // w = 2 (after the 15 ms glide): the 2 kHz side doubles, the 50 Hz side stays (bass stays centred)
    auto side = [](const Render& r, size_t a, size_t b) {
        std::vector<float> s(r.left.size());
        for (size_t i = 0; i < s.size(); ++i) s[i] = 0.5f * (r.left[i] - r.right[i]);
        return rms(s, a, b);
    };
    // separate the bands with single-source runs
    auto one = [&](const ModuleSnapshot& m, double w) { return renderLive(chain({ m }, fx("wid", ModuleType::width, { { "width", w } }), false), 0.8); };
    const ModuleSnapshot hi = pannedOsc("a", 2000, 0.2, -0.7), lo = pannedOsc("b", 50, 0.2, 0.8);
    const size_t a = 9600, b = in.left.size();
    CHECK(side(one(hi, 2), a, b) / side(one(hi, 1), a, b) == doctest::Approx(2.0).epsilon(0.02));
    CHECK(side(one(lo, 2), a, b) / side(one(lo, 1), a, b) < 1.1);
    CHECK(side(one(lo, 0.5), a, b) / side(one(lo, 1), a, b) == doctest::Approx(0.5).epsilon(0.01));
    CHECK(side(w2, a, b) > side(in, a, b));
}

TEST_CASE("Width module: Haas delays R of a mono input; always a stereo output")
{
    const Render plain = renderLive(chain({ oscModule("o", 220, 0.3) }, fx("wid", ModuleType::width), false), 0.6);
    CHECK(plain.left == plain.right); // mono in, width 1, haas 0: L == R
    const Render h = renderLive(chain({ oscModule("o", 220, 0.3) }, fx("wid", ModuleType::width, { { "haas", 10.0 } }), false), 0.6);
    const size_t d = 480; // 10 ms
    double e = 0;
    for (size_t i = 14400; i < h.left.size(); ++i) e = std::max(e, std::fabs((double) h.right[i] - h.left[i - d]));
    CHECK(e < 1e-4);
    CHECK(h.left != h.right);
    // a downstream mono effect folds the width output: 0.5 * (L + R)
    PatchSnapshot s = chain({ oscModule("o", 220, 0.3) }, fx("wid", ModuleType::width, { { "width", 0.0 } }), false);
    s.modules.insert(s.modules.end() - 1, fx("lp", ModuleType::lowpass, { { "cutoff", 18000.0 } }));
    s.cables.back() = cable("fo", "wid", "out", "lp", "in");
    s.cables.push_back(cable("lo", "lp", "out", "out", "in"));
    const Render f = renderLive(s, 0.3);
    CHECK(f.left == f.right);
    CHECK(peakOf(f.left) > 0.05);
}

TEST_CASE("Stereo fx: switching an effect from mono to stereo at run time keeps the mid on the mono output")
{
    struct Case
    {
        ModuleType t;
        std::vector<std::pair<std::string, ParamValue>> p;
        double tol;
    };
    const Case cases[] = {
        { ModuleType::reverb, { { "size", 0.5 }, { "mix", 0.6 } }, 2e-5 },
        { ModuleType::delay, { { "time", std::string("0.25") }, { "mix", 0.5 } }, 2e-6 },
        { ModuleType::chorus, { { "depth", 0.8 } }, 2e-6 },
        { ModuleType::flanger, { { "depth", 0.8 } }, 2e-6 },
        { ModuleType::compressor, { { "threshold", -30.0 } }, 1e-6 },
    };
    for (const Case& c : cases)
    {
        CAPTURE((int) c.t);
        const PatchSnapshot mono = chain({ oscModule("o", 330, 0.3) }, fx("fx", c.t, c.p), false);
        const PatchSnapshot st = chain({ oscModule("o", 330, 0.3) }, fx("fx", c.t, c.p), true);
        const Render ref = renderLive(mono, 1.6);
        const Render sw = renderLive(mono, 1.6, 1, 256, [&](Engine& e, int64_t pos) {
            if (pos == 256 * 56) e.setSnapshot(st); // ~0.3 s
        });
        CHECK(maxMidErr(sw, ref, 48000) <= c.tol);
        CHECK(rms(sw.right, 48000, sw.right.size()) > 0.02);
    }
}
