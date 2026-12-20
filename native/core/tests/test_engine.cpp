#include "TestUtil.h"
#include "modules/Drums.h"
#include "phase/Semantics.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstring>

using namespace phase;
using namespace phase::test;

namespace
{
bool allZero(const std::vector<float>& x)
{
    for (float v : x)
        if (v != 0.0f) return false;
    return true;
}
} // namespace

TEST_CASE("Engine: no clock cable / clock stopped / no output cable -> silence")
{
    PatchSnapshot s = basicPatch(fourOnFloor());
    s.cables.erase(s.cables.begin()); // clock -> drums
    Render r = renderLive(s, 2.0);
    CHECK(allZero(r.left));
    CHECK(r.notes.empty());

    s = basicPatch(fourOnFloor());
    s.modules[0] = clockModule("clk", "1", false);
    r = renderLive(s, 2.0);
    CHECK(allZero(r.left));

    s = basicPatch(fourOnFloor());
    s.cables.pop_back(); // drums -> output
    r = renderLive(s, 2.0);
    CHECK(allZero(r.left));
    CHECK_FALSE(r.notes.empty()); // still playing (and emitting notes), just not routed

    s = basicPatch(fourOnFloor());
    s.cables[0] = cable("bad", "clk", "out", "drm", "trig"); // clock -> note port: type mismatch
    r = renderLive(s, 1.0);
    CHECK(allZero(r.left));
}

TEST_CASE("Engine: a bass fed only by drum-pattern clock ticks stays silent")
{
    PatchSnapshot b = basicPatch(fourOnFloor());
    ModuleSnapshot bass;
    bass.id = "bass";
    bass.type = ModuleType::bass;
    b.modules.push_back(bass);
    b.cables = { cable("c1", "clk", "out", "bass", "clk"), cable("c2", "bass", "out", "out", "in") };
    CHECK(allZero(renderLive(b, 1.0).left));
}

TEST_CASE("Engine: compressor in the path compresses and reports its gain reduction through moduleMeters()")
{
    PatchSnapshot s = basicPatch(fourOnFloor());
    ModuleSnapshot fx;
    fx.id = "cmp";
    fx.type = ModuleType::compressor;
    fx.params = { { "threshold", -40.0 }, { "ratio", 20.0 }, { "makeup", 0.0 } };
    s.modules.push_back(fx);
    s.cables = { cable("c1", "clk", "out", "drm", "clk"), cable("c2", "drm", "out", "cmp", "in"),
                 cable("c3", "cmp", "out", "out", "in") };
    std::vector<std::pair<std::string, float>> meters;
    float deepest = 0;
    const Render via = renderLive(s, 2.0, 4, 256, [&](Engine& e, int64_t) {
        e.moduleMeters(meters);
        REQUIRE(meters.size() == 1);
        CHECK(meters[0].first == "cmp");
        deepest = std::min(deepest, meters[0].second);
    });
    const Render direct = renderLive(basicPatch(fourOnFloor()), 2.0, 4);
    const double inLevel = rms(direct.left, 0, direct.left.size()), outLevel = rms(via.left, 0, via.left.size());
    MESSAGE("compressed rms " << outLevel << " vs " << inLevel << ", deepest reduction " << deepest << " dB");
    CHECK(outLevel < 0.7 * inLevel);
    CHECK(outLevel > 0.05 * inLevel);
    CHECK(deepest < -10);
}

TEST_CASE("Engine: reverb in the path adds a decaying tail, and a size change swaps the impulse after the debounce")
{
    auto patch = [](double size, double mix) {
        PatchSnapshot s = basicPatch(fourOnFloor());
        ModuleSnapshot fx;
        fx.id = "rev";
        fx.type = ModuleType::reverb;
        fx.params = { { "size", size }, { "mix", mix }, { "predelay", 0.0 } };
        s.modules.push_back(fx);
        s.cables = { cable("c1", "clk", "out", "drm", "clk"), cable("c2", "drm", "out", "rev", "in"),
                     cable("c3", "rev", "out", "out", "in") };
        return s;
    };
    const Render dry = renderLive(patch(2.0, 0.0), 2.0, 4);
    const Render wet = renderLive(patch(2.0, 0.6), 2.0, 4);
    writeWav16(outPath("reverb_drums.wav"), wet.left, wet.right, 48000);
    for (float v : wet.left) REQUIRE(std::isfinite(v));
    const double dl = rms(dry.left, 0, dry.left.size()), wl = rms(wet.left, 0, wet.left.size());
    MESSAGE("dry rms " << dl << ", wet rms " << wl);
    CHECK(wl > 0.05 * dl);
    CHECK(wl != doctest::Approx(dl).epsilon(0.02));
    // size change mid-render (compiled again while playing) stays finite and keeps sounding
    const Render sw = renderLive(patch(2.0, 0.6), 2.0, 4, 256, [&](Engine& e, int64_t frame) {
        if (frame == 48000) e.setSnapshot(patch(0.6, 0.6));
    });
    for (float v : sw.left) REQUIRE(std::isfinite(v));
    CHECK(rms(sw.left, 72000, sw.left.size()) > 0.01);
}

