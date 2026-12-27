// Plug modules in modules/PlugMods.cpp.
#include "ModularUtil.h"
#include "modules/Plug.h"
#include "phase/Semantics.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <string_view>

using namespace phase;
using namespace phase::test;

namespace
{
constexpr double kSr = 48000;
int frames(double sec) { return (int) std::llround(sec * kSr); }

struct In { double t; int port; double midi = 60, dur = 0.1, vel = 1; };
struct Gate { int64_t frame; int port; double midi, vel, dur; };
struct Run
{
    std::array<std::vector<float>, 4> out; // out and the taps
    std::vector<Gate> gates;
};
struct Setup
{
    ModuleType type;
    std::vector<std::pair<std::string, double>> knobs {};
    std::vector<In> in {};
    std::array<float, kPlugCv> cv {}; // a constant per input; 0 = nothing patched
    uint32_t patched = ~0u;
};
/** The module on its own, `sec` seconds in pieces of `chunk` frames. */
Run run(const Setup& s, double sec, int chunk = 128)
{
    const PlugDef* d = plugDef(s.type);
    REQUIRE(d != nullptr);
    PlugParams p;
    p.patched = s.patched;
    for (int k = 0; k < d->count; ++k) p.v[(size_t) k] = (float) d->params[k].def;
    for (const auto& [id, value] : s.knobs)
    {
        int k = 0;
        while (k < d->count && id != d->params[k].id) ++k;
        REQUIRE(k < d->count);
        p.v[(size_t) k] = (float) value;
    }
    auto state = makePlug(s.type, 1);
    for (const In& e : s.in) state->onEvent(e.port, NoteEvent { e.t, e.midi, e.vel, e.dur, false, false });

    Run r;
    TimeGrid grid;
    const int total = frames(sec);
    std::vector<float> l((size_t) chunk), cv[kPlugCv];
    for (int k = 0; k < kPlugCv; ++k) cv[k].assign((size_t) chunk, s.cv[(size_t) k]);
    for (int pos = 0; pos < total; pos += chunk)
    {
        PlugIo io;
        io.l = l.data(), io.n = std::min(chunk, total - pos), io.grid = &grid, io.f0 = pos;
        for (int k = 0; k < kPlugCv; ++k)
            if (s.cv[(size_t) k] != 0) io.cv[(size_t) k] = cv[k].data();
        state->clearGates();
        state->process(p, io);
        r.out[0].insert(r.out[0].end(), l.begin(), l.begin() + io.n);
        for (int k = 0; k < 3; ++k) r.out[(size_t) k + 1].insert(r.out[(size_t) k + 1].end(), state->tap(k), state->tap(k) + io.n);
        for (int i = 0; i < state->gateCount(); ++i)
        {
            const auto& g = state->gates()[i];
            r.gates.push_back({ g.frame, g.port, g.midi, g.vel, g.dur });
        }
    }
    return r;
}
std::vector<Gate> port(const Run& r, int p)
{
    std::vector<Gate> g;
    for (const Gate& x : r.gates)
        if (x.port == p) g.push_back(x);
    return g;
}
float at(const Run& r, double sec, int k = 0) { return r.out[(size_t) k][(size_t) frames(sec)]; }
bool differs(const Run& a, const Run& b)
{
    if (a.out != b.out || a.gates.size() != b.gates.size()) return true;
    for (size_t i = 0; i < a.gates.size(); ++i)
        if (a.gates[i].frame != b.gates[i].frame || a.gates[i].port != b.gates[i].port || a.gates[i].midi != b.gates[i].midi || a.gates[i].dur != b.gates[i].dur) return true;
    return false;
}
bool finite(const Run& r)
{
    bool ok = true;
    for (const auto& o : r.out)
        for (float v : o) ok = ok && std::isfinite(v) && std::fabs(v) < 20;
    for (const Gate& g : r.gates) ok = ok && std::isfinite(g.dur) && g.dur > 0 && g.dur < 100 && g.midi >= 0 && g.midi <= 127;
    return ok;
}

/** Every knob (at its ends) and every cv input changes what `base` does; the ends are finite. */
void knobsAndCvs(const Setup& base, double sec, int cvs, const std::vector<std::string>& skip = {})
{
    const PlugDef* d = plugDef(base.type);
    const Run ref = run(base, sec);
    CHECK(finite(ref));
    CHECK_FALSE(differs(ref, run(base, sec)));
    for (int k = 0; k < cvs; ++k)
    {
        CAPTURE(k);
        Setup s = base;
        s.cv[(size_t) k] = 0.3f;
        CHECK(differs(ref, run(s, sec)));
        for (float v : { -10.0f, 10.0f })
        {
            s.cv[(size_t) k] = v;
            CHECK(finite(run(s, sec)));
        }
    }
    for (int k = 0; k < d->count; ++k)
    {
        const std::string id = d->params[k].id;
        CAPTURE(id);
        double lo = 0, hi = 1;
        if (d->params[k].options) hi = (double) std::count(d->params[k].options, d->params[k].options + std::string_view(d->params[k].options).size(), '|');
        if (id == "gap") hi = 20;
        if (id == "hold") hi = 2;
        if (id == "hrate") lo = 0.02, hi = 2000;
        if (id == "count") lo = 1, hi = 4;
        if (id == "loopat") hi = 4;
        bool changed = false;
        for (double v : { lo, hi, lo + (hi - lo) * 0.7 })
        {
            Setup s = base;
            s.knobs.emplace_back(id, d->params[k].options || id == "count" || id == "loopat" ? std::round(v) : v);
            const Run r = run(s, sec);
            CHECK(finite(r));
            changed = changed || differs(ref, r);
        }
        if (std::find(skip.begin(), skip.end(), id) == skip.end()) CHECK(changed);
    }
}

// ---- the same in the engine ----
using Params = std::vector<std::pair<std::string, ParamValue>>;
ModuleSnapshot mod(const std::string& id, ModuleType t, Params p = {})
{
    ModuleSnapshot m;
    m.id = id;
    m.type = t;
    m.params = std::move(p);
    return m;
}
/** Clock, drums and two note lines into `x`; its mod outputs open VCAs on a saw, its gates play drums. */
PatchSnapshot rack(ModuleSnapshot x, const std::vector<std::pair<std::string, std::string>>& ins, const std::vector<std::string>& mods,
                   const std::vector<std::string>& gates)
{
    DrumPattern d = modularPattern();
    PatchSnapshot s;
    s.bpm = 140;
    s.modules = { modClock(), drumseqModule(d), sequencerModule(notePattern({ 0, 3, 5, 7, 2 }), "sq1"), sequencerModule(notePattern({ 4, 1, 6 }), "sq2"),
                  mod("lfo", ModuleType::lfo, { { "shape", std::string("sine") }, { "rate", std::string("1") }, { "depth", 0.4 } }), std::move(x), mixerModule(), outputModule() };
    s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("c2", "clk", "out", "sq1", "clk"), cable("c3", "clk", "s16", "sq2", "clk"), cable("o", "mix", "out", "out", "in") };
    int n = 0, in = 1;
    for (const auto& [from, to] : ins)
    {
        const size_t dot = from.find('.');
        s.cables.push_back(cable("i" + std::to_string(n++), from.substr(0, dot), from.substr(dot + 1), "x", to));
    }
    for (const std::string& port : mods)
    {
        const std::string i = std::to_string(in);
        s.modules.push_back(mod("saw" + i, ModuleType::vco));
        s.modules.push_back(mod("amp" + i, ModuleType::vca));
        s.cables.push_back(cable("a" + i, "saw" + i, "out", "amp" + i, "in"));
        s.cables.push_back(cable("m" + i, "x", port, "amp" + i, "amp"));
        s.cables.push_back(cable("x" + i, "amp" + i, "out", "mix", "in" + i));
        ++in;
    }
    for (const std::string& port : gates)
    {
        const std::string i = std::to_string(in);
        s.modules.push_back(voiceModule(ModuleType::perc, "drm" + i));
        s.cables.push_back(cable("g" + i, "x", port, "drm" + i, "trig"));
        s.cables.push_back(cable("y" + i, "drm" + i, "out", "mix", "in" + i));
        ++in;
    }
    return s;
}
void everyBlock(const PatchSnapshot& s, double sec = 2)
{
    const Render ref = renderLive(s, sec, 9, 128);
    CHECK(rms(ref.left, 0, ref.left.size()) > 0.001);
    for (int b : { 32, 100, 128, 512, 1000 })
    {
        CAPTURE(b);
        const Render r = renderLive(s, sec, 9, b);
        const size_t n = std::min(ref.left.size(), r.left.size());
        size_t k = 0;
        while (k < n && ref.left[k] == r.left[k]) ++k;
        CHECK(k == n); // (else: the first sample that differs)
    }
}
int hitsOf(const Render& r, const std::string& id) { return (int) std::count(r.activityIds.begin(), r.activityIds.end(), id); }
} // namespace

