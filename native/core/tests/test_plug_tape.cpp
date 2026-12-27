// Plug modules in modules/PlugTape.cpp.
#include "modules/Plug.h"
#include "modules/Tick.h"
#include "phase/Semantics.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

using namespace phase;

namespace
{
constexpr double kSr = 48000;
using Sound = std::vector<float>;
size_t at(double sec) { return (size_t) std::llround(sec * kSr); }

/** One module on its own: its knobs by name, a signal into it, events and control inputs. Blocks of more than 128
 *  samples are cut up as the engine cuts them. */
struct Rig
{
    ModuleType type;
    PlugParams p;
    struct In { int port; NoteEvent e; };
    std::vector<In> events;
    std::array<std::function<float(double)>, kPlugCv> cv {}; // by seconds
    std::function<void(double, PlugParams&)> turn;            // moves knobs, called before every block
    int block = 128;
    Sound l, r;
    std::array<Sound, kPlugTaps> taps;

    Rig(ModuleType t, std::initializer_list<std::pair<const char*, double>> knobs = {}) : type(t)
    {
        const PlugDef& d = *plugDef(t);
        for (int i = 0; i < d.count; ++i) p.v[(size_t) i] = (float) d.params[i].def;
        for (const auto& [id, v] : knobs) set(id, v);
    }
    Rig& set(std::string_view id, double v)
    {
        const PlugDef& d = *plugDef(type);
        for (int i = 0; i < d.count; ++i)
            if (id == d.params[i].id) { p.v[(size_t) i] = (float) v; return *this; }
        FAIL("no such knob");
        return *this;
    }
    Rig& event(int port, double when, double dur, double midi = 60)
    {
        NoteEvent e {};
        e.time = when, e.dur = dur, e.midi = midi, e.vel = 1;
        events.push_back({ port, e });
        p.patched |= 1u << port;
        return *this;
    }
    /** A clock into port `port`: a pulse every `every` seconds from 0 to `until`. */
    Rig& clock(double every, double until, int port = 0)
    {
        for (int i = 0; i * every < until; ++i) event(port, i * every, every);
        return *this;
    }
    Rig& operator()(const Sound& in, const Sound* right = nullptr)
    {
        const auto m = makePlug(type, 3);
        m->seed(11);
        std::vector<In> waiting = events;
        std::stable_sort(waiting.begin(), waiting.end(), [](const In& a, const In& b) { return a.e.time < b.e.time; });
        size_t next = 0;
        l = in, r = right ? *right : in;
        for (auto& t : taps) t.assign(in.size(), 0);
        TimeGrid grid;
        std::array<Sound, kPlugCv> c;
        for (size_t k = 0; k < c.size(); ++k)
            if (cv[k])
            {
                c[k].resize(in.size());
                for (size_t i = 0; i < in.size(); ++i) c[k][i] = cv[k]((double) i / kSr);
            }
        for (size_t host = 0; host < in.size(); host += (size_t) block)
        {
            const size_t end = std::min(host + (size_t) block, in.size());
            if (turn) turn((double) host / kSr, p);
            for (size_t f = host; f < end; f += kPlugBlock)
            {
                PlugIo io;
                io.n = (int) std::min((size_t) kPlugBlock, end - f);
                io.l = l.data() + f, io.r = plugDef(type)->stereo ? r.data() + f : nullptr, io.grid = &grid, io.f0 = (int64_t) f;
                for (size_t k = 0; k < c.size(); ++k) io.cv[k] = cv[k] ? c[k].data() + f : nullptr;
                while (next < waiting.size() && waiting[next].e.time < (double) (f + (size_t) io.n) / kSr + 0.02)
                    m->onEvent(waiting[next].port, waiting[next].e), ++next;
                m->process(p, io);
                for (size_t k = 0; k < taps.size(); ++k) std::copy_n(m->tap((int) k), io.n, taps[k].begin() + (long) f);
            }
        }
        return *this;
    }
};

Sound sine(double hz, double sec, double total, double level = 0.3)
{
    Sound x(at(total));
    for (size_t i = 0; i < std::min(at(sec), x.size()); ++i) x[i] = (float) (level * std::sin(6.283185307179586 * hz * (double) i / kSr));
    return x;
}
Sound saw(double hz, double sec, double total, double level = 0.3)
{
    Sound x(at(total));
    for (size_t i = 0; i < std::min(at(sec), x.size()); ++i) x[i] = (float) (level * (2 * std::fmod(hz * (double) i / kSr, 1.0) - 1));
    return x;
}
Sound hiss(double sec, double total, double level = 0.2)
{
    Sound x(at(total));
    uint32_t s = 77;
    for (size_t i = 0; i < std::min(at(sec), x.size()); ++i) s ^= s << 13, s ^= s >> 17, s ^= s << 5, x[i] = (float) (level * (s / 2147483648.0 - 1));
    return x;
}
double loudness(const Sound& x, double from, double to)
{
    double s = 0;
    const size_t a = at(from), b = std::min(at(to), x.size());
    for (size_t i = a; i < b; ++i) s += (double) x[i] * x[i];
    return std::sqrt(s / (double) std::max<size_t>(1, b - a));
}
double partial(const Sound& x, double hz, double from, double sec)
{
    double re = 0, im = 0;
    const size_t a = at(from), n = std::min(at(sec), x.size() - a);
    for (size_t i = 0; i < n; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos(6.283185307 * (double) i / (double) n), q = 6.283185307179586 * hz * (double) i / kSr;
        re += w * x[a + i] * std::cos(q), im += w * x[a + i] * std::sin(q);
    }
    return 4 * std::sqrt(re * re + im * im) / (double) n;
}
/** The strongest partial within 12 Hz of `hz`. */
double near(const Sound& x, double hz, double from, double sec)
{
    double top = 0;
    for (double d = -12; d <= 12; d += 1) top = std::max(top, partial(x, hz + d, from, sec));
    return top;
}
double peak(const Sound& x)
{
    double p = 0;
    for (float s : x) p = std::max(p, (double) std::abs(s));
    return p;
}
bool finite(const Sound& x) { return std::all_of(x.begin(), x.end(), [](float s) { return std::isfinite(s); }); }
double steepest(const Sound& x, double from = 0, double to = 1e9)
{
    double d = 0;
    for (size_t i = std::max<size_t>(1, at(from)); i < std::min(x.size(), at(std::min(to, 1000.0))); ++i) d = std::max(d, (double) std::abs(x[i] - x[i - 1]));
    return d;
}
double apart(const Sound& a, const Sound& b)
{
    double d = 0;
    for (size_t i = 0; i < a.size(); ++i) d = std::max(d, (double) std::abs(a[i] - b[i]));
    return d;
}
double wobble(double s) { return 0.4 * std::sin(6.283185307 * 0.9 * s); }

const ModuleType kTapeAll[] = { ModuleType::pitchdust, ModuleType::warmwash, ModuleType::roundtape, ModuleType::stumble, ModuleType::sendsteps };
/** A rig that has everything its module needs to be busy. */
Rig busy(ModuleType t)
{
    Rig g(t);
    if (t == ModuleType::stumble) g.clock(0.125, 3), g.set("repeat", 0.5).set("reverse", 0.5).set("speed", 1.5);
    if (t == ModuleType::sendsteps) g.clock(0.125, 3), g.set("s2", 2).set("s3", 3).set("s4", 4);
    if (t == ModuleType::roundtape) g.set("size", 1).set("drift", 0.8).set("speed", 1.25);
    return g;
}
std::vector<const Sound*> outputs(const Rig& g) { return { &g.l, &g.r, &g.taps[0], &g.taps[1], &g.taps[2], &g.taps[3] }; }
bool same(const Rig& a, const Rig& b) { return a.l == b.l && a.r == b.r && a.taps == b.taps; }
double differ(const Rig& a, const Rig& b)
{
    double d = 0;
    for (size_t k = 0; k < 6; ++k) d = std::max(d, apart(*outputs(a)[k], *outputs(b)[k]));
    return d;
}
} // namespace