TEST_CASE("Engine: master bus - highcut/lowcut shape the mix, glue + limiter report reduction, output stays finite")
{
    struct MasterOn
    {
        MasterOn() { Engine::setMasterBypassForTests(false); }
        ~MasterOn() { Engine::setMasterBypassForTests(true); }
    } masterOn;
    auto render = [](double lowcut, double highcut, double drive, double glue, float* reduction) {
        PatchSnapshot s = basicPatch(fourOnFloor());
        s.master.lowcut = lowcut;
        s.master.highcut = highcut;
        s.master.drive = drive;
        s.master.glue = glue;
        s.master.volume = 1.0;
        float deepest = 0;
        const Render r = renderLive(s, 2.0, 4, 256, [&](Engine& e, int64_t) { deepest = std::min(deepest, e.masterReduction()); });
        if (reduction) *reduction = deepest;
        for (float v : r.left) REQUIRE(std::isfinite(v));
        return r;
    };
    // these checks are about shaping a hot mix (as the chain saw before the -6 dB headroom): feed it at unity
    Engine::setMasterHeadroomForTests(1.0f);
    float redOpen = 0, redGlued = 0;
    const Render open = render(20, 20000, 0.0, 0.0, &redOpen);
    const Render glued = render(20, 20000, 0.0, 1.0, &redGlued);
    const Render dull = render(20, 300, 0.0, 0.0, nullptr);
    const Render thin = render(2000, 20000, 0.0, 0.0, nullptr);
    const Render driven = render(20, 20000, 1.0, 0.4, nullptr);
    Engine::setMasterHeadroomForTests(-1.0f);
    writeWav16(outPath("master_glue.wav"), glued.left, glued.right, 48000);
    const double ro = rms(open.left, 0, open.left.size());
    MESSAGE("open rms " << ro << " glued " << rms(glued.left, 0, glued.left.size()) << " reduction " << redOpen << " / " << redGlued);
    CHECK(ro > 0.02);
    CHECK(rms(glued.left, 0, glued.left.size()) < ro);
    CHECK(rms(dull.left, 0, dull.left.size()) < ro);
    CHECK(rms(thin.left, 0, thin.left.size()) < ro);
    CHECK(rms(driven.left, 0, driven.left.size()) > 0.01);
}

TEST_CASE("Engine: song mode mutes a part (silent after the 12 ms gate lead) and emits __song")
{
    PatchSnapshot s = basicPatch(fourOnFloor());
    s.song.enabled = true;
    s.song.parts = { { "p1", "Muted", 1, { "drm" } }, { "p2", "Open", 1, {} } };
    const double bar = 16 * stepDur(128);
    const Render r = renderLive(s, 4 * bar + 0.2, 9);
    writeWav16(outPath("song_mute_alternating.wav"), r.left, r.right, 48000);
    auto at = [&](double t) { return (size_t) (t * r.sr); };
    const double t0 = r.startTime;
    const double open1 = rms(r.left, at(t0 + bar), at(t0 + 2 * bar));
    CHECK(open1 > 0.02);
    // bar 0 (muted from play) and bar 2 (muted again after wrap): gate closed by the bar line
    CHECK(rms(r.left, at(t0), at(t0 + bar - 0.013)) < open1 * 1e-3);
    CHECK(rms(r.left, at(t0 + 2 * bar + 0.002), at(t0 + 3 * bar - 0.013)) < open1 * 2e-3);
    // __song activity every bar with the song bar as value
    std::vector<float> songBars;
    for (size_t i = 0; i < r.activity.size(); ++i)
        if (r.activityIds[i] == "__song")
        {
            songBars.push_back(r.activity[i].value);
            CHECK(r.activity[i].time == doctest::Approx(t0 + bar * (double) (songBars.size() - 1)));
        }
    REQUIRE(songBars.size() >= 4);
    CHECK(songBars[0] == 0);
    CHECK(songBars[1] == 1);
    CHECK(songBars[2] == 0);
    CHECK(songBars[3] == 1);
}

