// Modular clock outputs (s16 .. t16, rst), the `rst` inputs of drumseq / sequencer.
#include "ModularUtil.h"
#include "modules/Clock.h"
#include "phase/Semantics.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace phase;
using namespace phase::test;

TEST_CASE("Clock outs: tick counts, indices and times over 8 bars (swing 0)")
{
    const double dur = stepDur(128);
    ClockParams p;
    int count[kClockOuts] = {};
    int64_t nextIndex[kClockOuts] = {};
    const uint32_t all = 0xFFFFu & ~((1u << kClockOut) | (1u << kClockRst));
    const int bars = 8;
    for (int64_t g = 0; g < 16 * bars; ++g)
    {
        const double t0 = (double) g * dur;
        clockOnStepOuts(p, Tick { g, g, t0, dur }, t0, all, [&](uint8_t out, const Tick& t) {
            CHECK(t.globalStep == g);
            CHECK(t.index == nextIndex[out]); // per-output counter: idx % len works as for `out`
            ++nextIndex[out];
            ++count[out];
            double period = 1;
            switch (out)
            {
                case kClockS16: period = 1; break;
                case kClockS8: period = 2; break;
                case kClockS4: period = 4; break;
                case kClockBar: period = 16; break;
                case kClockBar2: period = 32; break;
                case kClockBar4: period = 64; break;
                case kClockT8: period = 4.0 / 3.0; break;
                case kClockT16: period = 2.0 / 3.0; break;
                default: FAIL("unexpected out");
            }
            CHECK(std::fabs(t.time - (double) t.index * period * dur) < 1e-9);
            CHECK(std::fabs(t.dur - period * dur) < 1e-12);
            CHECK(t.time >= t0 - 1e-12);
            CHECK(t.time < t0 + dur); // at most one step of look-ahead
        });
    }
    CHECK(count[kClockS16] == 16 * bars);
    CHECK(count[kClockS8] == 8 * bars);
    CHECK(count[kClockS4] == 4 * bars);
    CHECK(count[kClockBar] == bars);
    CHECK(count[kClockBar2] == bars / 2);
    CHECK(count[kClockBar4] == bars / 4);
    CHECK(count[kClockT8] == 12 * bars);
    CHECK(count[kClockT16] == 24 * bars);
    CHECK(count[kClockOut] == 0);

    // only the requested outputs fire; run = false silences them all
    int n = 0;
    clockOnStepOuts(p, Tick { 0, 0, 0, dur }, 0, 1u << kClockBar, [&](uint8_t out, const Tick&) {
        CHECK(out == kClockBar);
        ++n;
    });
    CHECK(n == 1);
    p.run = false;
    clockOnStepOuts(p, Tick { 0, 0, 0, dur }, 0, all, [&](uint8_t, const Tick&) { FAIL("clock stopped"); });
}

TEST_CASE("Clock rst: transport start, then every resetEvery bars")
{
    const double dur = stepDur(128);
    for (int every : { 0, 1, 2, 4, 8 })
    {
        CAPTURE(every);
        ClockParams p;
        p.resetEvery = every;
        std::vector<int64_t> at;
        for (int64_t g = 0; g < 16 * 16; ++g)
        {
            Tick t {};
            if (clockResetAt(p, Tick { g, g, (double) g * dur, dur }, t))
            {
                at.push_back(g);
                CHECK(t.globalStep == g);
                CHECK(t.time == (double) g * dur);
            }
        }
        REQUIRE(!at.empty());
        CHECK(at[0] == 0);
        if (every == 0) CHECK(at.size() == 1);
        else
        {
            CHECK(at.size() == (size_t) (16 / every));
            for (size_t i = 0; i < at.size(); ++i) CHECK(at[i] == (int64_t) i * 16 * every);
        }
    }
}

