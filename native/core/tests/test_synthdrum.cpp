// Synth drum voices (hard kick, deep kick, analog snare, analog clap, metal, FM drum) played from a drumseq row.
#include "ModularUtil.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace phase;
using namespace phase::test;

namespace
{
PatchSnapshot synthDrum(ModuleType t, const std::string& metalMode = "closed")
{
    ModuleSnapshot v;
    v.id = "v";
    v.type = t;
    if (t == ModuleType::metal) v.params = { { "metalMode", metalMode } }; // the other knobs use their defaults
    PatchSnapshot s;
    s.bpm = 128;
    s.modules = { modClock(), drumseqModule(modularPattern()), v, outputModule() };
    s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("g1", "dsq", "bd", "v", "trig"), cable("a1", "v", "out", "out", "in") };
    return s;
}
float peak(const std::vector<float>& x)
{
    float p = 0;
    for (float v : x) p = std::max(p, std::fabs(v));
    return p;
}
} // namespace

TEST_CASE("Synth drums: every kind renders audible, finite, bounded audio from its trigger, the same at any block size")
{
    struct Case { ModuleType t; const char* mode; };
    for (const Case& c : { Case { ModuleType::hardkick, "" }, Case { ModuleType::deepkick, "" }, Case { ModuleType::asnare, "" },
                           Case { ModuleType::aclap, "" }, Case { ModuleType::metal, "closed" }, Case { ModuleType::metal, "open" },
                           Case { ModuleType::metal, "ride" }, Case { ModuleType::metal, "crash" }, Case { ModuleType::fmdrum, "" } })
    {
        CAPTURE((int) c.t);
        CAPTURE(c.mode);
        const PatchSnapshot s = synthDrum(c.t, c.mode);
        const Render r = renderLive(s, 3.0, 9, 256);
        for (float v : r.left) REQUIRE(std::isfinite(v));
        CHECK(rms(r.left, 0, r.left.size()) > 0.002);
        CHECK(peak(r.left) > 0.05f);
        CHECK(peak(r.left) < 1.5f);
        // hits start on their sample, not on a block boundary (renders are rounded up to whole blocks: compare 3 s)
        const Render small = renderLive(s, 3.0, 9, 64);
        REQUIRE(small.left.size() >= 144000);
        REQUIRE(r.left.size() >= 144000);
        bool same = true;
        for (size_t i = 0; i < 144000 && same; ++i) same = small.left[i] == r.left[i];
        CHECK(same);
    }
    // unpatched: silent
    PatchSnapshot s = synthDrum(ModuleType::hardkick);
    s.cables.erase(s.cables.begin() + 1);
    CHECK(rms(renderLive(s, 1.0, 9, 256).left, 0, 48000) == 0);
}

TEST_CASE("Synth drums: the kick knobs do what they say (lower pitch -> more energy below 60 Hz)")
{
    auto kick = [](double pitch) {
        PatchSnapshot s = synthDrum(ModuleType::deepkick);
        for (auto& m : s.modules)
            if (m.id == "v") m.params = { { "tune", pitch }, { "sweep", 0.0 }, { "click", 0.0 }, { "drive", 0.0 } };
        return renderLive(s, 2.0, 9, 256);
    };
    // count zero crossings: a lower tuned kick crosses zero less often
    auto crossings = [](const std::vector<float>& x) {
        int n = 0;
        for (size_t i = 1; i < x.size(); ++i) n += (x[i - 1] < 0) != (x[i] < 0);
        return n;
    };
    CHECK(crossings(kick(35).left) < crossings(kick(65).left));
}