TEST_CASE("plug modulators: registered")
{
    const struct { ModuleType type; const char* name; bool mod, stereo; } all[] = {
        { ModuleType::funnel, "funnel", true, false },
        { ModuleType::gaterule, "gaterule", true, false },
        { ModuleType::fourhills, "fourhills", true, false },
        { ModuleType::stagepath, "stagepath", true, false },
    };
    for (const auto& m : all)
    {
        CAPTURE(m.name);
        CHECK(moduleTypeFromName(m.name) == m.type);
        const PlugDef* d = plugDef(m.type);
        REQUIRE(d != nullptr);
        CHECK(d->modSource == m.mod);
        CHECK(d->stereo == m.stereo);
        CHECK(modulePorts(m.type).count > 0);
        CHECK(makePlug(m.type, 1).get() != nullptr);
    }
}

TEST_CASE("Funnel: every pick mode against a list of notes")
{
    // line 0: 64 at 0.1 for 0.4; line 1: 55 at 0.2 for 0.1; line 2: 67 at 0.25 for 0.4
    const std::vector<In> in = { { 0.1, 0, 64, 0.4 }, { 0.2, 1, 55, 0.1 }, { 0.25, 2, 67, 0.4 } };
    struct Hit { double t, midi, dur; };
    const double g = 0.002;
    const struct { int pick; std::vector<Hit> hits; } all[] = {
        { 0, { { 0.1, 64, 0.4 }, { 0.2, 55, 0.1 }, { 0.25, 67, 0.4 } } },                      // last: 67 outlasts the others
        { 1, { { 0.1, 64, 0.4 }, { 0.5, 67, 0.15 } } },                                        // first
        { 2, { { 0.1, 64, 0.4 }, { 0.2, 55, 0.1 }, { 0.3, 64, 0.2 }, { 0.5, 67, 0.15 } } },   // low
        { 3, { { 0.1, 64, 0.4 }, { 0.25, 67, 0.4 } } },                                        // high
        { 4, { { 0.1, 64, 0.4 }, { 0.2, 59, 0.3 }, { 0.25, 66, 0.25 }, { 0.3, 71, 0.2 } } }, // add: 64, -5, +7
    };
    for (const auto& m : all)
    {
        CAPTURE(m.pick);
        const Run r = run({ ModuleType::funnel, { { "pick", m.pick } }, in }, 0.8);
        const auto notes = port(r, 0), hits = port(r, 1);
        REQUIRE(notes.size() == m.hits.size());
        REQUIRE(hits.size() == m.hits.size());
        for (size_t i = 0; i < m.hits.size(); ++i)
        {
            CAPTURE(i);
            CHECK(std::abs(notes[i].frame - frames(m.hits[i].t)) <= 1);
            CHECK(hits[i].frame == notes[i].frame);
            CHECK(notes[i].midi == m.hits[i].midi);
            CHECK(notes[i].dur == doctest::Approx(m.hits[i].dur - g).epsilon(0.001));
            CHECK(at(r, m.hits[i].t + 0.001) == doctest::Approx((m.hits[i].midi - 60) / 12));
        }
        CHECK(at(r, 0.05) == 0);
    }
}

