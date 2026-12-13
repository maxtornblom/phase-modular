// Sequencer + note-cable routing. Tables in gen_ts_tables.h come from the real TS SequencerModule (and,
// for routing, SequencerModule -> LeadModule / BassModule.onNote wired as Engine.ts emitNote does).
#include "TestUtil.h"
#include "gen_ts_tables.h"
#include "modules/Drums.h"
#include "modules/Sequencer.h"
#include "phase/Semantics.h"
#include "phase/Theory.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstring>
#include <map>
#include <string>

using namespace phase;
using namespace phase::test;

namespace
{
struct SeqHost final : ModuleHost
{
    double t = 0;
    int tick = -1;
    std::vector<std::pair<int, NoteEvent>> events;
    int noteOuts = 0;
    void activity(uint32_t, double, float) noexcept override {}
    void note(uint32_t, double, uint8_t, float, float) noexcept override { ++noteOuts; }
    void emitNote(uint32_t, const NoteEvent& ev) noexcept override { events.push_back({ tick, ev }); }
    double sampleRate() const noexcept override { return 48000; }
    double now() const noexcept override { return t; }
};

NotePattern fromSteps(const gen::EvStep* s, int n)
{
    NotePattern p;
    p.length = n;
    for (int i = 0; i < n; ++i) p.steps.push_back(Step { (float) s[i].w, s[i].deg, s[i].oct, s[i].len, s[i].acc, s[i].slide });
    return p;
}

bool badSamples(const std::vector<float>& x)
{
    for (float v : x)
        if (!std::isfinite(v) || std::fpclassify(v) == FP_SUBNORMAL) return true;
    return false;
}

ModuleSnapshot seqPad(const std::string& id)
{
    ModuleSnapshot m;
    m.id = id;
    m.type = ModuleType::pad;
    m.params = { { "movement", std::string("sustain") }, { "voicing", std::string("seventh") }, { "wave", std::string("saw") },
                 { "octave", 3.0 }, { "detune", 12.0 }, { "attack", 0.01 }, { "release", 0.3 }, { "cutoff", 1400.0 },
                 { "res", 1.0 }, { "chorus", 0.5 }, { "space", 0.3 }, { "level", 0.45 } };
    return m;
}

/** NoteOuts per source handle (fresh engine: handle = 2 + module index). */
std::map<uint32_t, std::vector<NoteAt>> bySource(const Render& r)
{
    std::map<uint32_t, std::vector<NoteAt>> m;
    for (const NoteAt& n : r.notes) m[n.note.sourceHandle].push_back(n);
    return m;
}
} // namespace

TEST_CASE("Sequencer: notes per mode (melodic/rhythmic/drums, lengths 8-32, evolve/prob/groove) match the TS SequencerModule")
{
    for (const gen::SeqCase* c : gen::kSeqCases)
    {
        SequencerParams p;
        p.drums = std::string(c->mode) == "drums";
        p.octave = c->octave;
        p.density = c->density;
        p.prob = c->prob;
        p.evolve = c->evolve;
        p.gate = c->gate;
        p.pattern = StepPattern::from(fromSteps(c->steps, c->length));
        p.patternRev = 1;
        Harmony h;
        h.key = c->key;
        h.scale = &scaleById(c->scale);
        h.progression.assign(c->prog, c->prog + c->progN);
        h.barsPerChord = c->bpc;
        SequencerState st(2);
        st.seed(c->seed);
        st.adopt(p);
        SeqHost host;
        const double dur = stepDur(128);
        for (int k = 0; k < 96; ++k)
        {
            host.tick = k;
            host.t = 1 + k * dur - 0.02;
            st.onClock(p, h, Tick { k, k, 1 + k * dur, dur }, c->groove, host);
        }
        INFO("case " << c->name);
        REQUIRE(host.events.size() == (size_t) c->nNotes);
        CHECK(host.noteOuts == c->nNotes); // every emitted note is also a NoteOut (routed plugins)
        for (int i = 0; i < c->nNotes; ++i)
        {
            const auto& w = c->notes[i];
            const auto& [tick, g] = host.events[(size_t) i];
            INFO("note " << i << " tick " << w.tick);
            CHECK(tick == w.tick);
            CHECK(g.midi == w.midi);
            CHECK(g.time == doctest::Approx(w.time).epsilon(1e-12));
            CHECK(g.vel == doctest::Approx(w.vel).epsilon(1e-12));
            CHECK(g.dur == doctest::Approx(w.dur).epsilon(1e-12));
            CHECK(g.slide == w.slide);
            CHECK(g.accent == w.acc);
        }
    }
}

