// Pad module (port of src/engine/modules/pad.ts). Chord tables in gen_ts_tables.h are generated from the TS.
#include "Denormals.h"
#include "TestUtil.h"
#include "gen_ts_tables.h"
#include "modules/Pad.h"
#include "phase/Semantics.h"
#include "phase/dsp/Convolver.h"

#include <doctest/doctest.h>

#include <chrono>
#include <cmath>
#include <cstring>

using namespace phase;
using namespace phase::test;

namespace
{
bool badSamples(const std::vector<float>& x)
{
    for (float v : x)
        if (!std::isfinite(v) || std::fpclassify(v) == FP_SUBNORMAL) return true;
    return false;
}

ModuleSnapshot padModule(const std::string& id = "pad", const std::string& movement = "sustain",
                         const std::string& voicing = "seventh", double chorus = 0.5, double space = 0.5)
{
    ModuleSnapshot m;
    m.id = id;
    m.type = ModuleType::pad;
    m.params = { { "movement", movement }, { "voicing", voicing }, { "wave", std::string("saw") }, { "octave", 3.0 },
                 { "detune", 12.0 },       { "attack", 0.8 },      { "release", 1.5 },             { "cutoff", 1400.0 },
                 { "res", 1.0 },           { "chorus", chorus },   { "space", space },             { "level", 0.45 } };
    return m;
}

/** clock -> pad -> output. */
PatchSnapshot padPatch(const ModuleSnapshot& pad)
{
    PatchSnapshot s;
    s.bpm = 128;
    s.modules = { clockModule(), pad, outputModule() };
    s.cables = { cable("c1", "clk", "out", pad.id, "clk"), cable("c2", pad.id, "out", "out", "in") };
    s.progression = { 0, 5, 3, 4 };
    s.barsPerChord = 1;
    return s;
}

struct MockHost final : ModuleHost
{
    double t = 0;
    std::vector<std::pair<double, float>> act;
    void activity(uint32_t, double time, float v) noexcept override { act.emplace_back(time, v); }
    void note(uint32_t, double, uint8_t, float, float) noexcept override {}
    double sampleRate() const noexcept override { return 48000; }
    double now() const noexcept override { return t; }
};

PadParams quietParams(PadParams::Movement mv)
{
    PadParams p;
    p.movement = mv;
    p.wave = dsp::Osc::Wave::sine;
    p.cutoff = 10000;
    p.chorus = 0;
    p.space = 0;
    p.level = 1;
    return p;
}

/** Drives PadState with steps 0..steps-1 at 128 bpm (tick times on the grid) and renders. */
std::vector<float> runState(PadState& st, const PadParams& p, const Harmony& h, int steps, double seconds, MockHost& host)
{
    DenormalGuard guard;
    TimeGrid grid;
    const double dur = stepDur(128);
    st.adopt(p, 0);
    st.onStart();
    std::vector<float> out;
    float buf[kChunk];
    int next = 0;
    const auto total = (int64_t) (seconds * grid.sr);
    for (int64_t f = 0; f < total; f += kChunk)
    {
        host.t = grid.at(f);
        while (next < steps && next * dur < grid.at(f + kChunk) + 0.02)
        {
            st.onClock(p, h, Tick { next, next, next * dur, dur }, 128, host);
            ++next;
        }
        st.render(p, buf, kChunk, grid, f);
        out.insert(out.end(), buf, buf + kChunk);
    }
    return out;
}

Harmony harmony(int key, const char* scale, std::vector<int> prog, int bpc)
{
    Harmony h;
    h.key = key;
    h.scale = &scaleById(scale);
    h.progression = std::move(prog);
    h.barsPerChord = bpc;
    return h;
}
} // namespace

