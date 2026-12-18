// Drum sequencer -> separate drum voice modules (kick / snare / clap / hat / perc) -> mixer.
#include "ModularUtil.h"
#include "modules/Drums.h"
#include "phase/Semantics.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstring>

using namespace phase;
using namespace phase::test;

namespace
{
bool hasBadSamples(const std::vector<float>& x)
{
    for (float v : x)
        if (!std::isfinite(v) || std::fpclassify(v) == FP_SUBNORMAL) return true;
    return false;
}

/** One voice alone: drumseq lane `port` -> voice -> output. */
PatchSnapshot single(ModuleType t, const char* port, const DrumPattern& p, const std::string& hatMode = "closed")
{
    PatchSnapshot s;
    s.bpm = 128;
    s.modules = { modClock(), drumseqModule(p), voiceModule(t, "v", hatMode), outputModule() };
    s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("g1", "dsq", port, "v", "trig"),
                 cable("a1", "v", "out", "out", "in") };
    return s;
}
} // namespace

TEST_CASE("Drum voices: each voice renders non-silent from its drumseq row, no NaN / denormals")
{
    struct Case { ModuleType t; const char* port; const char* hat; };
    for (const Case& c : { Case { ModuleType::kick, "bd", "closed" }, Case { ModuleType::snare, "sd", "closed" },
                           Case { ModuleType::clap, "cp", "closed" }, Case { ModuleType::hat, "ch", "closed" },
                           Case { ModuleType::hat, "oh", "open" }, Case { ModuleType::perc, "pc", "closed" } })
    {
        CAPTURE(c.port);
        const Render r = renderLive(single(c.t, c.port, modularPattern(), c.hat), 4.0, 9);
        CHECK_FALSE(hasBadSamples(r.left));
        CHECK(rms(r.left, 0, r.left.size()) > 0.002);
        float pk = 0;
        for (float v : r.left) pk = std::max(pk, std::fabs(v));
        CHECK(pk > 0.05f);
    }
    // an unpatched voice is silent
    PatchSnapshot s = single(ModuleType::kick, "bd", modularPattern());
    s.cables.erase(s.cables.begin() + 1);
    const Render r = renderLive(s, 2.0, 9);
    CHECK(rms(r.left, 0, r.left.size()) == 0);
}

TEST_CASE("Drumseq rows route to the right voices; trigger times match the pattern steps within 1 ms (groove 0)")
{
    const PatchSnapshot s = drumRackPatch(modularPattern());
    const double dur = stepDur(128);
    const int bars = 4;
    const Render r = renderLive(s, bars * 16 * dur + 0.3, 21);
    CHECK_FALSE(hasBadSamples(r.left));
    CHECK(rms(r.left, 0, r.left.size()) > 0.02);
    const DrumPattern p = modularPattern();
    struct Row { const char* id; int lane; };
    for (const Row& row : { Row { "kck", kKick }, Row { "snr", kSnare }, Row { "clp", kClap }, Row { "hhc", kChh },
                            Row { "hho", kOhh }, Row { "prc", kPerc } })
    {
        CAPTURE(row.id);
        const uint32_t h = handleIn(s, row.id);
        std::vector<int64_t> expect;
        for (int64_t g = 0; g < bars * 16; ++g)
            if (p.lanes[(size_t) row.lane].w[(size_t) (g % 16)] > 0) expect.push_back(g);
        std::vector<int64_t> got;
        for (const NoteAt& n : r.notes)
        {
            if (n.note.sourceHandle != h) continue;
            CHECK(n.note.midi == kDrumMidi[row.lane]); // the voice plays its own lane, whatever row feeds it
            const double t = noteTime(r, n);
            const auto k = (int64_t) std::llround((t - r.startTime) / dur);
            CHECK(std::fabs(t - (r.startTime + (double) k * dur)) <= 0.001);
            if (k < bars * 16) got.push_back(k);
        }
        CHECK(got == expect);
    }
    // the drumseq itself makes no NoteOut / audio of its own
    const uint32_t dsq = handleIn(s, "dsq");
    for (const NoteAt& n : r.notes) CHECK(n.note.sourceHandle != dsq);
}

TEST_CASE("Drumseq: kick onset lands on the beat (kick shaper latency as the drum machine)")
{
    const PatchSnapshot s = single(ModuleType::kick, "bd", pattern(16, { { kKick, { 0, 4, 8, 12 } } }));
    const Render r = renderLive(s, 2 * 16 * stepDur(128) + 0.3, 3);
    const double beat = 4 * stepDur(128);
    int found = 0;
    for (int k = 0; k < 8; ++k)
    {
        const double T = r.startTime + k * beat;
        const auto a = (size_t) ((T - 0.005) * r.sr), b = (size_t) ((T + 0.005) * r.sr);
        CHECK(rms(r.left, (size_t) ((T - 0.05) * r.sr), a) < 0.01);
        for (size_t i = a; i < b; ++i)
            if (std::fabs(r.left[i]) > 0.01f)
            {
                CHECK(std::fabs((double) i / r.sr - (T + dsp::Oversampler2x::kChromium2x / r.sr)) <= 0.001);
                ++found;
                break;
            }
    }
    CHECK(found == 8);
}

TEST_CASE("Drumseq + voices: same seed -> byte-identical; different seed differs; block size independent")
{
    PatchSnapshot s = drumRackPatch(fourOnFloor());
    setParam(s.modules[1], "density", 0.6);
    setParam(s.modules[1], "prob", 0.4);
    setParam(s.modules[1], "variation", 0.8);
    s.groove = 0.5;
    const Render a = renderLive(s, 6.0, 42, 256);
    const Render b = renderLive(s, 6.0, 42, 256);
    const Render c = renderLive(s, 6.0, 43, 256);
    const Render d = renderLive(s, 6.0, 42, 64);
    const Render e = renderLive(s, 6.0, 42, 480);
    REQUIRE(a.left.size() == b.left.size());
    CHECK(std::memcmp(a.left.data(), b.left.data(), a.left.size() * sizeof(float)) == 0);
    CHECK(a.left != c.left);
    size_t n = std::min(a.left.size(), d.left.size());
    CHECK(std::memcmp(a.left.data(), d.left.data(), n * sizeof(float)) == 0);
    n = std::min(a.left.size(), e.left.size());
    CHECK(std::memcmp(a.left.data(), e.left.data(), n * sizeof(float)) == 0);
    CHECK(rms(a.left, 0, a.left.size()) > 0.02);
}

TEST_CASE("Drum voices: knob params reach the voice (kick tune / hat mode)")
{
    const DrumPattern p = pattern(16, { { kKick, { 0, 4, 8, 12 } }, { kChh, { 2, 6, 10, 14 } } });
    PatchSnapshot lo = single(ModuleType::kick, "bd", p), hi = lo;
    setParam(hi.modules[2], "tune", 90.0);
    const Render a = renderLive(lo, 2.0, 4), b = renderLive(hi, 2.0, 4);
    CHECK(a.left != b.left);
    // hat in open mode plays the open-hat lane (midi 46) from the closed-hat row
    const PatchSnapshot oh = single(ModuleType::hat, "ch", p, "open");
    const Render r = renderLive(oh, 2.0, 4);
    REQUIRE(!r.notes.empty());
    for (const NoteAt& n : r.notes) CHECK(n.note.midi == 46);
}
