#include "TestUtil.h"
#include "modules/Clock.h"
#include "phase/Transport.h"

#include <doctest/doctest.h>

#include <cmath>
#include <map>

using namespace phase;
using namespace phase::test;

TEST_CASE("Transport: step times, swing on odd steps, tempo change lands next step")
{
    Transport t;
    t.start(0.08);
    std::vector<std::pair<int64_t, double>> got;
    double bpm = 120;
    t.schedule(10.0, [&] { return bpm; }, [] { return 0.5; },
               [&](int64_t g, double time, double dur) {
                   got.emplace_back(g, time);
                   CHECK(dur == doctest::Approx(stepDur(bpm)));
                   if (g == 9) bpm = 140; // affects step 10 onwards
               },
               20);
    REQUIRE(got.size() == 20);
    double unswung = 0.08;
    for (int k = 0; k < 20; ++k)
    {
        const double dur = stepDur(k < 10 ? 120 : 140);
        CHECK(got[(size_t) k].first == k);
        CHECK(got[(size_t) k].second == doctest::Approx(unswung + swingOffset(k, 0.5, dur)));
        unswung += dur;
    }
    CHECK(t.nextTime == doctest::Approx(unswung));
    CHECK(t.globalStep == 20);
    CHECK(t.nextBarTime(140) == doctest::Approx(unswung + 12 * stepDur(140)));
}

TEST_CASE("Clock: rates 0.25..2 tick count, index and duration")
{
    struct Case
    {
        double rate;
        int ticksPer16;
        double durMul;
    };
    for (Case c : { Case { 0.25, 4, 4 }, Case { 0.5, 8, 2 }, Case { 1, 16, 1 }, Case { 2, 32, 0.5 } })
    {
        CAPTURE(c.rate);
        ClockParams p;
        p.rate = c.rate;
        std::vector<Tick> ticks;
        int acts = 0;
        const double dur = 0.1;
        for (int64_t g = 0; g < 16; ++g)
            clockOnStep(p, Tick { g, g, 1 + (double) g * dur, dur }, [&](const Tick& t) { ticks.push_back(t); },
                        [&](double time, double v) {
                            CHECK(time == doctest::Approx(1 + (double) g * dur));
                            CHECK(v == (double) ((g / 4) % 4));
                            ++acts;
                        });
        CHECK(acts == 4);
        REQUIRE((int) ticks.size() == c.ticksPer16);
        for (size_t i = 0; i < ticks.size(); ++i)
        {
            CHECK(ticks[i].index == (int64_t) i);
            CHECK(ticks[i].dur == doctest::Approx(dur * c.durMul));
            const double expectTime = 1 + (double) i * dur * c.durMul;
            CHECK(ticks[i].time == doctest::Approx(expectTime));
        }
    }
    ClockParams off;
    off.run = false;
    int n = 0;
    clockOnStep(off, Tick { 0, 0, 0, 0.1 }, [&](const Tick&) { ++n; }, [&](double, double) { ++n; });
    CHECK(n == 0);
}

namespace
{
/** Kick on every step: one note per drum tick. */
PatchSnapshot everyStep(double bpm, double swing, const std::string& rate = "1", int length = 64)
{
    std::vector<int> all;
    for (int s = 0; s < length; ++s) all.push_back(s);
    PatchSnapshot s = basicPatch(pattern(length, { { 0, all } }));
    s.bpm = bpm;
    s.swing = swing;
    s.modules[0] = clockModule("clk", rate);
    return s;
}
} // namespace

TEST_CASE("Engine: note sample positions == round((start + k*dur + swing) * sr) within 1 sample")
{
    for (double bpm : { 90.0, 128.0, 174.0 })
        for (double swing : { 0.0, 0.35, 1.0 })
            for (double sr : { 44100.0, 48000.0 })
            {
                CAPTURE(bpm);
                CAPTURE(swing);
                CAPTURE(sr);
                const Render r = renderLive(everyStep(bpm, swing), 3.0, 1, 256, sr);
                const double dur = stepDur(bpm);
                REQUIRE(r.notes.size() > 10);
                CHECK(r.startTime == doctest::Approx(0.08));
                for (size_t k = 0; k < r.notes.size(); ++k)
                {
                    const double expect = std::round((r.startTime + (double) k * dur + swingOffset((int64_t) k, swing, dur)) * sr);
                    CHECK(std::fabs((double) r.notes[k].frame - expect) <= 1.0);
                    CHECK(r.notes[k].note.midi == 36);
                }
            }
}

TEST_CASE("Engine: mid-render bpm change switches step duration on the next step")
{
    PatchSnapshot a = everyStep(120, 0), b = everyStep(150, 0);
    const double sr = 48000;
    const Render r = renderLive(a, 4.0, 1, 256, [&](Engine& e, int64_t pos) {
        if (pos == 256 * 200) e.setSnapshot(b); // ~1.07 s in
    }, sr);
    const double d1 = stepDur(120) * sr, d2 = stepDur(150) * sr;
    int switches = 0;
    bool fast = false;
    for (size_t k = 1; k < r.notes.size(); ++k)
    {
        const double gap = (double) (r.notes[k].frame - r.notes[k - 1].frame);
        const bool isSlow = std::fabs(gap - d1) <= 1.0, isFast = std::fabs(gap - d2) <= 1.0;
        CHECK((isSlow || isFast));
        if (isFast && !fast) ++switches;
        if (isSlow) CHECK_FALSE(fast); // never back to the old tempo
        fast = fast || isFast;
    }
    CHECK(switches == 1);
}

TEST_CASE("Engine: clock rates drive drums at 0.25..2 (activity index/time)")
{
    for (const char* rate : { "0.25", "0.5", "1", "2" })
    {
        CAPTURE(rate);
        const double rv = std::atof(rate);
        const Render r = renderLive(everyStep(120, 0, rate), 2.2, 1);
        const double dur = stepDur(120) / (rv >= 1 ? rv : 1) * (rv < 1 ? std::round(1 / rv) : 1);
        std::vector<ActivityOut> drum;
        for (size_t i = 0; i < r.activity.size(); ++i)
            if (r.activityIds[i] == "drm") drum.push_back(r.activity[i]);
        // ticks scheduled before the last block's end + 20 ms lead
        const double rendered = (double) r.left.size() / r.sr;
        const int expect = (int) std::ceil((rendered + 0.02 - 0.08) / dur);
        CHECK(std::abs((int) drum.size() - expect) <= 1);
        for (size_t k = 0; k < drum.size(); ++k)
        {
            CHECK(drum[k].value == (float) (k % 64));
            CHECK(drum[k].time == doctest::Approx(0.08 + (double) k * dur));
        }
        // the clock itself reports every 4 master steps
        int clockActs = 0;
        for (const auto& id : r.activityIds) clockActs += id == "clk";
        CHECK(clockActs >= 4);
    }
}
