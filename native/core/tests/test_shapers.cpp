// Filters & shapers: RAWVCF, LPG, MULTIFOLD, CARVE.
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
double rmsRange(const std::vector<float>& x, size_t a, size_t b)
{
    double s = 0;
    for (size_t i = a; i < b && i < x.size(); ++i) s += (double) x[i] * x[i];
    return std::sqrt(s / std::max<size_t>(1, b - a));
}
double rmsAll(const Render& r) { return rmsRange(r.left, 2400, r.left.size()); }
/** clock + drumseq (BD on the beats) + a saw VCO through `t`; `patch` adds the module's own cables. */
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
    return renderLive(s, 2.0, 9, block);
}
void sane(const Render& r)
{
    for (float v : r.left) REQUIRE(std::isfinite(v));
    for (float v : r.left) REQUIRE(std::abs(v) < 2.0f);
}
bool sameStart(const Render& a, const Render& b, size_t n = 96000)
{
    REQUIRE(a.left.size() >= n);
    REQUIRE(b.left.size() >= n);
    for (size_t i = 0; i < n; ++i)
        if (a.left[i] != b.left[i]) return false;
    return true;
}
} // namespace

TEST_CASE("RAWVCF: low-pass and band-pass, CV moves the cutoff, it whistles at full RES, bounded")
{
    const Render lp = run(ModuleType::rawvcf, {}), bp = run(ModuleType::rawvcf, { { "mode", std::string("bp") } });
    sane(lp), sane(bp);
    CHECK(rmsAll(lp) > 0.01);
    CHECK(lp.left != bp.left);
    CHECK(lp.left != run(ModuleType::rawvcf, {}, { cable("m1", "lfo", "out", "t", "cut") }).left);
    // full RES on silence-ish input still rings but stays bounded
    const Render ring = run(ModuleType::rawvcf, { { "res", 1.0 }, { "drive", 1.0 }, { "analog", true } });
    sane(ring);
    CHECK(sameStart(lp, run(ModuleType::rawvcf, {}, {}, "out", 64)));
}

TEST_CASE("LPG: silent until pinged (OFFSET 0), each TRIG opens it, CV holds it open, OFFSET keeps it a little open")
{
    const Render closed = run(ModuleType::lpg, {});
    CHECK(rmsAll(closed) < 1e-4);
    const Render pinged = run(ModuleType::lpg, {}, { cable("g1", "dsq", "bd", "t", "trig") });
    sane(pinged);
    CHECK(rmsAll(pinged) > 0.01);
    const Render held = run(ModuleType::lpg, {}, { cable("m1", "lfo", "out", "t", "lpgcv") });
    CHECK(rmsAll(held) > 0.01);
    CHECK(rmsAll(run(ModuleType::lpg, { { "offset", 0.5 } })) > 0.01);
    // slower RESP rings longer: more energy
    CHECK(rmsAll(run(ModuleType::lpg, { { "resp", 1.0 } }, { cable("g1", "dsq", "bd", "t", "trig") })) > rmsAll(pinged));
    for (const char* m : { "vca", "lp" })
        CHECK(run(ModuleType::lpg, { { "mode", std::string(m) } }, { cable("g1", "dsq", "bd", "t", "trig") }).left != pinged.left);
    CHECK(sameStart(pinged, run(ModuleType::lpg, {}, { cable("g1", "dsq", "bd", "t", "trig") }, "out", 64)));
}

TEST_CASE("MULTIFOLD: OUT A / B / C, IN 2 feeds the B folder, CV moves the folds")
{
    const Render a = run(ModuleType::multifold, {}), b = run(ModuleType::multifold, {}, {}, "outb"), c = run(ModuleType::multifold, {}, {}, "outc");
    sane(a), sane(b), sane(c);
    CHECK(rmsAll(a) > 0.05);
    CHECK(rmsAll(b) > 0.05);
    CHECK(rmsAll(c) > 0.01);
    CHECK(a.left != b.left);
    CHECK(b.left != run(ModuleType::multifold, {}, { cable("a3", "v2", "out", "t", "in2") }, "outb").left);
    CHECK(a.left != run(ModuleType::multifold, {}, { cable("m1", "lfo", "out", "t", "mfcv") }).left);
    CHECK(a.left != run(ModuleType::multifold, { { "analog", true } }).left);
}

TEST_CASE("CARVE: a TRIG fires the envelope (filter + VCA), THRESH fires it from the input, GATE holds, ENV out")
{
    const Render none = run(ModuleType::carve, {});
    CHECK(rmsAll(none) < 1e-3); // VCA 1: closed between hits, no hits
    const Render hit = run(ModuleType::carve, {}, { cable("g1", "dsq", "bd", "t", "trig") });
    sane(hit);
    CHECK(rmsAll(hit) > 0.01);
    CHECK(rmsAll(run(ModuleType::carve, { { "thresh", 0.3 } })) > 0.01); // the saw is above THRESH: it fires itself
    CHECK(rmsAll(run(ModuleType::carve, { { "gate", true }, { "decay", 0.05 } }, { cable("g1", "dsq", "bd", "t", "trig") })) > 0.001);
    for (const char* f : { "bp", "hp" })
        CHECK(run(ModuleType::carve, { { "filter", std::string(f) } }, { cable("g1", "dsq", "bd", "t", "trig") }).left != hit.left);
    // ENV into a VCA
    {
        PatchSnapshot s;
        s.bpm = 128;
        s.modules = { modClock(), drumseqModule(modularPattern()), mod("vco", ModuleType::vco), mod("t", ModuleType::carve), mod("vca", ModuleType::vca),
                      mod("sink", ModuleType::mixer, { { "level1", 0.0 } }), outputModule() };
        s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("g1", "dsq", "bd", "t", "trig"), cable("a1", "vco", "out", "t", "in"),
                     cable("a2", "t", "out", "sink", "in1"), cable("a3", "vco", "out", "vca", "in"), cable("m1", "t", "env", "vca", "amp"),
                     cable("a4", "vca", "out", "sink", "in2"), cable("a5", "sink", "out", "out", "in") };
        CHECK(rmsAll(renderLive(s, 2.0, 9, 256)) > 0.01);
    }
    CHECK(hit.left != run(ModuleType::carve, {}, { cable("g1", "dsq", "bd", "t", "trig"), cable("m1", "lfo", "out", "t", "cutin") }).left);
    CHECK(sameStart(hit, run(ModuleType::carve, {}, { cable("g1", "dsq", "bd", "t", "trig") }, "out", 64)));
}