TEST_CASE("Engine: switching song mode on while playing starts part 1 at the next unscheduled bar")
{
    PatchSnapshot s = basicPatch(fourOnFloor());
    PatchSnapshot song = s;
    song.song.enabled = true;
    song.song.parts = { { "p1", "A", 2, {} }, { "p2", "B", 2, { "drm" } } };
    const double bar = 16 * stepDur(128);
    const Render r = renderLive(s, 7 * bar, 9, 256, [&](Engine& e, int64_t pos) {
        if (pos == (int64_t) std::llround(1.5 * bar * 48000) / 256 * 256) e.setSnapshot(song);
    });
    // step 24 (bar 1) already scheduled -> origin = ceil(steps/16) = bar 2
    std::vector<std::pair<double, float>> sb;
    for (size_t i = 0; i < r.activity.size(); ++i)
        if (r.activityIds[i] == "__song") sb.emplace_back(r.activity[i].time, r.activity[i].value);
    REQUIRE(sb.size() >= 3);
    CHECK(sb[0].first == doctest::Approx(r.startTime + 2 * bar));
    CHECK(sb[0].second == 0);
    CHECK(sb[2].second == 2);
    // bars 4,5 of the master = song part B (muted)
    const double open = rms(r.left, (size_t) ((r.startTime + 2 * bar) * 48000), (size_t) ((r.startTime + 4 * bar) * 48000));
    const double muted = rms(r.left, (size_t) ((r.startTime + 4 * bar + 0.002) * 48000),
                             (size_t) ((r.startTime + 6 * bar - 0.013) * 48000));
    CHECK(muted < open * 2e-3);
}

TEST_CASE("Engine: re-sending an equal snapshot keeps the variation; pattern edits reset it")
{
    PatchSnapshot s = basicPatch(fourOnFloor(), 0.7, 0.3, 0.9);
    const Render once = renderLive(s, 5.0, 21);
    int calls = 0;
    const Render resent = renderLive(s, 5.0, 21, 256, [&](Engine& e, int64_t) {
        PatchSnapshot copy = s; // by value, as NativeEngineClient sends it
        e.setSnapshot(copy);
        ++calls;
    });
    CHECK(calls > 100);
    CHECK(once.left == resent.left);

    PatchSnapshot other = s;
    std::get<DrumPattern>(other.modules[1].pattern).lanes[kSnare].w[6] = 1;
    const Render edited = renderLive(s, 5.0, 21, 256, [&](Engine& e, int64_t pos) {
        if (pos == 256 * 300) e.setSnapshot(other);
    });
    CHECK(edited.left != once.left);
}

TEST_CASE("Engine: knob edits glide (no reset), removing a module frees it, handles stay stable")
{
    PatchSnapshot s = basicPatch(fourOnFloor());
    Engine e;
    e.prepare(48000, 512);
    e.seed(1);
    e.setSnapshot(s);
    e.play();
    std::vector<float> l(512), r(512);
    float* out[2] = { l.data(), r.data() };
    NoteOut nb[256];
    NoteBlock notes { nb, 256, 0 };
    uint32_t drumHandle = 0;
    for (int i = 0; i < 200; ++i)
    {
        if (i == 50)
        {
            setParam(s.modules[1], "level", 0.0);
            e.setSnapshot(s);
        }
        e.process(out, 2, 512, notes);
        e.drainActivity([&](const ActivityOut& a) {
            std::string id;
            REQUIRE(e.handleToId(a.moduleHandle, id));
            if (id == "drm") drumHandle = a.moduleHandle;
        });
        e.collectGarbage();
    }
    float peak = 0;
    for (float v : l) peak = std::max(peak, std::fabs(v));
    CHECK(peak < 1e-6f); // level 0 reached by glide
    CHECK(drumHandle >= 2);
    const TransportView tv = e.transport();
    CHECK(tv.playing);
    CHECK(tv.step > 0);
    CHECK(tv.bar == tv.step / 16);
    CHECK(tv.songBar == -1);
    CHECK(tv.now == doctest::Approx(200 * 512 / 48000.0));
    CHECK(tv.nextBarTime >= tv.now);

    s.modules.erase(s.modules.begin() + 1);
    s.cables.clear();
    e.setSnapshot(s);
    e.process(out, 2, 512, notes);
    e.collectGarbage();
    std::string id;
    CHECK(e.handleToId(drumHandle, id)); // never recycled
    CHECK(id == "drm");
    CHECK(e.handleToId(1, id));
    CHECK(id == "__song");
    CHECK_FALSE(e.handleToId(9999, id));

    e.stop();
    e.process(out, 2, 512, notes);
    CHECK_FALSE(e.transport().playing);
}

