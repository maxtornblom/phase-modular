// Knob automation (SongSnapshot::automation): per-16th params frames swapped in by the step scheduler in song mode.
#include "ModularUtil.h"
#include "TestUtil.h"
#include "Graph.h"
#include "phase/Semantics.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace phase;
using namespace phase::test;

namespace
{
constexpr double kBpm = 120;              // bar = 2 s, 16th = 0.125 s
constexpr double kBarSec = 2.0;

AutoLaneSnapshot lane(const std::string& module, const std::string& param, std::vector<AutoPointSnapshot> pts)
{
    return AutoLaneSnapshot { module, param, std::move(pts) };
}

/** osc -> out, song of `bars` bars (one part), osc level 0.5 at base. */
PatchSnapshot oscSong(int bars, bool enabled = true)
{
    PatchSnapshot s;
    s.bpm = kBpm;
    s.modules = { oscModule("osc", 220, 0.5), outputModule() };
    s.cables = { cable("a", "osc", "out", "out", "in") };
    s.song.enabled = enabled;
    s.song.parts = { { "a", "A", bars, {}, 0, {} } };
    return s;
}

std::vector<double> barRms(const std::vector<float>& x, size_t start, double sr, int bars)
{
    std::vector<double> r;
    const auto len = (size_t) std::llround(kBarSec * sr);
    for (int b = 0; b < bars; ++b) r.push_back(rms(x, start + (size_t) b * len, start + (size_t) (b + 1) * len));
    return r;
}

/** RMS of the osc at level 1 through the output (measured: the output stage scales the mix). */
double unitRms()
{
    static const double v = [] {
        PatchSnapshot s = oscSong(1, false);
        s.modules[0].params = oscModule("osc", 220, 1.0).params;
        const Render r = renderLive(s, 1.0);
        return rms(r.left, 4800, r.left.size());
    }();
    return v;
}

size_t startFrame(const Render& r) { return (size_t) std::llround(r.startTime * r.sr); }

int zeroCrossings(const std::vector<float>& x, size_t a, size_t b)
{
    int n = 0;
    for (size_t i = a + 1; i < b && i < x.size(); ++i) n += (x[i - 1] < 0) != (x[i] < 0);
    return n;
}

double maxDiff(const std::vector<float>& a, const std::vector<float>& b)
{
    double d = 0;
    for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) d = std::max(d, (double) std::fabs(a[i] - b[i]));
    return d;
}
} // namespace

TEST_CASE("automationValueAt: linear, hold, clamped ends")
{
    const std::vector<AutoPointSnapshot> pts { { 4, 1, false }, { 8, 3, true }, { 12, 0, false }, { 16, 2, false } };
    CHECK(automationValueAt(pts, 0) == 1);
    CHECK(automationValueAt(pts, 4) == 1);
    CHECK(automationValueAt(pts, 6) == doctest::Approx(2));
    CHECK(automationValueAt(pts, 8) == 3);
    CHECK(automationValueAt(pts, 11.9) == 3); // hold: a step at the next point
    CHECK(automationValueAt(pts, 12) == 0);
    CHECK(automationValueAt(pts, 14) == doctest::Approx(1));
    CHECK(automationValueAt(pts, 100) == 2);
    CHECK(std::isnan(automationValueAt({}, 3)));
    CHECK_FALSE(automatable(ModuleType::reverb, "size"));
    CHECK(automatable(ModuleType::reverb, "mix"));
}