TEST_CASE("Funnel: hits keep GAP apart, GLIDE slides the pitch")
{
    const std::vector<In> in = { { 0.1, 0, 72, 0.2 }, { 0.105, 1, 48, 0.2 } };
    const auto n = port(run({ ModuleType::funnel, { { "gap", 20 } }, in }, 0.5), 0);
    REQUIRE(n.size() >= 2);
    CHECK(n[1].frame - n[0].frame == frames(0.02));
    CHECK(n[1].midi == 48);
    const Run r = run({ ModuleType::funnel, { { "glide", 0.1 } }, { { 0.1, 0, 72, 0.1 }, { 0.2, 0, 48, 0.3 } } }, 0.5);
    CHECK(at(r, 0.11) == doctest::Approx(1));
    CHECK(at(r, 0.25) == doctest::Approx(0).epsilon(0.01));
    CHECK(at(r, 0.35) == doctest::Approx(-1));
}

TEST_CASE("Gate Rule: truth table, edges and silence before the first input")
{
    // A alone 0.1..0.2, both 0.2..0.3, B alone 0.3..0.4, neither after
    const std::vector<In> in = { { 0.1, 0, 60, 0.2 }, { 0.2, 1, 60, 0.2 } };
    const bool want[6][4] = { { 0, 1, 0, 0 }, { 1, 1, 1, 0 }, { 1, 0, 1, 0 }, { 1, 0, 1, 1 }, { 0, 0, 0, 1 }, { 0, 1, 0, 1 } };
    for (int rule = 0; rule < 6; ++rule)
    {
        CAPTURE(rule);
        const Run r = run({ ModuleType::gaterule, { { "rule", rule } }, in }, 0.5);
        for (int i = 0; i < frames(0.1) - 1; ++i) REQUIRE(r.out[0][(size_t) i] == 0);
        for (int k = 0; k < 4; ++k) CHECK(at(r, 0.15 + 0.1 * k) == (want[rule][k] ? 1.0f : 0.0f));
        std::vector<std::pair<int, int>> edges, got; // (port, tenth of a second)
        bool was = false;
        for (int k = 0; k < 4; ++k)
            if (want[rule][k] != was) was = want[rule][k], edges.push_back({ was ? 0 : 1, k + 1 });
        for (const Gate& g : r.gates) got.push_back({ g.port, (int) std::llround((double) g.frame / (kSr / 10)) });
        CHECK(got == edges);
    }
    // lengths follow the inputs, or HOLD
    const auto both = run({ ModuleType::gaterule, {}, in }, 0.5);
    CHECK(both.gates[0].dur == doctest::Approx(0.1).epsilon(0.001));
    const auto any = run({ ModuleType::gaterule, { { "rule", 1 } }, { { 0.1, 0, 60, 0.1 }, { 0.1, 1, 60, 0.3 } } }, 0.5);
    CHECK(any.gates[0].dur == doctest::Approx(0.3).epsilon(0.001));
    CHECK(any.gates[1].dur == doctest::Approx(0.05)); // nothing will end it
    const auto held = run({ ModuleType::gaterule, { { "hold", 0.7 } }, in }, 0.5);
    for (const Gate& g : held.gates) CHECK(g.dur == doctest::Approx(0.7));
}