TEST_CASE("Sequencer -> lead + bass + pad: routed pitches at the TS sample times; targets do not self-sequence")
{
    PatchSnapshot s;
    s.bpm = 128;
    s.key = 9;
    s.scale = "minor";
    s.progression = { 0, 5, 3, 4 };
    s.barsPerChord = 1;
    ModuleSnapshot lead = leadModule(notePattern({ 0, 4 }), "led");
    setParam(lead, "octave", 5.0);
    ModuleSnapshot bass = bassModule(notePattern({ 0, 7 }), "bas");
    setParam(bass, "octave", 2.0);
    // modules: clk 2, seq 3, led 4, bas 5, pad 6, out 7
    s.modules = { clockModule(), sequencerModule(fromSteps(gen::kRouteSteps, 16)), lead, bass, seqPad("pad"), outputModule() };
    s.cables = { cable("c1", "clk", "out", "seq", "clk"), cable("c2", "seq", "nout", "led", "note"),
                 cable("c3", "seq", "nout", "bas", "note"), cable("c4", "seq", "nout", "pad", "note"),
                 cable("c5", "led", "out", "out", "in"), cable("c6", "bas", "out", "out", "in"),
                 cable("c7", "pad", "out", "out", "in"),
                 // a clock into the targets too: their cabled `note` input still wins (no self-sequencing)
                 cable("c8", "clk", "out", "led", "clk"), cable("c9", "clk", "out", "bas", "clk") };
    const double dur = stepDur(128);
    const Render r = renderLive(s, 64 * dur + 0.3, 3);
    auto src = bySource(r);
    const struct { uint32_t h; const gen::RouteNote* want; int n; const char* name; } cases[] = {
        { 3, gen::kRoute_seq, gen::kRouteN_seq, "seq" }, { 4, gen::kRoute_led, gen::kRouteN_led, "led" },
        { 5, gen::kRoute_bas, gen::kRouteN_bas, "bas" } };
    for (const auto& c : cases)
    {
        INFO("source " << c.name);
        const auto& got = src[c.h];
        REQUIRE(got.size() >= (size_t) c.n);
        for (int i = 0; i < c.n; ++i)
        {
            INFO("note " << i);
            const double at = (r.startTime + c.want[i].time - 1) * r.sr;
            CHECK(std::fabs((double) got[(size_t) i].frame - at) <= 1.0001);
            CHECK((int) got[(size_t) i].note.midi == c.want[i].midi);
            CHECK(got[(size_t) i].note.velocity == doctest::Approx(c.want[i].vel).epsilon(1e-6));
            CHECK(got[(size_t) i].note.durationSec == doctest::Approx(c.want[i].dur).epsilon(1e-6));
        }
    }
    // pad: onNote -> chord(midiToDegree(key, scale, midi, octave)); chord activity carries the shifted root
    std::vector<float> padRoots, ledAct;
    for (size_t i = 0; i < r.activity.size(); ++i)
    {
        if (r.activityIds[i] == "pad") padRoots.push_back(r.activity[i].value);
        if (r.activityIds[i] == "led") ledAct.push_back(r.activity[i].value);
    }
    REQUIRE(padRoots.size() >= (size_t) gen::kRouteN_seq);
    for (int i = 0; i < gen::kRouteN_seq; ++i)
    {
        const int deg = midiToDegree(9, scaleById("minor"), gen::kRoute_seq[i].midi, 3);
        CHECK(padRoots[(size_t) i] == (float) (deg > 3 ? deg - 7 : deg));
    }
    REQUIRE(ledAct.size() >= (size_t) gen::kRouteN_led);
    for (float v : ledAct) CHECK(v == -1.0f); // onNote activity, never a self-sequenced step
    // audible from the first routed note on, silent before it
    const size_t first = (size_t) src[3][0].frame;
    CHECK(rms(r.left, 0, first) == 0);
    CHECK(rms(r.left, first, first + 4800) > 0.01);
    CHECK_FALSE(badSamples(r.left));
}

