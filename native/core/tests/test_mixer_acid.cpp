// Mixer module (in1..in6 levels + master) and the acid voice (sequencer cv / gate, LFO -> cut).
#include "ModularUtil.h"
#include "phase/Semantics.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace phase;
using namespace phase::test;

namespace
{
float peak(const std::vector<float>& x, size_t a = 0)
{
    float p = 0;
    for (size_t i = a; i < x.size(); ++i) p = std::max(p, std::fabs(x[i]));
    return p;
}
} // namespace

TEST_CASE("Mixer: sums its inputs with level x master (known peak, sample-exact against the solo source)")
{
    PatchSnapshot solo;
    solo.bpm = 128;
    solo.modules = { oscModule("osc", 220, 0.5), outputModule() };
    solo.cables = { cable("a1", "osc", "out", "out", "in") };
    const Render ref = renderLive(solo, 0.5, 1);
    const float p0 = peak(ref.left);
    REQUIRE(p0 > 0.1f);

    struct Case { double l1, l2, master; };
    for (const Case& c : { Case { 0.5, 0.25, 1 }, Case { 1, 1, 0.5 }, Case { 0.8, 0, 1 } })
    {
        CAPTURE(c.l1);
        CAPTURE(c.master);
        PatchSnapshot s;
        s.bpm = 128;
        s.modules = { oscModule("osc", 220, 0.5), mixerModule("mix", { c.l1, c.l2 }, c.master), outputModule() };
        // the same source into two inputs is summed twice; an unpatched input adds nothing
        s.cables = { cable("a1", "osc", "out", "mix", "in1"), cable("a2", "osc", "out", "mix", "in2"),
                     cable("a3", "mix", "out", "out", "in") };
        const Render r = renderLive(s, 0.5, 1);
        const double g = (c.l1 + c.l2) * c.master;
        REQUIRE(r.left.size() == ref.left.size());
        double maxErr = 0;
        for (size_t i = 0; i < r.left.size(); ++i) maxErr = std::max(maxErr, std::fabs(r.left[i] - g * ref.left[i]));
        CHECK(maxErr < 1e-5);
        CHECK(std::fabs(peak(r.left) - g * p0) < 1e-4);
    }

    // unpatched mixer output / no inputs: silence
    PatchSnapshot e;
    e.modules = { mixerModule(), outputModule() };
    e.cables = { cable("a1", "mix", "out", "out", "in") };
    CHECK(peak(renderLive(e, 0.2, 1).left) == 0);
}

TEST_CASE("Mixer: a level change glides (~15 ms) instead of stepping")
{
    PatchSnapshot s;
    s.bpm = 128;
    s.modules = { oscModule("osc", 220, 0.5), mixerModule("mix", { 1 }, 1), outputModule() };
    s.cables = { cable("a1", "osc", "out", "mix", "in1"), cable("a3", "mix", "out", "out", "in") };
    const int64_t at = 9728; // a block boundary (38 x 256)
    const Render r = renderLive(s, 0.4, 1, 256, [&](Engine& e, int64_t pos) {
        if (pos == at)
        {
            PatchSnapshot q = s;
            setParam(q.modules[1], "level1", 0.0);
            e.setSnapshot(q);
        }
    });
    const float before = peak(std::vector<float>(r.left.begin() + at - 2000, r.left.begin() + at));
    REQUIRE(before > 0.05f);
    CHECK(peak(std::vector<float>(r.left.begin() + at, r.left.begin() + at + 200)) > 0.5f * before); // still gliding
    CHECK(peak(r.left, (size_t) at + 9600) < 1e-3f * before);                                         // gone after 200 ms
}

TEST_CASE("Acid: sequencer cv + gate play each note once at the sequencer's pitch")
{
    const NotePattern np = notePattern({ 0, 2, 4, 5, 7, 0, 3, 5 });
    struct Case { bool cv, gate; };
    for (const Case& c : { Case { true, true }, Case { true, false }, Case { false, true } })
    {
        CAPTURE(c.cv);
        CAPTURE(c.gate);
        const PatchSnapshot s = acidPatch(np, c.cv, c.gate);
        const Render r = renderLive(s, 4.0, 7);
        const uint32_t hs = handleIn(s, "seq"), ha = handleIn(s, "acd");
        std::vector<int> seqMidi, acidMidi;
        for (const NoteAt& n : r.notes)
        {
            if (n.note.sourceHandle == hs) seqMidi.push_back(n.note.midi);
            if (n.note.sourceHandle == ha) acidMidi.push_back(n.note.midi);
        }
        CHECK(seqMidi.size() > 20);
        CHECK(acidMidi == seqMidi);
        CHECK(rms(r.left, 0, r.left.size()) > 0.02);
    }
    // nothing patched into cv / gate: the acid voice is silent (it never self-sequences)
    const Render r = renderLive(acidPatch(np, false, false), 2.0, 7);
    CHECK(rms(r.left, 0, r.left.size()) == 0);
}

TEST_CASE("Acid: drumseq row -> acid gate plays (gate signal type), LFO -> acid.cut modulates the filter")
{
    PatchSnapshot s = acidPatch(notePattern({ 0, 3, 5, 7 }));
    const Render dry = renderLive(s, 3.0, 2);
    ModuleSnapshot lfo;
    lfo.id = "lfo";
    lfo.type = ModuleType::lfo;
    lfo.params = { { "shape", std::string("sine") }, { "rate", std::string("1") }, { "depth", 1.0 } };
    s.modules.push_back(lfo);
    s.cables.push_back(cable("m1", "lfo", "out", "acd", "cut"));
    const Render wet = renderLive(s, 3.0, 2);
    REQUIRE(dry.left.size() == wet.left.size());
    std::vector<float> diff(dry.left.size());
    for (size_t i = 0; i < diff.size(); ++i) diff[i] = wet.left[i] - dry.left[i];
    CHECK(rms(diff, 0, diff.size()) > 0.01);
    // note timing is untouched by the modulation
    CHECK(noteTimesOf(s, wet, "acd").size() == noteTimesOf(s, dry, "acd").size());

    PatchSnapshot g;
    g.bpm = 128;
    g.modules = { modClock(), drumseqModule(pattern(16, { { 0, { 0, 4, 8, 12 } } })), acidModule(), outputModule() };
    g.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("g1", "dsq", "bd", "acd", "gate"),
                 cable("a1", "acd", "out", "out", "in") };
    const Render r = renderLive(g, 2.0, 2);
    CHECK(noteTimesOf(g, r, "acd").size() == 5); // steps 0 4 8 12 16 within 2 s
    CHECK(rms(r.left, 0, r.left.size()) > 0.01);
    // a gate cable into a note input (or a note cable into a gate input) is not routable
    CHECK_FALSE(cableIsValid(ModuleType::drumseq, "bd", ModuleType::bass, "note"));
    CHECK_FALSE(cableIsValid(ModuleType::sequencer, "nout", ModuleType::acid, "gate"));
    CHECK(cableIsValid(ModuleType::sequencer, "gate", ModuleType::kick, "trig"));
    CHECK(cableIsValid(ModuleType::clock, "bar", ModuleType::drumseq, "rst"));
}
