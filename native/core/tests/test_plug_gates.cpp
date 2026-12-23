// Gate outputs of plug modules (PlugState::gateOut): they are made while rendering, held for kChunk samples and then sent
// over the cables, so their timing may depend neither on the block size nor on the order of the modules.
#include "ModularUtil.h"
#include "modules/Lead.h"
#include "modules/Plug.h"
#include "phase/Semantics.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>

using namespace phase;
using namespace phase::test;

namespace
{
using Params = std::vector<std::pair<std::string, ParamValue>>;
constexpr int kBlocks[] = { 32, 64, 100, 128, 256, 512, 1000 };
constexpr double kSr = 48000;

ModuleSnapshot mod(const std::string& id, ModuleType t, Params p = {})
{
    ModuleSnapshot m;
    m.id = id;
    m.type = t;
    m.params = std::move(p);
    return m;
}
ModuleSnapshot cycling(double rise, double fall) { return mod("rf", ModuleType::risefall, { { "rise", rise }, { "fall", fall }, { "cycle", true } }); }
PatchSnapshot patch(std::vector<ModuleSnapshot> m, std::vector<CableSnapshot> c)
{
    PatchSnapshot s;
    s.bpm = 120; // a 16th = 0.125 s
    s.modules = std::move(m), s.cables = std::move(c);
    return s;
}
/** EOC of a cycling Rise Fall into a kick. */
PatchSnapshot eocKick(double rise = 0.05, double fall = 0.193, bool kickFirst = false)
{
    auto s = patch({ cycling(rise, fall), mod("k", ModuleType::kick), outputModule() }, { cable("g", "rf", "eoc", "k", "trig"), cable("a", "k", "out", "out", "in") });
    if (kickFirst) std::swap(s.modules[0], s.modules[1]);
    return s;
}
/** Kicks on the beat (0, 0.5, 1 ... s after the start). */
DrumPattern beat()
{
    DrumPattern p = modularPattern();
    for (auto& lane : p.lanes) lane.w.fill(0);
    for (size_t i = 0; i < 16; i += 4) p.lanes[0].w[i] = 1, p.lanes[0].v[i] = 1;
    return p;
}
void sameAudio(const std::vector<float>& a, const std::vector<float>& b)
{
    const size_t n = std::min(a.size(), b.size());
    size_t k = 0;
    while (k < n && a[k] == b[k]) ++k;
    CHECK(k == n); // (else: the first sample that differs)
}
/** The same patch at every block size sounds the same. */
Render everyBlock(const PatchSnapshot& s, double sec)
{
    const Render ref = renderLive(s, sec, 9, 128);
    for (int b : kBlocks)
    {
        CAPTURE(b);
        const Render r = renderLive(s, sec, 9, b);
        sameAudio(ref.left, r.left);
        sameAudio(ref.right, r.right);
    }
    return ref;
}
std::vector<int64_t> hits(const Render& r, const std::string& id)
{
    std::vector<int64_t> f;
    for (size_t i = 0; i < r.activity.size(); ++i)
        if (r.activityIds[i] == id) f.push_back(std::llround(r.activity[i].time * kSr));
    return f;
}
float peak(const std::vector<float>& x, int64_t a, int64_t b)
{
    float p = 0;
    for (int64_t i = std::max<int64_t>(0, a); i < std::min(b, (int64_t) x.size()); ++i) p = std::max(p, std::fabs(x[(size_t) i]));
    return p;
}
} // namespace

TEST_CASE("Gate outputs: EOC plays a kick, the same at every block size and in any module order")
{
    const Render r = everyBlock(eocKick(), 2);
    const auto f = hits(r, "k");
    REQUIRE(f.size() == 7); // every 0.243 s
    const double start = 0.08 * kSr;
    CHECK(std::fabs((double) f[0] - (start + 0.243 * kSr + kChunk)) <= 1);
    CHECK(peak(r.left, 0, f[0]) == 0);
    CHECK(peak(r.left, f[0], f[0] + 200) > 0.05);
    for (size_t i = 0; i < f.size(); ++i) CHECK(std::fabs((double) f[i] - (start + (double) (i + 1) * 0.243 * kSr + kChunk)) <= 1); // (no drift)
    for (int b : { 32, 128, 1000 }) CHECK(hits(renderLive(eocKick(0.05, 0.193, true), 2, 9, b), "k") == f);
}