TEST_CASE("Four Hills: phase offsets, V/OCT and run modes")
{
    const std::vector<std::pair<std::string, double>> plain = { { "hrate", 10 }, { "soft", 0.5 }, { "lean", 0.5 }, { "apart", 1 } };
    const Run r = run({ ModuleType::fourhills, plain }, 0.5);
    for (int k = 1; k < 4; ++k)
        for (int i = frames(0.2); i < frames(0.4); i += 97)
            CHECK(r.out[(size_t) k][(size_t) i] == doctest::Approx(r.out[0][(size_t) (i - k * 1200)]).epsilon(0.001)); // a quarter of 0.1 s
    CHECK(at(r, 0.05) == doctest::Approx(1).epsilon(0.001));

    auto peaks = [](const Run& x) {
        int n = 0;
        for (size_t i = 1; i < x.out[0].size(); ++i) n += x.out[0][i] > 0.5f && x.out[0][i - 1] <= 0.5f;
        return n;
    };
    for (int oct : { -1, 0, 1, 2 })
    {
        CAPTURE(oct);
        Setup s { ModuleType::fourhills, plain, { { 0.0, 1, 60.0 + 12 * oct } } };
        CHECK(peaks(run(s, 1.0)) == doctest::Approx(10 * std::pow(2.0, oct)).epsilon(0.01));
    }

    auto mode = [&](int m, double dur) {
        Setup s { ModuleType::fourhills, plain, { { 0.1, 0, 60, dur } } };
        s.knobs.push_back({ "run", (double) m }), s.knobs.push_back({ "apart", 0.0 });
        return run(s, 0.6);
    };
    const Run once = mode(0, 0.3), cycle = mode(1, 0.3), held = mode(2, 0.3);
    CHECK(at(once, 0.05) == 0);
    CHECK(at(once, 0.15) == doctest::Approx(1).epsilon(0.001));
    CHECK(peaks(once) == 1);
    CHECK(at(once, 0.35) == 0);
    CHECK(at(cycle, 0.05) > 0.99f);
    CHECK(peaks(cycle) == 6);
    CHECK(at(held, 0.35) == doctest::Approx(1).epsilon(0.001)); // waits at the top while the gate is up
    CHECK(at(held, 0.425) == doctest::Approx(0.5).epsilon(0.01));
    CHECK(at(held, 0.5) == 0);
}