namespace
{
/** drumseq with a kick on every step, clocked from `out`, -> kick voice -> output. */
PatchSnapshot kickEveryStep(const std::string& out)
{
    PatchSnapshot s;
    s.bpm = 128;
    std::vector<int> all;
    for (int i = 0; i < 16; ++i) all.push_back(i);
    s.modules = { modClock(), drumseqModule(pattern(16, { { 0, all } })), voiceModule(ModuleType::kick, "kck"), outputModule() };
    s.cables = { cable("c1", "clk", out, "dsq", "clk"), cable("g1", "dsq", "bd", "kck", "trig"),
                 cable("a1", "kck", "out", "out", "in") };
    return s;
}
} // namespace

TEST_CASE("Clock outs through the engine: s16 / s8 / s4 / bar / bar2 / t8 / t16 trigger times within 1 ms")
{
    const double dur = stepDur(128);
    const int bars = 4;
    struct Case { const char* out; double period; int perBar; };
    for (const Case& c : { Case { "s16", 1, 16 }, Case { "s8", 2, 8 }, Case { "s4", 4, 4 }, Case { "bar", 16, 1 },
                           Case { "bar2", 32, 0 }, Case { "t8", 4.0 / 3.0, 12 }, Case { "t16", 2.0 / 3.0, 24 },
                           Case { "out", 1, 16 } })
    {
        CAPTURE(c.out);
        const PatchSnapshot s = kickEveryStep(c.out);
        const Render r = renderLive(s, bars * 16 * dur + 0.2, 3);
        const std::vector<double> t = noteTimesOf(s, r, "kck");
        const double end = r.startTime + bars * 16 * dur - 1e-4;
        int inWindow = 0;
        for (size_t k = 0; k < t.size(); ++k)
        {
            CHECK(std::fabs(t[k] - (r.startTime + (double) k * c.period * dur)) <= 0.001);
            if (t[k] < end) ++inWindow;
        }
        CHECK(inWindow == (c.perBar ? c.perBar * bars : bars / 2));
        CHECK(rms(r.left, 0, r.left.size()) > 0.01);
    }
}

TEST_CASE("Clock rst restarts a drumseq pattern (length 12, reset every bar)")
{
    const double dur = stepDur(128);
    auto patch = [](bool withReset) {
        PatchSnapshot s;
        s.bpm = 128;
        s.modules = { modClock("clk", 1), drumseqModule(pattern(12, { { 0, { 0 } } })), voiceModule(ModuleType::kick, "kck"),
                      outputModule() };
        s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("g1", "dsq", "bd", "kck", "trig"),
                     cable("a1", "kck", "out", "out", "in") };
        if (withReset) s.cables.push_back(cable("r1", "clk", "rst", "dsq", "rst"));
        return s;
    };
    auto steps = [&](const PatchSnapshot& s) {
        const Render r = renderLive(s, 4 * 16 * dur + 0.1, 5);
        std::vector<int64_t> out;
        for (double t : noteTimesOf(s, r, "kck")) out.push_back(std::llround((t - r.startTime) / dur));
        return out;
    };
    CHECK(steps(patch(false)) == std::vector<int64_t> { 0, 12, 24, 36, 48, 60 });
    CHECK(steps(patch(true)) == std::vector<int64_t> { 0, 12, 16, 28, 32, 44, 48, 60, 64 });
}

TEST_CASE("Clock rst restarts a sequencer pattern; old patches (no rst cable) are unchanged")
{
    const double dur = stepDur(128);
    NotePattern np;
    np.length = 3;
    np.steps = { Step { 1, 0, 0, 1, false, false }, Step { 0, 0, 0, 1, false, false }, Step { 0, 0, 0, 1, false, false } };
    auto patch = [&](bool withReset) {
        PatchSnapshot s;
        s.bpm = 128;
        s.modules = { modClock("clk", 1), sequencerModule(np), outputModule() };
        s.cables = { cable("c1", "clk", "out", "seq", "clk") };
        if (withReset) s.cables.push_back(cable("r1", "clk", "rst", "seq", "rst"));
        return s;
    };
    auto steps = [&](const PatchSnapshot& s) {
        const Render r = renderLive(s, 2 * 16 * dur + 0.1, 5);
        std::vector<int64_t> out;
        for (double t : noteTimesOf(s, r, "seq")) out.push_back(std::llround((t - r.startTime) / dur));
        return out;
    };
    CHECK(steps(patch(false)) == std::vector<int64_t> { 0, 3, 6, 9, 12, 15, 18, 21, 24, 27, 30 });
    CHECK(steps(patch(true)) == std::vector<int64_t> { 0, 3, 6, 9, 12, 15, 16, 19, 22, 25, 28, 31, 32 });
}