TEST_CASE("Plug tape: registered")
{
    const struct { ModuleType type; const char* name; bool mod, stereo; int knobs, ports; } all[] = {
        { ModuleType::pitchdust, "pitchdust", false, false, 5, 5 },
        { ModuleType::warmwash, "warmwash", false, true, 7, 4 },
        { ModuleType::roundtape, "roundtape", false, true, 7, 8 },
        { ModuleType::stumble, "stumble", false, false, 5, 3 },
        { ModuleType::sendsteps, "sendsteps", false, false, 20, 8 },
    };
    for (const auto& m : all)
    {
        CAPTURE(m.name);
        CHECK(moduleTypeFromName(m.name) == m.type);
        const PlugDef* d = plugDef(m.type);
        REQUIRE(d != nullptr);
        CHECK(d->modSource == m.mod);
        CHECK(d->stereo == m.stereo);
        CHECK(d->count == m.knobs);
        CHECK(modulePorts(m.type).count == m.ports);
        CHECK(makePlug(m.type, 1).get() != nullptr);
    }
}

TEST_CASE("Plug tape: silence in, silence out: no noise of its own")
{
    const Sound quiet(at(2), 0);
    for (ModuleType t : kTapeAll)
    {
        CAPTURE(std::string(moduleTypeName(t)));
        Rig g = busy(t);
        g(quiet);
        for (const Sound* x : outputs(g)) CHECK(peak(*x) == 0);
    }
}