TEST_CASE("Pad: chord tones for triad/seventh/ninth across progression changes match TS; chords start on boundaries")
{
    const double dur = stepDur(128);
    for (const gen::PadCase& c : gen::kPadCases)
    {
        CAPTURE(c.voicing);
        CAPTURE(c.scale);
        const Harmony h = harmony(c.key, c.scale, std::vector<int>(c.prog, c.prog + c.progN), c.bpc);
        PadParams p = quietParams(PadParams::Movement::sustain);
        p.size = c.size;
        p.octave = c.octave;
        PadState st(1);
        st.seed(5);
        MockHost host;
        st.adopt(p, 0);
        st.onStart();
        for (int g = 0; g < 8 * 16; ++g) st.onClock(p, h, Tick { g, g, g * dur, dur }, 128, host); // schedule only
        // sustain: one chord per chord boundary (every bpc bars), lasting exactly to the next boundary
        const int chords = 8 / c.bpc;
        REQUIRE(st.chordCount == (uint64_t) chords);
        for (int k = 0; k < chords; ++k)
        {
            const PadState::ChordLog& L = st.logAt((uint64_t) k);
            const int bar = k * c.bpc;
            CHECK(L.time == doctest::Approx(bar * 16 * dur).epsilon(1e-12));
            CHECK(L.dur == doctest::Approx(16 * c.bpc * dur).epsilon(1e-12));
            CHECK(L.root == c.root[bar]);
            REQUIRE(L.n == c.size);
            for (int i = 0; i < c.size; ++i) CHECK(L.midi[i] == c.midi[bar][i]);
            CHECK(host.act[(size_t) k].first == L.time); // activity(id, t, r) per chord
            CHECK(host.act[(size_t) k].second == (float) c.root[bar]);
        }
    }
}

TEST_CASE("Pad: movement envelopes (sustain/swell/pulse/stab) follow pad.ts; swell == sustain bit for bit")
{
    const Harmony h = harmony(9, "minor", { 0, 5, 3, 4 }, 1);
    const double dur = stepDur(128);
    auto run = [&](PadParams::Movement mv, PadState& st, MockHost& host) {
        PadParams p = quietParams(mv);
        return runState(st, p, h, 64, 4 * 16 * dur + 1, host);
    };

    SUBCASE("sustain / swell")
    {
        PadState a(1), b(1);
        a.seed(3);
        b.seed(3);
        MockHost ha, hb;
        const auto xa = run(PadParams::Movement::sustain, a, ha);
        const auto xb = run(PadParams::Movement::swell, b, hb);
        CHECK(xa == xb);
        REQUIRE(a.chordCount == 4);
        const PadState::ChordLog& L = a.logAt(1); // second chord: bar 1
        const double t = 16 * dur, peak = 0.8 * 0.6 / std::sqrt(8.0);
        CHECK(L.peak == doctest::Approx(peak));
        CHECK(L.attack == 0.8);
        CHECK(L.release == 1.5);
        CHECK(L.hold == doctest::Approx(t + 16 * dur));
        CHECK(L.stopAt == doctest::Approx(t + 16 * dur + 1.5 * 1.7 + 0.05));
        dsp::AutomatedParam env = L.env;
        auto at = [&](double tt) { return env.valueAt(tt); };
        CHECK(at(t) == doctest::Approx(0).epsilon(1e-6));
        CHECK(at(t + 0.4) == doctest::Approx(peak * 0.5).epsilon(1e-3)); // linear attack
        CHECK(at(t + 0.8) == doctest::Approx(peak).epsilon(1e-3));
        CHECK(at(t + 1.8) == doctest::Approx(peak).epsilon(1e-6)); // held to the chord end
        const double rel0 = L.hold; // setTargetAtTime(0, hold, rel / 3)
        CHECK(at(rel0 + 0.5) == doctest::Approx(peak * std::exp(-0.5 / 0.5)).epsilon(1e-3)); // TC = rel / 3
        // audio: silent before the first chord, rising through the attack
        CHECK(rms(xa, 0, 100) < 0.005);
        CHECK(rms(xa, 4800, 9600) < rms(xa, 33600, 38400));
    }
    SUBCASE("pulse")
    {
        PadState st(1);
        st.seed(3);
        MockHost host;
        const auto x = run(PadParams::Movement::pulse, st, host);
        REQUIRE(st.chordCount == 32); // every even step
        for (uint64_t k = 0; k < 32; ++k)
        {
            const PadState::ChordLog& L = st.logAt(k);
            const int g = (int) k * 2;
            CHECK(L.time == doctest::Approx(g * dur));
            CHECK(L.vel == (g % 4 == 0 ? 0.9 : 0.6));
            CHECK(L.shortEnv);
            CHECK(L.attack == 0.015);
            CHECK(L.release == 0.25);
            CHECK(L.hold == doctest::Approx(g * dur + 1.2 * dur));
        }
        dsp::AutomatedParam env = st.logAt(4).env;
        const double t = 8 * dur, peak = st.logAt(4).peak;
        auto at = [&](double tt) { return env.valueAt(tt); };
        CHECK(at(t + 0.015) == doctest::Approx(peak).epsilon(1e-3));
        CHECK(at(t + 1.2 * dur + 0.25 / 3) == doctest::Approx(peak * std::exp(-1.0)).epsilon(1e-3));
        // audio: loud right after each pulse onset, decayed before the next one
        const double on = rms(x, (size_t) ((t + 0.02) * 48000), (size_t) ((t + 0.1) * 48000));
        CHECK(on > 0.05);
    }
    SUBCASE("stab")
    {
        PadState st(1);
        st.seed(3);
        MockHost host;
        const auto x = run(PadParams::Movement::stab, st, host);
        REQUIRE(st.chordCount == 16); // g % 4 == 2
        for (uint64_t k = 0; k < 16; ++k)
        {
            const PadState::ChordLog& L = st.logAt(k);
            CHECK(L.time == doctest::Approx((4 * (int) k + 2) * dur));
            CHECK(L.vel == 0.9);
            CHECK(L.hold == doctest::Approx(L.time + 0.8 * dur));
            CHECK(L.stopAt == doctest::Approx(L.hold + 0.25 * 1.7 + 0.05));
        }
        // silence before the first stab (step 2), sound right after it
        CHECK(rms(x, 0, (size_t) (2 * dur * 48000) - 10) < 1e-6);
        CHECK(rms(x, (size_t) ((2 * dur + 0.02) * 48000), (size_t) ((2 * dur + 0.1) * 48000)) > 0.05);
    }
}