TEST_CASE("Stage Path: times, levels, loop and EOC")
{
    // ramp 0.1 s up, hold 0.25 for 0.1 s, ramp 0.01 s down
    Setup s { ModuleType::stagepath,
              { { "amt1", 0.5 }, { "kind2", 2 }, { "amt2", 0.25 }, { "curve2", 0.5 }, { "amt3", 0.25 } },
              { { 0.05, 0 } } };
    const Run r = run(s, 0.5);
    CHECK(at(r, 0.04) == 0);
    CHECK(at(r, 0.1) == doctest::Approx(0.125).epsilon(0.01)); // halfway to the next stage's level
    CHECK(at(r, 0.2) == 0.25f);
    CHECK(at(r, 0.255) == doctest::Approx(0.125).epsilon(0.01));
    CHECK(at(r, 0.3) == 0);
    CHECK(at(r, 0.1, 1) == doctest::Approx(0.5).epsilon(0.01));
    CHECK(at(r, 0.1, 2) == doctest::Approx(0.25).epsilon(0.01));
    CHECK(at(r, 0.3, 1) == 1);
    REQUIRE(r.gates.size() == 1);
    CHECK(std::abs(r.gates[0].frame - frames(0.26)) <= 3);

    // a step waits for the gate, then the path goes on
    Setup st { ModuleType::stagepath, { { "count", 2 }, { "kind1", 1 }, { "amt1", 0.8 }, { "curve1", 0 }, { "amt2", 0.25 } }, { { 0.05, 0, 60, 0.2 } } };
    const Run w = run(st, 0.5);
    CHECK(at(w, 0.1) == 0.8f);
    CHECK(at(w, 0.249) == 0.8f);
    CHECK(at(w, 0.255) == doctest::Approx(0.4).epsilon(0.02));
    CHECK(at(w, 0.3) == 0);

    // LOOP AT with nothing in TRIG runs by itself, an EOC per round
    s.in.clear(), s.patched = 0, s.knobs.push_back({ "loopat", 1 });
    const auto g = run(s, 1.0).gates;
    REQUIRE(g.size() >= 4);
    for (size_t i = 1; i < g.size(); ++i) CHECK(std::abs(g[i].frame - g[i - 1].frame - frames(0.21)) <= 3);
    s.knobs.back().second = 2; // ... from stage 2: 0.11 s a round
    const auto g2 = run(s, 1.0).gates;
    REQUIRE(g2.size() >= 3);
    CHECK(std::abs(g2[2].frame - g2[1].frame - frames(0.11)) <= 3);
}