TEST_CASE("Plug tape: the same sound at every block size and every time")
{
    const Sound in = saw(110, 1.2, 2);
    for (ModuleType t : kTapeAll)
        for (bool cvs : { false, true })
        {
            CAPTURE(std::string(moduleTypeName(t)));
            CAPTURE(cvs);
            const auto play = [&](int block) {
                Rig g = busy(t);
                g.block = block;
                if (cvs)
                    for (int k = 0; k < 3; ++k) g.cv[(size_t) k] = [k](double s) { return (float) wobble(s * (k + 1)); };
                if (cvs && t == ModuleType::pitchdust) g.event(0, 0.4, 0.2, 67);
                if (cvs && t == ModuleType::roundtape) g.event(0, 0.05, 1.3);
                if (cvs && t == ModuleType::sendsteps) g.event(1, 0.61, 0.01);
                return g(in);
            };
            const Rig base = play(128);
            CHECK(loudness(t == ModuleType::sendsteps ? base.taps[0] : base.l, 0, 1.9) > 0.01);
            CHECK(same(play(128), base));
            for (int block : { 32, 100, 512, 1000 })
            {
                CAPTURE(block);
                CHECK(same(play(block), base));
            }
        }
}

TEST_CASE("Plug tape: every knob and control input is heard; extremes stay finite")
{
    const Sound shortIn = saw(110, 1.5, 2.5), longIn = saw(110, 2.5, 2.5), side = sine(331, 2.5, 2.5);
    for (ModuleType t : kTapeAll)
    {
        CAPTURE(std::string(moduleTypeName(t)));
        const Sound& in = t == ModuleType::sendsteps ? longIn : shortIn; // (16 steps take 2 s)
        Rig base = busy(t);
        base(in, &side);
        const PlugDef& d = *plugDef(t);
        for (int i = 0; i < d.count; ++i)
        {
            const std::string id = d.params[i].id;
            CAPTURE(id);
            double lo = 0, hi = 1;
            if (id == "gpitch") lo = -12, hi = 12;
            if (id == "size") lo = t == ModuleType::pitchdust ? 0.01 : 1, hi = t == ModuleType::pitchdust ? 0.3 : 30;
            if (id == "mode") hi = 2;
            if (t == ModuleType::roundtape && id == "speed") lo = -2, hi = 2;
            if (t == ModuleType::stumble && id == "speed") lo = 0.25, hi = 2;
            if (t == ModuleType::stumble && id == "slice") hi = 3;
            if (t == ModuleType::sendsteps)
            {
                if (id[0] == 's' && id != "smooth") hi = 4;
                if (id == "length") lo = 1, hi = 16;
                if (id == "hold") lo = 0.1;
                if (id == "smooth") lo = 2, hi = 50;
            }
            bool heard = false;
            for (double value : { lo, hi })
            {
                Rig g = busy(t);
                g.p.v[(size_t) i] = (float) value;
                g(in, &side);
                for (const Sound* x : outputs(g))
                {
                    CHECK(finite(*x));
                    CHECK(peak(*x) < 4);
                }
                heard = heard || differ(g, base) > 0.01;
            }
            CHECK(heard);
        }
        const int cvs = t == ModuleType::pitchdust ? 2 : t == ModuleType::roundtape ? 3 : 0;
        for (int k = 0; k < cvs; ++k)
        {
            CAPTURE(k);
            Rig g = busy(t);
            g.cv[(size_t) k] = [](double s) { return (float) (0.2 + wobble(s)); };
            CHECK(differ(g(in, &side), base) > 0.01);
            for (float x : { -1e3f, 1e3f })
            {
                g.cv[(size_t) k] = [x](double) { return x; };
                g(in, &side);
                CHECK((finite(g.l) && finite(g.r) && peak(g.l) < 4));
            }
        }
    }
}

