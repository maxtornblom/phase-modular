// RANDMEM: memory loop, T modes, X CLK, seeding, the XM / RY taps, and the self clock.
#include "ModularUtil.h"
#include "modules/Bass.h" // Harmony
#include "modules/Sequencers3.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

using namespace phase;
using namespace phase::test;

namespace
{
struct Ev { uint8_t port; double time, midi, dur; };
struct RecHost final : ModuleHost
{
    std::vector<Ev> ev;
    void activity(uint32_t, double, float) noexcept override {}
    void note(uint32_t, double, uint8_t, float, float) noexcept override {}
    double sampleRate() const noexcept override { return 48000; }
    double now() const noexcept override { return 0; }
    void emitNotePort(uint32_t, uint8_t port, const NoteEvent& e) noexcept override { ev.push_back({ port, e.time, e.midi, e.dur }); }
};

/** One played slot: gate bits and the X notes (if any). */
struct Slot
{
    int gates = 0;
    double x[3] { -1, -1, -1 };
    bool operator==(const Slot& o) const { return gates == o.gates && x[0] == o.x[0] && x[1] == o.x[1] && x[2] == o.x[2]; }
};

constexpr double kDur = 0.25;

/** `ticks` T CLK ticks of kDur s; the events grouped per tick (jitter must be 0). */
std::vector<Slot> runSlots(const RandMemParams& p, int ticks, uint32_t seed = 7)
{
    RandMemState st(1);
    st.seed(seed);
    Harmony h;
    RecHost host;
    for (int i = 0; i < ticks; ++i) st.onClock(p, h, Tick { i, i, i * kDur, kDur }, host);
    std::vector<Slot> s((size_t) ticks);
    for (const Ev& e : host.ev)
    {
        Slot& sl = s[(size_t) std::lround(e.time / kDur)];
        if (e.port < 3) sl.gates |= 1 << e.port;
        else sl.x[e.port - 3] = e.midi;
    }
    return s;
}

RandMemParams base()
{
    RandMemParams p;
    p.memory = 0;
    return p;
}

TimeGrid grid48()
{
    TimeGrid g;
    g.sr = 48000;
    g.invSr = 1.0 / 48000;
    return g;
}

ModuleSnapshot mod(const std::string& id, ModuleType t, std::vector<std::pair<std::string, ParamValue>> params = {})
{
    ModuleSnapshot m;
    m.id = id;
    m.type = t;
    m.params = std::move(params);
    return m;
}
} // namespace

TEST_CASE("RANDMEM: MEMORY 0.5 repeats exactly after LENGTH, 0 and 1 keep changing")
{
    RandMemParams p = base();
    p.length = 5;
    p.spread = 1;
    p.memory = 0.5;
    const std::vector<Slot> locked = runSlots(p, 60);
    for (size_t i = 5; i < locked.size(); ++i) CHECK(locked[i] == locked[i - 5]);
    for (double m : { 0.0, 1.0 })
    {
        p.memory = m;
        const std::vector<Slot> free = runSlots(p, 200);
        int differs = 0;
        for (size_t i = 5; i < free.size(); ++i) differs += !(free[i] == free[i - 5]);
        CHECK(differs > 150);
    }
    // between: some slots kept, some new
    p.memory = 0.3; // p(new) = 0.16
    const std::vector<Slot> mid = runSlots(p, 400);
    int differs = 0;
    for (size_t i = 5; i < mid.size(); ++i) differs += !(mid[i] == mid[i - 5]);
    CHECK(differs > 20);
    CHECK(differs < 200);
}

TEST_CASE("RANDMEM: T MODE distributions")
{
    auto counts = [](const RandMemParams& p, int n, int perSlot[8], int fires[3]) {
        const std::vector<Slot> s = runSlots(p, n);
        for (int k = 0; k < 8; ++k) perSlot[k] = 0;
        for (int k = 0; k < 3; ++k) fires[k] = 0;
        for (const Slot& sl : s)
        {
            ++perSlot[sl.gates];
            for (int k = 0; k < 3; ++k) fires[k] += (sl.gates >> k) & 1;
        }
        return s;
    };
    const int n = 4000;
    int per[8], f[3];
    SUBCASE("coin: exactly one output, weights (1-b)^2, 2b(1-b), b^2")
    {
        RandMemParams p = base();
        p.tbias = 0.5;
        counts(p, n, per, f);
        CHECK(per[1] + per[2] + per[4] == n);
        CHECK(f[0] == doctest::Approx(0.25 * n).epsilon(0.12));
        CHECK(f[1] == doctest::Approx(0.5 * n).epsilon(0.08));
        CHECK(f[2] == doctest::Approx(0.25 * n).epsilon(0.12));
        p.tbias = 0;
        counts(p, n, per, f);
        CHECK(f[0] == n);
        p.tbias = 1;
        counts(p, n, per, f);
        CHECK(f[2] == n);
    }
    SUBCASE("cluster: one output, repeats the last one more often than coin")
    {
        RandMemParams p = base();
        p.tmode = RandMemParams::cluster;
        const std::vector<Slot> s = counts(p, n, per, f);
        CHECK(per[1] + per[2] + per[4] == n);
        int rep = 0;
        for (size_t i = 1; i < s.size(); ++i) rep += s[i].gates == s[i - 1].gates;
        // coin at b = .5 repeats with p = .375; cluster: .6 + .4 * .375 = .75
        CHECK((double) rep / n == doctest::Approx(0.75).epsilon(0.08));
    }
    SUBCASE("drums: T1 on the beats, T2 on the backbeats, T3 fills by bias")
    {
        RandMemParams p = base();
        p.tmode = RandMemParams::drums;
        p.tbias = 0.2;
        const std::vector<Slot> s = runSlots(p, n);
        int t1On = 0, t1Off = 0, t2On = 0, t2Off = 0, t3 = 0;
        for (size_t i = 0; i < s.size(); ++i)
        {
            const int pos = (int) (i % 4);
            (pos == 0 ? t1On : t1Off) += s[i].gates & 1;
            (pos == 2 ? t2On : t2Off) += (s[i].gates >> 1) & 1;
            t3 += (s[i].gates >> 2) & 1;
        }
        CHECK(t1On > 0.8 * n / 4);
        CHECK(t1Off < 0.1 * n * 3 / 4);
        CHECK(t2On > 0.75 * n / 4);
        CHECK(t2Off < 0.1 * n * 3 / 4);
        p.tbias = 0.9;
        const std::vector<Slot> dense = runSlots(p, n);
        int t3d = 0;
        for (const Slot& sl : dense) t3d += (sl.gates >> 2) & 1;
        CHECK(t3d > 2 * t3);
    }
    SUBCASE("indep: each output 0.5 -+ lean")
    {
        RandMemParams p = base();
        p.tmode = RandMemParams::indep;
        counts(p, n, per, f);
        for (int k = 0; k < 3; ++k) CHECK(f[k] == doctest::Approx(0.5 * n).epsilon(0.08));
        CHECK(per[7] == doctest::Approx(0.125 * n).epsilon(0.2)); // independent: all three together 1/8
        p.tbias = 0.8;
        counts(p, n, per, f);
        CHECK(f[0] == doctest::Approx(0.2 * n).epsilon(0.15));
        CHECK(f[2] == doctest::Approx(0.8 * n).epsilon(0.06));
    }
    SUBCASE("divider: T2 every 2nd T1, T3 every 4th")
    {
        RandMemParams p = base();
        p.tmode = RandMemParams::divider;
        p.tbias = 0; // T1 every slot
        const std::vector<Slot> s = counts(p, 64, per, f);
        CHECK(f[0] == 64);
        CHECK(f[1] == 32);
        CHECK(f[2] == 16);
        for (const Slot& sl : s)
            if (sl.gates & 4) CHECK((sl.gates & 2) != 0);
        p.tbias = 0.5;
        counts(p, n, per, f);
        CHECK(f[0] == doctest::Approx(0.6 * n).epsilon(0.08));
        CHECK(f[1] == doctest::Approx(f[0] / 2.0).epsilon(0.02));
    }
    SUBCASE("three: one state at a time, moving on with p = bias")
    {
        RandMemParams p = base();
        p.tmode = RandMemParams::three;
        p.tbias = 0;
        counts(p, 200, per, f);
        CHECK(f[0] == 200); // never moves
        p.tbias = 0.3;
        const std::vector<Slot> s = counts(p, n, per, f);
        CHECK(per[1] + per[2] + per[4] == n);
        int changes = 0;
        for (size_t i = 1; i < s.size(); ++i) changes += s[i].gates != s[i - 1].gates;
        CHECK((double) changes / n == doctest::Approx(0.3).epsilon(0.12));
    }
    SUBCASE("markov: one output, all three states visited")
    {
        RandMemParams p = base();
        p.tmode = RandMemParams::markov;
        counts(p, n, per, f);
        CHECK(per[1] + per[2] + per[4] == n);
        for (int k = 0; k < 3; ++k) CHECK(f[k] > n / 20);
    }
}

