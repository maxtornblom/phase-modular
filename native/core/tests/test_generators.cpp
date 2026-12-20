// EUCLID and RANDOM: clocked gate / note generators.
#include "ModularUtil.h"
#include "modules/Generators.h"

#include <doctest/doctest.h>

#include <cmath>
#include <map>

using namespace phase;
using namespace phase::test;

namespace
{
ModuleSnapshot gen(const std::string& id, ModuleType t, std::vector<std::pair<std::string, ParamValue>> params)
{
    ModuleSnapshot m;
    m.id = id;
    m.type = t;
    m.params = std::move(params);
    return m;
}
/** clock 1/16 -> generator -> (a closed metal hat on its first out, so the rack makes sound). */
PatchSnapshot rack(ModuleSnapshot g, const char* out)
{
    PatchSnapshot s;
    s.bpm = 120;
    ModuleSnapshot hat;
    hat.id = "hat";
    hat.type = ModuleType::metal;
    s.modules = { modClock(), g, hat, outputModule() };
    s.cables = { cable("c1", "clk", "s16", "g", "clk"), cable("g1", "g", out, "hat", "trig"), cable("a1", "hat", "out", "out", "in") };
    return s;
}
} // namespace

TEST_CASE("Euclid: 3 of 8 is the tresillo (steps 0, 3, 6), ROTATE shifts it, PROB thins it")
{
    EuclidParams p;
    p.steps = 8;
    p.pulses = 3;
    std::string a;
    for (int i = 0; i < 8; ++i) a += EuclidState::hit(p, i) ? 'x' : '.';
    CHECK(a == "x..x..x.");
    p.rotate = 1;
    std::string b;
    for (int i = 0; i < 8; ++i) b += EuclidState::hit(p, i) ? 'x' : '.';
    CHECK(b == "..x..x.x");
    p = EuclidParams { 16, 16, 0, 1 };
    for (int i = 0; i < 16; ++i) CHECK(EuclidState::hit(p, i));
    p.pulses = 0;
    for (int i = 0; i < 16; ++i) CHECK_FALSE(EuclidState::hit(p, i));

    // in the engine: 4 s at 120 BPM = 32 sixteenths = 4 cycles of 8 = 12 hits on TRIG
    auto hits = [](double prob) {
        const PatchSnapshot s = rack(gen("g", ModuleType::euclid, { { "steps", 8.0 }, { "pulses", 3.0 }, { "prob", prob } }), "hit");
        const Render r = renderLive(s, 4.0, 5, 256);
        // activity per module: the clock reports its beats (8), the generator and the hat each report every hit
        std::map<uint32_t, int> per;
        for (const auto& a : r.activity) ++per[a.moduleHandle];
        int n = 0;
        for (const auto& [h, c] : per) n = std::max(n, c == 8 ? 0 : c);
        return std::pair<int, double>(n, rms(r.left, 0, r.left.size()));
    };
    const auto full = hits(1);
    CHECK(full.first >= 11);
    CHECK(full.first <= 12); // (the last hit may fall just past the end)
    CHECK(full.second > 0.001);
    CHECK(hits(0.3).first < full.first);
}

TEST_CASE("Random: CHANGE 0 repeats its LENGTH-step line, CHANGE 1 keeps rewriting it; QUANT stays in the scale")
{
    auto notes = [](double change, bool quant) {
        const PatchSnapshot s = rack(gen("g", ModuleType::random, { { "change", change }, { "length", 4.0 }, { "gatePct", 1.0 }, { "range", 1.0 }, { "quant", quant } }), "gate");
        std::vector<int> m;
        for (const auto& n : renderLive(s, 4.0, 5, 256).notes) m.push_back(n.note.midi);
        return m;
    };
    const std::vector<int> fixed = notes(0, true), moving = notes(1, true);
    REQUIRE(fixed.size() >= 24);
    for (size_t i = 4; i < fixed.size(); ++i) CHECK(fixed[i] == fixed[i - 4]);
    int differs = 0;
    for (size_t i = 4; i < moving.size(); ++i) differs += moving[i] != moving[i - 4];
    CHECK(differs > (int) moving.size() / 2);
    // the default test patch is A minor (key 9): every quantized note is in the scale
    const int minor[7] = { 0, 2, 3, 5, 7, 8, 10 };
    for (int m : moving)
    {
        const int pc = ((m - 9) % 12 + 12) % 12;
        CHECK(std::find(std::begin(minor), std::end(minor), pc) != std::end(minor));
    }
}