TEST_CASE("Plug tape: Pitch Dust: +12 doubles a tone, V/OCT adds to it")
{
    const Sound in = sine(220, 2, 2);
    Rig up(ModuleType::pitchdust, { { "gpitch", 12 }, { "chaos", 0 }, { "fbk", 0 }, { "mix", 1 } });
    up(in);
    CHECK(near(up.l, 440, 0.5, 1) > 0.2);
    CHECK(near(up.l, 220, 0.5, 1) < 0.03);
    Rig voct = up;
    voct.set("gpitch", 0).event(0, 0, 2, 72);
    CHECK(near(voct(in).l, 440, 0.5, 1) > 0.2);
    voct.set("gpitch", -12);
    CHECK(near(voct(in).l, 220, 0.5, 1) > 0.2);
}

TEST_CASE("Plug tape: Pitch Dust stays bounded at full feedback, and moving knobs does not click")
{
    for (double semi : { -12.0, 0.0, 7.0, 12.0 })
    {
        Rig g(ModuleType::pitchdust, { { "gpitch", semi }, { "fbk", 1 }, { "mix", 1 }, { "chaos", 1 } });
        g(hiss(8, 8, 1));
        CHECK(finite(g.l));
        CHECK(peak(g.l) < 1.5);
    }
    Rig g(ModuleType::pitchdust, { { "chaos", 0 }, { "fbk", 0 } });
    g.turn = [](double s, PlugParams& p) { p.v[1] = (float) (0.08 + 0.06 * std::sin(9 * s)), p.v[0] = (float) (7 * std::sin(3 * s)), p.v[4] = s < 1 ? 0.2f : 1; };
    g(sine(220, 2, 2));
    CHECK(steepest(g.l, 0.05) < 0.06); // (a 330 Hz sine of 0.3 moves 0.013 a sample)
}