TEST_CASE("RANDMEM: T RANGE, JITTER and WIDTH")
{
    RandMemState st(1);
    st.seed(3);
    Harmony h;
    RandMemParams p = base();
    p.trange = 2; // x4: four slots per tick
    p.tbias = 0;  // coin, all on T1
    p.gwidth = 0.5;
    RecHost host;
    st.onClock(p, h, Tick { 0, 0, 0, 1.0 }, host);
    std::vector<double> t1;
    for (const Ev& e : host.ev)
        if (e.port == 0)
        {
            t1.push_back(e.time);
            CHECK(e.dur == doctest::Approx(0.125));
        }
    REQUIRE(t1.size() == 4);
    for (int k = 0; k < 4; ++k) CHECK(t1[(size_t) k] == doctest::Approx(0.25 * k));
    // quarter: a slot on every 4th tick, a slot as long as 4 ticks
    p.trange = 0;
    host.ev.clear();
    for (int i = 0; i < 8; ++i) st.onClock(p, h, Tick { i, i, i * 0.25, 0.25 }, host);
    t1.clear();
    for (const Ev& e : host.ev)
        if (e.port == 0)
        {
            t1.push_back(e.time);
            CHECK(e.dur == doctest::Approx(0.5));
        }
    REQUIRE(t1.size() == 2);
    CHECK(t1[0] == doctest::Approx(0.0));
    CHECK(t1[1] == doctest::Approx(1.0));
    // JITTER 1 delays by up to half a slot, never more
    p.trange = 1;
    p.jitter = 1;
    host.ev.clear();
    for (int i = 0; i < 200; ++i) st.onClock(p, h, Tick { i, i, i * 0.25, 0.25 }, host);
    double maxLate = 0;
    for (const Ev& e : host.ev)
        if (e.port == 0)
        {
            const double late = e.time - std::floor(e.time / 0.25 + 1e-9) * 0.25;
            CHECK(late >= 0);
            maxLate = std::max(maxLate, late);
        }
    CHECK(maxLate > 0.08);
    CHECK(maxLate <= 0.125 + 1e-9);
}

TEST_CASE("RANDMEM: X notes follow X CLK when patched, the gates otherwise; ranges, modes and STEPS")
{
    Harmony h; // key 9 (A), minor
    RandMemParams p = base();
    RecHost host;
    RandMemState st(1);
    st.seed(5);
    // unpatched: X1..X3 with every slot that fires (coin: every slot)
    for (int i = 0; i < 8; ++i) st.onClock(p, h, Tick { i, i, i * 0.25, 0.25 }, host);
    int xs = 0;
    for (const Ev& e : host.ev) xs += e.port >= 3;
    CHECK(xs == 24);
    // patched: the T ticks send no X, the X CLK ticks do (at their own times)
    p.xclkPatched = true;
    host.ev.clear();
    for (int i = 0; i < 8; ++i) st.onClock(p, h, Tick { i, i, i * 0.25, 0.25 }, host);
    for (const Ev& e : host.ev) CHECK(e.port < 3);
    host.ev.clear();
    for (int i = 0; i < 3; ++i) st.onXClock(p, h, Tick { i, i, 0.1 + i * 0.7, 0.7 }, host);
    REQUIRE(host.ev.size() == 9);
    for (const Ev& e : host.ev)
    {
        CHECK(e.port >= 3);
        CHECK(std::fabs((e.time - 0.1) / 0.7 - std::round((e.time - 0.1) / 0.7)) < 1e-9);
    }
    // ranges (STEPS 1: notes of the patch scale)
    auto xNotes = [&](const RandMemParams& q, int n) {
        RandMemState s(2);
        s.seed(9);
        RecHost hh;
        for (int i = 0; i < n; ++i) s.onClock(q, h, Tick { i, i, i * 0.25, 0.25 }, hh);
        std::vector<Ev> x;
        for (const Ev& e : hh.ev)
            if (e.port >= 3) x.push_back(e);
        return x;
    };
    RandMemParams q = base();
    q.spread = 1;
    for (int r = 0; r < 3; ++r)
    {
        q.xrange = (uint8_t) r;
        const double lo = r == 2 ? 0 : 48, hi = r == 0 ? 72 : r == 1 ? 108 : 120;
        double mn = 1e9, mx = -1e9;
        for (const Ev& e : xNotes(q, 300))
        {
            mn = std::min(mn, e.midi), mx = std::max(mx, e.midi);
            const int pc = (((int) std::lround(e.midi) - h.key) % 12 + 12) % 12;
            bool inScale = false;
            for (int i = 0; i < h.scale->n; ++i) inScale |= h.scale->steps[i] == pc;
            CHECK(inScale);
            CHECK(e.midi == std::round(e.midi));
        }
        CHECK(mn >= lo - 2);
        CHECK(mx <= hi + 2);
        CHECK(mx - mn > (hi - lo) * 0.4);
    }
    // STEPS 0: raw voltages (not all on semitones)
    q.xrange = 0;
    q.steps = 0;
    int off = 0;
    for (const Ev& e : xNotes(q, 100)) off += std::fabs(e.midi - std::round(e.midi)) > 0.01;
    CHECK(off > 200);
    // XMODE tilt: X1 lower than X3 on average; mid: X2 mirrors the bias
    q.steps = 1;
    q.xmode = 2;
    double sum[3] {};
    for (const Ev& e : xNotes(q, 400)) sum[e.port - 3] += e.midi;
    CHECK(sum[0] < sum[1]);
    CHECK(sum[1] < sum[2]);
    q.xmode = 1;
    q.xbias = 0.9;
    for (double& v : sum) v = 0;
    for (const Ev& e : xNotes(q, 400)) sum[e.port - 3] += e.midi;
    CHECK(sum[1] < sum[0] - 400 * 6);
}