TEST_CASE("Gate outputs: an export and a rack that idled before play are in step")
{
    const PatchSnapshot s = eocKick();
    const auto off = OfflineRenderer::render(s, 1, kSr, 9);
    REQUIRE(peak(off.left, 0, (int64_t) off.left.size()) > 0.05);
    for (const int idle : { 0, (int) (1.3 * kSr) })
        for (int b : { 100, 512 })
        {
            CAPTURE(idle);
            CAPTURE(b);
            Engine e;
            e.prepare(kSr, b);
            e.seed(9);
            e.setSnapshot(s);
            std::vector<float> l((size_t) b), r(l), all;
            float* out[2] = { l.data(), r.data() };
            NoteOut nb[64];
            NoteBlock notes { nb, 64, 0 };
            int64_t start = -1;
            for (int64_t pos = 0; start < 0 || (int64_t) all.size() < start + (int64_t) off.left.size(); pos += b)
            {
                const bool go = start < 0 && pos >= idle;
                if (go) e.play();
                e.process(out, 2, b, notes);
                all.insert(all.end(), l.begin(), l.end());
                if (go) start = std::llround(e.transport().startTime * kSr);
            }
            CHECK(peak(all, 0, start) < 1e-6);
            double worst = 0;
            for (size_t i = 0; i < off.left.size(); ++i) worst = std::max(worst, (double) std::fabs(all[(size_t) start + i] - off.left[i]));
            CHECK(worst < 1e-3); // (engine time differs, so the envelopes' corners round differently)
        }
}

TEST_CASE("Gate outputs: an envelope that a sequencer plays too opens on time for both")
{
    auto s = patch({ modClock(), drumseqModule(beat()), cycling(0.05, 0.193), mod("saw", ModuleType::vco, { { "wave", std::string("square") }, { "level", 1.0 } }),
                     mod("env", ModuleType::adsr, { { "attack", 0.001 }, { "decay", 0.004 }, { "sustain", 0.0 }, { "release", 0.004 }, { "depth", 1.0 } }), mod("amp", ModuleType::vca),
                     outputModule() },
                   { cable("c", "clk", "s16", "dsq", "clk"), cable("g1", "dsq", "bd", "env", "gate"), cable("g2", "rf", "eoc", "env", "gate"), cable("a", "saw", "out", "amp", "in"),
                     cable("m", "env", "out", "amp", "amp"), cable("o", "amp", "out", "out", "in") });
    const Render r = everyBlock(s, 2.6);
    std::vector<int64_t> want;
    const int64_t start = std::llround(0.08 * kSr), period = std::llround(0.243 * kSr);
    for (int i = 0; i < 5; ++i) want.push_back(start + (int64_t) (0.5 * kSr) * i);
    for (int i = 1; i <= 9; ++i) want.push_back(start + period * i + kChunk); // (the second one 11 ms before a beat that is queued already)
    std::sort(want.begin(), want.end());
    for (int64_t f : want)
    {
        CAPTURE(f);
        CHECK(peak(r.left, f - 60, f - 1) < 0.15); // over by now ...
        CHECK(peak(r.left, f + 20, f + 120) > 0.3);  // ... and open again
    }
}

TEST_CASE("Gate outputs: a hit scheduled ahead does not swallow the gate before it, nor the gate the hit")
{
    struct { ModuleType t; const char* in; } targets[] = {
        { ModuleType::kick, "trig" }, { ModuleType::hardkick, "trig" }, { ModuleType::deepkick, "trig" }, { ModuleType::fmdrum, "trig" }, { ModuleType::perc4, "trig1" },
        { ModuleType::fracture, "trig" }, { ModuleType::twindrum, "triga" }, { ModuleType::acid, "gate" },
        { ModuleType::resonator, "trig" },
    };
    const int64_t beat1 = std::llround(0.58 * kSr), gate = std::llround(0.08 * kSr) + 2 * std::llround(0.243 * kSr) + kChunk; // 0.5 s and 11 ms before it
    REQUIRE(gate < beat1);
    REQUIRE(gate > beat1 - (int64_t) (0.013 * kSr));
    for (const auto& t : targets)
    {
        CAPTURE(std::string(moduleTypeName(t.t)));
        auto s = patch({ modClock(), drumseqModule(beat()), cycling(0.05, 0.193), mod("x", t.t), outputModule() },
                       { cable("c", "clk", "s16", "dsq", "clk"), cable("a", "x", "out", "out", "in"), cable("s", "dsq", "bd", "x", t.in) });
        const Render alone = renderLive(s, 0.7, 9, 128);
        s.cables.push_back(cable("e", "rf", "eoc", "x", t.in));
        const Render both = t.t == ModuleType::fracture ? renderLive(s, 0.7, 9, 128) : everyBlock(s, 0.7); // (FRACTURE frees its bursts per chunk)
        s.cables.erase(s.cables.end() - 2);
        const Render gates = renderLive(s, 0.7, 9, 128);
        CHECK(peak(both.left, gate, gate + 400) > 0.4f * peak(gates.left, gate, gate + 400));
        double beatHeard = 0; // what the beat adds to the gates alone
        for (int64_t i = beat1; i < beat1 + 1000; ++i) beatHeard = std::max(beatHeard, (double) std::fabs(both.left[(size_t) i] - gates.left[(size_t) i]));
        CHECK(beatHeard > 0.3 * peak(alone.left, beat1, beat1 + 1000));
    }
}

