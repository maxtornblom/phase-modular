// Jacks added to modules that were there: COMPRESSOR SC, ACID ACC and SLIDE, VCO SUB, EUCLID ACC.
#include "ModularUtil.h"
#include "phase/Semantics.h"

#include <doctest/doctest.h>

#include <algorithm>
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
Render play(std::vector<ModuleSnapshot> modules, std::vector<CableSnapshot> cables, double seconds = 1.0, int block = 256)
{
    PatchSnapshot s;
    s.bpm = 120;
    s.modules = std::move(modules);
    s.modules.push_back(outputModule());
    s.cables = std::move(cables);
    return renderLive(s, seconds, 3, block);
}
double loud(const Render& r) { return rms(r.left, r.left.size() / 4, r.left.size()); }
bool same(const Render& a, const Render& b)
{
    const size_t n = std::min(a.left.size(), b.left.size()); // (a render ends with its last whole block)
    if (n + 256 < std::max(a.left.size(), b.left.size())) return false;
    for (size_t i = 0; i < n; ++i) if (a.left[i] != b.left[i] || a.right[i] != b.right[i]) return false;
    return true;
}
int rises(const Render& r)
{
    int n = 0;
    for (size_t i = r.left.size() / 2; i < r.left.size(); ++i) n += r.left[i - 1] <= 0 && r.left[i] > 0;
    return n;
}
const std::string kSine = "sine";
} // namespace

TEST_CASE("COMPRESSOR SC: another sound decides how far it turns down, mono and stereo")
{
    for (const std::string stereo : { "mono", "stereo" })
    {
        CAPTURE(stereo);
        auto run = [&](double keyLevel, bool patched, int block = 256) {
            std::vector<CableSnapshot> c { cable("1", "tone", "out", "comp", "in"), cable("2", "comp", "out", "out", "in") };
            if (patched) c.push_back(cable("3", "key", "out", "comp", "sc"));
            return play({ mod("tone", ModuleType::vco, { { "wave", kSine }, { "level", 0.2 } }), mod("key", ModuleType::noise, { { "level", keyLevel } }),
                          mod("comp", ModuleType::compressor, { { "threshold", -30.0 }, { "ratio", 20.0 }, { "attack", 0.001 }, { "makeup", 0.0 }, { "stereo", stereo } }) }, c, 1.0, block);
        };
        const double open = loud(run(0, true)), pushed = loud(run(1, true)), alone = loud(run(1, false));
        REQUIRE(alone > 0.001);
        CHECK(pushed < 0.4 * open); // a loud key turns the tone down
        CHECK(open > alone);        // with a silent key the tone does not turn itself down
        CHECK(same(run(1, true, 256), run(1, true, 64)));
    }
    CHECK(cableIsValid(ModuleType::kick, "out", ModuleType::compressor, "sc"));
}

TEST_CASE("VCO SUB: an octave under the wave, with the pitch")
{
    auto run = [](const std::string& port, double coarse) {
        return play({ mod("v", ModuleType::vco, { { "wave", std::string("saw") }, { "coarse", coarse } }) }, { cable("1", "v", port, "out", "in") });
    };
    for (const double coarse : { 0.0, 12.0, 19.0 })
    {
        CAPTURE(coarse);
        const int wave = rises(run("sqr", coarse)), sub = rises(run("subout", coarse));
        REQUIRE(wave > 20);
        CHECK(std::abs(wave - 2 * sub) <= 2);
        CHECK(loud(run("subout", coarse)) == doctest::Approx(loud(run("sqr", coarse))).epsilon(0.1));
    }
}

TEST_CASE("EUCLID ACC: once a round, on the first hit")
{
    auto hits = [](const std::string& port, double rotate) {
        const Render r = play({ clockModule("clk", "1"), mod("e", ModuleType::euclid, { { "steps", 8.0 }, { "pulses", 3.0 }, { "rotate", rotate } }), mod("k", ModuleType::kick) },
                              { cable("1", "clk", "s16", "e", "clk"), cable("2", "e", port, "k", "trig"), cable("3", "k", "out", "out", "in") }, 4.0);
        std::vector<double> t;
        for (size_t i = 0; i < r.activity.size(); ++i) if (r.activityIds[i] == "k") t.push_back(r.activity[i].time);
        return t;
    };
    for (const double rotate : { 0.0, 2.0, 5.0 })
    {
        CAPTURE(rotate);
        const auto all = hits("hit", rotate), acc = hits("acc", rotate);
        REQUIRE(acc.size() >= 3);
        CHECK(std::abs((double) all.size() - 3.0 * (double) acc.size()) <= 2);
        for (double a : acc) CHECK(std::any_of(all.begin(), all.end(), [&](double t) { return std::abs(t - a) < 1e-9; }));
        for (size_t i = 1; i < acc.size(); ++i) CHECK(acc[i] - acc[i - 1] == doctest::Approx(1.0).epsilon(0.01)); // 8 sixteenths at 120
    }
}

TEST_CASE("ACID ACC and SLIDE: gates accent and slide its notes, whichever arrives first; unused they change nothing")
{
    auto run = [](const std::vector<std::pair<std::string, std::string>>& marks, double prob = 1, int block = 256, bool marksFirst = false) {
        std::vector<CableSnapshot> c { cable("1", "clk", "s16", "e", "clk"), cable("2", "clk", "s16", "f", "clk"), cable("3", "e", "hit", "a", "gate"), cable("4", "a", "out", "out", "in") };
        int n = 5;
        for (const auto& [from, to] : marks)
        {
            const CableSnapshot x = cable(std::to_string(n++), "f", from, "a", to);
            if (marksFirst) c.insert(c.begin(), x);
            else c.push_back(x);
        }
        ModuleSnapshot e = mod("e", ModuleType::euclid, { { "steps", 8.0 }, { "pulses", 5.0 } }), f = mod("f", ModuleType::euclid, { { "steps", 8.0 }, { "pulses", 5.0 }, { "prob", prob } });
        std::vector<ModuleSnapshot> m { clockModule("clk", "1"), e, f, mod("a", ModuleType::acid, { { "accent", 1.0 }, { "cutoff", 300.0 } }) };
        if (marksFirst) std::swap(m[1], m[2]);
        return play(m, c, 3.0, block);
    };
    const Render plain = run({});
    REQUIRE(loud(plain) > 0.005);
    CHECK(same(plain, run({ { "acc", "acc" }, { "hit", "slide" } }, 0))); // patched, but no gate comes
    const Render some = run({ { "acc", "acc" } }), all = run({ { "hit", "acc" } }), slid = run({ { "hit", "slide" } });
    CHECK_FALSE(same(plain, some));
    CHECK_FALSE(same(some, all));
    CHECK_FALSE(same(plain, slid));
    CHECK(loud(all) > loud(plain));
    CHECK(same(all, run({ { "hit", "acc" } }, 1, 256, true))); // the accent before its note or after it
    CHECK(same(all, run({ { "hit", "acc" } }, 1, 64)));
    CHECK(same(slid, run({ { "hit", "slide" } }, 1, 64)));
}