TEST_CASE("RANDMEM: the same seed plays the same, another seed plays something else")
{
    RandMemParams p = base();
    p.tmode = RandMemParams::markov;
    p.jitter = 0.5;
    auto run = [&](uint32_t seed) {
        RandMemState st(1);
        st.seed(seed);
        Harmony h;
        RecHost host;
        for (int i = 0; i < 64; ++i) st.onClock(p, h, Tick { i, i, i * 0.25, 0.25 }, host);
        return host.ev;
    };
    const auto a = run(11), b = run(11), c = run(12);
    REQUIRE(a.size() == b.size());
    for (size_t i = 0; i < a.size(); ++i) CHECK((a[i].port == b[i].port && a[i].time == b[i].time && a[i].midi == b[i].midi));
    bool same = a.size() == c.size();
    for (size_t i = 0; same && i < a.size(); ++i) same = a[i].port == c[i].port && a[i].time == c[i].time && a[i].midi == c[i].midi;
    CHECK_FALSE(same);
}

TEST_CASE("RANDMEM: XM taps hold (STEPS 1) or glide (STEPS < 1) to the X voltages; RY is a smooth +-1 random")
{
    Harmony h;
    RandMemParams p = base();
    p.spread = 1;
    RandMemState st(1);
    st.seed(4);
    RecHost host;
    const TimeGrid g = grid48();
    std::vector<float> xm, ry;
    auto renderTo = [&](double seconds) {
        const int64_t total = (int64_t) (seconds * 48000);
        for (int64_t f = (int64_t) xm.size(); f < total; f += kChunk)
        {
            st.render(kChunk, g, f);
            xm.insert(xm.end(), st.tap(0), st.tap(0) + kChunk);
            ry.insert(ry.end(), st.tap(3), st.tap(3) + kChunk);
        }
    };
    for (int i = 0; i < 16; ++i)
    {
        st.onClock(p, h, Tick { i, i, i * 0.25, 0.25 }, host);
        renderTo((i + 1) * 0.25);
    }
    // STEPS 1: just before each next slot XM1 = (X1 - 60) / 12
    std::vector<double> x1;
    for (const Ev& e : host.ev)
        if (e.port == 3) x1.push_back(e.midi);
    REQUIRE(x1.size() == 16);
    int distinct = 0;
    for (int i = 0; i < 15; ++i)
    {
        const size_t f = (size_t) ((i + 1) * 0.25 * 48000) - 10;
        CHECK(xm[f] == doctest::Approx((x1[(size_t) i] - 60) / 12).epsilon(1e-5));
        distinct += x1[(size_t) i + 1] != x1[(size_t) i];
    }
    CHECK(distinct > 5);
    // RY within +-1, moving, and smooth (no steps)
    float mn = 1, mx = -1, jump = 0;
    for (size_t i = 1; i < ry.size(); ++i) mn = std::min(mn, ry[i]), mx = std::max(mx, ry[i]), jump = std::max(jump, std::fabs(ry[i] - ry[i - 1]));
    CHECK(mn >= -1.0f);
    CHECK(mx <= 1.0f);
    CHECK(mx - mn > 0.3f);
    CHECK(jump < 0.001f);
    // STEPS 0: XM1 glides over the whole slot (half-way at mid-slot)
    p.steps = 0;
    const size_t before = xm.size();
    host.ev.clear();
    st.onClock(p, h, Tick { 16, 16, 4.0, 0.25 }, host);
    renderTo(4.25);
    const double from = xm[before - 1], to = (host.ev[1].midi - 60) / 12; // ev[0] = the gate, then X1
    REQUIRE(host.ev[1].port == 3);
    CHECK(xm[(size_t) (4.125 * 48000)] == doctest::Approx(from + (to - from) * 0.5).epsilon(0.01));
}