TEST_CASE("Plug tape: Warm Wash: echo time follows RATE, three modes, NEG, stereo")
{
    Sound click(at(2), 0);
    for (size_t i = 0; i < 48; ++i) click[i] = 0.5f;
    const auto first = [&](double rateKnob) {
        Rig g(ModuleType::warmwash, { { "mode", 0 }, { "rate", rateKnob }, { "depth", 0 }, { "mix", 1 } });
        g(click);
        for (size_t i = 100; i < g.l.size(); ++i)
            if (std::abs(g.l[i]) > 0.05) return (double) i / kSr;
        return 0.0;
    };
    CHECK(first(0) == doctest::Approx(1.2).epsilon(0.02));
    CHECK(first(0.5) == doctest::Approx(std::sqrt(1.2 * 0.04)).epsilon(0.02));
    CHECK(first(1) == doctest::Approx(0.04).epsilon(0.02));

    const Sound in = saw(220, 1, 1.5);
    std::vector<Rig> modes;
    for (double mode : { 0.0, 1.0, 2.0 })
    {
        Rig g(ModuleType::warmwash, { { "mode", mode }, { "mix", 1 } });
        g(in);
        CHECK(apart(g.l, g.r) > 0.01);
        CHECK(loudness(g.l, 0.3, 1) > 0.05);
        Rig n = g;
        n.set("neg", 1);
        CHECK(apart(n(in).l, g.l) > 0.01);
        modes.push_back(g);
    }
    CHECK(apart(modes[0].l, modes[1].l) > 0.05);
    CHECK(apart(modes[1].l, modes[2].l) > 0.05);
    CHECK(apart(modes[0].l, modes[2].l) > 0.05);
}

TEST_CASE("Plug tape: Warm Wash: bounded at full feedback, no clicks from knobs or the mode switch")
{
    for (double mode : { 0.0, 1.0, 2.0 })
        for (double neg : { 0.0, 1.0 })
        {
            Rig g(ModuleType::warmwash, { { "mode", mode }, { "neg", neg }, { "fbk", 1 }, { "tube", 1 }, { "depth", 1 }, { "rate", 1 }, { "mix", 1 } });
            g(hiss(6, 6, 1));
            CHECK(finite(g.l));
            CHECK(peak(g.l) < 1.2);
        }
    Rig g(ModuleType::warmwash, { { "mix", 1 } });
    g.turn = [](double s, PlugParams& p) {
        p.v[0] = (float) ((int) (s * 4) % 3), p.v[1] = (float) (0.5 + 0.4 * std::sin(5 * s)), p.v[2] = (float) (0.5 + 0.5 * std::sin(7 * s));
        p.v[6] = (float) ((int) (s * 3) % 2);
    };
    g(sine(220, 3, 3));
    CHECK(steepest(g.l) < 0.08);
    Rig dry(ModuleType::warmwash, { { "mix", 0 } });
    const Sound in = saw(100, 0.5, 0.5);
    CHECK(dry(in).l == in);
}

TEST_CASE("Plug tape: Round Tape records a loop of the set length and repeats it; REC off keeps it")
{
    const Sound burst = sine(500, 0.2, 5);
    Rig g(ModuleType::roundtape, { { "size", 1 }, { "mix", 1 }, { "spread", 0 }, { "keep", 1 } });
    g(burst);
    CHECK(loudness(g.l, 0.02, 0.18) < 0.01);
    for (int pass : { 1, 2, 4 })
    {
        CHECK(loudness(g.l, pass + 0.02, pass + 0.18) == doctest::Approx(0.212).epsilon(0.05));
        CHECK(loudness(g.l, pass + 0.3, pass + 0.9) < 0.001);
    }
    Rig longer = g;
    CHECK(loudness(longer.set("size", 2)(burst).l, 2.02, 2.18) > 0.2);
    CHECK(loudness(longer.l, 1.02, 1.18) < 0.001);
    Rig half = g;
    CHECK(loudness(half.set("keep", 0.5)(burst).l, 2.02, 2.18) == doctest::Approx(0.106).epsilon(0.05));
    Rig replaced = g;
    CHECK(loudness(replaced.set("keep", 0)(burst).l, 2.02, 2.18) < 0.001);

    Rig off = g;
    off.turn = [](double s, PlugParams& p) { p.v[6] = s < 0.5 ? 1 : 0; };
    Sound after = burst; // a second sound that must not get onto the tape
    for (size_t i = at(1.5); i < at(2); ++i) after[i] = 0.5f;
    off.set("mix", 1)(after);
    Rig clean = off;
    clean(burst);
    for (size_t i = at(2.1); i < at(5); ++i) REQUIRE(off.l[i] == clean.l[i]);
    CHECK(loudness(off.l, 4.02, 4.18) > 0.2);
    for (size_t i = at(2); i < at(4); ++i) REQUIRE(off.l[i] == off.l[i + at(1)]);
}

