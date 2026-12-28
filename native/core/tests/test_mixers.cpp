// The bigger mixers (MIX 8, MIX 16, STEREO MIX share the MIXER's engine) and ONE KNOB.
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
    for (auto& [k, v] : params) setParam(m, k, v);
    return m;
}
struct Wire { std::string from, port, to; };

/** Two sines (a: low, b: an octave up), a wide saw (w: panned hard left) and a mixer. */
Render mixed(ModuleType type, const std::vector<std::pair<std::string, double>>& knobs, const std::vector<Wire>& wires, int block = 256)
{
    PatchSnapshot s;
    s.bpm = 120;
    ModuleSnapshot m = mod("m", type, {});
    for (const auto& [k, v] : knobs) setParam(m, k, v);
    s.modules = { mod("a", ModuleType::vco, { { "wave", std::string("sine") } }), mod("b", ModuleType::vco, { { "wave", std::string("sine") }, { "coarse", 12.0 } }),
                  mod("w", ModuleType::vco, { { "wave", std::string("saw") }, { "pan", -1.0 } }), m, outputModule() };
    int n = 0;
    for (const Wire& w : wires) s.cables.push_back(cable("c" + std::to_string(n++), w.from, w.port, "m", w.to));
    s.cables.push_back(cable("o", "m", "out", "out", "in"));
    return renderLive(s, 0.4, 3, block);
}
double loud(const std::vector<float>& x) { return rms(x, 0, x.size()); }
bool same(const std::vector<float>& a, const std::vector<float>& b, float by = 0)
{
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) if (std::abs(a[i] - b[i]) > by) return false;
    return true;
}
} // namespace

TEST_CASE("MIX 8 and MIX 16: sum like the MIXER, on every channel, at any block size")
{
    const Render six = mixed(ModuleType::mixer, { { "level1", 0.7 }, { "level2", 0.4 } }, { { "a", "out", "in1" }, { "b", "out", "in2" } });
    REQUIRE(loud(six.left) > 0.01);
    CHECK(same(six.left, mixed(ModuleType::mix8, { { "level1", 0.7 }, { "level8", 0.4 } }, { { "a", "out", "in1" }, { "b", "out", "in8" } }).left, 1e-6f));
    CHECK(same(six.left, mixed(ModuleType::mix16, { { "level9", 0.7 }, { "level16", 0.4 } }, { { "a", "out", "in9" }, { "b", "out", "in16" } }).left, 1e-6f));
    for (const ModuleType t : { ModuleType::mix8, ModuleType::mix16 })
    {
        const int last = t == ModuleType::mix8 ? 8 : 16;
        for (int k = 1; k <= last; ++k)
        {
            CAPTURE(k);
            const std::string n = std::to_string(k);
            CHECK(loud(mixed(t, {}, { { "a", "out", "in" + n } }).left) > 0.01);
            CHECK(loud(mixed(t, { { "level" + n, 0 } }, { { "a", "out", "in" + n } }).left) < 1e-6);
            const Render r = mixed(t, { { "pan" + n, 1 } }, { { "a", "out", "in" + n } });
            CHECK(loud(r.left) < 1e-4);
            CHECK(loud(r.right) > 0.01);
        }
        const std::vector<Wire> wires { { "a", "out", "in2" }, { "w", "out", "in" + std::to_string(last) } };
        const Render x = mixed(t, { { "pan2", 0.3 } }, wires, 256), y = mixed(t, { { "pan2", 0.3 } }, wires, 64);
        CHECK(same(x.left, y.left));
        CHECK(same(x.right, y.right));
    }
    CHECK_FALSE(cableIsValid(ModuleType::vco, "out", ModuleType::mix8, "in9"));
    CHECK(cableIsValid(ModuleType::vco, "out", ModuleType::mix16, "in16"));
}