TEST_CASE("Automation: identical frames are shared; lanes of one module make one frame per value tuple")
{
    Engine e;
    e.prepare(48000, 256);
    PatchSnapshot s = oscSong(4);
    // hold lane: two values over 64 steps -> 2 frames
    s.song.automation = { lane("osc", "level", { { 0, 0.2, true }, { 32, 0.8, true } }) };
    e.setSnapshot(s);
    CHECK(e.automationStats().frames == 2);
    CHECK(e.automationStats().slotCount == 64);
    // back and forth: 0.2 -> 0.8 -> 0.2 (held) shares the 0.2 frame
    s.song.automation = { lane("osc", "level", { { 0, 0.2, true }, { 16, 0.8, true }, { 32, 0.2, true } }) };
    e.setSnapshot(s);
    CHECK(e.automationStats().frames == 2);
    // linear 0 -> 1 over the song: one frame per 16th
    s.song.automation = { lane("osc", "level", { { 0, 0 }, { 64, 1 } }) };
    e.setSnapshot(s);
    CHECK(e.automationStats().frames == 64);
    // a second (held) lane on the same module: still one frame per distinct tuple
    s.song.automation.push_back(lane("osc", "freq", { { 0, 110, true }, { 32, 220, true } }));
    e.setSnapshot(s);
    CHECK(e.automationStats().frames == 64);
    CHECK(e.automationStats().slotCount == 64);
    // unknown module, empty lane, non-automatable param, song off: nothing
    s.song.automation = { lane("nope", "level", { { 0, 1 } }), lane("osc", "level", {}) };
    e.setSnapshot(s);
    CHECK(e.automationStats().frames == 0);
    s.song.automation = { lane("osc", "wave", { { 0, 1 } }) }; // a select (string): not a knob
    e.setSnapshot(s);
    CHECK(e.automationStats().frames == 0);
    s.song.automation = { lane("osc", "level", { { 0, 1 } }) };
    s.song.enabled = false;
    e.setSnapshot(s);
    CHECK(e.automationStats().frames == 0);
    {
        PatchSnapshot r = oscSong(4);
        ModuleSnapshot rev;
        rev.id = "rev";
        rev.type = ModuleType::reverb;
        rev.params = { { "size", 2.0 } };
        r.modules.push_back(rev);
        r.song.automation = { lane("rev", "size", { { 0, 0.5 }, { 64, 8 } }) };
        e.setSnapshot(r);
        CHECK(e.automationStats().frames == 0);
    }
    // a long song: slots coarsen to keep at most 16384, distinct frames to at most 1024
    {
        PatchSnapshot l = oscSong(128);
        for (int i = 0; i < 9; ++i) l.song.parts.push_back({ "p" + std::to_string(i), "P", 128, {}, 0, {} });
        l.song.automation = { lane("osc", "level", { { 0, 0 }, { 1280 * 16, 1 } }) };
        e.setSnapshot(l);
        CHECK(e.automationStats().slotCount <= 16384);
        CHECK(e.automationStats().frames <= 1024);
        CHECK(e.automationStats().frames > 500);
    }
}

TEST_CASE("Automation: tone level 0 -> 1 over 4 bars rises bar by bar (realtime and OfflineRenderer)")
{
    PatchSnapshot s = oscSong(4);
    s.song.automation = { lane("osc", "level", { { 0, 0 }, { 64, 1 } }) };
    const Render r = renderLive(s, 4 * kBarSec + 0.5);
    const auto live = barRms(r.left, startFrame(r), r.sr, 4);
    const auto off = OfflineRenderer::render(s, -1, 48000, 1);
    REQUIRE(off.left.size() == (size_t) std::llround(4 * kBarSec * 48000));
    const auto offline = barRms(off.left, 0, 48000, 4);
    for (int b = 0; b < 4; ++b)
    {
        MESSAGE("bar " << b << " live " << live[(size_t) b] << " offline " << offline[(size_t) b]);
        if (b > 0)
        {
            CHECK(live[(size_t) b] > live[(size_t) b - 1] * 1.2);
            CHECK(offline[(size_t) b] > offline[(size_t) b - 1] * 1.2);
        }
        CHECK(offline[(size_t) b] == doctest::Approx(live[(size_t) b]).epsilon(0.02));
    }
    // a 1/16 grid of the 0..1 ramp: bar 3 averages ~0.88 of full level, bar 0 ~0.12
    const double full = unitRms();
    CHECK(live[3] == doctest::Approx(full * 0.88).epsilon(0.1));
    CHECK(live[0] < full * 0.25);
    // without automation the level stays at its base (0.5)
    PatchSnapshot b = oscSong(4);
    const Render rb = renderLive(b, 4 * kBarSec + 0.5);
    for (double v : barRms(rb.left, startFrame(rb), rb.sr, 4)) CHECK(v == doctest::Approx(full * 0.5).epsilon(0.01));
}

TEST_CASE("Automation: the song loop wraps (two passes identical)")
{
    PatchSnapshot s = oscSong(2);
    s.song.automation = { lane("osc", "level", { { 0, 0 }, { 32, 1 } }) };
    const Render r = renderLive(s, 4 * kBarSec + 0.5);
    const size_t st = startFrame(r);
    const auto stepLen = (size_t) std::llround(0.125 * r.sr);
    double worst = 0;
    for (size_t k = 0; k < 32; ++k)
    {
        const double a = rms(r.left, st + k * stepLen, st + (k + 1) * stepLen);
        const double b = rms(r.left, st + (k + 32) * stepLen, st + (k + 33) * stepLen);
        worst = std::max(worst, std::fabs(a - b));
    }
    CHECK(worst < 1e-4);
    // the ramp restarts: the first 16th of pass 2 is far quieter than the last of pass 1
    CHECK(rms(r.left, st + 32 * stepLen, st + 33 * stepLen) < 0.1 * rms(r.left, st + 31 * stepLen, st + 32 * stepLen));
}