TEST_CASE("RANDMEM in the engine: self clock at RATE when T CLK is unpatched, T CLK when it is; taps play; CV reaches the knobs")
{
    auto patch = [](std::vector<std::pair<std::string, ParamValue>> params, bool tclk) {
        PatchSnapshot s;
        s.bpm = 120; // a 16th = 0.125 s
        s.key = 0;
        s.modules = { modClock(), mod("rm", ModuleType::randmem, std::move(params)), oscModule("osc", 220, 0.5), mod("vca", ModuleType::vca), outputModule() };
        s.cables = { cable("a1", "osc", "out", "vca", "in"), cable("a2", "vca", "out", "out", "in"), cable("m1", "rm", "ry", "vca", "amp") };
        if (tclk) s.cables.push_back(cable("c1", "clk", "s16", "rm", "tclk"));
        return s;
    };
    auto gaps = [](const Render& r) {
        std::vector<double> t;
        for (const auto& n : r.notes) t.push_back(noteTime(r, n));
        std::vector<double> d;
        for (size_t i = 1; i < t.size(); ++i) d.push_back(t[i] - t[i - 1]);
        return d;
    };
    // coin mode fires every slot: one X1 note per tick
    for (auto [rate, gap] : { std::pair { "s16", 0.125 }, std::pair { "s8", 0.25 }, std::pair { "s4", 0.5 }, std::pair { "bar", 2.0 } })
    {
        const Render r = renderLive(patch({ { "rmrate", std::string(rate) } }, false), 4.5);
        const std::vector<double> d = gaps(r);
        REQUIRE(d.size() >= 1);
        for (double x : d) CHECK(x == doctest::Approx(gap).epsilon(0.01));
    }
    // T CLK patched: the clock (s16), RATE ignored
    {
        const Render r = renderLive(patch({ { "rmrate", std::string("bar") } }, true), 2.0);
        const std::vector<double> d = gaps(r);
        REQUIRE(d.size() >= 10);
        for (double x : d) CHECK(x == doctest::Approx(0.125).epsilon(0.01));
    }
    // RY through the VCA: sound, and the same seed renders the same
    {
        const Render a = renderLive(patch({}, false), 3.0), b = renderLive(patch({}, false), 3.0);
        CHECK(rms(a.left, 4800, a.left.size()) > 0.005);
        CHECK(a.left == b.left);
        const Render c = renderLive(patch({}, false), 3.0, 2);
        CHECK(a.left != c.left);
    }
    // RATE CV: a slow square LFO at full depth holds +-1 for the whole render: two rate steps away from 1/4
    // (1/16 or 1 bar, whichever sign the square starts on), never the knob's own 1/4
    {
        PatchSnapshot s = patch({ { "rmrate", std::string("s4") } }, false);
        s.modules.push_back(mod("lfo", ModuleType::lfo, { { "shape", std::string("square") }, { "rate", 0.01 }, { "depth", 1.0 } }));
        s.cables.push_back(cable("m2", "lfo", "out", "rm", "rmratecv"));
        const Render r = renderLive(s, 4.5);
        const std::vector<double> d = gaps(r);
        REQUIRE(d.size() >= 2);
        for (size_t i = 1; i < d.size(); ++i) CHECK((std::fabs(d[i] - 0.125) < 0.01 || std::fabs(d[i] - 2.0) < 0.01));
    }
    // and in the state itself: CV latched per chunk, read by the next tick
    {
        RandMemState st(1);
        RandMemParams p;
        p.rate = 2;
        CHECK(st.selfSteps(p) == 4);
        const float plus[kChunk] = { 0, 0, 1.0f }; // (the last sample counts)
        float buf[kChunk];
        std::fill(buf, buf + kChunk, 1.0f);
        st.latchCv(0, buf, kChunk);
        CHECK(st.selfSteps(p) == 16);
        st.latchCv(0, plus, 3);
        CHECK(st.selfSteps(p) == 16);
        st.latchCv(0, nullptr, kChunk);
        CHECK(st.selfSteps(p) == 4);
    }
}

// ---------------------------------------------------------------- HARMONY

namespace
{
constexpr double kStep = 0.125; // one 16th
const int kMinor = 0;           // kScales[0]

HarmonyModParams cMinor()
{
    HarmonyModParams p;
    p.key = 0;
    p.scale = kMinor;
    p.lead = false;
    return p;
}

/** `ticks` 16ths; the events of one chord (the four tones, root first) at the tick each chord change fell on. */
struct Chords
{
    std::vector<int> at;                  // tick index of each CHANGE
    std::vector<std::array<double, 4>> t; // ROOT 3RD 5TH 7TH
    std::vector<double> bass, dur;
};

Chords runChords(const HarmonyModParams& p, int ticks, HarmonyModState* keep = nullptr, const Harmony& h = Harmony {})
{
    HarmonyModState local(1);
    HarmonyModState& st = keep ? *keep : local;
    RecHost host;
    for (int i = 0; i < ticks; ++i) st.onClock(p, h, Tick { i, i, i * kStep, kStep }, host);
    Chords c;
    for (const Ev& e : host.ev)
    {
        if (e.port == HarmonyModState::outChange) c.at.push_back((int) std::lround(e.time / kStep)), c.t.emplace_back();
        else if (e.port == HarmonyModState::outBass) c.bass.push_back(e.midi), c.dur.push_back(e.dur);
        else if (e.port >= HarmonyModState::outRoot) c.t.back()[(size_t) (e.port - HarmonyModState::outRoot)] = e.midi;
    }
    return c;
}
} // namespace

TEST_CASE("HARMONY: a chord every BARS bars, wrapping at LENGTH; dur is the chord length")
{
    HarmonyModParams p = cMinor();
    p.bars = 2, p.len = 3;
    p.deg[0] = 0, p.deg[1] = 3, p.deg[2] = 4;
    const Chords c = runChords(p, 32 * 7);
    REQUIRE(c.at.size() == 7);
    for (size_t i = 0; i < 7; ++i) CHECK(c.at[i] == (int) i * 32);
    // roots (C minor, degree 0 / 3 / 4, folded into 48..59): C F G C F G C
    const double want[3] = { 48, 53, 55 };
    for (size_t i = 0; i < 7; ++i) CHECK(c.t[i][0] == want[i % 3]);
    for (size_t i = 0; i < 7; ++i) CHECK(c.bass[i] == want[i % 3] - 12);
    CHECK(c.dur[0] == doctest::Approx(32 * kStep));
    p.bars = 1, p.len = 1;
    CHECK(runChords(p, 16 * 3).at == std::vector<int> { 0, 16, 32 }); // one slot: the same chord again each bar
}

TEST_CASE("HARMONY: PUSH moves the changes earlier by that many 16ths; RESET restarts at the first chord")
{
    HarmonyModParams p = cMinor();
    p.bars = 1, p.len = 4;
    p.push = 3;
    const Chords c = runChords(p, 16 * 3 + 2);
    CHECK(c.at == std::vector<int> { 0, 13, 29, 45 });
    CHECK(c.t[0][0] == 48); // the first chord is slot 1 (i)
    CHECK(c.t[1][0] == 56); // slot 2 (VI) on the bar line minus 3
    p.push = 0;
    HarmonyModState st(1);
    RecHost host;
    const Harmony h;
    for (int i = 0; i < 20; ++i) st.onClock(p, h, Tick { i, i, i * kStep, kStep }, host);
    st.onReset(Tick { 20, 20, 20 * kStep, kStep });
    host.ev.clear();
    for (int i = 20; i < 22; ++i) st.onClock(p, h, Tick { i, i, i * kStep, kStep }, host);
    int roots = 0;
    for (const Ev& e : host.ev)
        if (e.port == HarmonyModState::outRoot)
        {
            ++roots; // chord i again, on the reset tick
            CHECK(e.midi == 48);
            CHECK(e.time == doctest::Approx(20 * kStep));
        }
    CHECK(roots == 1);
}

TEST_CASE("HARMONY: COLOR tones in C minor, stacked above the root")
{
    HarmonyModParams p = cMinor();
    p.bars = 1, p.len = 1, p.deg[0] = 0;
    const std::array<double, 4> want[6] = {
        { 48, 51, 55, 58 }, // 7th: C Eb G Bb
        { 48, 51, 55, 60 }, // triad (+ the root up)
        { 48, 51, 58, 62 }, // 9th: C Eb Bb D
        { 48, 53, 55, 58 }, // sus4: C F G Bb
        { 48, 50, 51, 55 }, // add2: C D Eb G
        { 48, 55, 58, 65 }, // 11th: C G Bb F
    };
    for (int col = 0; col < 6; ++col)
    {
        p.color = (uint8_t) col;
        const Chords c = runChords(p, 1);
        REQUIRE(c.t.size() == 1);
        CHECK(c.t[0] == want[col]);
        CHECK(c.bass[0] == 36);
    }
    // the patch key / scale when the module's are unset (A minor from the patch)
    p.key = -1, p.scale = -1, p.color = 0;
    Harmony h;
    h.key = 9;
    const Chords a = runChords(p, 1, nullptr, h);
    CHECK(a.t[0] == std::array<double, 4> { 57, 60, 64, 67 });
}