TEST_CASE("STEREO MIX: two cables stay left and right, one goes to both sides, a stereo cable keeps its sides")
{
    const ModuleType t = ModuleType::stereomix;
    const Render onlyA = mixed(t, {}, { { "a", "out", "in1l" } }), onlyB = mixed(t, {}, { { "b", "out", "in1r" } });
    REQUIRE(loud(onlyA.left) > 0.01);
    CHECK(same(onlyA.left, onlyA.right, 1e-6f)); // one cable: both sides
    CHECK(same(onlyB.left, onlyB.right, 1e-6f));
    for (int k = 1; k <= 4; ++k)
    {
        CAPTURE(k);
        const std::string n = std::to_string(k);
        const Render lr = mixed(t, {}, { { "a", "out", "in" + n + "l" }, { "b", "out", "in" + n + "r" } });
        // each side is one sine alone: the same shape as that sine by itself
        const double a = loud(lr.left) / loud(onlyA.left), b = loud(lr.right) / loud(onlyB.right);
        CHECK(a > 0.5);
        CHECK(b > 0.5);
        double errL = 0, errR = 0;
        for (size_t i = 0; i < lr.left.size(); ++i)
        {
            errL = std::max(errL, std::abs(lr.left[i] - a * onlyA.left[i]));
            errR = std::max(errR, std::abs(lr.right[i] - b * onlyB.right[i]));
        }
        CHECK(errL < 1e-3);
        CHECK(errR < 1e-3);
        const Render off = mixed(t, { { "level" + n, 0 } }, { { "a", "out", "in" + n + "l" }, { "b", "out", "in" + n + "r" } });
        CHECK(loud(off.left) + loud(off.right) < 1e-6);
        const Render right = mixed(t, { { "pan" + n, 1 } }, { { "a", "out", "in" + n + "l" }, { "b", "out", "in" + n + "r" } });
        CHECK(loud(right.left) < 1e-4);
        CHECK(loud(right.right) > 0.01);
    }
    const Render wide = mixed(t, {}, { { "w", "out", "in2l" } });
    CHECK(loud(wide.left) > 0.01);
    CHECK(loud(wide.right) < 0.05 * loud(wide.left));
    const std::vector<Wire> all { { "a", "out", "in1l" }, { "b", "out", "in1r" }, { "w", "out", "in3l" } };
    const Render x = mixed(t, { { "pan3", 0.4 } }, all, 256), y = mixed(t, { { "pan3", 0.4 } }, all, 64);
    CHECK(same(x.left, y.left));
    CHECK(same(x.right, y.right));
}

TEST_CASE("ONE KNOB: four outputs by their amounts, a minus closes, CV turns it")
{
    // a VCA opens as far as the output it is patched to says
    auto open = [](const std::string& port, double turn, const std::vector<std::pair<std::string, double>>& knobs = {}, int block = 256, bool cv = false) {
        PatchSnapshot s;
        s.bpm = 120;
        ModuleSnapshot k = mod("k", ModuleType::oneknob, {}), one = mod("k2", ModuleType::oneknob, {});
        setParam(k, "turn", turn);
        setParam(one, "turn", 1.0);
        for (const auto& [id, v] : knobs) setParam(k, id, v);
        s.modules = { mod("a", ModuleType::vco, { { "wave", std::string("sine") } }), mod("v", ModuleType::vca, { { "level", 1.0 } }), k, one, outputModule() };
        s.cables = { cable("1", "a", "out", "v", "in"), cable("2", "k", port, "v", "amp"), cable("3", "v", "out", "out", "in") };
        if (cv) s.cables.push_back(cable("4", "k2", "out", "k", "turncv"));
        return renderLive(s, 0.4, 3, block);
    };
    const double a = loud(open("out", 1).left), b = loud(open("b", 1).left);
    REQUIRE(a > 0.01);
    CHECK(b / a == doctest::Approx(0.5).epsilon(0.03));
    CHECK(loud(open("out", 0.5).left) / a == doctest::Approx(0.5).epsilon(0.03));
    CHECK(loud(open("c", 1).left) < 1e-6);
    CHECK(loud(open("d", 1).left) < 1e-6);
    CHECK(loud(open("d", 1, { { "amtd", 1.0 } }).left) / a == doctest::Approx(1).epsilon(0.03));
    CHECK(loud(open("out", 0).left) < 1e-6);
    CHECK(loud(open("out", 0, { { "lag", 0.0 } }, 256, true).left) / a > 0.9);
    CHECK(same(open("out", 0.7).left, open("out", 0.7, {}, 64).left));
}