TEST_CASE("Gate outputs: CHOKE and LFO RESET from a gate leave what is scheduled after it")
{
    for (ModuleType t : { ModuleType::kick, ModuleType::fmdrum })
    {
        CAPTURE(std::string(moduleTypeName(t)));
        auto s = patch({ modClock(), drumseqModule(beat()), cycling(0.05, 0.193), mod("x", t), outputModule() },
                       { cable("c", "clk", "s16", "dsq", "clk"), cable("a", "x", "out", "out", "in"), cable("s", "dsq", "bd", "x", "trig"), cable("e", "rf", "eoc", "x", "choke") });
        const Render r = everyBlock(s, 0.7);
        s.cables.pop_back();
        const Render free = renderLive(s, 0.7, 9, 128);
        CHECK(rms(r.left, 27840, 29000) > 0.9 * rms(free.left, 27840, 29000)); // the hit at 0.5 s, choked 11 ms before it
    }
    // a saw LFO that both restart: it is back at its start on the beat
    auto s = patch({ modClock(), drumseqModule(beat()), cycling(0.05, 0.193), mod("lfo", ModuleType::lfo, { { "shape", std::string("saw") }, { "rate", std::string("0.25") }, { "depth", 1.0 } }),
                     mod("osc", ModuleType::vco), mod("amp", ModuleType::vca), outputModule() },
                   { cable("c", "clk", "s16", "dsq", "clk"), cable("r1", "dsq", "bd", "lfo", "rst"), cable("r2", "rf", "eoc", "lfo", "rst"), cable("a", "osc", "out", "amp", "in"),
                     cable("m", "lfo", "saw", "amp", "amp"), cable("o", "amp", "out", "out", "in") });
    const Render r = everyBlock(s, 0.8);
    CHECK(peak(r.left, 27845, 27940) < 0.06); // (11 ms after the gate it would be at 0.18)
}

TEST_CASE("Gate outputs: a live note plays up to the note a lead has scheduled")
{
    struct Host final : ModuleHost
    {
        double t = 0;
        void activity(uint32_t, double, float) noexcept override {}
        void note(uint32_t, double, uint8_t, float, float) noexcept override {}
        void emitNote(uint32_t, const NoteEvent&) noexcept override {}
        void emitNotePort(uint32_t, uint8_t, const NoteEvent&) noexcept override {}
        double sampleRate() const noexcept override { return kSr; }
        double now() const noexcept override { return t; }
    } host;
    auto render = [&](bool ahead, bool live) {
        LeadState st(3);
        LeadParams p;
        p.attack = 0.001, p.release = 0.01;
        st.adopt(p, 0);
        host.t = 0;
        if (ahead) st.onNote(p, NoteEvent { 0.020, 72, 1, 0.1, false, false }, host);
        host.t = 0.005;
        if (live) st.onNote(p, NoteEvent { 0.005, 48, 1, 0.008, false, false }, host);
        std::vector<float> x(4800 / kChunk * kChunk);
        for (size_t i = 0; i < x.size(); i += kChunk) st.render(p, x.data() + i, kChunk, TimeGrid {}, (int64_t) i);
        return x;
    };
    const auto a = render(true, false), b = render(true, true);
    CHECK(rms(a, 240, 900) == 0);
    CHECK(rms(b, 240, 900) > 0.005);
    CHECK(rms(b, 1500, 4000) == doctest::Approx(rms(a, 1500, 4000)).epsilon(0.1));
}