TEST_CASE("Pad: state render with chorus 1 + space 1 has no NaN/denormals (engine clip would hide NaN)")
{
    const Harmony h = harmony(9, "minor", { 0, 5, 3, 4 }, 1);
    PadParams p;
    p.size = 5;
    p.chorus = 1;
    p.space = 1;
    p.res = 15;
    p.release = 6;
    PadState st(1);
    st.seed(2);
    st.setSpaceIR(makePadSpaceIR(48000));
    MockHost host;
    const auto x = runState(st, p, h, 64, 4 * 16 * stepDur(128) + 4, host);
    CHECK_FALSE(badSamples(x));
    CHECK(rms(x, 0, x.size()) > 0.01);
    CHECK(rms(x, x.size() - 48000, x.size()) > 1e-4); // release + space tail after the last chord
}

TEST_CASE("Convolver: non-uniform partitioned FFT + direct head equals direct convolution")
{
    for (const size_t taps : { (size_t) 1500, (size_t) 12000 })
    {
        CAPTURE(taps);
        Rng r(11);
        std::vector<float> h(taps), x(taps + 9000 + 14000);
        for (size_t i = 0; i < h.size(); ++i) h[i] = (float) ((r.next() * 2 - 1) * std::exp(-(double) i / 3000));
        for (size_t i = 0; i < x.size(); ++i)
            x[i] = (i > 3000 && i < 3600) || (i > taps + 2000 && i < taps + 7000) || (i > taps + 9500 && i < taps + 22500) ? 0.0f : (float) (r.next() * 2 - 1);
        dsp::ConvolverState c;
        c.setIR(dsp::ConvolverIR::make(h));
        CHECK(c.partitions() == (taps == 1500 ? 11 : 63 + 1));
        double maxErr = 0, maxRef = 0;
        for (size_t n = 0; n < x.size(); ++n)
        {
            const float y = c.process(x[n]); // the 13000-sample gap exercises the silent-skip path of both tiers
            if (n % 4) continue;
            double ref = 0;
            for (size_t i = 0; i < h.size() && i <= n; ++i) ref += (double) h[i] * x[n - i];
            maxErr = std::max(maxErr, std::fabs(ref - y));
            maxRef = std::max(maxRef, std::fabs(ref));
        }
        CHECK(maxErr < 1e-5 * maxRef * std::sqrt((double) taps));
    }
}