TEST_CASE("Automation: song disabled or transport stopped -> base value")
{
    PatchSnapshot base = oscSong(4, false);
    PatchSnapshot s = base;
    s.song.automation = { lane("osc", "level", { { 0, 0 }, { 64, 1 } }) };
    const Render rb = renderLive(base, 3.0);
    const Render rs = renderLive(s, 3.0);
    CHECK(maxDiff(rb.left, rs.left) == 0);

    // song on, level automated to 0 (base 0.5): silent while playing and once stopped (the oscillator rests); with the
    // song off, the next play has the base level again
    PatchSnapshot on = oscSong(4);
    on.song.automation = { lane("osc", "level", { { 0, 0 } }) };
    PatchSnapshot off = on;
    off.song.enabled = false;
    const Render r = renderLive(on, 3.0, 1, 256, [&](Engine& e, int64_t pos) {
        if (pos == 256 * 200) e.stop(); // ~1.07 s
        if (pos == 256 * 280) e.setSnapshot(off), e.play(); // ~1.5 s
    });
    const double full = unitRms();
    CHECK(rms(r.left, 4800, 48000) < 1e-6);
    CHECK(rms(r.left, 60000, 71000) < 1e-6);
    CHECK(rms(r.left, 96000, 144000) == doctest::Approx(full * 0.5).epsilon(0.01));
}

TEST_CASE("Automation: a scene switch and automation together (scene graphs share unswapped modules' frames)")
{
    // osc -> vca -> out; scene 1 swaps the osc (freq 440); the vca level ramps 0 -> 1 over the 4-bar song
    PatchSnapshot s;
    s.bpm = kBpm;
    ModuleSnapshot vca;
    vca.id = "vca";
    vca.type = ModuleType::vca;
    vca.params = { { "level", 1.0 } };
    s.modules = { oscModule("osc", 220, 1.0), vca, outputModule() };
    s.cables = { cable("a", "osc", "out", "vca", "in"), cable("b", "vca", "out", "out", "in") };
    SceneSnapshot sc;
    sc.modules = { oscModule("osc", 440, 1.0) };
    s.scenes = { sc };
    s.song.enabled = true;
    s.song.parts = { { "a", "A", 2, {}, 0, {} }, { "b", "B", 2, {}, 0, {} } };
    s.song.parts[1].scene = 1;
    s.song.automation = { lane("vca", "level", { { 0, 0 }, { 64, 1 } }), lane("osc", "level", { { 0, 1 }, { 64, 0.5 } }) };
    Engine e;
    e.prepare(48000, 256);
    e.setSnapshot(s);
    const auto st = e.automationStats();
    CHECK(st.sharedTracks == 1);       // the scene graph reuses the root's vca frames
    CHECK(st.frames == 64 + 64 + 64); // vca (root), osc (root), osc (scene 1: its own variant)
    const Render r = renderLive(s, 4 * kBarSec + 0.5);
    const size_t s0 = startFrame(r);
    const auto bars = barRms(r.left, s0, r.sr, 4);
    for (int b = 1; b < 4; ++b) CHECK(bars[(size_t) b] > bars[(size_t) b - 1]);
    const auto len = (size_t) std::llround(kBarSec * r.sr);
    const int z1 = zeroCrossings(r.left, s0 + len, s0 + 2 * len), z2 = zeroCrossings(r.left, s0 + 2 * len, s0 + 3 * len);
    CHECK(z2 == doctest::Approx(2.0 * z1).epsilon(0.02)); // scene 1 plays its osc
    // vca 0.5 * osc 0.875 at the middle of bar 2 (step 40): both lanes apply in the scene graph
    const auto stepLen = (size_t) std::llround(0.125 * r.sr);
    const double v40 = rms(r.left, s0 + 40 * stepLen, s0 + 41 * stepLen);
    CHECK(v40 == doctest::Approx(unitRms() * (40 / 64.0) * (1 - 0.5 * 40 / 64.0)).epsilon(0.03));
}