TEST_CASE("HARMONY: LEAD moves the outputs less than the stacked order")
{
    HarmonyModParams p = cMinor();
    p.bars = 1, p.len = 8;
    for (int i = 0; i < 8; ++i) p.deg[i] = (i * 3) % 7;
    auto movement = [&](bool lead) {
        p.lead = lead;
        const Chords c = runChords(p, 16 * 8);
        double total = 0;
        for (size_t i = 1; i < c.t.size(); ++i)
            for (size_t k = 0; k < 4; ++k) total += std::fabs(c.t[i][k] - c.t[i - 1][k]);
        for (const auto& ch : c.t)
            for (double m : ch) CHECK((m >= 48 && m <= 84));
        return total;
    };
    const double stacked = movement(false), led = movement(true);
    CHECK(led < stacked);
    // every chord keeps its four pitch classes: the same set of notes, only spread differently
    p.lead = true;
    const Chords c = runChords(p, 16 * 8);
    HarmonyModParams q = p;
    q.lead = false;
    const Chords s = runChords(q, 16 * 8);
    for (size_t i = 0; i < c.t.size(); ++i)
    {
        std::array<int, 4> a, b;
        for (size_t k = 0; k < 4; ++k) a[k] = (int) c.t[i][k] % 12, b[k] = (int) s.t[i][k] % 12;
        std::sort(a.begin(), a.end()), std::sort(b.begin(), b.end());
        CHECK(a == b);
    }
}

TEST_CASE("HARMONY: IN notes move to the nearest chord tone; a tie goes up; BASS IN gives the root; the chord is the one sounding at the note's time")
{
    HarmonyModParams p = cMinor();
    p.bars = 1, p.len = 2;
    p.deg[0] = 0, p.deg[1] = 3; // Cm7 (C Eb G Bb), then Fm7 (F Ab C Eb)
    p.push = 0;
    HarmonyModState st(1);
    RecHost host;
    const Harmony h;
    for (int i = 0; i < 17; ++i) st.onClock(p, h, Tick { i, i, i * kStep, kStep }, host); // both chords are queued: C at 0, F at 16 * kStep
    auto harmonise = [&](int in, double midi, double time) {
        host.ev.clear();
        NoteEvent e { time, midi, 0.6, 0.3, true, true };
        st.onNote(p, in, e, host);
        REQUIRE(host.ev.size() == 1);
        CHECK(host.ev[0].port == HarmonyModState::outIn + in);
        CHECK(host.ev[0].time == time);
        CHECK(host.ev[0].dur == 0.3);
        return host.ev[0].midi;
    };
    CHECK(harmonise(0, 60, 0.5) == 60); // already a chord tone
    CHECK(harmonise(0, 62, 0.5) == 63); // D: Eb above and C below are one step away: up
    CHECK(harmonise(0, 61, 0.5) == 63); // C#: snaps to D (a tie goes up), then Eb
    CHECK(harmonise(1, 65, 0.5) == 67); // F: G above, Eb below (a step each way): up
    CHECK(harmonise(2, 69, 0.5) == 70); // A: Bb
    CHECK(harmonise(3, 72 + 2, 0.5) == 75);
    // the second chord from its time on (F Ab C Eb)
    CHECK(harmonise(0, 65, 16 * kStep) == 65);
    CHECK(harmonise(0, 66, 16 * kStep + 0.1) == 68); // F# -> G -> Ab
    CHECK(harmonise(0, 66, 16 * kStep - 0.01) == 67); // still the first chord: F# -> G
    // BASS IN: the root of the chord, in the octave nearest the input
    p.bassIn = 2;
    CHECK(harmonise(2, 70, 0.5) == 72);
    CHECK(harmonise(2, 52, 0.5) == 48);
    CHECK(harmonise(2, 54, 0.5) == 60); // 6 away both ways: up
    CHECK(harmonise(2, 70, 16 * kStep) == 65);
    CHECK(harmonise(2, 40, 16 * kStep) == 41);
    CHECK(harmonise(0, 62, 0.5) == 63); // the other INs are still harmonised
}

TEST_CASE("HARMONY in the engine: self clock when CLK is unpatched, the clock when it is; a sequencer through IN -> OUT plays")
{
    auto harmonyMod = [](std::vector<std::pair<std::string, ParamValue>> params) {
        ModuleSnapshot m;
        m.id = "hm";
        m.type = ModuleType::harmony;
        m.params = std::move(params);
        return m;
    };
    auto times = [](const PatchSnapshot& s, const Render& r) { return noteTimesOf(s, r, "acd"); };
    // no CLK cable: the master 16ths at 120 bpm (a bar = 2 s); ROOT -> acid CV: one note per chord
    {
        PatchSnapshot s;
        s.bpm = 120;
        s.modules = { modClock(), harmonyMod({ { "hbars", 1.0 } }), acidModule(), outputModule() };
        s.cables = { cable("n1", "hm", "hroot", "acd", "cv"), cable("a1", "acd", "out", "out", "in") };
        const Render r = renderLive(s, 5.0);
        const std::vector<double> t = times(s, r);
        REQUIRE(t.size() == 3);
        CHECK(t[1] - t[0] == doctest::Approx(2.0).epsilon(0.01));
        CHECK(t[2] - t[1] == doctest::Approx(2.0).epsilon(0.01));
        CHECK(rms(r.left, 0, r.left.size()) > 0.005);
    }
    // CLK patched (the 1/8-note out): every tick counts, so a one-bar chord lasts 16 ticks = 4 s
    {
        PatchSnapshot s;
        s.bpm = 120;
        s.modules = { modClock(), harmonyMod({ { "hbars", 1.0 } }), acidModule(), outputModule() };
        s.cables = { cable("n1", "hm", "hroot", "acd", "cv"), cable("a1", "acd", "out", "out", "in"), cable("c1", "clk", "s8", "hm", "clk") };
        const Render r = renderLive(s, 9.0);
        const std::vector<double> t = times(s, r);
        REQUIRE(t.size() == 3);
        CHECK(t[1] - t[0] == doctest::Approx(4.0).epsilon(0.01));
    }
    // sequencer -> IN 1 -> OUT 1 -> acid: every note still plays, and each is a tone of chord i (C minor 7th)
    {
        const NotePattern np = notePattern({ 0, 1, 2, 3, 4, 5, 6, 0 });
        auto patch = [&](bool viaHarmony) {
            PatchSnapshot s;
            s.bpm = 128;
            s.key = 0;
            s.modules = { modClock(), sequencerModule(np), acidModule(), outputModule() };
            s.cables = { cable("c1", "clk", "out", "seq", "clk"), cable("a1", "acd", "out", "out", "in") };
            if (viaHarmony)
            {
                s.modules.push_back(harmonyMod({ { "hkey", std::string("0") }, { "hscale", std::string("minor") }, { "hbars", 8.0 } }));
                s.cables.push_back(cable("n1", "seq", "cv", "hm", "hin1"));
                s.cables.push_back(cable("n2", "hm", "hout1", "acd", "cv"));
            }
            else s.cables.push_back(cable("n1", "seq", "cv", "acd", "cv"));
            return s;
        };
        const PatchSnapshot direct = patch(false), through = patch(true);
        const Render a = renderLive(direct, 4.0), b = renderLive(through, 4.0);
        const uint32_t acd = handleIn(through, "acd");
        int n = 0;
        for (const NoteAt& note : b.notes)
            if (note.note.sourceHandle == acd)
            {
                ++n;
                const int pc = note.note.midi % 12;
                CHECK((pc == 0 || pc == 3 || pc == 7 || pc == 10)); // C Eb G Bb
            }
        CHECK(n == (int) times(direct, a).size());
        CHECK(n >= 8);
        CHECK(rms(b.left, 4800, b.left.size()) > 0.005);
    }
}

