// VCO, ADSR and VCA: a hand-patched synth voice (sequencer -> VCO -> VCA <- ADSR) and the parts on their own.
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
/** clock -> sequencer: NOTE -> VCO -> VCA -> output, GATE -> ADSR -> VCA CV (when `env`). */
PatchSnapshot voice(bool env, const std::string& wave = "saw")
{
    PatchSnapshot s;
    s.bpm = 120;
    s.modules = { modClock(), sequencerModule(notePattern({ 0, 2, 4, 5 })), mod("vco", ModuleType::vco, { { "wave", wave } }),
                  mod("vca", ModuleType::vca), mod("env", ModuleType::adsr, { { "attack", 0.005 }, { "decay", 0.05 }, { "sustain", 0.0 }, { "release", 0.02 } }),
                  outputModule() };
    s.cables = { cable("c1", "clk", "out", "seq", "clk"), cable("n1", "seq", "nout", "vco", "note"), cable("a1", "vco", "out", "vca", "in"),
                 cable("a2", "vca", "out", "out", "in") };
    if (env) s.cables.push_back(cable("g1", "seq", "gate", "env", "gate")), s.cables.push_back(cable("m1", "env", "out", "vca", "amp"));
    return s;
}
double rmsRange(const std::vector<float>& x, size_t a, size_t b)
{
    double s = 0;
    for (size_t i = a; i < b && i < x.size(); ++i) s += (double) x[i] * x[i];
    return std::sqrt(s / std::max<size_t>(1, b - a));
}
} // namespace

TEST_CASE("VCO: without a note cable it holds C3 + COARSE, and the wave knob picks the shape")
{
    auto tone = [](const std::string& wave, double coarse) {
        PatchSnapshot s;
        s.bpm = 120;
        s.modules = { mod("vco", ModuleType::vco, { { "wave", wave }, { "coarse", coarse } }), outputModule() };
        s.cables = { cable("a1", "vco", "out", "out", "in") };
        return renderLive(s, 1.0, 3, 256);
    };
    auto crossings = [](const std::vector<float>& x, size_t a, size_t b) {
        int n = 0;
        for (size_t i = a + 1; i < b; ++i) n += (x[i - 1] < 0) != (x[i] < 0);
        return n;
    };
    const Render c3 = tone("sine", 0), c4 = tone("sine", 12);
    // 0.5 s of a 130.8 Hz sine crosses zero about 131 times
    CHECK(std::abs(crossings(c3.left, 24000, 48000) - 131) <= 3);
    CHECK(std::abs(crossings(c4.left, 24000, 48000) - 262) <= 4);
    for (const char* w : { "sine", "triangle", "saw", "square" })
    {
        CAPTURE(w);
        const Render r = tone(w, 0);
        for (float v : r.left) REQUIRE(std::isfinite(v));
        CHECK(rmsRange(r.left, 4800, 48000) > 0.1);
    }
}

TEST_CASE("VCO + ADSR + VCA: the envelope opens on each gate and closes between notes")
{
    const Render open = renderLive(voice(false), 2.0, 3, 256), shaped = renderLive(voice(true), 2.0, 3, 256);
    for (float v : shaped.left) REQUIRE(std::isfinite(v));
    const double full = rmsRange(open.left, 4800, 96000), env = rmsRange(shaped.left, 4800, 96000);
    CHECK(full > 0.05);
    CHECK(env > 0.005);
    CHECK(env < 0.8 * full); // a short plucky envelope (sustain 0) lets less through than the open VCA
    // somewhere between two notes the shaped voice is (nearly) silent: look for a quiet 5 ms window
    double quietest = 1;
    for (size_t a = 4800; a + 240 < 96000; a += 120) quietest = std::min(quietest, rmsRange(shaped.left, a, a + 240));
    CHECK(quietest < 0.002);
}

TEST_CASE("VCA: LEVEL scales the audio; with nothing on CV it passes at LEVEL")
{
    auto vca = [](double level) {
        PatchSnapshot s = voice(false);
        for (auto& m : s.modules)
            if (m.id == "vca") m.params = { { "level", level } };
        return renderLive(s, 1.0, 3, 256);
    };
    const double half = rmsRange(vca(0.5).left, 4800, 48000), full = rmsRange(vca(1).left, 4800, 48000);
    CHECK(half == doctest::Approx(full * 0.5).epsilon(0.02));
}

TEST_CASE("VCO: the SIN / TRI / SAW / SQR outputs carry each wave, and match OUT for the same WAVE sample for sample")
{
    auto from = [](const std::string& port, const std::string& wave) {
        PatchSnapshot s;
        s.bpm = 120;
        s.modules = { mod("vco", ModuleType::vco, { { "wave", wave } }), outputModule() };
        s.cables = { cable("a1", "vco", port, "out", "in") };
        return renderLive(s, 0.5, 3, 256);
    };
    const char* ports[] = { "sin", "tri", "saw", "sqr" };
    const char* waves[] = { "sine", "triangle", "saw", "square" };
    std::vector<std::vector<float>> got;
    for (int k = 0; k < 4; ++k)
    {
        CAPTURE(ports[k]);
        const Render tap = from(ports[k], "sine"), out = from("out", waves[k]);
        CHECK(rmsRange(tap.left, 2400, 24000) > 0.1);
        CHECK(tap.left == out.left);
        got.push_back(tap.left);
    }
    for (int a = 0; a < 4; ++a)
        for (int b = a + 1; b < 4; ++b) CHECK(got[a] != got[b]);
    // two outputs of one VCO into a mixer: both play
    PatchSnapshot s;
    s.bpm = 120;
    s.modules = { mod("vco", ModuleType::vco), mixerModule("mix", { 1, 1 }, 1), outputModule() };
    s.cables = { cable("a1", "vco", "sin", "mix", "in1"), cable("a2", "vco", "sqr", "mix", "in2"), cable("a3", "mix", "out", "out", "in") };
    const Render both = renderLive(s, 0.5, 3, 256);
    CHECK(rmsRange(both.left, 2400, 24000) > rmsRange(from("sin", "saw").left, 2400, 24000));
}