TEST_CASE("Automation: a mod cable still adds on top of the automated value")
{
    // osc -> vca -> out with an LFO into the vca AMP: the lane (0.3) replaces the knob (0.9), the LFO still modulates
    auto patch = [](double level, bool lfoCable, bool laneOn) {
        PatchSnapshot s;
        s.bpm = kBpm;
        ModuleSnapshot vca;
        vca.id = "vca";
        vca.type = ModuleType::vca;
        vca.params = { { "level", level } };
        ModuleSnapshot lfo;
        lfo.id = "lfo";
        lfo.type = ModuleType::lfo;
        lfo.params = { { "shape", std::string("sine") }, { "rate", std::string("1") }, { "depth", 1.0 } };
        s.modules = { oscModule("osc", 220, 1.0), vca, lfo, outputModule() };
        s.cables = { cable("a", "osc", "out", "vca", "in"), cable("b", "vca", "out", "out", "in") };
        if (lfoCable) s.cables.push_back(cable("m", "lfo", "out", "vca", "amp"));
        s.song.enabled = true;
        s.song.parts = { { "a", "A", 2, {}, 0, {} } };
        if (laneOn) s.song.automation = { lane("vca", "level", { { 0, 0.3 } }) };
        return s;
    };
    const Render a = renderLive(patch(0.3, true, false), 3.0);
    const Render b = renderLive(patch(0.9, true, true), 3.0);
    const Render c = renderLive(patch(0.9, false, true), 3.0);
    const Render d = renderLive(patch(0.9, true, false), 3.0);
    CHECK(maxDiff(a.left, b.left) < 1e-6); // automated 0.3 + LFO == knob 0.3 + LFO
    CHECK(maxDiff(b.left, c.left) > 0.01); // the LFO moves it
    CHECK(maxDiff(b.left, d.left) > 0.01); // the lane moves it
    CHECK(rms(b.left, 0, b.left.size()) > 0.01);
}

TEST_CASE("Automation: a frame keeps the cable-derived params (note-cabled bass at its base level == no lane)")
{
    PatchSnapshot s;
    s.bpm = kBpm;
    s.modules = { clockModule(), sequencerModule(notePattern({ 0, 4, 2, 7 }), "seq", "melodic", 1, 0, 0),
                  bassModule(notePattern({ 0, 3, 5, 7, 0, 3, 5, 7 }), "bas", 1, 0, 0), outputModule() };
    s.cables = { cable("c1", "clk", "out", "seq", "clk"), cable("c2", "clk", "out", "bas", "clk"),
                 cable("n", "seq", "nout", "bas", "note"), cable("o", "bas", "out", "out", "in") };
    s.song.enabled = true;
    s.song.parts = { { "a", "A", 2, {}, 0, {} } };
    const Render a = renderLive(s, 3.0);
    PatchSnapshot t = s;
    t.song.automation = { lane("bas", "level", { { 0, 0.8 } }), lane("seq", "gate", { { 0, 0.6 } }) }; // = the bases
    const Render b = renderLive(t, 3.0);
    CHECK(rms(a.left, 0, a.left.size()) > 0.01);
    CHECK(maxDiff(a.left, b.left) < 1e-6);
    CHECK(a.notes.size() == b.notes.size());
}

TEST_CASE("Automation: a lane on an effect carrying a panned source keeps the pan (lane at base == no lane)")
{
    PatchSnapshot s;
    s.bpm = kBpm;
    ModuleSnapshot flt;
    flt.id = "flt";
    flt.type = ModuleType::lowpass;
    flt.params = { { "cutoff", 900.0 } };
    ModuleSnapshot osc = oscModule("osc", 220, 0.8);
    osc.params.emplace_back("pan", 0.8);
    s.modules = { osc, flt, outputModule() };
    s.cables = { cable("a", "osc", "out", "flt", "in"), cable("b", "flt", "out", "out", "in") };
    s.song.enabled = true;
    s.song.parts = { { "a", "A", 1, {}, 0, {} } };
    const Render a = renderLive(s, 2.5);
    PatchSnapshot t = s;
    t.song.automation = { lane("flt", "cutoff", { { 0, 900 } }) };
    const Render b = renderLive(t, 2.5);
    CHECK(maxDiff(a.left, a.right) > 0.01); // panned through the (carried) mono filter
    CHECK(maxDiff(a.left, b.left) < 1e-6);
    CHECK(maxDiff(a.right, b.right) < 1e-6);
    // automating the source pan moves the carried chain: right at the start, left at the end
    PatchSnapshot u = s;
    u.song.automation = { lane("osc", "pan", { { 0, 1 }, { 16, -1 } }) };
    const Render c = renderLive(u, 2.5);
    const size_t st = startFrame(c);
    const auto stepLen = (size_t) std::llround(0.125 * c.sr);
    CHECK(rms(c.right, st, st + stepLen) > 3 * rms(c.left, st, st + stepLen));
    CHECK(rms(c.left, st + 15 * stepLen, st + 16 * stepLen) > 3 * rms(c.right, st + 15 * stepLen, st + 16 * stepLen));
}