TEST_CASE("plug modulators: every knob and cv matters, finite, deterministic, any chunk size")
{
    const std::vector<In> notes = { { 0.05, 0, 64, 0.3 }, { 0.1, 1, 55, 0.1 }, { 0.12, 2, 67, 0.3 }, { 0.5, 0, 62, 0.2 }, { 0.51, 1, 50, 0.3 } };
    const std::vector<In> gates = { { 0.05, 0, 60, 0.2 }, { 0.15, 1, 60, 0.2 }, { 0.5, 0, 60, 0.1 }, { 0.55, 1, 60, 0.3 } };
    const std::vector<In> trigs = { { 0.05, 0, 60, 0.3 }, { 0.5, 0, 60, 0.05 }, { 0.6, 0, 60, 0.3 } };
    const Setup funnel { ModuleType::funnel, {}, notes }, rule { ModuleType::gaterule, {}, gates };
    Setup hills { ModuleType::fourhills, {}, trigs };
    Setup path { ModuleType::stagepath, { { "count", 4 }, { "kind2", 1 }, { "kind3", 2 }, { "curve3", 0.4 } }, trigs };
    {
        CAPTURE("funnel");
        knobsAndCvs(funnel, 1.0, 0);
    }
    {
        CAPTURE("gaterule");
        knobsAndCvs(rule, 1.0, 0);
    }
    for (int family = 0; family < 4; ++family)
    {
        CAPTURE(family);
        Setup h = hills;
        h.knobs = { { "family", (double) family } };
        knobsAndCvs(h, 1.0, 4);
    }
    {
        CAPTURE("stagepath");
        knobsAndCvs(path, 1.5, 4);
    }
    for (const Setup& s : { funnel, rule, hills, path })
        for (int chunk : { 1, 32, 100 })
        {
            CAPTURE(chunk);
            CHECK_FALSE(differs(run(s, 1.0), run(s, 1.0, chunk)));
        }
}

TEST_CASE("Funnel: NOUT and HIT play their targets")
{
    const PatchSnapshot s = rack(mod("x", ModuleType::funnel), { { "sq1.cv", "note" }, { "sq2.cv", "note2" } }, { "out" }, { "hit" });
    const Render r = renderLive(s, 2, 9, 128);
    CHECK(hitsOf(r, "drm2") > 4);
    PatchSnapshot a = s;
    a.modules.push_back(acidModule("acd"));
    a.cables = { cable("c2", "clk", "out", "sq1", "clk"), cable("i", "sq1", "cv", "x", "note"), cable("n", "x", "nout", "acd", "cv"), cable("g", "x", "hit", "acd", "gate"),
                 cable("o", "acd", "out", "out", "in") };
    const Render n = renderLive(a, 2, 9, 128);
    CHECK(rms(n.left, 0, n.left.size()) > 0.01);
    everyBlock(a);
}

TEST_CASE("plug modulators: the same at every block size in a rack")
{
    {
        CAPTURE("funnel");
        everyBlock(rack(mod("x", ModuleType::funnel, { { "glide", 0.05 }, { "pick", std::string("low") } }), { { "sq1.cv", "note" }, { "sq2.cv", "note2" } }, { "out" }, { "hit" }));
    }
    {
        CAPTURE("gaterule");
        everyBlock(rack(mod("x", ModuleType::gaterule, { { "rule", std::string("one") } }), { { "dsq.bd", "ga" }, { "dsq.ch", "gb" } }, { "out" }, { "yes", "no" }));
    }
    {
        CAPTURE("fourhills");
        everyBlock(rack(mod("x", ModuleType::fourhills, { { "hrate", 7.0 } }), { { "dsq.bd", "trig" }, { "sq1.cv", "voct" }, { "lfo.out", "leancv" }, { "lfo.out", "apartcv" } },
                        { "out", "b", "c", "d" }, {}));
    }
    {
        CAPTURE("stagepath");
        everyBlock(rack(mod("x", ModuleType::stagepath, { { "amt1", 0.3 }, { "amt3", 0.4 } }), { { "dsq.sd", "trig" }, { "lfo.out", "amt1cv" } }, { "out", "place", "stageout" }, { "eoc" }));
    }
}