TEST_CASE("Plug tape: Round Tape: speed, drift, and a RECG cable over the switch")
{
    const Sound in = sine(300, 1, 4);
    Sound ramp(at(3), 0); // a rising one, so that reversed shows
    for (size_t i = 0; i < at(1); ++i) ramp[i] = (float) (0.4 * (double) i / kSr * std::sin(6.283185307 * 300 * (double) i / kSr));
    const auto play = [&](double sp, const Sound& src) {
        Rig g(ModuleType::roundtape, { { "size", 1 }, { "mix", 1 }, { "spread", 0 } });
        g.turn = [sp](double s, PlugParams& p) { p.v[6] = s < 1 ? 1 : 0, p.v[1] = s < 1.0 ? 1 : (float) sp; };
        return g(src);
    };
    const Rig fwd = play(1, ramp), rev = play(-1, ramp);
    CHECK(loudness(fwd.l, 1.7, 1.9) > 2 * loudness(fwd.l, 1.1, 1.3));
    CHECK(loudness(rev.l, 2.1, 2.3) > 2 * loudness(rev.l, 2.7, 2.9));
    CHECK(near(play(2, in).l, 600, 1.2, 0.7) > 0.2);
    CHECK(near(play(2, in).l, 300, 1.2, 0.7) < 0.02);

    Rig still(ModuleType::roundtape, { { "size", 1 }, { "mix", 1 }, { "spread", 1 } });
    still(in);
    CHECK(still.l == still.r);
    Rig moved = still;
    moved.set("drift", 1)(in);
    CHECK(apart(moved.l, moved.r) > 0.05);

    Rig cabled(ModuleType::roundtape, { { "size", 1 }, { "mix", 1 }, { "rec", 0 } });
    cabled.event(0, 0, 0.5);
    cabled(in);
    CHECK(loudness(cabled.l, 1.1, 1.4) > 0.1);
    CHECK(loudness(cabled.l, 1.6, 1.9) < 0.001);
    Rig never = cabled;
    never.events.clear();
    never.set("rec", 1).event(0, 100, 0.5); // a cable with no gate: the switch does not count
    CHECK(peak(never(in).l) == 0);
}

TEST_CASE("Plug tape: Round Tape: bounded at full keep, and no clicks as it is turned")
{
    Rig full(ModuleType::roundtape, { { "size", 1 }, { "keep", 1 }, { "mix", 1 } });
    full(hiss(8, 8, 1));
    CHECK(finite(full.l));
    CHECK(peak(full.l) <= 1);

    const Sound in = sine(220, 8, 8);
    const auto smooth = [&](const std::function<void(double, PlugParams&)>& turn) {
        Rig g(ModuleType::roundtape, { { "size", 2 }, { "mix", 1 }, { "keep", 0.5 } });
        g.turn = turn;
        g(in);
        CHECK(loudness(g.l, 3, 8) > 0.02);
        for (size_t i = 1; i < g.l.size(); ++i)
            if (std::abs(g.l[i] - g.l[i - 1]) >= 0.08f) { MESSAGE("jump at ", (double) i / kSr, ": ", g.l[i - 1], " to ", g.l[i]); break; }
        return steepest(g.l);
    };
    // (a 440 Hz sine of 0.6 moves 0.035 a sample)
    CHECK(smooth([](double s, PlugParams& p) { p.v[0] = (float) (2 + std::sin(2 * s)); }) < 0.08);
    CHECK(smooth([](double s, PlugParams& p) { p.v[1] = (float) (2 * std::sin(1.3 * s)); }) < 0.08);
    CHECK(smooth([](double s, PlugParams& p) { p.v[6] = (float) ((int) (s * 3) % 2); }) < 0.08);
    CHECK(smooth([](double s, PlugParams& p) { p.v[1] = 1.7f, p.v[3] = 1, p.v[6] = s < 3 ? 1 : 0; }) < 0.08);
    Rig scrub(ModuleType::roundtape, { { "size", 1 }, { "mix", 1 } });
    scrub.cv[2] = [](double s) { return s < 2 ? 0.0f : 0.37f; };
    CHECK(steepest(scrub(in).l) < 0.2);
}