TEST_CASE("Clock: a reset at transport start works again after stop + play (step 0 on the first tick)")
{
    const double dur = stepDur(128);
    PatchSnapshot s;
    s.bpm = 128;
    s.modules = { modClock("clk", 0), drumseqModule(pattern(5, { { 0, { 0 } } })), voiceModule(ModuleType::kick, "kck"),
                  outputModule() };
    s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("r1", "clk", "rst", "dsq", "rst"),
                 cable("g1", "dsq", "bd", "kck", "trig"), cable("a1", "kck", "out", "out", "in") };
    const auto stopAt = (int64_t) std::llround((7 * dur + 0.05) * 48000); // mid pattern (after step 7)
    const auto playAt = stopAt + 48000 / 2;
    const Render r = renderLive(s, 2.6, 5, 256, [&](Engine& e, int64_t pos) {
        if (pos <= stopAt && stopAt < pos + 256) e.stop();
        if (pos <= playAt && playAt < pos + 256) e.play();
    });
    const std::vector<double> t = noteTimesOf(s, r, "kck");
    // first run: steps 0 and 5; second run restarts at step 0 (fresh play) -> its first hit is the first tick
    REQUIRE(t.size() >= 4);
    CHECK(std::llround((t[1] - t[0]) / dur) == 5);
    const double secondStart = t[2];
    CHECK(secondStart > (double) playAt / 48000);
    CHECK(secondStart < (double) playAt / 48000 + 0.2); // play lead 80 ms + < 1 chunk
    CHECK(std::llround((t[3] - t[2]) / dur) == 5);
}

TEST_CASE("Clock: an earlier rst does not leak into a fresh play once the rst cable is gone")
{
    const double dur = stepDur(128);
    PatchSnapshot s;
    s.bpm = 128;
    s.modules = { modClock("clk", 1), drumseqModule(pattern(12, { { 0, { 0 } } })), voiceModule(ModuleType::kick, "kck"),
                  outputModule() };
    s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("r1", "clk", "rst", "dsq", "rst"),
                 cable("g1", "dsq", "bd", "kck", "trig"), cable("a1", "kck", "out", "out", "in") };
    PatchSnapshot unpatched = s;
    unpatched.cables.erase(unpatched.cables.begin() + 1);
    const auto stopAt = (int64_t) std::llround((20 * dur + 0.1) * 48000); // after the bar-2 reset (step 16)
    const auto playAt = stopAt + 48000 / 2;
    const Render r = renderLive(s, 4.5, 5, 256, [&](Engine& e, int64_t pos) {
        if (pos <= stopAt && stopAt < pos + 256)
        {
            e.stop();
            e.setSnapshot(unpatched);
        }
        if (pos <= playAt && playAt < pos + 256) e.play();
    });
    const std::vector<double> t = noteTimesOf(s, r, "kck");
    // first run: steps 0, 12, 16 (reset); second run (no rst): steps 0, 12, ... from its own start
    REQUIRE(t.size() >= 5);
    CHECK(std::llround((t[1] - t[0]) / dur) == 12);
    CHECK(std::llround((t[2] - t[0]) / dur) == 16);
    CHECK(t[3] > (double) playAt / 48000);
    CHECK(t[3] < (double) playAt / 48000 + 0.2); // the first tick of the new run plays step 0
    CHECK(std::llround((t[4] - t[3]) / dur) == 12);
}