// ---------------------------------------------------------------- MULTISEQ

namespace
{
struct MsEv { uint8_t port; double time, midi, vel, dur; bool slide; };
struct MsHost final : ModuleHost
{
    std::vector<MsEv> ev;
    void activity(uint32_t, double, float) noexcept override {}
    void note(uint32_t, double, uint8_t, float, float) noexcept override {}
    double sampleRate() const noexcept override { return 48000; }
    double now() const noexcept override { return 0; }
    void emitNotePort(uint32_t, uint8_t port, const NoteEvent& e) noexcept override { ev.push_back({ port, e.time, e.midi, e.vel, e.dur, e.slide }); }
    /** Events of one out port (track t's CV: 2t, gate 2t + 1, ACC 8 + t). */
    std::vector<MsEv> on(uint8_t port) const
    {
        std::vector<MsEv> r;
        for (const MsEv& e : ev)
            if (e.port == port) r.push_back(e);
        return r;
    }
};

Step msStep(int deg, float w = 0.7f)
{
    Step s;
    s.w = w;
    s.deg = deg;
    return s;
}

/** Every track empty (all rests). */
MultiSeqParams msParams()
{
    MultiSeqParams p;
    p.count = 64;
    return p;
}

Harmony msHarmony()
{
    Harmony h;
    h.key = 0; // C minor, one chord (i)
    return h;
}

void msRun(MultiSeqState& st, const MultiSeqParams& p, const Harmony& h, MsHost& host, int from, int ticks)
{
    for (int i = from; i < from + ticks; ++i) st.onClock(p, h, Tick { i, i, i * kDur, kDur }, host);
}

std::vector<int> msMidi(const std::vector<MsEv>& ev)
{
    std::vector<int> m;
    for (const MsEv& e : ev) m.push_back((int) std::lround(e.midi));
    return m;
}
} // namespace

TEST_CASE("MULTISEQ: NOTES plays its steps; LEN, DIV, OCT, ROOT, TRANS and GATE LEN")
{
    MultiSeqParams p = msParams();
    for (int i = 0; i < 16; ++i) p.steps[i] = msStep(i % 13);
    p.steps[1].oct = 1;
    p.track[0].len = 4;
    p.track[0].div = 2;
    p.track[0].gateLen = 0.25;
    MultiSeqState st(1);
    st.seed(7);
    MsHost host;
    msRun(st, p, msHarmony(), host, 0, 12);
    const std::vector<MsEv> cv = host.on(0);
    CHECK(msMidi(cv) == std::vector<int> { 48, 61, 50, 51, 48, 61 });
    CHECK(msMidi(host.on(1)) == msMidi(cv)); // the gate out carries the same notes
    for (size_t i = 0; i < cv.size(); ++i)
    {
        CHECK(cv[i].time == doctest::Approx(2.0 * (double) i * kDur));
        CHECK(cv[i].dur == doctest::Approx(0.25 * 2 * kDur));
    }
    CHECK(host.on(2).empty()); // the other tracks rest

    p.track[0].oct = -1;
    p.mroot = 3;
    p.transPatched = true;
    MultiSeqState moved(2);
    MsHost h2;
    moved.onNote(p, msHarmony(), 0, NoteEvent { 0, 62, 1, 1, false, false }, h2); // TRANS: two semitones up
    msRun(moved, p, msHarmony(), h2, 0, 1);
    CHECK(msMidi(h2.on(0)) == std::vector<int> { 48 - 12 + 3 + 2 });
}

TEST_CASE("MULTISEQ: RAT splits the step, SWING delays odd steps, CHANCE 0 plays nothing")
{
    MultiSeqParams p = msParams();
    p.steps[0] = msStep(0);
    p.steps[0].rat = 4;
    p.steps[1] = msStep(2);
    p.track[0].len = 2;
    p.track[0].swing = 0.5;
    MultiSeqState st(1);
    MsHost host;
    msRun(st, p, msHarmony(), host, 0, 2);
    const std::vector<MsEv> ev = host.on(0);
    REQUIRE(ev.size() == 5);
    for (int k = 0; k < 4; ++k)
    {
        CHECK(ev[(size_t) k].time == doctest::Approx(k * kDur / 4));
        CHECK(ev[(size_t) k].dur == doctest::Approx(0.5 * kDur / 4));
    }
    CHECK(ev[4].time == doctest::Approx(1.25 * kDur));

    p.track[0].chance = 0;
    MultiSeqState silent(2);
    MsHost none;
    msRun(silent, p, msHarmony(), none, 0, 8);
    CHECK(none.ev.empty());
}

TEST_CASE("MULTISEQ: TIE holds the note with no new gate, SLD slides into its step")
{
    MultiSeqParams p = msParams();
    p.steps[0] = msStep(0);
    p.steps[1] = msStep(5);
    p.steps[1].tie = true;
    p.steps[3] = msStep(7);
    p.steps[4] = msStep(3);
    p.steps[4].slide = true;
    p.track[0].len = 8;
    MultiSeqState st(1);
    MsHost host;
    msRun(st, p, msHarmony(), host, 0, 8);
    const std::vector<MsEv> ev = host.on(1);
    REQUIRE(ev.size() == 3);
    CHECK(ev[0].dur == doctest::Approx(1.5 * kDur)); // the step and half of the tied one
    CHECK_FALSE(ev[0].slide);
    CHECK(ev[1].time == doctest::Approx(3 * kDur));
    CHECK(ev[1].slide); // step 4 slides in: step 3 is held into it
    CHECK(ev[1].dur == doctest::Approx(1.02 * kDur));
    CHECK_FALSE(ev[2].slide);
}

