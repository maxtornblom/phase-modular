// RESONATOR (16 modes, struck or fed audio) and FRACTURE (particle bursts, stereo).
#include "ModularUtil.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>

using namespace phase;
using namespace phase::test;

namespace
{
ModuleSnapshot mk(const std::string& id, ModuleType t, std::vector<std::pair<std::string, ParamValue>> params)
{
    ModuleSnapshot m;
    m.id = id;
    m.type = t;
    m.params = std::move(params);
    return m;
}
/** clock -> drumseq BD row -> TRIG of `g`; `g` -> output. */
PatchSnapshot struck(ModuleSnapshot g)
{
    PatchSnapshot s;
    s.bpm = 120;
    s.modules = { modClock(), drumseqModule(modularPattern()), std::move(g), outputModule() };
    s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("g1", "dsq", "bd", "g", "trig"), cable("a1", "g", "out", "out", "in") };
    return s;
}
double rmsAt(const std::vector<float>& x, size_t a, size_t b)
{
    double s = 0;
    for (size_t i = a; i < b && i < x.size(); ++i) s += (double) x[i] * x[i];
    return std::sqrt(s / std::max<size_t>(1, b - a));
}
bool sameStart(const Render& a, const Render& b, size_t n)
{
    if (a.left.size() < n || b.left.size() < n) return false;
    for (size_t i = 0; i < n; ++i)
        if (a.left[i] != b.left[i] || a.right[i] != b.right[i]) return false;
    return true;
}
} // namespace

TEST_CASE("Resonator: a strike rings at FREQ (string), longer DECAY rings longer, audio on IN excites it, block-size independent")
{
    auto one = [](double decay, double structure) {
        PatchSnapshot s;
        s.bpm = 120;
        // one strike per 16 steps (2 s at 120 BPM): a drum pattern with a single BD on step 0
        DrumPattern one;
        one.length = 16;
        one.lanes[0].w[0] = 1;
        one.lanes[0].v[0] = 1;
        s.modules = { modClock(), drumseqModule(one), mk("g", ModuleType::resonator, { { "freq", 220.0 }, { "structure", structure }, { "decay", decay }, { "bright", 0.0 } }), outputModule() };
        s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("g1", "dsq", "bd", "g", "trig"), cable("a1", "g", "out", "out", "in") };
        return renderLive(s, 3.0, 2, 256);
    };
    const Render shortR = one(0.3, 0), longR = one(3.0, 0);
    for (float v : longR.left) REQUIRE(std::isfinite(v));
    CHECK(rmsAt(longR.left, 0, 24000) > 0.01);
    CHECK(rmsAt(longR.left, 48000, 72000) > 10 * rmsAt(shortR.left, 48000, 72000)); // still ringing 1 s later
    // the tail of a dark string is its fundamental: 0.5 s of 220 Hz crosses zero about 220 times
    int z = 0;
    for (size_t i = 24001; i < 48000; ++i) z += (longR.left[i - 1] < 0) != (longR.left[i] < 0);
    CHECK(std::abs(z - 220) <= 12);
    // audio in: a noise source through it makes it ring too
    PatchSnapshot fed;
    fed.bpm = 120;
    fed.modules = { mk("n", ModuleType::noise, {}), mk("g", ModuleType::resonator, { { "structure", 0.8 } }), outputModule() };
    fed.cables = { cable("a1", "n", "out", "g", "in"), cable("a2", "g", "out", "out", "in") };
    CHECK(rmsAt(renderLive(fed, 1.0, 2, 256).left, 4800, 48000) > 0.005);
    const PatchSnapshot s = struck(mk("g", ModuleType::resonator, { { "structure", 1.0 } }));
    CHECK(sameStart(renderLive(s, 3.0, 2, 256), renderLive(s, 3.0, 2, 64), 144000));
}

TEST_CASE("Fracture: bursts on each trigger, spread in stereo; INF plays without triggers; every surface bounded")
{
    for (const char* surf : { "clicks", "sticks", "pingpong", "claps", "snaps", "metal", "wood", "glass" })
    {
        CAPTURE(surf);
        const PatchSnapshot s = struck(mk("g", ModuleType::fracture, { { "surface", std::string(surf) }, { "fspread", 1.0 }, { "density", 0.8 } }));
        const Render r = renderLive(s, 3.0, 2, 256);
        float pk = 0;
        for (size_t i = 0; i < r.left.size(); ++i)
        {
            REQUIRE(std::isfinite(r.left[i]));
            pk = std::max({ pk, (float) std::fabs(r.left[i]), (float) std::fabs(r.right[i]) });
        }
        CHECK(rmsAt(r.left, 0, 144000) > 0.001);
        CHECK(pk <= 1.0f);
        CHECK(r.left != r.right); // spread over the stereo field
        CHECK(sameStart(r, renderLive(s, 3.0, 2, 64), 144000));
    }
    PatchSnapshot cloud;
    cloud.bpm = 120;
    cloud.modules = { mk("g", ModuleType::fracture, { { "inf", true }, { "density", 0.7 } }), outputModule() };
    cloud.cables = { cable("a1", "g", "out", "out", "in") };
    CHECK(rmsAt(renderLive(cloud, 2.0, 2, 256).left, 24000, 96000) > 0.001);
}