TEST_CASE("Engine: stop fades sounding voices (20 ms TC) and silences within 150 ms")
{
    PatchSnapshot s = basicPatch(pattern(16, { { kOhh, { 0 } } }));
    setParam(s.modules[1], "hatDecay", 1.0); // 0.75 s open hat
    const double sr = 48000;
    const Render r = renderLive(s, 1.0, 1, 256, [&](Engine& e, int64_t pos) {
        if (pos == 256 * 40) e.stop(); // ~0.21 s, 0.13 s into the hat
    });
    const double stopT = 256 * 40 / sr;
    CHECK(rms(r.left, (size_t) ((stopT - 0.03) * sr), (size_t) (stopT * sr)) > 1e-3);
    CHECK(rms(r.left, (size_t) ((stopT + 0.15) * sr), r.left.size()) == 0.0);
    CHECK(rms(r.left, (size_t) ((stopT + 0.1) * sr), (size_t) ((stopT + 0.15) * sr)) < 1e-4);
}

TEST_CASE("Engine: output level (monitor, level^2) and master volume^2")
{
    PatchSnapshot s = basicPatch(fourOnFloor());
    const Render full = renderLive(s, 2.0, 3);
    const Render half = renderLive(s, 2.0, 3, 256, [](Engine& e, int64_t pos) {
        if (pos == 0) e.setOutputLevel(0.5f);
    });
    // monitor glides from 1 to 0.25 with a 30 ms TC; compare after it settled
    const size_t a = 48000 / 2, b = full.left.size();
    CHECK(rms(half.left, a, b) == doctest::Approx(rms(full.left, a, b) * 0.25).epsilon(0.01));
    PatchSnapshot quiet = s;
    quiet.master.volume = 0.4; // 0.16 vs 0.64
    const Render q = renderLive(quiet, 2.0, 3);
    CHECK(rms(q.left, a, b) == doctest::Approx(rms(full.left, a, b) * 0.25).epsilon(0.01));
}

TEST_CASE("OfflineRenderer: bar export length, whole-song export, determinism, WAV file")
{
    PatchSnapshot s = basicPatch(fourOnFloor(), 0.7, 0.2, 0.5);
    const auto r = OfflineRenderer::render(s, 4, 48000, 77);
    const size_t expect = (size_t) std::llround(4 * 16 * stepDur(128) * 48000);
    CHECK(r.left.size() == expect);
    CHECK(r.right.size() == expect);
    CHECK(rms(r.left, 0, r.left.size()) > 0.02);
    // the first kick sounds at frame 0 of the export (first step = start of the capture window)
    float early = 0;
    for (size_t i = 0; i < 48; ++i) early = std::max(early, std::fabs(r.left[i]));
    CHECK(early > 0.001f);
    const auto r2 = OfflineRenderer::render(s, 4, 48000, 77);
    CHECK(r.left == r2.left);
    CHECK(writeWav16(outPath("offline_4bars.wav"), r.left, r.right, 48000));

    PatchSnapshot song = s;
    song.song.enabled = false; // exportSong forces song mode on
    song.song.parts = { { "a", "A", 2, {} }, { "b", "B", 1, { "drm" } } };
    const auto sr = OfflineRenderer::render(song, -1, 44100, 1);
    CHECK(sr.left.size() == (size_t) std::llround(3 * 16 * stepDur(128) * 44100));
    const size_t barLen = (size_t) (16 * stepDur(128) * 44100);
    CHECK(rms(sr.left, 2 * barLen + 100, sr.left.size()) < rms(sr.left, 0, 2 * barLen) * 2e-3);
    CHECK(OfflineRenderer::render(s, -1, 48000, 1).left.empty()); // no parts

    const auto bytes = encodeWav16({ r.left.data(), r.right.data() }, 2, 48000);
    CHECK(bytes.size() == 44 + 8);
    CHECK(std::memcmp(bytes.data(), "RIFF", 4) == 0);
    const float pcm[2] = { 1.0f, -1.0f };
    const auto edge = encodeWav16({ pcm }, 2, 8000);
    CHECK((edge[44] | (edge[45] << 8)) == 0x7fff);
    CHECK((edge[46] | (edge[47] << 8)) == 0x8000);
}

TEST_CASE("Engine: activity ring overflow is counted, not blocking")
{
    PatchSnapshot s = basicPatch(fourOnFloor());
    s.bpm = 1000;
    s.modules[0] = clockModule("clk", "2");
    Engine e;
    e.prepare(48000, 512);
    e.setSnapshot(s);
    e.play();
    std::vector<float> l(512), r(512);
    float* out[2] = { l.data(), r.data() };
    NoteOut nb[64];
    NoteBlock notes { nb, 64, 0 };
    for (int i = 0; i < 6000; ++i) e.process(out, 2, 512, notes); // never drained
    CHECK(e.droppedActivity() > 0);
    int n = 0;
    e.drainActivity([&](const ActivityOut&) { ++n; });
    CHECK(n == 4096);
}

