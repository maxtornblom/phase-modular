// Plug modules in modules/PlugLab.cpp.
#include "Denormals.h"
#include "ModularUtil.h"
#include "modules/Plug.h"
#include "modules/Tick.h"
#include "phase/Semantics.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

using namespace phase;
using namespace phase::test;

namespace
{
constexpr double kSr = 48000;
const char* kModes[] = { "grains", "stretch", "loop", "spectral" };
using Sound = std::vector<float>;
struct Range { double lo, hi; };
const std::vector<Range>& ranges(ModuleType t)
{
    static const std::vector<Range> lab = { { 0, 3 }, { 0, 1 }, { 0, 1 }, { -24, 24 }, { 0, 1 }, { 0, 1 }, { 0, 1 }, { 0, 1 }, { 0, 1 }, { 0, 1 }, { 0, 1 }, { 0, 1 } };
    static const std::vector<Range> bind = { { 0, 1 }, { 0, 1 } };
    return t == ModuleType::cloudlab ? lab : bind;
}

/** One module on its own: its knobs by name, a sound into it, events and control inputs. */
struct Rig
{
    ModuleType type;
    PlugParams p;
    std::vector<std::pair<int, NoteEvent>> events;
    std::array<std::function<float(double)>, kPlugCv> cv {}; // by seconds
    std::function<void(double, Rig&)> turn;                  // moves knobs, called at every block
    int block = 128;
    double rate = kSr;
    Sound l, r;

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
    Rig& event(int port, double at, double dur = 0.05, double midi = 60)
    {
        NoteEvent e {};
        e.time = at, e.dur = dur, e.midi = midi, e.vel = 1;
        events.push_back({ port, e });
        p.patched |= 1u << port;
        return *this;
    }
    Rig& operator()(const Sound& in, const Sound* right = nullptr)
    {
        const auto m = makePlug(type, 3);
        m->seed(0x5a17c3e9);
        for (const auto& [port, e] : events) m->onEvent(port, e);
        l = in, r = right ? *right : in;
        TimeGrid grid;
        grid.sr = rate, grid.invSr = 1 / rate;
        std::array<Sound, kPlugCv> c;
        for (size_t k = 0; k < c.size(); ++k)
            if (cv[k])
            {
                c[k].resize(in.size());
                for (size_t i = 0; i < in.size(); ++i) c[k][i] = cv[k]((double) i / kSr);
            }
        for (size_t f = 0; f < in.size(); f += (size_t) block)
        {
            PlugIo io;
            io.l = l.data() + f, io.r = r.data() + f, io.wired = true;
            io.n = (int) std::min((size_t) block, in.size() - f), io.grid = &grid, io.f0 = (int64_t) f;
            for (size_t k = 0; k < c.size(); ++k) io.cv[k] = cv[k] ? c[k].data() + f : nullptr;
            if (turn) turn((double) f / kSr, *this);
            m->process(p, io);
        }
        return *this;
    }
};
Rig lab(int mode, std::initializer_list<std::pair<const char*, double>> knobs = {})
{
    Rig g(ModuleType::cloudlab, { { "mode", (double) mode }, { "mix", 1 }, { "verb", 0 }, { "spread", 0 } });
    for (const auto& [id, v] : knobs) g.set(id, v);
    return g;
}
size_t at(double sec) { return (size_t) (sec * kSr); }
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
Sound hiss(double sec, double total, double level = 0.2, uint32_t s = 77)
{
    Sound x(at(total));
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
double db(double x) { return 20 * std::log10(x + 1e-12); }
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
float top(const Sound& x)
{
    float m = 0;
    for (float v : x) m = std::isfinite(v) ? std::max(m, std::fabs(v)) : std::numeric_limits<float>::infinity();
    return m;
}
/** The loudest 5 ms above about 8 kHz: a click is there, a low tone is not. */
double crackle(const Sound& x, double from, double to)
{
    double most = 0, sum = 0;
    size_t n = 0;
    for (size_t i = at(from) + 4; i < std::min(at(to), x.size()); ++i)
    {
        const double d = (double) x[i] - 4.0 * x[i - 1] + 6.0 * x[i - 2] - 4.0 * x[i - 3] + x[i - 4]; // steep high-pass
        sum += d * d;
        if (++n == 240) most = std::max(most, std::sqrt(sum / 240) / 16), n = 0, sum = 0;
    }
    return most;
}
double wobble(double t) { return 0.5 * std::sin(6.283185307 * 1.7 * t); }
} // namespace

TEST_CASE("Plug lab: registered")
{
    const struct { ModuleType type; const char* name; bool mod, stereo; int knobs, ports; } all[] = {
        { ModuleType::cloudlab, "cloudlab", false, true, 12, 12 },
        { ModuleType::binder, "binder", false, true, 2, 4 },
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

TEST_CASE("Plug lab: the same sound at every block size, and every time")
{
    const Sound in = saw(110, 1, 1.6), other = hiss(1.2, 1.6);
    for (int kind = 0; kind < 10; ++kind) // four modes, full tape and LOFI; the compressor without and with its limiter
    {
        CAPTURE(kind);
        const auto play = [&](int block) {
            Rig g(kind < 8 ? ModuleType::cloudlab : ModuleType::binder);
            if (kind < 8)
            {
                g.set("mode", kind & 3).set("lofi", kind >> 2).set("fbk", 0.4).set("texture", 0.8);
                g.event(0, 0.41).event(0, 1.013).event(1, 0.5, 0.3).event(1, 1.1, 0.2).event(2, 0.3, 0.1, 67).event(2, 0.9, 0.1, 55);
                for (int k = 0; k < kPlugCv; ++k) g.cv[(size_t) k] = [k](double t) { return (float) wobble(t * (k + 1)); };
            }
            else g.set("amount", 0.8).set("limit", kind - 8);
            g.block = block;
            return g(in, &other);
        };
        const Rig base = play(128);
        CHECK(loudness(base.l, 0.3, 1.5) > 0.01);
        for (int block : { 32, 100, 128, 512, 1000 })
        {
            CAPTURE(block);
            const Rig again = play(block);
            CHECK((again.l == base.l && again.r == base.r));
        }
    }
}

TEST_CASE("Plug lab: every knob, event and control input changes the sound, and the extremes stay sane")
{
    const DenormalGuard ftz;
    const Sound in = saw(110, 1.3, 1.5), other = saw(163, 1.4, 1.5), hot = saw(97, 1.4, 1.5, 3);
    for (int kind = 0; kind < 5; ++kind)
    {
        CAPTURE(kind);
        const ModuleType t = kind < 4 ? ModuleType::cloudlab : ModuleType::binder;
        const auto rig = [&] {
            Rig g(t);
            if (kind < 4) g.set("mode", kind);
            return g;
        };
        const PlugDef& d = *plugDef(t);
        const Rig base = rig()(kind < 4 ? in : hot, &other);
        for (int i = 0; i < d.count; ++i)
            for (double v : { ranges(t)[(size_t) i].lo, ranges(t)[(size_t) i].hi })
            {
                Rig g = rig();
                if (std::fabs(v - g.p.v[(size_t) i]) < 1e-6) continue;
                CAPTURE(std::string(d.params[i].id));
                CAPTURE(v);
                g.p.v[(size_t) i] = (float) v;
                g(kind < 4 ? in : hot, &other);
                CHECK((g.l != base.l || g.r != base.r));
                CHECK(top(g.l) < 7);
                CHECK(top(g.r) < 7);
            }
        if (kind < 4)
        {
            for (int k = 0; k < kPlugCv; ++k)
            {
                CAPTURE(k);
                Rig g = rig();
                g.cv[(size_t) k] = [](double s) { return (float) wobble(s); };
                CHECK(g(in, &other).l != base.l);
            }
            for (int port = 0; port < 3; ++port)
            {
                CAPTURE(port);
                CHECK(rig().event(port, 0.5, 0.4, 64)(in, &other).l != base.l);
            }
        }
        uint32_t s = 5; // every knob at one end or the other, too hot an input, wild controls
        for (int round = 0; round < 32; ++round)
        {
            Rig g(t);
            for (int i = 0; i < d.count; ++i)
            {
                s ^= s << 13, s ^= s >> 17, s ^= s << 5;
                const Range q = ranges(t)[(size_t) i];
                g.p.v[(size_t) i] = (float) (s & 64 ? q.hi : q.lo);
            }
            if (kind < 4) g.set("mode", kind);
            if (round & 1)
                for (auto& c : g.cv) c = [](double u) { return (float) (20 * wobble(u * 9)); };
            if (round & 2) g.event(1, 0.4, 0.5).event(0, 0.7).event(2, 0.2, 0.1, round & 4 ? 127 : 0);
            g(hot, &other);
            CAPTURE(round);
            CHECK(top(g.l) < 30);
            CHECK(top(g.r) < 30);
        }
    }
}

TEST_CASE("Plug lab: other sample rates")
{
    const DenormalGuard ftz;
    const Sound in = hiss(4, 4, 0.8);
    for (double rate : { 22050.0, 44100.0, 96000.0, 192000.0 })
        for (int kind = 0; kind < 5; ++kind)
            for (double up : { -24.0, 0.0, 24.0 })
            {
                CAPTURE(rate);
                CAPTURE(kind);
                Rig g(kind < 4 ? ModuleType::cloudlab : ModuleType::binder);
                if (kind < 4) g.set("mode", kind).set("gpitch", up).set("size", up == 0 ? 0.5 : 1).set("density", 1).set("mix", 1).event(2, 0.01, 0.1, up > 0 ? 84 : 60);
                g.rate = rate;
                g(in);
                CHECK(top(g.l) < (kind < 4 ? 6 : 0.944061f));
                CHECK(loudness(g.l, 2, 4) > 0.02);
            }
}

TEST_CASE("Plug lab: Cloud Lab: with MIX at 0 the input passes untouched, in and out of every mode")
{
    const Sound in = saw(110, 1, 1.2), other = hiss(1, 1.2);
    for (int m = 0; m < 4; ++m)
    {
        const Rig g = lab(m, { { "mix", 0 }, { "verb", 1 }, { "fbk", 1 } })(in, &other);
        CHECK((g.l == in && g.r == other));
    }
    CHECK(top(Rig(ModuleType::cloudlab, { { "verb", 1 }, { "fbk", 1 } })(Sound(48000)).l) == 0); // and silence stays silent
}

TEST_CASE("Plug lab: Cloud Lab: a note an octave up doubles a tone, in every mode")
{
    const DenormalGuard ftz;
    const Sound in = sine(330, 2.5, 2.5);
    for (int m = 0; m < 4; ++m)
        for (int lofi = 0; lofi < 2; ++lofi)
        {
            CAPTURE(std::string(kModes[m]));
            CAPTURE(lofi);
            const auto play = [&](double note) { return lab(m, { { "density", 1 }, { "position", 0 }, { "lofi", lofi } }).event(2, 0, 0.1, note)(in).l; };
            const Sound same = play(60), up = play(72);
            CHECK(partial(same, 330, 1.2, 1.2) > 0.1);
            CHECK(partial(same, 330, 1.2, 1.2) > 30 * partial(same, 660, 1.2, 1.2));
            CHECK(loudness(up, 1.2, 2.4) > 0.1);
            // (grains start at random phases, so the partial moves around the target; nothing is left at the old pitch)
            double near = 0;
            for (double f = 640; f <= 680; f += 1) near = std::max(near, partial(up, f, 1.2, 1.2));
            CHECK(near > 0.04);
            CHECK(near > 20 * partial(up, 330, 1.2, 1.2));
        }
}

TEST_CASE("Plug lab: Cloud Lab: FREEZE keeps the sound after the input ends, then lets go")
{
    const DenormalGuard ftz;
    const Sound in = sine(330, 1.2, 9);
    for (int m = 0; m < 4; ++m)
        for (bool knob : { false, true })
        {
            CAPTURE(std::string(kModes[m]));
            CAPTURE(knob);
            Rig g = lab(m, { { "position", 0.1 } });
            if (knob) g.turn = [](double t, Rig& q) { q.set("freeze", t >= 1.2 && t < 3); };
            else g.event(1, 1.2, 1.8);
            g(in);
            CHECK(loudness(g.l, 1.5, 2) > 0.08);
            CHECK(loudness(g.l, 2.4, 3) > 0.08);
            CHECK(loudness(g.l, 8, 9) < 0.002);
            CHECK(crackle(g.l, 1.3, 9) < 0.001);
        }
}

TEST_CASE("Plug lab: Cloud Lab: with DENSITY in the middle only trig plays")
{
    const DenormalGuard ftz;
    const Sound in = saw(110, 3, 3);
    for (int m = 0; m < 4; ++m)
        for (int lofi = 0; lofi < 2; ++lofi)
        {
            CAPTURE(std::string(kModes[m]));
            const Rig still = lab(m, { { "density", 0.5 }, { "lofi", lofi } })(in);
            CHECK(top(still.l) == 0);
            const Rig hit = lab(m, { { "density", 0.5 }, { "lofi", lofi } }).event(0, 1)(in);
            CHECK(loudness(hit.l, 0, 0.999) == 0);
            CHECK(loudness(hit.l, 1, 1.15) > 0.03);
            if (m == 0) CHECK(loudness(hit.l, 1.2, 3) == 0); // one grain of 0.12 s
        }
}

TEST_CASE("Plug lab: Cloud Lab: more grains are not louder")
{
    const DenormalGuard ftz;
    for (const Sound& in : { hiss(9, 9), saw(131, 9, 9) })
        for (double spread : { 0.0, 0.5 })
            for (bool frozen : { false, true })
            {
                double least = 100, most = -100;
                for (double d : { 0.3, 0.2, 0.1, 0.0, 0.7, 0.8, 0.9, 1.0 })
                {
                    Rig g = lab(0, { { "density", d }, { "spread", spread } });
                    if (frozen) g.event(1, 6, 9);
                    const double now = db(loudness(g(in).l, 6.5, 9) / loudness(in, 1, 9));
                    least = std::min(least, now), most = std::max(most, now);
                }
                CAPTURE(spread);
                CAPTURE(frozen);
                CAPTURE(least);
                CAPTURE(most);
                CHECK(most < 4);
                CHECK(most - least < 4);
                CHECK(least > -5);
            }
}

TEST_CASE("Plug lab: Cloud Lab: LOFI is darker, mono and remembers longer")
{
    const DenormalGuard ftz;
    const auto late = [](double lofi) { return loudness(lab(2, { { "position", 1 }, { "density", 1 }, { "lofi", lofi } })(hiss(1, 10)).l, 8, 10); };
    CHECK(late(0) < 1e-4);
    CHECK(late(1) > 0.01);
    const Sound a = hiss(2, 2), b = hiss(2, 2, 0.2, 5);
    const Rig lofi = lab(1, { { "lofi", 1 } })(a, &b), full = lab(1)(a, &b);
    CHECK(lofi.l == lofi.r);
    CHECK(full.l != full.r);
    CHECK(crackle(lofi.l, 1, 2) < 0.4 * crackle(full.l, 1, 2));
}

TEST_CASE("Plug lab: Cloud Lab: feedback repeats but never runs away")
{
    const DenormalGuard ftz;
    for (int m = 0; m < 4; ++m)
        for (double density : { 0.0, 0.7, 1.0 })
        {
            CAPTURE(std::string(kModes[m]));
            CAPTURE(density);
            const auto play = [&](double fbk) { return lab(m, { { "fbk", fbk }, { "density", density }, { "size", 0.4 } })(saw(110, 1, 12, 0.8)).l; };
            const Sound none = play(0), full = play(1);
            CHECK(loudness(none, 6.8, 9) < 1e-3);
            CHECK(loudness(full, 6.8, 9) > 10 * loudness(none, 6.8, 9));
            CHECK(top(full) < 4);
            CHECK(loudness(full, 10, 12) < loudness(full, 1, 3));
        }
}

TEST_CASE("Plug lab: Cloud Lab: the modes differ, and MODE, LOFI and the knobs move without a click")
{
    const DenormalGuard ftz;
    const Sound in = sine(330, 3, 3);
    std::array<Sound, 4> modes;
    for (int m = 0; m < 4; ++m) modes[(size_t) m] = Rig(ModuleType::cloudlab, { { "mode", m }, { "mix", 1 } })(saw(110, 3, 3)).l;
    for (int a = 0; a < 4; ++a)
        for (int b = 0; b < 4; ++b)
        {
            CAPTURE(std::string(kModes[a]));
            CAPTURE(std::string(kModes[b]));
            if (a < b)
            {
                Sound d(modes[0].size());
                for (size_t i = 0; i < d.size(); ++i) d[i] = modes[(size_t) a][i] - modes[(size_t) b][i];
                CHECK(loudness(d, 1, 3) > 0.03);
            }
            Rig g = lab(a);
            g.turn = [&](double t, Rig& q) { q.set("mode", std::fmod(t, 0.7) < 0.4 ? a : b); };
            g(in);
            CHECK(crackle(g.l, 0.5, 2.9) < 0.0005);
            CHECK(loudness(g.l, 1, 2.9) > 0.1);
        }
    for (int m = 0; m < 4; ++m)
        for (const char* id : { "position", "size", "gpitch", "density", "texture", "lofi", "mix", "spread", "fbk", "verb", "freeze" })
        {
            CAPTURE(std::string(kModes[m]));
            CAPTURE(std::string(id));
            Rig g = lab(m);
            g.turn = [&](double t, Rig& q) { q.set(id, std::fmod(t, 0.5) < 0.25 ? 0.1 : 0.9); };
            g(in);
            CHECK(crackle(g.l, 1, 2.9) < 0.0005);
        }
}

TEST_CASE("Plug lab: Binder: with AMOUNT at 0 and no limiter every sample is untouched")
{
    const Sound a = saw(110, 1, 1.1, 3), b = hiss(1, 1.1, 0.9);
    Rig g(ModuleType::binder, { { "amount", 0 }, { "limit", 0 } });
    g(a, &b);
    CHECK((g.l == a && g.r == b));
    g.turn = [](double t, Rig& q) { q.set("amount", t < 0.3 ? 1 : 0); }; // and it comes back to that
    Sound c = hiss(8, 8, 0.7);
    g(c);
    CHECK(std::equal(c.end() - 48000, c.end(), g.l.end() - 48000));
    // below the ceiling the limiter only delays
    const Rig late = Rig(ModuleType::binder, { { "amount", 0 }, { "limit", 1 } })(b);
    CHECK(std::equal(b.begin(), b.end() - 47, late.l.begin() + 47));
}

TEST_CASE("Plug lab: Binder: more AMOUNT brings loud and quiet closer, at about the same loudness")
{
    Sound in = sine(300, 6, 6, 1); // half a second quiet, half a second 20 dB louder
    for (size_t i = 0; i < in.size(); ++i) in[i] *= (i / 24000) % 2 ? 0.5f : 0.05f;
    double before = 20.1;
    for (double amount : { 0.2, 0.4, 0.6, 0.8, 1.0 })
        for (double limit : { 0.0, 1.0 })
        {
            CAPTURE(amount);
            const Rig g = Rig(ModuleType::binder, { { "amount", amount }, { "limit", limit } })(in);
            const double apart = db(loudness(g.l, 3.7, 3.95) / loudness(g.l, 3.2, 3.45));
            if (limit < 0.5) CHECK(apart < before - 1);
            before = std::min(before, apart);
            CHECK(std::fabs(db(loudness(g.l, 1, 6) / loudness(in, 1, 6))) < 4);
        }
    CHECK(before < 11);
}

TEST_CASE("Plug lab: Binder: the gain falls in milliseconds, comes back within half a second and keeps still on a steady sound")
{
    Sound in = sine(300, 6, 6, 0.6);
    for (size_t i = at(3); i < in.size(); ++i) in[i] *= 0.1f;
    for (size_t i = 0; i < at(1); ++i) in[i] *= 0.1f;
    const Sound y = Rig(ModuleType::binder, { { "amount", 0.7 }, { "limit", 0 } })(in).l;
    const auto gain = [&](double t) { return db(loudness(y, t, t + 0.0033334) / loudness(in, t, t + 0.0033334)); };
    const double quiet = gain(0.9), loud = gain(2.9);
    CHECK(quiet - loud > 5);
    CHECK(gain(1.0) - loud > 3);                                                      // the front comes through
    CHECK(gain(1.04) - loud < 1);                                                     // caught
    CHECK(gain(3.02) - loud < 0.5 * (quiet - loud));                                  // holds on
    CHECK(gain(3.5) - loud > 0.5 * (quiet - loud));                                   // lets go
    CHECK(quiet - gain(5.9) < 0.5);                                                   // all the way
    for (double t = 2; t < 2.9; t += 0.0033334) CHECK(std::fabs(gain(t) - loud) < 0.1); // no ripple
    // a kick must not pull the rest down much at a moderate amount
    Sound mix = sine(1200, 4, 4, 0.12);
    for (size_t i = 0; i < mix.size(); ++i)
    {
        const double t = std::fmod((double) i / kSr, 0.5);
        mix[i] += (float) (0.6 * std::exp(-t * 14) * std::sin(6.283185307 * 52 * t));
    }
    const Sound z = Rig(ModuleType::binder, { { "amount", 0.4 }, { "limit", 0 } })(mix).l;
    double least = 1, most = 0;
    for (double t = 2; t < 3; t += 0.02)
    {
        const double now = partial(z, 1200, t, 0.02);
        least = std::min(least, now), most = std::max(most, now);
    }
    CAPTURE(db(most / least));
    CHECK(db(most / least) < 3);
}

TEST_CASE("Plug lab: Binder: nothing gets over -0.5 dBFS, and the stereo image stays")
{
    const float ceiling = 0.944061f;
    std::vector<Sound> all = { hiss(1, 1, 6), saw(55, 1, 1, 20), sine(3000, 1, 1, 1.2), Sound(48000, 1000.0f) };
    Sound clicks(48000), flip(48000);
    for (size_t i = 0; i < clicks.size(); ++i)
    {
        if (i % 128 == 127 || i % 1000 == 0 || i % 32 == 31) clicks[i] = i & 256 ? -9.0f : 3.0f;
        flip[i] = (i / 777 % 3 ? 0.1f : 4.0f) * (i & 1 ? 1.0f : -1.0f);
    }
    all.push_back(clicks), all.push_back(flip);
    for (size_t k = 0; k < all.size(); ++k)
        for (double amount : { 0.0, 0.4, 1.0 })
            for (int block : { 32, 100, 1000 })
            {
                CAPTURE(k);
                CAPTURE(amount);
                Rig g(ModuleType::binder, { { "amount", amount } });
                g.block = block;
                g(all[k], &all[(k + 1) % all.size()]);
                CHECK(top(g.l) <= ceiling);
                CHECK(top(g.r) <= ceiling);
                CHECK(std::max(top(g.l), top(g.r)) > 0.8f);
            }
    const Sound left = hiss(1, 1, 1.4);
    Sound right = left;
    for (float& x : right) x *= -0.25f;
    const Rig g = Rig(ModuleType::binder, { { "amount", 0.8 } })(left, &right);
    float off = 0;
    for (size_t i = 0; i < g.l.size(); ++i) off = std::max(off, std::fabs(g.r[i] + 0.25f * g.l[i]));
    CHECK(off < 1e-6f);
}

TEST_CASE("Plug lab: heard through the engine, with cables into their inputs")
{
    for (ModuleType t : { ModuleType::cloudlab, ModuleType::binder })
    {
        CAPTURE(std::string(moduleTypeName(t)));
        const auto play = [&](const char* from, const char* fromPort, const char* to, const char* out = "out") {
            PatchSnapshot s;
            s.bpm = 120;
            ModuleSnapshot m, lfo;
            m.id = "t", m.type = t, lfo.id = "lfo", lfo.type = ModuleType::lfo;
            s.modules = { modClock(), drumseqModule(modularPattern()), oscModule("osc", 220, 0.3), m, lfo, outputModule() };
            s.cables = { cable("c", "clk", "s16", "dsq", "clk"), cable("a", "osc", "out", "t", "in"), cable("b", "t", out, "out", "in") };
            if (to) s.cables.push_back(cable("x", from, fromPort, "t", to));
            return renderLive(s, 1.5, 9, 256).left;
        };
        const auto base = play("", "", nullptr);
        CHECK(top(base) > 0.03f);
        CHECK(top(base) < 4);
        const PortList l = modulePorts(t);
        for (int i = 0; i < l.count; ++i)
        {
            const PortDef& q = l.ports[i];
            const std::string id = q.id;
            CAPTURE(id);
            if (q.dir == PortDir::out) CHECK(top(play("", "", nullptr, id.c_str())) > 0.01f);
            else if (q.type == SignalType::mod) CHECK(play("lfo", "out", id.c_str()) != base);
            else if (q.type == SignalType::gate) CHECK(play("dsq", "ch", id.c_str()) != base);
        }
    }
}

TEST_CASE("Plug lab: cpu" * doctest::skip())
{
    const DenormalGuard ftz;
    const auto run = [](const char* name, Rig g) {
        const Sound in = saw(110, 20, 20), other = hiss(20, 20);
        std::vector<double> best(in.size() / 128, 1e9);
        for (int pass = 0; pass < 5; ++pass)
        {
            const auto m = makePlug(g.type, 3);
            for (const auto& [port, e] : g.events) m->onEvent(port, e);
            TimeGrid grid;
            float l[128], r[128];
            for (size_t b = 0; b < best.size(); ++b)
            {
                std::copy_n(in.data() + b * 128, 128, l), std::copy_n(other.data() + b * 128, 128, r);
                PlugIo io;
                io.l = l, io.r = r, io.n = 128, io.grid = &grid, io.f0 = (int64_t) b * 128;
                const auto from = std::chrono::steady_clock::now();
                m->process(g.p, io);
                best[b] = std::min(best[b], std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count());
            }
        }
        double mean = 0;
        for (double b : best) mean += b / (double) best.size();
        std::sort(best.begin(), best.end());
        std::printf("%-26s mean %.2f %%  p99.9 %.2f %%  of a core\n", name, mean / (128 / kSr) * 100, best[(size_t) ((double) best.size() * 0.999)] / (128 / kSr) * 100);
    };
    for (int m = 0; m < 4; ++m)
    {
        run(kModes[m], Rig(ModuleType::cloudlab, { { "mode", (double) m } }));
        run("  dense, all on", Rig(ModuleType::cloudlab, { { "mode", (double) m }, { "density", 1 }, { "texture", 1 }, { "fbk", 0.7 }, { "verb", 1 }, { "size", 0.2 } }));
        run("  lofi", Rig(ModuleType::cloudlab, { { "mode", (double) m }, { "lofi", 1 } }));
    }
    run("binder", Rig(ModuleType::binder));
    run("binder full", Rig(ModuleType::binder, { { "amount", 1 } }));
}