TEST_CASE("MULTISEQ: ARP counts chord tones over the CHORD input")
{
    MultiSeqParams p = msParams();
    for (int i = 0; i < 5; ++i) p.steps[i] = msStep(i);
    p.track[0].mode = MultiSeqTrack::arp;
    p.track[0].len = 5;
    p.chordPatched = true;
    MultiSeqState st(1);
    MsHost host;
    st.onNote(p, msHarmony(), 1, NoteEvent { 0, 53, 1, 1, false, false }, host); // F
    msRun(st, p, msHarmony(), host, 0, 5);
    CHECK(msMidi(host.on(0)) == std::vector<int> { 53, 56, 60, 65, 68 }); // F Ab C, then up an octave

    p.track[0].type = MultiSeqTrack::power;
    MultiSeqState power(2);
    MsHost h2;
    power.onNote(p, msHarmony(), 1, NoteEvent { 0, 53, 1, 1, false, false }, h2);
    msRun(power, p, msHarmony(), h2, 0, 5);
    CHECK(msMidi(h2.on(0)) == std::vector<int> { 53, 60, 65, 72, 77 });
}

TEST_CASE("MULTISEQ: ARP follows the progression, AHEAD early, or another track's note")
{
    Harmony h = msHarmony();
    h.progression = { 0, 3 };
    h.barsPerChord = 1;
    MultiSeqParams p = msParams();
    p.steps[0] = msStep(0);
    p.track[0].mode = MultiSeqTrack::arp;
    p.track[0].len = 1;
    auto at = [&](const MultiSeqParams& q, int tick) {
        MultiSeqState st(1);
        MsHost host;
        st.onClock(q, h, Tick { tick, tick, tick * kDur, kDur }, host);
        return msMidi(host.on(0));
    };
    CHECK(at(p, 12) == std::vector<int> { 48 });
    CHECK(at(p, 16) == std::vector<int> { 53 });
    p.track[0].ahead = 4;
    CHECK(at(p, 12) == std::vector<int> { 53 });

    // track A arpeggiates over track B's current note (B is read first although it comes second)
    p.track[0].ahead = 0;
    p.track[0].src = 2;
    p.steps[MultiSeqParams::kSteps] = msStep(7); // G
    p.steps[0] = msStep(1);
    CHECK(at(p, 0) == std::vector<int> { 58 }); // the third of G in C minor: Bb
}

TEST_CASE("MULTISEQ: FOLLOW plays its own notes on each hit of its SRC")
{
    MultiSeqParams p = msParams();
    p.steps[0] = msStep(0);
    p.steps[2] = msStep(0);
    p.steps[2].rat = 2;
    p.track[0].len = 4;
    for (int i = 0; i < 16; ++i) p.steps[MultiSeqParams::kSteps + i] = msStep(i % 13);
    p.track[1].mode = MultiSeqTrack::follow;
    p.track[1].src = 1;
    p.track[1].div = 8; // (FOLLOW ignores DIV)
    MultiSeqState st(1);
    MsHost host;
    msRun(st, p, msHarmony(), host, 0, 4);
    const std::vector<MsEv> a = host.on(0), b = host.on(2);
    REQUIRE(b.size() == 3);
    CHECK(msMidi(b) == std::vector<int> { 48, 49, 50 });
    for (size_t i = 0; i < 3; ++i) CHECK(b[i].time == doctest::Approx(a[i].time));
    CHECK(b[1].dur == doctest::Approx(0.5 * kDur / 2)); // half of the ratchet hit

    // SRC CHORD: a hit per CHORD note
    p.track[1].src = 0;
    MultiSeqState chord(2);
    MsHost h2;
    chord.onNote(p, msHarmony(), 1, NoteEvent { 0, 60, 1, kDur, false, false }, h2);
    chord.onNote(p, msHarmony(), 1, NoteEvent { kDur, 60, 1, kDur, false, false }, h2);
    CHECK(msMidi(h2.on(2)) == std::vector<int> { 48, 49 });

    // two tracks following each other have no source
    p.track[0].mode = MultiSeqTrack::follow;
    p.track[0].src = 2;
    p.track[1].src = 1;
    MultiSeqState loop(3);
    MsHost h3;
    msRun(loop, p, msHarmony(), h3, 0, 8);
    CHECK(h3.ev.empty());
}

TEST_CASE("MULTISEQ: EVOLVE mutates each loop, is home again every 8th, and repeats for a seed")
{
    MultiSeqParams p = msParams();
    for (int i = 0; i < 16; i += 2) p.steps[i] = msStep(i % 13);
    p.track[0].evolve = 0.85;
    p.track[0].seed = 5;
    auto loops = [](const MultiSeqParams& q, uint32_t seed) {
        MultiSeqState st(1);
        st.seed(seed);
        MsHost host;
        msRun(st, q, msHarmony(), host, 0, 16 * 17);
        std::vector<std::vector<std::array<double, 3>>> out(17);
        for (const MsEv& e : host.on(0))
        {
            const double step = e.time / kDur;
            const int loop = (int) (step / 16 + 1e-9);
            out[(size_t) loop].push_back({ step - 16 * loop, e.midi, e.vel });
        }
        return out;
    };
    const auto a = loops(p, 1);
    CHECK(a[0].size() == 8);
    CHECK(a[8] == a[0]);
    CHECK(a[16] == a[0]);
    int differ = 0;
    for (int i = 1; i < 8; ++i) differ += a[(size_t) i] != a[0];
    CHECK(differ >= 4);
    CHECK(loops(p, 999) == a); // SEED fixes it, whatever the module's seed
    p.track[0].seed = 6;
    CHECK(loops(p, 1) != a);
    p.track[0].seed = 0; // from the module
    CHECK(loops(p, 1) == loops(p, 1));
    CHECK(loops(p, 1) != loops(p, 2));
    p.track[0].seed = 5;
    p.track[0].evolve = 1; // accumulates: loop 8 is not home
    const auto acc = loops(p, 1);
    CHECK(acc[8] != acc[0]);
}

