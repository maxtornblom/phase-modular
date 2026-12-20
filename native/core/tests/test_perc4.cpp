// PERC4: four FM percussion voices, TRIG 1-4 in, OUT 1-4 (taps) and the soft-limited MIX out.
#include "ModularUtil.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace phase;
using namespace phase::test;

namespace
{
/** drumseq rows -> TRIG 1-4 (`trigs` says which are cabled), `port` of PERC4 -> output. */
PatchSnapshot perc(const std::string& port, std::initializer_list<int> trigs, int vari = 0)
{
    ModuleSnapshot p;
    p.id = "p4";
    p.type = ModuleType::perc4;
    p.params = { { "vari", (double) vari } };
    PatchSnapshot s;
    s.bpm = 120;
    s.modules = { modClock(), drumseqModule(modularPattern()), p, outputModule() };
    s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("a1", "p4", port, "out", "in") };
    const char* rows[4] = { "bd", "sd", "ch", "pc" };
    for (int k : trigs) s.cables.push_back(cable("g" + std::to_string(k), "dsq", rows[k - 1], "p4", "trig" + std::to_string(k)));
    return s;
}
double level(const Render& r) { return rms(r.left, 0, std::min<size_t>(r.left.size(), 144000)); }
} // namespace

TEST_CASE("Perc4: each TRIG plays only its own voice; OUT 1-4 carry the voices, MIX all four, bounded, block-size independent")
{
    // only TRIG 2 cabled: OUT 2 sounds, OUT 1 / 3 / 4 stay silent
    CHECK(level(renderLive(perc("o2", { 2 }), 3.0, 4, 256)) > 0.002);
    for (const char* o : { "o1", "o3", "o4" })
    {
        CAPTURE(o);
        CHECK(level(renderLive(perc(o, { 2 }), 3.0, 4, 256)) == 0);
    }
    // all four cabled: every voice and the mix play
    for (const char* o : { "o1", "o2", "o3", "o4", "out" })
    {
        CAPTURE(o);
        const Render r = renderLive(perc(o, { 1, 2, 3, 4 }), 3.0, 4, 256);
        for (float v : r.left) REQUIRE(std::isfinite(v));
        CHECK(level(r) > 0.002);
        float pk = 0;
        for (float v : r.left) pk = std::max(pk, std::fabs(v));
        CHECK(pk <= 1.0f);
    }
    // every VARI set renders, and hits start on their sample (same 3 s at 64 and 256 frame blocks)
    for (int vari = 0; vari < 8; ++vari)
    {
        CAPTURE(vari);
        const Render a = renderLive(perc("out", { 1, 2, 3, 4 }, vari), 3.0, 4, 256), b = renderLive(perc("out", { 1, 2, 3, 4 }, vari), 3.0, 4, 64);
        CHECK(level(a) > 0.002);
        bool same = a.left.size() >= 144000 && b.left.size() >= 144000;
        for (size_t i = 0; i < 144000 && same; ++i) same = a.left[i] == b.left[i];
        CHECK(same);
    }
}