TEST_CASE("Convolver: a pair gives what two convolvers give, also through silence and after a new response")
{
    for (const size_t taps : { (size_t) 100, (size_t) 1500, (size_t) 30000 }) // head only, with mid, with tail
    {
        CAPTURE(taps);
        Rng r(12);
        const auto noise = [&] {
            std::vector<float> h(taps);
            for (size_t i = 0; i < taps; ++i) h[i] = (float) ((r.next() * 2 - 1) * std::exp(-(double) i / 6000));
            return dsp::ConvolverIR::make(h);
        };
        dsp::ConvolverState l, rr, pl, pr;
        for (int round = 0; round < 2; ++round)
        {
            const auto a = noise(), b = noise();
            l.setIR(a), pl.setIR(a), rr.setIR(b), pr.setIR(b);
            REQUIRE(pl.pairsWith(pr));
            double err = 0, ref = 0;
            for (size_t n = 0; n < 120000; ++n)
            {
                const float x = n > 30000 && n < 85000 ? 0.0f : (float) (r.next() * 2 - 1);
                float yl = 9, yr = 9;
                pl.processPair(pr, x, yl, yr);
                const float wl = l.process(x), wr = rr.process(x);
                err = std::max({ err, (double) std::fabs(yl - wl), (double) std::fabs(yr - wr) });
                ref = std::max({ ref, (double) std::fabs(wl), (double) std::fabs(wr) });
            }
            CHECK(err < 1e-5 * ref);
        }
    }
    dsp::ConvolverState shorter, longer;
    shorter.setIR(dsp::ConvolverIR::make(std::vector<float>(500, 0.1f)));
    longer.setIR(dsp::ConvolverIR::make(std::vector<float>(5000, 0.1f)));
    CHECK_FALSE(shorter.pairsWith(longer));
}

TEST_CASE("Pad: engine render - activity on chord boundaries, no NaN/denormals, block-size independent, seeds")
{
    PatchSnapshot s = padPatch(padModule("pad", "sustain", "ninth", 0.7, 0.6));
    const double dur = stepDur(128), bar = 16 * dur;
    const Render a = renderLive(s, 4 * bar + 1, 9, 256);
    CHECK_FALSE(badSamples(a.left));
    CHECK(rms(a.left, 0, a.left.size()) > 0.01);
    std::vector<double> times;
    for (size_t i = 0; i < a.activity.size(); ++i)
        if (a.activityIds[i] == "pad") times.push_back(a.activity[i].time - a.startTime);
    REQUIRE(times.size() == 5); // bars 0..4 (the last within the 1 s tail)
    for (size_t k = 0; k < times.size(); ++k) CHECK(times[k] == doctest::Approx((double) k * bar).epsilon(1e-9));

    const Render b = renderLive(s, 4 * bar + 1, 9, 64);
    const Render c = renderLive(s, 4 * bar + 1, 9, 333);
    const size_t n = std::min({ a.left.size(), b.left.size(), c.left.size() });
    CHECK(std::memcmp(a.left.data(), b.left.data(), n * sizeof(float)) == 0);
    CHECK(std::memcmp(a.left.data(), c.left.data(), n * sizeof(float)) == 0);
    const Render d = renderLive(s, 2.0, 9, 256), e = renderLive(s, 2.0, 10, 256);
    CHECK(std::memcmp(a.left.data(), d.left.data(), d.left.size() * sizeof(float)) == 0);
    CHECK(std::memcmp(d.left.data(), e.left.data(), d.left.size() * sizeof(float)) != 0); // detune jitter
}

TEST_CASE("Pad: space and chorus are audible; space tail rings after stop")
{
    const double bar = 16 * stepDur(128);
    auto tailAfterStop = [&](double space) {
        PatchSnapshot s = padPatch(padModule("pad", "stab", "seventh", 0, space));
        const Render r = renderLive(s, bar + 1.5, 4, 256, [&](Engine& e, int64_t pos) {
            if (pos == (int64_t) (bar * 48000) / 256 * 256) e.stop();
        });
        const size_t st = (size_t) (bar * 48000) / 256 * 256;
        CHECK_FALSE(badSamples(r.left));
        return rms(r.left, st + (size_t) (0.4 * 48000), st + (size_t) (0.9 * 48000));
    };
    const double dry = tailAfterStop(0), wet = tailAfterStop(1);
    CHECK(dry < 1e-4);    // voices are gone 150 ms after stop
    CHECK(wet > 1e-3);    // the convolver keeps ringing (as in Web Audio)
    const Render c0 = renderLive(padPatch(padModule("pad", "sustain", "seventh", 0, 0)), 2.0, 4);
    const Render c1 = renderLive(padPatch(padModule("pad", "sustain", "seventh", 1, 0)), 2.0, 4);
    CHECK(std::memcmp(c0.left.data(), c1.left.data(), c0.left.size() * sizeof(float)) != 0);
}