TEST_CASE("Engine: play() before the first snapshot starts cleanly when the graph arrives (no burst)")
{
    const double sr = 48000;
    const int64_t snapAt = 256 * 190; // ~1 s
    Engine e;
    e.prepare(sr, 256);
    e.play(); // before any snapshot
    std::vector<float> l(256), rr(256);
    float* out[2] = { l.data(), rr.data() };
    NoteOut nb[256];
    NoteBlock notes { nb, 256, 0 };
    std::vector<int64_t> kicks;
    for (int64_t pos = 0; pos < (int64_t) (3 * sr); pos += 256)
    {
        if (pos == snapAt) e.setSnapshot(basicPatch(fourOnFloor()));
        e.process(out, 2, 256, notes);
        int kicksInBlock = 0;
        for (int i = 0; i < notes.count; ++i)
            if (nb[i].midi == 36)
            {
                kicks.push_back(pos + nb[i].sampleOffset);
                ++kicksInBlock;
            }
        CHECK(kicksInBlock <= 1);
        if (pos < snapAt) CHECK_FALSE(e.transport().playing);
    }
    REQUIRE_FALSE(kicks.empty());
    CHECK(kicks.front() >= snapAt + (int64_t) (0.08 * sr) - 1);
    CHECK(e.transport().playing);
}

TEST_CASE("Engine: song scenes swap track params on the bar line, in a ramp, and render deterministically")
{
    // scene 1 = the same drums with density 0 (every step fails the density check -> silence)
    auto sceneSong = [](bool ramp) {
        PatchSnapshot s = basicPatch(fourOnFloor());
        s.song.enabled = true;
        SceneSnapshot sc;
        sc.modules = { drumsModule(fourOnFloor(), "drm", 0) };
        s.scenes = { sc };
        if (ramp)
        {
            s.song.parts = { { "p1", "A", 2, {} } };
            s.song.parts[0].ramp = { { 16, 1 } }; // second bar of one two-bar part
        }
        else
        {
            s.song.parts = { { "p1", "A", 1, {} }, { "p2", "B", 1, {} } };
            s.song.parts[1].scene = 1;
        }
        return s;
    };
    const double bar = 16 * stepDur(128);
    for (bool ramp : { false, true })
    {
        const PatchSnapshot s = sceneSong(ramp);
        const Render r = renderLive(s, 4 * bar + 0.2, 9);
        auto at = [&](double t) { return (size_t) (t * r.sr); };
        const double t0 = r.startTime;
        const double open = rms(r.left, at(t0 + 0.05), at(t0 + bar));
        CHECK(open > 0.02);
        // scene 1 from the second bar: after the kick tail of bar 0 has died the bar is silent...
        CHECK(rms(r.left, at(t0 + bar + 0.9), at(t0 + 2 * bar - 0.02)) < open * 1e-2);
        // ... and the loop wraps back into scene 0 (bar 2)
        CHECK(rms(r.left, at(t0 + 2 * bar + 0.05), at(t0 + 3 * bar)) > open * 0.5);
        // the new scene must not take effect before the bar line (bar 0 is fully audible to its end)
        CHECK(rms(r.left, at(t0 + bar - 0.5), at(t0 + bar - 0.05)) > open * 0.2);
        const Render again = renderLive(s, 4 * bar + 0.2, 9);
        CHECK(again.left == r.left);
    }
}

TEST_CASE("Engine: play(resume) continues from where stop() left off; plain play() restarts at step 0")
{
    PatchSnapshot s = basicPatch(pattern(16, { { kKick, { 0, 8 } } }));
    int64_t stopped = -1, resumed = -1, restarted = -1;
    renderLive(s, 9.0, 1, 256, [&](Engine& e, int64_t pos) {
        if (pos == 256 * 700) { e.stop(); }
        if (pos == 256 * 702) stopped = e.transport().step;
        if (pos == 256 * 800) e.play(true);
        if (pos == 256 * 900) resumed = e.transport().step;
        if (pos == 256 * 950) e.stop();
        if (pos == 256 * 1000) e.play();
        if (pos == 256 * 1100) restarted = e.transport().step;
    });
    CHECK(stopped > 20);
    CHECK(resumed >= stopped);
    CHECK(resumed < stopped + 16);
    CHECK(restarted < 16);
}