TEST_CASE("Sequencer (drums mode) -> drums trig fires the DRUM_MIDI lanes; unknown pitches play perc")
{
    CHECK(DrumsState::laneForMidi(36) == kKick);
    CHECK(DrumsState::laneForMidi(38) == kSnare);
    CHECK(DrumsState::laneForMidi(39) == kClap);
    CHECK(DrumsState::laneForMidi(42) == kChh);
    CHECK(DrumsState::laneForMidi(46) == kOhh);
    CHECK(DrumsState::laneForMidi(37) == kPerc);
    CHECK(DrumsState::laneForMidi(60) == kPerc);
    CHECK(DrumsState::laneForMidi(36.5) == kPerc);

    const std::vector<int> deg = { 0, 1, 2, 3, 4, 5, 6, -1, 7, -6, 3, 0 };
    PatchSnapshot s;
    s.bpm = 128;
    // modules: clk 2, seq 3, drm 4, out 5; drums are not clocked: only `trig` plays them
    s.modules = { clockModule(), sequencerModule(notePattern(deg), "seq", "drums"), drumsModule(fourOnFloor()), outputModule() };
    s.cables = { cable("c1", "clk", "out", "seq", "clk"), cable("c2", "seq", "nout", "drm", "trig"),
                 cable("c3", "drm", "out", "out", "in") };
    const double dur = stepDur(128);
    const Render r = renderLive(s, 24 * dur + 0.1, 4);
    auto src = bySource(r);
    const auto& seq = src[3];
    const auto& drm = src[4];
    REQUIRE(seq.size() >= 24);
    REQUIRE(drm.size() >= 24);
    for (size_t i = 0; i < 24; ++i)
    {
        const int d = deg[i % deg.size()];
        CHECK((int) seq[i].note.midi == kDrumMidi[((d % 6) + 6) % 6]);
        CHECK(drm[i].note.midi == seq[i].note.midi);
        CHECK(drm[i].frame == seq[i].frame);
        CHECK(std::fabs((double) seq[i].frame - (r.startTime + (double) i * dur) * r.sr) <= 1.0001);
    }
    int trigAct = 0;
    for (size_t i = 0; i < r.activity.size(); ++i) trigAct += r.activityIds[i] == "drm" && r.activity[i].value == -1.0f;
    CHECK(trigAct == (int) drm.size());
    CHECK(rms(r.left, 0, r.left.size()) > 0.01);
}

TEST_CASE("Note feedback loop (lead <-> bass) terminates at the TS depth guard: 4 lead + 3 bass notes per step")
{
    PatchSnapshot s;
    s.bpm = 128;
    // modules: clk 2, seq 3, led 4, bas 5, out 6
    s.modules = { clockModule(), sequencerModule(notePattern({ 0, 2, 4, 7 })), leadModule(notePattern({ 0 }), "led"),
                  bassModule(notePattern({ 0 }), "bas"), outputModule() };
    s.cables = { cable("c1", "clk", "out", "seq", "clk"), cable("c2", "seq", "nout", "led", "note"),
                 cable("c3", "led", "nout", "bas", "note"), cable("c4", "bas", "nout", "led", "note"),
                 cable("c5", "led", "out", "out", "in"), cable("c6", "bas", "out", "out", "in") };
    const double dur = stepDur(128);
    const Render r = renderLive(s, 8 * dur + 0.05, 5);
    auto src = bySource(r);
    const size_t n = src[3].size();
    REQUIRE(n >= 8);
    CHECK(src[4].size() == n * 4);
    CHECK(src[5].size() == n * 3);
    CHECK_FALSE(badSamples(r.left));
}