TEST_CASE("Pad: song-muted part is silent; note input cabled -> no self-sequencing")
{
    PatchSnapshot s = padPatch(padModule("pad", "pulse"));
    s.song.enabled = true;
    s.song.parts = { { "a", "A", 1, {} }, { "b", "B", 1, { "pad" } } };
    const double bar = 16 * stepDur(128);
    const Render r = renderLive(s, 3 * bar, 2);
    const auto at = [&](double t) { return (size_t) ((r.startTime + t) * r.sr); };
    CHECK(rms(r.left, at(0.1), at(bar - 0.02)) > 0.01);
    CHECK(rms(r.left, at(bar + 0.01), at(2 * bar - 0.02)) < 1e-4);
    CHECK(rms(r.left, at(2 * bar + 0.05), at(3 * bar - 0.02)) > 0.01);

    PatchSnapshot n = padPatch(padModule());
    n.modules.push_back(bassModule(notePattern({ 0 }), "b2"));
    n.cables.push_back(cable("c3", "b2", "nout", "pad", "note"));
    const Render rn = renderLive(n, 1.0, 2);
    for (const std::string& id : rn.activityIds) CHECK(id != "pad");
    CHECK(rms(rn.left, 0, rn.left.size()) == 0);
}

TEST_CASE("Pad: CPU cost sanity (render speed vs realtime); WAV pad + bass + drums")
{
    // worst-ish case: ninth chords (10 oscs/voice), long release overlapping several chords, chorus + space
    PatchSnapshot s = padPatch(padModule("pad", "sustain", "ninth", 1, 1));
    setParam(s.modules[1], "release", 6.0);
    const double seconds = 16;
    const auto t0 = std::chrono::steady_clock::now();
    const Render r = renderLive(s, seconds, 1, 256);
    const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    const double x = seconds / wall;
    MESSAGE("pad (ninth, release 6 s, chorus + space): " << x << "x realtime");
    CHECK_FALSE(badSamples(r.left));
    {
        DenormalGuard guard;
        dsp::ConvolverState conv; // the space convolver alone (4.5 s IR at 48 kHz)
        conv.setIR(makePadSpaceIR(48000));
        Rng rn(1);
        float acc = 0;
        double cw = 0, worst = 0;
        for (int b = 0; b < (int) (seconds * 48000) / 128; ++b)
        {
            const auto c0 = std::chrono::steady_clock::now();
            for (int i = 0; i < 128; ++i) acc += conv.process((float) (rn.next() - 0.5));
            const double d = std::chrono::duration<double>(std::chrono::steady_clock::now() - c0).count();
            cw += d;
            worst = std::max(worst, d);
        }
        MESSAGE("space convolver alone: " << seconds / cw << "x realtime, " << conv.partitions() << " partitions, worst "
                                          << worst * 1e6 << " us per 128 frames (budget 2667 us)");
        CHECK(std::isfinite(acc));
    }
#ifdef NDEBUG
    CHECK(x > 15);
#endif

    const double bar = 16 * stepDur(128);
    NotePattern bp = notePattern({ 0, 0, 7, 0, 3, 0, 5, 7, 0, 0, 10, 0, 3, 5, 0, -2 }, { 0, 0, 0, 0, 0, 0, 0, 1 });
    const float w[16] = { 0, 0, 1, 0.4f, 0, 0, 1, 0.6f, 0, 0, 1, 0.3f, 0, 0.5f, 1, 0.7f };
    for (int i = 0; i < 16; ++i) bp.steps[(size_t) i].w = w[i];
    PatchSnapshot full = basicPatch(fourOnFloor(), 0.7, 0.2, 0.3);
    full.modules.push_back(bassModule(bp, "bas", 0.7, 0.15, 0.3));
    full.cables.push_back(cable("c3", "clk", "out", "bas", "clk"));
    full.cables.push_back(cable("c4", "bas", "out", "out", "in"));
    ModuleSnapshot pad = padModule("pad", "sustain", "seventh", 0.6, 0.6);
    setParam(pad, "level", 0.35);
    full.modules.push_back(pad);
    full.cables.push_back(cable("c5", "clk", "out", "pad", "clk"));
    full.cables.push_back(cable("c6", "pad", "out", "out", "in"));
    full.progression = { 0, 5, 3, 4 };
    full.barsPerChord = 2;
    full.groove = 0.4;
    full.master.volume = 0.65; // drums alone peak near full scale at the default 0.8 (no master limiter yet)
    const Render fr = renderLive(full, 8 * bar + 2, 7);
    CHECK_FALSE(badSamples(fr.left));
    float peak = 0;
    for (float v : fr.left) peak = std::max(peak, std::fabs(v));
    MESSAGE("pad + bass + drums peak " << peak);
    CHECK(peak < 1.0f);
    CHECK(writeWav16(outPath("pad_bass_drums_8bars.wav"), fr.left, fr.right, 48000));
}