TEST_CASE("MULTISEQ: ACC gates on accented steps and the VEL outs hold the velocity")
{
    MultiSeqParams p = msParams();
    p.steps[0] = msStep(0, 1.0f);
    p.steps[1] = msStep(0, 0.7f);
    p.track[0].len = 2;
    MultiSeqState st(1);
    MsHost host;
    msRun(st, p, msHarmony(), host, 0, 2);
    const std::vector<MsEv> acc = host.on(8);
    REQUIRE(acc.size() == 1);
    CHECK(acc[0].time == doctest::Approx(0.0));
    std::vector<float> v((size_t) (48000 * kDur * 2));
    st.renderVel(0, v.data(), (int) v.size(), grid48(), 0);
    CHECK(v[10] == doctest::Approx(1.0f));
    CHECK(v.back() == doctest::Approx(0.7f));
}

TEST_CASE("MULTISEQ: a line of two bars; without second bars of its own the first comes again")
{
    std::vector<Step> saved(128);
    for (int i = 0; i < 128; ++i) saved[(size_t) i] = msStep(i / 64 * 6 + i / 16 % 4 + i % 2); // bar, line and step all show
    auto notes = [&](int count, int line, int len) {
        MultiSeqParams p;
        p.setSteps(saved.data(), count);
        for (auto& t : p.track) t.len = len;
        MultiSeqState st(1);
        MsHost host;
        msRun(st, p, msHarmony(), host, 0, 32);
        return msMidi(host.on((uint8_t) (2 * line)));
    };
    for (int line = 0; line < 4; ++line)
    {
        CAPTURE(line);
        const auto one = notes(64, line, 16), again = notes(64, line, 32), two = notes(128, line, 32), first = notes(128, line, 16);
        REQUIRE(one.size() == 32);
        CHECK(one == again);
        CHECK(first == one);
        CHECK(std::equal(two.begin(), two.begin() + 16, one.begin()));
        for (int i = 16; i < 32; ++i) CHECK(two[(size_t) i] == one[(size_t) i] + 6);
    }
    // a length between the bars turns there
    const auto odd = notes(128, 0, 20);
    CHECK(odd[19] == odd[17]);
    CHECK(odd[20] == odd[0]);
}

TEST_CASE("MULTISEQ in the engine: clocked, it drives an acid voice")
{
    NotePattern np;
    np.length = 64;
    np.steps.assign(64, Step {});
    for (int i = 0; i < 16; i += 4) np.steps[(size_t) i] = msStep(i % 13, 1.0f);
    ModuleSnapshot ms;
    ms.id = "ms";
    ms.type = ModuleType::multiseq;
    ms.params = { { "a_gatelen", 0.5 }, { "a_div", 1.0 } };
    ms.pattern = np;
    PatchSnapshot s;
    s.bpm = 120;
    s.modules = { modClock(), ms, acidModule(), outputModule() };
    s.cables = { cable("c1", "clk", "s16", "ms", "clk"), cable("n1", "ms", "macv", "acd", "cv"), cable("a1", "acd", "out", "out", "in") };
    const Render r = renderLive(s, 3.9);
    const std::vector<double> t = noteTimesOf(s, r, "acd");
    REQUIRE(t.size() == 8); // a note every 4 sixteenths = 0.5 s
    CHECK(t[1] - t[0] == doctest::Approx(0.5).epsilon(0.01));
    CHECK(rms(r.left, 0, r.left.size()) > 0.005);
}

TEST_CASE("MULTISEQ: CHANCE draws anew after each RESET")
{
    MultiSeqParams p = msParams();
    for (int i = 0; i < 16; ++i) p.steps[i] = msStep(0);
    p.track[0].chance = 0.5;
    MultiSeqState st(1);
    st.seed(3);
    MsHost host;
    for (int i = 0; i < 16 * 4; ++i)
    {
        if (i % 16 == 0) st.onReset(Tick { i, i, i * kDur, kDur });
        st.onClock(p, msHarmony(), Tick { i, i, i * kDur, kDur }, host);
    }
    std::array<std::vector<int>, 4> bars;
    for (const MsEv& e : host.on(0))
    {
        const int step = (int) std::lround(e.time / kDur);
        bars[(size_t) (step / 16)].push_back(step % 16);
    }
    CHECK((bars[0] != bars[1] || bars[1] != bars[2] || bars[2] != bars[3]));
}

TEST_CASE("MULTISEQ in the engine: CHORD roots the ARP, VEL drives a VCA")
{
    NotePattern np;
    np.length = 64;
    np.steps.assign(64, Step {});
    for (int i = 0; i < 16; ++i) np.steps[(size_t) i] = msStep(i % 3, 1.0f);
    ModuleSnapshot ms;
    ms.id = "ms";
    ms.type = ModuleType::multiseq;
    ms.pattern = np;
    // HARMONY ROOT -> CHORD: the ARP counts the tones of its chord (C minor: C Eb G)
    {
        ModuleSnapshot hm;
        hm.id = "hm";
        hm.type = ModuleType::harmony;
        hm.params = { { "hkey", std::string("0") }, { "hscale", std::string("minor") }, { "hbars", 8.0 } };
        ModuleSnapshot arp = ms;
        arp.params = { { "a_mode", std::string("arp") } };
        PatchSnapshot s;
        s.bpm = 120;
        s.key = 0;
        s.modules = { modClock(), hm, arp, acidModule(), outputModule() };
        s.cables = { cable("c1", "clk", "s16", "ms", "clk"), cable("n0", "hm", "hroot", "ms", "chord"), cable("n1", "ms", "macv", "acd", "cv"),
                     cable("a1", "acd", "out", "out", "in") };
        const Render r = renderLive(s, 2.0);
        const uint32_t acd = handleIn(s, "acd");
        int n = 0;
        std::map<int, int> pcs;
        for (const NoteAt& note : r.notes)
            if (note.note.sourceHandle == acd) ++n, ++pcs[note.note.midi % 12];
        CHECK(n >= 12);
        CHECK(pcs.size() == 3);
        CHECK(pcs.count(0) == 1);
        CHECK(pcs.count(3) == 1);
        CHECK(pcs.count(7) == 1);
    }
    // A VEL -> VCA AMP: the oscillator sounds only while the track has a velocity
    {
        auto render = [&](const NotePattern& pat) {
            ModuleSnapshot seq = ms;
            seq.pattern = pat;
            ModuleSnapshot vca;
            vca.id = "vca";
            vca.type = ModuleType::vca;
            PatchSnapshot s;
            s.bpm = 120;
            s.modules = { modClock(), seq, oscModule(), vca, outputModule() };
            s.cables = { cable("c1", "clk", "s16", "ms", "clk"), cable("a1", "osc", "out", "vca", "in"), cable("a2", "vca", "out", "out", "in"),
                         cable("m1", "ms", "mavel", "vca", "amp") };
            return renderLive(s, 1.0);
        };
        NotePattern rests = np;
        rests.steps.assign(64, Step {});
        const Render on = render(np), off = render(rests);
        CHECK(rms(off.left, 4800, off.left.size()) < 1e-4);
        CHECK(rms(on.left, 4800, on.left.size()) > 0.02);
    }
}