TEST_CASE("Plug tape: Stumble passes the sound, repeats slices on the clock, reverses")
{
    const Sound in = saw(97, 3, 3);
    Rig calm(ModuleType::stumble, { { "repeat", 0 }, { "reverse", 0 } });
    calm.clock(0.25, 3);
    CHECK(calm(in).l == in);
    Rig dry(ModuleType::stumble, { { "repeat", 1 }, { "reverse", 1 }, { "mix", 0 } });
    dry.clock(0.25, 3);
    CHECK(dry(in).l == in);
    Rig free(ModuleType::stumble, { { "repeat", 1 } });
    CHECK(free(in).l == in); // no clock, no slices

    // a different level in every quarter second
    Sound steps = sine(400, 3, 3, 1);
    for (size_t i = 0; i < steps.size(); ++i) steps[i] *= 0.05f * (float) (1 + i / at(0.25));
    for (double slice : { 0.0, 1.0, 2.0, 3.0 })
    {
        CAPTURE(slice);
        const double sec = 0.25 * std::pow(2.0, slice - 1);
        Rig g(ModuleType::stumble, { { "repeat", 1 }, { "reverse", 0 }, { "slice", slice } });
        g.clock(0.25, 3);
        g(steps);
        // the first slice plays live, then it comes round for good
        for (size_t i = at(0.01); i < at(sec - 0.01); ++i) REQUIRE(g.l[i] == steps[i]);
        for (int n = 1; n < 4 && (n + 1) * sec <= 3; ++n)
            for (size_t i = at(n * sec + 0.01); i < at((n + 1) * sec - 0.01); ++i) REQUIRE(std::abs(g.l[i] - steps[i - (size_t) n * at(sec)]) < 1e-4);
    }
    Rig rev(ModuleType::stumble, { { "repeat", 0 }, { "reverse", 1 } });
    rev.clock(0.25, 3);
    rev(steps);
    for (size_t i = at(0.26); i < at(0.49); ++i) REQUIRE(std::abs(rev.l[i] - steps[at(0.5) - 1 - i]) < 1e-4);
    Rig fast(ModuleType::stumble, { { "repeat", 1 }, { "reverse", 0 }, { "speed", 2 } });
    fast.clock(0.25, 3);
    CHECK(near(fast(sine(300, 3, 3)).l, 600, 0.26, 0.23) > 0.15);
}

TEST_CASE("Plug tape: Stumble does not click at its slice edges")
{
    for (double speed : { 0.25, 0.73, 1.0, 1.9 })
    {
        Rig g(ModuleType::stumble, { { "repeat", 0.5 }, { "reverse", 0.5 }, { "speed", speed }, { "slice", 0 } });
        g.clock(0.1373, 6);
        g(sine(220, 6, 6));
        CAPTURE(speed);
        CHECK(steepest(g.l) < 0.04); // (the sine moves 0.009 a sample, twice as fast 0.017)
    }
}