TEST_CASE("Automation: frame footprint (report)")
{
    MESSAGE("sizeof CompiledModule " << sizeof(CompiledModule) << " B, DrumsParams " << sizeof(DrumsParams) << " B, BassParams "
                                     << sizeof(BassParams) << " B, LeadParams " << sizeof(LeadParams) << " B");
    CHECK(sizeof(CompiledModule) > 0);
}

TEST_CASE("frames kept between snapshots: not when the module at the other end of a cable comes or goes")
{
    PatchSnapshot s = oscSong(8);
    NotePattern line;
    line.steps.resize(16);
    for (auto& x : line.steps) x.w = 1;
    ModuleSnapshot bass { "bass", ModuleType::bass, {}, {} };
    bass.pattern = line;
    s.modules = { ModuleSnapshot { "clk", ModuleType::clock, {}, {} }, bass, outputModule() };
    s.cables = { cable("a", "clk", "out", "bass", "clk"), cable("n", "seq", "nout", "bass", "note"), cable("b", "bass", "out", "out", "in") };
    s.song.automation = { lane("bass", "cutoff", { { 0, 0.4 }, { 128, 0.5 } }) };
    PatchSnapshot more = s;
    more.modules.insert(more.modules.begin(), ModuleSnapshot { "seq", ModuleType::sequencer, {}, {} }); // now the cable plays the bass: with silence
    const auto run = [&](bool keep) {
        int sent = 0;
        return renderLive(s, 3.0, 1, 256, [&](Engine& e, int64_t pos) {
            if (pos == 0) e.keepAutomationFramesForTests(keep), e.setSnapshot(s);
            if (pos > 48000 && !sent) sent = 1, e.setSnapshot(more);
        });
    };
    const Render kept = run(true), fresh = run(false);
    CHECK(rms(fresh.left, 9600, 48000) > 1.5 * rms(fresh.left, 96000, 144000));
    CHECK(kept.left == fresh.left);
}

TEST_CASE("frames kept between snapshots: the same sound, bit for bit, as compiling them all again")
{
    PatchSnapshot s = oscSong(4);
    s.modules.insert(s.modules.begin() + 1, ModuleSnapshot { "lp", ModuleType::lowpass, { { "cutoff", 800.0 } }, {} });
    s.modules.insert(s.modules.begin() + 2, ModuleSnapshot { "dist", ModuleType::distortion, { { "drive", 0.3 } }, {} });
    s.cables = { cable("a", "osc", "out", "lp", "in"), cable("b", "lp", "out", "dist", "in"), cable("c", "dist", "out", "out", "in") };
    s.song.automation = { lane("osc", "level", { { 0, 0.1 }, { 63, 0.9 } }), lane("lp", "cutoff", { { 0, 200 }, { 63, 4000 } }), lane("dist", "drive", { { 0, 0.1 }, { 63, 0.8 } }) };
    const auto run = [&](bool keep) {
        PatchSnapshot now = s;
        int n = 0;
        return renderLive(s, 9.0, 1, 256, [&](Engine& e, int64_t pos) {
            if (pos == 0) e.keepAutomationFramesForTests(keep);
            if (pos % (256 * 40) != 0) return;
            const int k = n++ % 8;
            if (k == 0) now.master.volume = 0.3 + 0.01 * n; // touches no module
            if (k == 1) now.modules[1].params[0].second = 700.0 + n; // the automated knob itself
            if (k == 2) now.modules[2].params.emplace_back("mix", 0.9 - 0.001 * n); // another knob of an automated module
            if (k == 3) now.song.automation[0].points[1].v = 0.9 - 0.005 * n; // a curve
            if (k == 4) now.cables[2] = cable("c", n % 16 < 8 ? "lp" : "dist", "out", "out", "in"); // a cable
            if (k == 5) now.bpm = kBpm + n % 3;
            if (k == 6) now = s; // undo
            e.setSnapshot(now);
        });
    };
    const Render kept = run(true), fresh = run(false);
    CHECK(rms(fresh.left, 0, fresh.left.size()) > 0.01);
    REQUIRE(kept.left.size() == fresh.left.size());
    CHECK(kept.left == fresh.left);
    CHECK(kept.right == fresh.right);
}
