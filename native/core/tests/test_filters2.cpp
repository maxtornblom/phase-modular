// More filters & shapers: DUALFILTER, MORPHFILTER, MORPHXY, SIEVE, XMOD.
#include "ModularUtil.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace phase;
using namespace phase::test;

namespace
{
ModuleSnapshot mod(const std::string& id, ModuleType t, std::vector<std::pair<std::string, ParamValue>> params = {})
{
    ModuleSnapshot m;
    m.id = id;
    m.type = t;
    m.params = std::move(params);
    return m;
}
double rmsAll(const std::vector<float>& x)
{
    double s = 0;
    for (size_t i = 2400; i < x.size(); ++i) s += (double) x[i] * x[i];
    return std::sqrt(s / std::max<size_t>(1, x.size() - 2400));
}
/** A saw VCO through `t`; `extra` adds cables (an LFO "lfo", a sine VCO "v2", a drumseq "dsq" are there to use). */
Render run(ModuleType t, std::vector<std::pair<std::string, ParamValue>> params, std::vector<CableSnapshot> extra = {}, const std::string& outPort = "out",
           int block = 256)
{
    PatchSnapshot s;
    s.bpm = 128;
    s.modules = { modClock(), drumseqModule(modularPattern()), mod("vco", ModuleType::vco, { { "wave", std::string("saw") } }),
                  mod("v2", ModuleType::vco, { { "wave", std::string("sine") }, { "coarse", 7.0 } }), mod("t", t, std::move(params)), outputModule(),
                  mod("lfo", ModuleType::lfo, { { "shape", std::string("sine") }, { "rate", std::string("1") }, { "depth", 1.0 } }) };
    s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("a1", "vco", "out", "t", "in"), cable("a2", "t", outPort, "out", "in") };
    for (auto& c : extra) s.cables.push_back(c);
    return renderLive(s, 1.5, 9, block);
}
void sane(const Render& r)
{
    for (float v : r.left) REQUIRE(std::isfinite(v));
    for (float v : r.left) REQUIRE(std::abs(v) < 2.0f);
    for (float v : r.right) REQUIRE(std::isfinite(v));
}
bool sameStart(const Render& a, const Render& b, size_t n = 72000)
{
    REQUIRE(a.left.size() >= n);
    REQUIRE(b.left.size() >= n);
    for (size_t i = 0; i < n; ++i)
        if (a.left[i] != b.left[i]) return false;
    return true;
}
/** Every option of `param` gives a different, sane sound; the CV ports move it; block-size independent. */
void sweep(ModuleType t, const char* param, std::vector<ParamValue> values, std::vector<const char*> cvPorts)
{
    const Render base = run(t, {});
    sane(base);
    CHECK(rmsAll(base.left) > 0.005);
    for (const ParamValue& v : values)
    {
        const Render r = run(t, { { param, v } });
        sane(r);
        CHECK(r.left != base.left);
    }
    for (const char* port : cvPorts)
    {
        CAPTURE(port);
        const Render r = run(t, {}, { cable("m1", "lfo", "out", "t", port) });
        sane(r);
        CHECK(r.left != base.left);
    }
    CHECK(sameStart(base, run(t, {}, {}, "out", 64)));
}
} // namespace

TEST_CASE("DUALFILTER: shapes, poles, serial / parallel, LINK, the modulator waves, SYNC, CV / MOD CV, LFO out")
{
    sweep(ModuleType::dualfilter, "shape1", { std::string("bp"), std::string("hp"), std::string("notch") }, { "cut" });
    for (auto params : { std::vector<std::pair<std::string, ParamValue>> { { "par", true } }, { { "pole1", true } }, { { "link", true } },
                         { { "analog", true }, { "res1", 1.0 } }, { { "drive", 1.0 } } })
    {
        const Render r = run(ModuleType::dualfilter, params);
        sane(r);
        CHECK(r.left != run(ModuleType::dualfilter, {}).left);
    }
    for (const char* w : { "sine", "tri", "sawup", "sawdown", "square", "sh", "env" })
    {
        CAPTURE(w);
        const Render r = run(ModuleType::dualfilter, { { "mod", 0.5 }, { "wave", std::string(w) } });
        sane(r);
        CHECK(r.left != run(ModuleType::dualfilter, {}).left);
    }
    CHECK(run(ModuleType::dualfilter, { { "mod", 0.5 }, { "sync", true } }).left != run(ModuleType::dualfilter, { { "mod", 0.5 } }).left);
    CHECK(run(ModuleType::dualfilter, { { "mod", 0.3 } }, { cable("m1", "lfo", "out", "t", "modcv") }).left != run(ModuleType::dualfilter, { { "mod", 0.3 } }).left);
    CHECK(rmsAll(run(ModuleType::dualfilter, {}, {}, "lfo").left) == 0); // (a mod out cabled to the output plays nothing)
}