TEST_CASE("Plug tape: Send Steps: each step opens its output, for HOLD of the step; the length wraps")
{
    const Sound in(at(3), 0.5f);
    const auto shut = [](const Sound& x, double from, double to) { return loudness(x, from, to) == 0; };
    Rig g(ModuleType::sendsteps, { { "s2", 2 }, { "s3", 3 }, { "s4", 4 }, { "s5", 0 }, { "length", 4 }, { "hold", 0.5 }, { "dry", 1 } });
    g.clock(0.2, 3);
    g(in);
    CHECK(g.l == in);
    for (int n = 0; n < 12; ++n)
        for (int f = 0; f < 4; ++f)
        {
            CAPTURE(n);
            CAPTURE(f);
            const double t = n * 0.2;
            if (f == n % 4)
            {
                CHECK(loudness(g.taps[(size_t) f], t + 0.01, t + 0.099) == doctest::Approx(0.5));
                CHECK(shut(g.taps[(size_t) f], t + 0.11, t + 0.199));
            }
            else CHECK(shut(g.taps[(size_t) f], t + 0.01, t + 0.199));
        }
    Rig quiet = g;
    CHECK(peak(quiet.set("dry", 0)(in).l) == 0);
    CHECK(quiet.taps == g.taps);
}

TEST_CASE("Plug tape: Send Steps: RST with CLK gives step 1 once; no clicks at the sends")
{
    const Sound in(at(2), 0.5f);
    const auto make = [] {
        Rig g(ModuleType::sendsteps, { { "s2", 2 }, { "s3", 3 }, { "s4", 4 }, { "s5", 0 }, { "length", 4 }, { "hold", 0.5 } });
        g.clock(0.2, 2);
        return g;
    };
    const auto open = [](const Rig& g, int n) {
        for (int f = 0; f < 4; ++f)
            if (loudness(g.taps[(size_t) f], n * 0.2 + 0.01, n * 0.2 + 0.09) > 0.4) return f + 1;
        return 0;
    };
    // at the same instant, and with the one a hair before the other
    for (double off : { 0.0, -0.001, 0.001 })
    {
        CAPTURE(off);
        Rig g = make();
        g.event(1, 0.4 + off, 0.01);
        g(in);
        CHECK(open(g, 1) == 2);
        CHECK(open(g, 2) == 1);
        CHECK(open(g, 3) == 2);
        CHECK(open(g, 4) == 3);
    }
    Rig first = make();
    first.event(1, 0, 0.01);
    first(in);
    CHECK(open(first, 0) == 1);
    CHECK(open(first, 1) == 2);
    Rig between = make(); // on its own it plays step 1 at once
    between.event(1, 0.7, 0.01);
    between(in);
    CHECK(loudness(between.taps[0], 0.71, 0.79) > 0.4);
    CHECK(open(between, 4) == 2);

    for (double hold : { 0.1, 1.0 })
    {
        Rig g = make();
        g.set("hold", hold).set("smooth", 2);
        g(in);
        for (const Sound& t : g.taps) CHECK(steepest(t) < 0.5 * 1.5 / 96 + 1e-4);
    }
    Rig held = make(); // the same send twice in a row stays open
    held.set("s2", 1).set("hold", 1);
    held(in);
    CHECK(loudness(held.taps[0], 0.05, 0.39) == doctest::Approx(0.5).epsilon(0.001));
}

TEST_CASE("Plug tape: CPU" * doctest::skip())
{
    const Sound in = saw(110, 30, 30);
    const auto measure = [&](const char* name, Rig g) {
        const auto from = std::chrono::steady_clock::now();
        g(in);
        const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count();
        MESSAGE(std::string(name), ": ", sec / 30 * 100, " % of a core");
    };
    for (ModuleType t : kTapeAll)
    {
        Rig g = busy(t);
        if (t == ModuleType::stumble || t == ModuleType::sendsteps) g.events.clear(), g.clock(0.125, 30);
        measure(std::string(moduleTypeName(t)).c_str(), g);
    }
    measure("pitchdust small", Rig(ModuleType::pitchdust, { { "size", 0.01 } }));
    measure("warmwash flange", Rig(ModuleType::warmwash, { { "mode", 1 } }));
}