TEST_CASE("Gate outputs: EOC into its own TRIG keeps going, bounded and the same at every block size")
{
    for (double len : { 0.001, 0.02 })
    {
        CAPTURE(len);
        auto s = patch({ modClock(), drumseqModule(beat()), mod("rf", ModuleType::risefall, { { "rise", len }, { "fall", len } }), mod("saw", ModuleType::vco), mod("amp", ModuleType::vca),
                         mod("k", ModuleType::perc4), outputModule() },
                       { cable("c", "clk", "s16", "dsq", "clk"), cable("t", "dsq", "bd", "rf", "trig"), cable("self", "rf", "eoc", "rf", "trig"), cable("a", "saw", "out", "amp", "in"),
                         cable("m", "rf", "out", "amp", "amp"), cable("o", "amp", "out", "out", "in"), cable("k1", "rf", "eoc", "k", "trig1"), cable("k2", "k", "out", "out", "in") });
        const Render r = everyBlock(s, 0.5);
        bool ok = true;
        for (float v : r.left) ok = ok && std::isfinite(v) && std::fabs(v) < 4;
        CHECK(ok);
        const auto f = hits(r, "k");
        CHECK((double) f.size() == doctest::Approx(0.42 * kSr / (2 * len * kSr + kChunk)).epsilon(0.1));
    }
}

TEST_CASE("Gate outputs: none after stop, and a new graph while gates are held is safe")
{
    std::vector<ActivityOut> late;
    int64_t from = 0;
    const PatchSnapshot s = eocKick(0.001, 0.001), other = patch({ outputModule() }, {}), noKick = patch({ cycling(0.001, 0.001), outputModule() }, {});
    renderLive(s, 0.5, 9, 64, [&](Engine& e, int64_t pos) {
        if (pos == 0x3000) e.stop(), from = pos; // (its last gates are still on their way)
    });
    Engine e;
    e.prepare(kSr, 64);
    e.setSnapshot(s);
    e.play();
    float l[64], r[64];
    float* out[2] = { l, r };
    NoteOut nb[64];
    NoteBlock notes { nb, 64, 0 };
    int heard = 0;
    bool ok = true;
    auto go = [&](int blocks) {
        int n = 0;
        for (int i = 0; i < blocks; ++i)
        {
            e.process(out, 2, 64, notes);
            n += notes.count;
            for (float v : l) ok = ok && std::isfinite(v);
            e.collectGarbage();
        }
        return n;
    };
    heard = go(200);
    CHECK(heard > 50);
    for (int i = 0; i < 60; ++i) // swap every few chunks, with gates held each time
    {
        e.setSnapshot(i % 3 == 0 ? other : i % 3 == 1 ? noKick : s);
        go(1 + i % 5);
    }
    e.setSnapshot(s);
    CHECK(go(50) > 10); // and it plays on
    e.stop();
    go(1);
    CHECK(go(200) == 0);
    e.play();
    go(70); // (the start is 80 ms after play)
    CHECK(go(50) > 10);
    CHECK(ok);
}

namespace
{
struct Pulse { int port; double time, dur; };
bool operator==(const Pulse& a, const Pulse& b) { return a.port == b.port && a.time == b.time && a.dur == b.dur; }
std::vector<Pulse> pulses; // what the probe saw
struct Probe
{
    Probe() { pulses.clear(), plugEventProbe = [](int port, const NoteEvent& e) { pulses.push_back({ port, e.time, e.dur }); }; }
    ~Probe() { plugEventProbe = nullptr; }
};
/** What reaches CLK of a Send Steps from clock output `out` in 2 s (block 0: an export). */
std::vector<Pulse> clocked(const char* out, double swing, int block, const std::string& rate = "1")
{
    auto s = patch({ mod("t", ModuleType::sendsteps), clockModule("clk", rate), mod("saw", ModuleType::vco), outputModule() },
                   { cable("c", "clk", out, "t", "clk"), cable("i", "saw", "out", "t", "in"), cable("a", "t", "out", "out", "in") });
    s.swing = swing;
    const Probe probe;
    if (block > 0) renderLive(s, 2, 9, block);
    else OfflineRenderer::render(s, 2, kSr, 9);
    return pulses;
}
} // namespace