TEST_CASE("MORPHFILTER: frames, MORPH / FREQ CV")
{
    sweep(ModuleType::morphfilter, "frame", { std::string("io"), std::string("phaser"), std::string("comb"), std::string("sweep"), std::string("talkbox"),
                                              std::string("metal"), std::string("dub") },
          { "morphcv", "freqcv" });
    CHECK(run(ModuleType::morphfilter, { { "morph", 1.0 } }).left != run(ModuleType::morphfilter, {}).left);
}

TEST_CASE("MORPHXY: sets, X / Y, SPREAD makes L and R differ, IN R")
{
    sweep(ModuleType::morphxy, "set", { 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0 }, { "xcv", "ycv", "freqcv" });
    const Render wide = run(ModuleType::morphxy, { { "spread", 1.0 } });
    CHECK(wide.left != wide.right);
    CHECK(run(ModuleType::morphxy, {}, { cable("a3", "v2", "out", "t", "inr") }).right != run(ModuleType::morphxy, {}).right);
}

TEST_CASE("SIEVE: notch / peak / phaser, spacing, count, the sweep, feedback stays bounded, stereo")
{
    sweep(ModuleType::sieve, "mode", { std::string("peak"), std::string("phaser") }, { "freqcv", "spacecv", "morphcv" });
    for (auto params : { std::vector<std::pair<std::string, ParamValue>> { { "spacing", 0.0 } }, { { "count", 10.0 } }, { { "ssweep", 1.0 } },
                         { { "fdbk", 1.0 } }, { { "fdbk", -1.0 }, { "mode", std::string("peak") } }, { { "smorph", 1.0 } } })
    {
        const Render r = run(ModuleType::sieve, params);
        sane(r);
        CHECK(r.left != run(ModuleType::sieve, {}).left);
    }
    const Render wide = run(ModuleType::sieve, { { "spread", 1.0 }, { "ssweep", 0.5 } });
    CHECK(wide.left != wide.right);
}

TEST_CASE("XMOD: every ALGO (and between them), OSC, V/OCT, CVs, AUX")
{
    auto withMod = [](std::vector<std::pair<std::string, ParamValue>> params, std::vector<CableSnapshot> extra = {}, const std::string& out = "out") {
        extra.push_back(cable("a3", "v2", "out", "t", "mod"));
        return run(ModuleType::xmod, std::move(params), std::move(extra), out);
    };
    const Render a0 = withMod({});
    sane(a0);
    for (double a : { 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 2.5, 6.5 })
    {
        CAPTURE(a);
        const Render r = withMod({ { "algo", a } });
        sane(r);
        CHECK(r.left != a0.left);
        CHECK(rmsAll(r.left) > 0.001);
    }
    for (double o : { 1.0, 2.0, 3.0 }) CHECK(withMod({ { "osc", o } }).left != a0.left);
    for (const char* port : { "algocv", "timbcv", "lvl1cv", "lvl2cv" })
    {
        CAPTURE(port);
        CHECK(withMod({ { "algo", 2.0 } }, { cable("m1", "lfo", "out", "t", port) }).left != withMod({ { "algo", 2.0 } }).left);
    }
    CHECK(rmsAll(withMod({}, {}, "aux").left) > 0.01);
    // V/OCT retunes the built-in oscillator
    {
        PatchSnapshot s;
        s.bpm = 128;
        s.modules = { modClock(), sequencerModule(notePattern({ 0, 4 })), mod("t", ModuleType::xmod, { { "osc", 1.0 } }), outputModule() };
        s.cables = { cable("c1", "clk", "out", "seq", "clk"), cable("a2", "t", "out", "out", "in") };
        const Render plain = renderLive(s, 1.0, 9, 256);
        s.cables.push_back(cable("n1", "seq", "nout", "t", "voct"));
        CHECK(renderLive(s, 1.0, 9, 256).left != plain.left);
    }
    // the vocoders are block-size independent too
    {
        auto voc = [](int block) {
            PatchSnapshot s;
            s.bpm = 128;
            s.modules = { mod("vco", ModuleType::vco, { { "wave", std::string("saw") } }), mod("v2", ModuleType::vco, { { "wave", std::string("square") }, { "coarse", 7.0 } }),
                          mod("t", ModuleType::xmod, { { "algo", 7.5 } }), outputModule() };
            s.cables = { cable("a1", "vco", "out", "t", "in"), cable("a3", "v2", "out", "t", "mod"), cable("a2", "t", "out", "out", "in") };
            return renderLive(s, 1.5, 9, block);
        };
        CHECK(sameStart(voc(256), voc(64)));
    }
}