TEST_CASE("Sequencer: deterministic per seed, block-size independent; seeds differ with prob/evolve/groove")
{
    PatchSnapshot s = basicPatch(fourOnFloor(), 0.8, 0.2, 0.3);
    NotePattern sp = fromSteps(gen::kSeq_melodic.steps, 16);
    s.modules.push_back(sequencerModule(sp, "seq", "melodic", 0.6, 0.4, 0.8));
    s.modules.push_back(sequencerModule(fromSteps(gen::kSeq_drums.steps, 8), "sqd", "drums", 0.6, 0.4, 0.8));
    s.modules.push_back(leadModule(notePattern({ 0 }), "led"));
    s.modules.push_back(bassModule(notePattern({ 0 }), "bas"));
    for (auto [id, a, b] : { std::tuple { "c3", "clk", "seq" }, std::tuple { "c4", "clk", "sqd" } })
        s.cables.push_back(cable(id, a, "out", b, "clk"));
    s.cables.push_back(cable("c5", "seq", "nout", "led", "note"));
    s.cables.push_back(cable("c6", "seq", "nout", "bas", "note"));
    s.cables.push_back(cable("c7", "sqd", "nout", "drm", "trig"));
    s.cables.push_back(cable("c8", "led", "out", "out", "in"));
    s.cables.push_back(cable("c9", "bas", "out", "out", "in"));
    s.groove = 0.5;
    s.progression = { 0, 5, 3, 4 };
    s.barsPerChord = 1;
    const Render a = renderLive(s, 4.0, 9, 256), b = renderLive(s, 4.0, 9, 64), c = renderLive(s, 4.0, 9, 333);
    const Render d = renderLive(s, 4.0, 10, 256);
    CHECK_FALSE(badSamples(a.left));
    CHECK(rms(a.left, 0, a.left.size()) > 0.01);
    REQUIRE(a.left.size() <= b.left.size());
    CHECK(std::memcmp(a.left.data(), b.left.data(), a.left.size() * sizeof(float)) == 0);
    const size_t m = std::min(a.left.size(), c.left.size());
    CHECK(std::memcmp(a.left.data(), c.left.data(), m * sizeof(float)) == 0);
    auto key = [](const Render& r, int64_t limit) {
        std::vector<std::tuple<int64_t, uint32_t, int>> k;
        for (const NoteAt& n : r.notes)
            if (n.frame < limit) k.emplace_back(n.frame, n.note.sourceHandle, n.note.midi);
        return k;
    };
    CHECK(key(a, (int64_t) m) == key(b, (int64_t) m));
    CHECK(key(a, (int64_t) m) == key(c, (int64_t) m));
    CHECK(a.left != d.left);
    CHECK(key(a, (int64_t) m) != key(d, (int64_t) m));
}

TEST_CASE("Sequencer: WAV sequencers driving lead + bass + drums, 8 bars")
{
    PatchSnapshot s = basicPatch(pattern(16, { { 0, { 0, 4, 8, 12 } }, { 3, { 2, 6, 10, 14 } } }), 1, 0, 0.2);
    // melody: TS-generated melodic sequence -> lead
    ModuleSnapshot sa = sequencerModule(fromSteps(gen::kSeq_melodic.steps, 16), "sqa", "melodic", 0.6, 0.25, 0.3);
    setParam(sa, "octave", 4.0);
    setParam(sa, "gate", 0.8);
    // bass line: rhythmic sequence (root + fifths) -> bass
    ModuleSnapshot sb = sequencerModule(fromSteps(gen::kSeq_rhythmic.steps, 12), "sqb", "rhythmic", 0.55, 0.2, 0.2);
    setParam(sb, "octave", 1.0);
    setParam(sb, "gate", 1.2);
    // percussion layer: drums-mode sequence -> drums trig (on top of the clocked kick / hats)
    ModuleSnapshot sc = sequencerModule(fromSteps(gen::kSeq_drums.steps, 8), "sqc", "drums", 0.5, 0.3, 0.4);
    ModuleSnapshot lead = leadModule(notePattern({ 0 }), "led");
    setParam(lead, "level", 0.35);
    setParam(lead, "fmAmt", 0.1);
    ModuleSnapshot bass = bassModule(notePattern({ 0 }), "bas");
    setParam(bass, "octave", 2.0);
    for (ModuleSnapshot* m : { &sa, &sb, &sc, &lead, &bass }) s.modules.push_back(*m);
    s.cables.push_back(cable("c3", "clk", "out", "sqa", "clk"));
    s.cables.push_back(cable("c4", "clk", "out", "sqb", "clk"));
    s.cables.push_back(cable("c5", "clk", "out", "sqc", "clk"));
    s.cables.push_back(cable("c6", "sqa", "nout", "led", "note"));
    s.cables.push_back(cable("c7", "sqb", "nout", "bas", "note"));
    s.cables.push_back(cable("c8", "sqc", "nout", "drm", "trig"));
    s.cables.push_back(cable("c9", "led", "out", "out", "in"));
    s.cables.push_back(cable("c10", "bas", "out", "out", "in"));
    s.progression = { 0, 5, 3, 4 };
    s.barsPerChord = 2;
    s.master.volume = 0.6; // two kick sources (clock + trig) can stack
    s.groove = 0.3;
    const double bar = 16 * stepDur(128);
    const Render r = renderLive(s, 8 * bar + 0.5, 7);
    CHECK_FALSE(badSamples(r.left));
    CHECK(rms(r.left, 0, r.left.size()) > 0.02);
    CHECK(writeWav16(outPath("sequencer_lead_bass_drums_8bars.wav"), r.left, r.right, 48000));
}