TEST_CASE("Clock inputs: one event per pulse, as long as the way to the next pulse, the same at every block size")
{
    const double step = 0.125, start = 0.08;
    for (const double swing : { 0.0, 0.5 })
        for (const char* out : { "s16", "s8", "s4", "t8", "out" })
        {
            CAPTURE(swing);
            CAPTURE(std::string(out));
            const std::string o = out;
            const bool triplet = o == "t8";
            const double gap = o == "s8" ? 2 * step : o == "s4" ? 4 * step : triplet ? step * 4 / 3 : step;
            const auto ref = clocked(out, swing, 128);
            REQUIRE((int) ref.size() >= (int) (1.9 / gap));
            for (size_t i = 0; i < ref.size(); ++i)
            {
                CAPTURE(i);
                const auto at = [&](size_t k) { return start + (double) k * gap + (gap == step && k % 2 == 1 ? swing * 0.42 * step : 0); };
                CHECK(ref[i].port == 0);
                CHECK(ref[i].time == doctest::Approx(at(i)).epsilon(1e-9));
                CHECK(ref[i].dur == doctest::Approx(at(i + 1) - at(i)).epsilon(1e-9));
            }
            for (int b : { 32, 100, 512, 1000 })
            {
                CAPTURE(b);
                const auto got = clocked(out, swing, b); // (a longer block may look a little further ahead at the end)
                const size_t n = std::min(got.size(), ref.size());
                REQUIRE(n + 1 >= ref.size());
                CHECK(std::equal(ref.begin(), ref.begin() + (long) n, got.begin()));
            }
        }
}

TEST_CASE("Clock inputs: a double-rate clock with swing, and an export")
{
    const auto a = clocked("out", 0.5, 128, "2");
    REQUIRE(a.size() > 20);
    for (size_t i = 0; i + 1 < a.size(); ++i) CHECK(a[i].time + a[i].dur == doctest::Approx(a[i + 1].time).epsilon(1e-9));
    CHECK(a[1].dur > a[0].dur + 0.02);
    const auto live = clocked("s16", 0.5, 512), off = clocked("s16", 0.5, 0);
    REQUIRE(off.size() >= 15);
    const size_t n = std::min(live.size(), off.size());
    for (size_t i = 0; i < n; ++i)
    {
        CHECK(off[i].time == doctest::Approx(live[i].time).epsilon(1e-9));
        CHECK(off[i].dur == doctest::Approx(live[i].dur).epsilon(1e-9));
    }
}

TEST_CASE("Clock inputs: numbered with the note and gate inputs in port order")
{
    // Send Steps: clk 0, rst 1
    const auto s = patch({ modClock(), mod("t", ModuleType::sendsteps), mod("saw", ModuleType::vco), outputModule() },
                         { cable("c", "clk", "s4", "t", "clk"), cable("r", "clk", "s8", "t", "rst"), cable("i", "saw", "out", "t", "in"), cable("a", "t", "out", "out", "in") });
    const Probe probe;
    renderLive(s, 1, 9, 128);
    const auto count = [](int port) { return std::count_if(pulses.begin(), pulses.end(), [port](const Pulse& p) { return p.port == port; }); };
    CHECK(count(0) == 2); // every 0.5 s from 0.08 s
    CHECK(count(1) == 4); // every 0.25 s
    CHECK(count(0) + count(1) == (long) pulses.size());
}

TEST_CASE("Stopped: free-running sources are silent before Play and after Stop, and sound in between")
{
    for (ModuleType t : { ModuleType::noise, ModuleType::osc, ModuleType::drone, ModuleType::vco, ModuleType::swarm, ModuleType::waveshelf,
                          ModuleType::choir, ModuleType::weather, ModuleType::gargle, ModuleType::foldpair, ModuleType::howl })
        for (const char* port : { "out", "l", "white", "saw", "sub", "bout" })
        {
            if (!portDef(t, port, PortDir::out)) continue;
            CAPTURE(std::string(moduleTypeName(t)));
            CAPTURE(port);
            PatchSnapshot s;
            s.bpm = 120;
            ModuleSnapshot m;
            m.id = "t", m.type = t;
            s.modules = { modClock(), m, outputModule() };
            s.cables = { cable("a", "t", port, "out", "in") };
            Engine e;
            e.prepare(48000, 480);
            e.setSnapshot(s);
            std::vector<float> l(480), r(480);
            float* out[2] = { l.data(), r.data() };
            std::vector<NoteOut> nb(64);
            const auto level = [&](int skip, int blocks) { // loudest sample after `skip` blocks
                float top = 0;
                for (int i = 0; i < blocks; ++i)
                {
                    NoteBlock notes { nb.data(), (int) nb.size(), 0 };
                    e.process(out, 2, 480, notes);
                    for (float v : l)
                        if (i >= skip) top = std::max(top, std::fabs(v));
                }
                return top;
            };
            CHECK(level(0, 50) == 0);
            e.play();
            CHECK(level(0, 100) > 0.005f);
            e.stop();
            CHECK(level(30, 60) < 1e-4f);
            e.play(true);
            CHECK(level(0, 100) > 0.005f);
        }
}
