// Plug modules in modules/PlugSpaces.cpp.
#include "ModularUtil.h"
#include "modules/Plug.h"
#include "modules/Tick.h"
#include "phase/Semantics.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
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
const ModuleType kSpacesAll[] = { ModuleType::stairwell, ModuleType::frost, ModuleType::bigair };
using Sound = std::vector<float>;
struct Range { double lo, hi; };
const std::vector<Range>& ranges(ModuleType t)
{
    static const std::vector<Range> stair = { { 0.001, 2 }, { 0, 1 }, { 0, 1 }, { -24, 24 }, { -24, 24 }, { 0, 50 }, { 0.02, 0.2 }, { 700, 18000 }, { 0, 1 }, { 0, 1 }, { 0, 1 } };
    static const std::vector<Range> frost = { { 0, 4 }, { 0, 1 }, { 0, 1 } };
    static const std::vector<Range> air = { { 0, 5 }, { 0.3, 24 }, { 0, 1 }, { 0, 0.25 }, { 0, 1 }, { 0, 1 }, { 0, 1 }, { 0, 1 } };
    return t == ModuleType::stairwell ? stair : t == ModuleType::frost ? frost : air;
}

/** One module on its own: its knobs by name, a signal into it, gates and control inputs. */
struct Rig
{
    ModuleType type;
    PlugParams p;
    std::vector<NoteEvent> gates;                                // into port 0
    std::array<std::function<float(double)>, kPlugCv> cv {};     // by seconds
    std::function<void(double, PlugParams&)> turn;               // moves knobs, called on every 128th sample
    int block = 128;
    Sound l, r;

    Rig(ModuleType t, std::initializer_list<std::pair<const char*, double>> knobs = {}) : type(t)
    {
        const PlugDef& d = *plugDef(t);
        for (int i = 0; i < d.count; ++i) p.v[(size_t) i] = (float) d.params[i].def;
        for (const auto& [id, v] : knobs) p.v[(size_t) index(id)] = (float) v;
    }
    int index(std::string_view id) const
    {
        const PlugDef& d = *plugDef(type);
        for (int i = 0; i < d.count; ++i)
            if (id == d.params[i].id) return i;
        FAIL("no such knob");
        return 0;
    }
    Rig& gate(double at, double dur)
    {
        NoteEvent e {};
        e.time = at, e.dur = dur, e.midi = 60, e.vel = 1;
        gates.push_back(e);
        p.patched = 1;
        return *this;
    }
    Rig& operator()(const Sound& in, const Sound* right = nullptr)
    {
        const auto m = makePlug(type, 3);
        m->seed(11);
        for (const NoteEvent& e : gates) m->onEvent(0, e);
        l = in, r = right ? *right : in;
        TimeGrid grid;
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
            io.l = l.data() + f, io.r = plugDef(type)->stereo ? r.data() + f : nullptr;
            io.n = (int) std::min((size_t) block, in.size() - f), io.grid = &grid, io.f0 = (int64_t) f;
            for (size_t k = 0; k < c.size(); ++k) io.cv[k] = cv[k] ? c[k].data() + f : nullptr;
            if (turn) turn((double) f / kSr, p);
            m->process(p, io);
        }
        return *this;
    }
};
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
/** How much the level pumps at the rate of FROST's frames, against the level. */
double flutter(const Sound& x, double from, double sec)
{
    Sound e(at(sec));
    double low = 0, mean = 0;
    for (size_t i = 0; i < e.size(); ++i)
    {
        const double v = x[at(from) + i];
        low += (v * v - low) * 0.05, e[i] = (float) low, mean += low / (double) e.size();
    }
    return partial(e, kSr / 256, 0, sec) / mean;
}
double decayTime(const Sound& x) // seconds to -60 dB, from the -5 .. -35 dB stretch of the energy still to come
{
    std::vector<double> e(x.size() + 1);
    for (size_t i = x.size(); i-- > 0;) e[i] = e[i + 1] + (double) x[i] * x[i];
    size_t a = 0;
    while (e[a] > e[0] * std::pow(10, -0.5)) ++a;
    size_t b = a;
    while (b < x.size() && e[b] > e[0] * std::pow(10, -3.5)) ++b;
    return (double) (b - a) / kSr * 2;
}
double wobble(double t) { return 0.5 * std::sin(6.283185307 * 1.7 * t); }
} // namespace

TEST_CASE("plug spaces: registered")
{
    const struct { ModuleType type; const char* name; bool mod, stereo; } all[] = {
        { ModuleType::stairwell, "stairwell", false, true },
        { ModuleType::frost, "frost", false, false },
        { ModuleType::bigair, "bigair", false, true },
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

TEST_CASE("Plug spaces: the same sound at every block size, every time, without allocating")
{
    const Sound in = saw(110, 1, 1.6);
    for (ModuleType t : kSpacesAll)
        for (int kind = 0; kind < (t == ModuleType::frost ? 5 : t == ModuleType::bigair ? 6 : 2); ++kind)
        {
            CAPTURE(std::string(moduleTypeName(t)));
            CAPTURE(kind);
            const auto play = [&](int block) {
                Rig g(t);
                g.p.v[t == ModuleType::stairwell ? 9 : 0] = (float) kind;
                g.block = block;
                if (t != ModuleType::stairwell) g.gate(0.5, 0.3).gate(1.1, 0.2);
                for (int k = 0; k < (t == ModuleType::stairwell ? 3 : t == ModuleType::frost ? 1 : 0); ++k) g.cv[(size_t) k] = [k](double s) { return (float) wobble(s * (k + 1)); };
                return g(in);
            };
            const Rig base = play(128);
            CHECK(loudness(base.l, 0.3, 1.5) > 0.01);
            for (int block : { 32, 100, 128, 512, 1000 })
            {
                CAPTURE(block);
                const Rig other = play(block);
                CHECK((other.l == base.l && other.r == base.r));
            }
        }
}

TEST_CASE("Plug spaces: every knob and control input changes the sound, and the extremes stay sane")
{
    const Sound in = saw(110, 1, 1.5), other = saw(163, 1.2, 1.5);
    for (ModuleType t : kSpacesAll)
    {
        CAPTURE(std::string(moduleTypeName(t)));
        const PlugDef& d = *plugDef(t);
        const Rig base = Rig(t)(in, &other);
        for (int i = 0; i < d.count; ++i)
            for (double v : { ranges(t)[(size_t) i].lo, ranges(t)[(size_t) i].hi })
            {
                if (std::fabs(v - d.params[i].def) < 1e-6) continue;
                CAPTURE(std::string(d.params[i].id));
                CAPTURE(v);
                Rig g(t);
                g.p.v[(size_t) i] = (float) v;
                g(in, &other);
                CHECK((g.l != base.l || g.r != base.r));
                CHECK(top(g.l) < 4);
                CHECK(top(g.r) < 4);
            }
        for (int k = 0; k < (t == ModuleType::stairwell ? 3 : t == ModuleType::frost ? 1 : 0); ++k)
        {
            CAPTURE(k);
            Rig g(t);
            g.cv[(size_t) k] = [](double s) { return (float) wobble(s); };
            CHECK(g(in, &other).l != base.l);
        }
        if (t != ModuleType::stairwell) CHECK(Rig(t).gate(0.3, 0.4)(in, &other).l != base.l);

        uint32_t s = 5; // every knob at one end or the other, too hot an input, wild controls
        for (int round = 0; round < 24; ++round)
        {
            Rig g(t);
            for (int i = 0; i < d.count; ++i)
            {
                s ^= s << 13, s ^= s >> 17, s ^= s << 5;
                const Range q = ranges(t)[(size_t) i];
                g.p.v[(size_t) i] = (float) (s & 64 ? q.hi : q.lo);
            }
            if (round & 1)
                for (auto& c : g.cv) c = [](double u) { return (float) (20 * wobble(u * 9)); };
            if (round & 2) g.gate(0.4, 0.5);
            g(saw(97, 1, 1.5, 2), &other);
            CAPTURE(round);
            CHECK(top(g.l) < 30);
            CHECK(top(g.r) < 30);
        }
    }
}

TEST_CASE("Plug spaces: heard through the engine, with cables into their inputs")
{
    for (ModuleType t : kSpacesAll)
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

TEST_CASE("Plug spaces: Stairwell climbs by its steps, once per repeat")
{
    const Sound in = sine(300, 0.25, 1.5);
    Rig g(ModuleType::stairwell, { { "time", 0.4 }, { "sync", 0 }, { "stepa", 12 }, { "stepb", -12 }, { "fine", 0 }, { "spread", 1 }, { "mix", 1 }, { "fbk", 0.7 } });
    g(in);
    CHECK(loudness(g.l, 0, 0.35) < 1e-3); // nothing before the first repeat
    CHECK(partial(g.l, 600, 0.45, 0.18) > 0.2);
    CHECK(partial(g.l, 600, 0.45, 0.18) > 50 * partial(g.l, 300, 0.45, 0.18));
    CHECK(partial(g.r, 150, 0.45, 0.18) > 0.2);
    CHECK(partial(g.l, 1200, 0.85, 0.18) > 0.08);
    CHECK(partial(g.l, 1200, 0.85, 0.18) > 20 * partial(g.l, 600, 0.85, 0.18));
    // CROSS: the second repeat has gone through both lines and is back at the start
    g.p.v[(size_t) g.index("cross")] = 1;
    g(in);
    CHECK(partial(g.l, 600, 0.45, 0.18) > 0.2);
    CHECK(partial(g.l, 300, 0.85, 0.18) > 0.08);
}

TEST_CASE("Plug spaces: Stairwell: SYNC takes the nearest note, the control inputs move time, step and feedback")
{
    const auto firstRepeat = [](Rig g) {
        const Sound in = sine(500, 0.02, 2.4);
        g(in);
        size_t i = 0;
        while (i < g.l.size() && std::fabs(g.l[i]) < 0.02f) ++i;
        return (double) i / kSr;
    };
    const auto rig = [](double time, double sync) { return Rig(ModuleType::stairwell, { { "time", time }, { "sync", sync }, { "stepa", 0 }, { "stepb", 0 }, { "fine", 0 }, { "mix", 1 } }); };
    CHECK(firstRepeat(rig(0.3, 0)) == doctest::Approx(0.3).epsilon(0.02));
    CHECK(firstRepeat(rig(0.3, 1)) == doctest::Approx(0.25).epsilon(0.02)); // an eighth at 120
    CHECK(firstRepeat(rig(0.4, 1)) == doctest::Approx(0.375).epsilon(0.02));
    CHECK(firstRepeat(rig(0.004, 0)) == doctest::Approx(0.004).epsilon(0.1));
    Rig late = rig(0.3, 0);
    late.cv[0] = [](double) { return 1.0f; };
    CHECK(firstRepeat(late) == doctest::Approx(0.6).epsilon(0.02)); // 1 = twice as long

    Rig up(ModuleType::stairwell, { { "time", 0.4 }, { "sync", 0 }, { "stepa", 0 }, { "stepb", 0 }, { "fine", 0 }, { "mix", 1 } });
    up.cv[1] = [](double) { return 1.0f; }; // 1 = an octave
    up(sine(300, 0.25, 1));
    CHECK(partial(up.l, 600, 0.45, 0.18) > 50 * partial(up.l, 300, 0.45, 0.18));

    Rig ring = rig(0.1, 0), dry = rig(0.1, 0);
    ring.cv[2] = [](double) { return 0.5f; };
    dry.cv[2] = [](double) { return -1.0f; };
    const Sound in = sine(300, 0.1, 2);
    CHECK(loudness(ring(in).l, 1.2, 1.9) > 0.02);
    CHECK(loudness(dry(in).l, 0.35, 1.9) < 1e-4);
}

TEST_CASE("Plug spaces: Stairwell stays bounded at full feedback and does not click when its knobs move")
{
    for (double step : { -24.0, -5.0, 0.0, 7.0, 24.0 })
    {
        CAPTURE(step);
        Rig g(ModuleType::stairwell, { { "time", 0.05 }, { "sync", 0 }, { "fbk", 1 }, { "stepa", step }, { "stepb", -step }, { "tone", 18000 }, { "mix", 1 } });
        g.cv[2] = [](double) { return 1.0f; };
        g(saw(110, 20, 20, 0.8));
        CHECK(top(g.l) < 4.5f);
        CHECK(top(g.r) < 4.5f);
    }
    // a low tone has nothing up there: what a jump of the tape would add stands out
    const struct { const char* id; double from, to; } moves[] = { { "time", 0.3, 0.12 }, { "time", 0.12, 0.6 }, { "stepa", 0, 7 }, { "stepa", 7, 0 }, { "stepa", 12, -12 },
                                                                  { "window", 0.2, 0.02 }, { "window", 0.02, 0.2 }, { "cross", 0, 1 } };
    for (const auto& m : moves)
    {
        CAPTURE(m.id);
        CAPTURE(m.to);
        Rig g(ModuleType::stairwell, { { "sync", 0 }, { "fbk", 0.3 }, { "stepb", -12 }, { "mix", 1 }, { m.id, m.from } });
        const int k = g.index(m.id);
        g.turn = [&m, k](double t, PlugParams& p) { p.v[(size_t) k] = (float) (t < 1.5 ? m.from : m.to); };
        g(sine(90, 3, 3));
        CHECK(loudness(g.l, 1, 1.5) > 0.05);
        CHECK(crackle(g.l, 1, 3) < 3e-4);
    }
}

TEST_CASE("Plug spaces: Frost: MIX 0 is the input 1024 samples later, and so is every way at AMOUNT 0")
{
    const Sound in = hiss(1, 1);
    Rig dry(ModuleType::frost, { { "mix", 0 } });
    dry(in);
    CHECK(std::equal(in.begin(), in.end() - 1024, dry.l.begin() + 1024));
    CHECK(top({ dry.l.begin(), dry.l.begin() + 1024 }) == 0);
    for (int way = 0; way < 5; ++way)
    {
        CAPTURE(way);
        Rig g(ModuleType::frost, { { "way", way }, { "amount", 0 } });
        g(in);
        float worst = 0;
        for (size_t i = 4096; i < in.size(); ++i) worst = std::max(worst, std::fabs(g.l[i] - in[i - 1024]));
        CHECK(worst < 1e-4f);
    }
}

TEST_CASE("Plug spaces: Frost: each way is its own")
{
    std::vector<Sound> all;
    const Sound in = saw(220, 1, 2);
    for (int way = 0; way < 5; ++way)
    {
        all.push_back(Rig(ModuleType::frost, { { "way", way } })(in).l);
        CHECK(loudness(all.back(), 0.3, 0.9) > 0.02);
        for (int k = 0; k < way; ++k)
        {
            double far = 0;
            for (size_t i = at(0.3); i < at(0.9); ++i) far += std::pow((double) all.back()[i] - all[(size_t) k][i], 2);
            CAPTURE(way);
            CAPTURE(k);
            CHECK(std::sqrt(far / (double) at(0.6)) > 0.02);
        }
    }
    CHECK(loudness(all[0], 1.1, 1.3) > 0.01); // SMEAR rings on
    for (size_t k = 1; k < 5; ++k) CHECK(loudness(all[k], 1.1, 1.3) < 1e-6);
    // MOVE: up by the same number of hertz
    const Sound moved = Rig(ModuleType::frost, { { "way", 1 }, { "amount", 0.5 } })(sine(1000, 1, 1)).l; // 1800 * 0.5^3 = 225
    CHECK(partial(moved, 1225, 0.3, 0.6) > 0.28);
    CHECK(partial(moved, 1225, 0.3, 0.6) > 100 * partial(moved, 1000, 0.3, 0.6));
    // FEW: of two tones only the stronger one is left
    Sound two = sine(500, 1, 1, 0.3);
    const Sound weak = sine(3000, 1, 1, 0.1);
    for (size_t i = 0; i < two.size(); ++i) two[i] += weak[i];
    const Sound one = Rig(ModuleType::frost, { { "way", 2 }, { "amount", 1 } })(two).l;
    CHECK(partial(one, 500, 0.3, 0.6) == doctest::Approx(0.3).epsilon(0.05));
    CHECK(partial(one, 3000, 0.3, 0.6) < 1e-3);
}

TEST_CASE("Plug spaces: Frost: FREEZE holds a steady sound after the input stops, and lets go")
{
    for (int way : { 0, 1, 2, 4 })
    {
        CAPTURE(way);
        const Sound held = Rig(ModuleType::frost, { { "way", way }, { "amount", way == 0 ? 0 : 0.3 } }).gate(0.5, 1.5)(saw(220, 0.7, 2.6)).l;
        const double a = loudness(held, 1, 1.2), b = loudness(held, 1.8, 2);
        CHECK(a > 0.05);
        CHECK(b == doctest::Approx(a).epsilon(0.1));
        CHECK(loudness(held, 2.1, 2.6) < 1e-5);
    }
    // the frames can not be heard: a held tone, and a tone that goes through, have a flat level
    const Sound on = sine(333, 2, 2);
    for (int way : { 0, 1, 2 })
    {
        CAPTURE(way);
        CHECK(flutter(Rig(ModuleType::frost, { { "way", way } })(on).l, 0.8, 1) < 1e-3);
        CHECK(flutter(Rig(ModuleType::frost, { { "way", way } }).gate(0.5, 2)(on).l, 0.8, 1) < 1e-3);
    }
    Sound chord = saw(110, 0.7, 2, 0.1); // its low partials share bins
    const Sound more = saw(138.6, 0.7, 2, 0.1), most = saw(164.8, 0.7, 2, 0.1);
    for (size_t i = 0; i < chord.size(); ++i) chord[i] += more[i] + most[i];
    double pump = 0;
    for (int k = 0; k < 6; ++k) pump += flutter(Rig(ModuleType::frost, { { "amount", 0 } }).gate(0.3 + 0.047 * k, 2)(chord).l, 0.8, 1) / 6;
    CHECK(pump < 0.12); // (0.4 when whole peaks turn as one)
}

TEST_CASE("Plug spaces: Big Air: DECAY is the length of the tail")
{
    for (double sec : { 1.0, 3.0, 8.0 })
        for (double size : { 0.3, 0.6, 1.0 })
        {
            CAPTURE(sec);
            CAPTURE(size);
            Rig g(ModuleType::bigair, { { "decay", sec }, { "size", size }, { "mix", 1 } });
            CHECK(decayTime(g(hiss(0.02, sec * 1.6 + 0.5)).l) == doctest::Approx(sec).epsilon(0.2));
        }
}

TEST_CASE("Plug spaces: Big Air: FREEZE holds the tail for as long as it takes, and lets nothing new in")
{
    for (int space = 0; space < 6; ++space)
    {
        CAPTURE(space);
        Rig g(ModuleType::bigair, { { "space", space }, { "decay", 24 }, { "glow", 1 }, { "sway", 1 }, { "mix", 1 } });
        g.gate(1, 30)(saw(220, 1, 31));
        const double early = loudness(g.l, 2, 4), late = loudness(g.l, 28, 31);
        CHECK(early > 0.01);
        CHECK(late > early * 0.7);
        CHECK(late < early * 1.42);
        CHECK(top(g.l) < 4);
        CHECK(top(g.r) < 4);
        // without FREEZE, fed for 30 s
        Rig fed(ModuleType::bigair, { { "space", space }, { "decay", 24 }, { "glow", 1 }, { "sway", 1 }, { "size", space & 1 }, { "mix", 1 } });
        fed(hiss(30, 30));
        CHECK(loudness(fed.l, 27, 30) < 1.3 * loudness(fed.l, 12, 15));
        CHECK(top(fed.l) < 4);
    }
    // a tone that starts while it is frozen does not get in, and does once it is open again
    Rig g(ModuleType::bigair, { { "mix", 1 } });
    Sound in = sine(300, 0.6, 3);
    const Sound late = sine(1700, 3, 3);
    std::copy(late.begin() + (ptrdiff_t) at(1), late.end(), in.begin() + (ptrdiff_t) at(1));
    g.gate(0.8, 1.2)(in);
    CHECK(partial(g.l, 300, 1.2, 0.7) > 0.005);
    CHECK(partial(g.l, 1700, 1.2, 0.7) < 2e-4);
    CHECK(partial(g.l, 1700, 2.3, 0.6) > 0.01);
}

TEST_CASE("Plug spaces: Big Air: six different spaces, all wide, all about as loud")
{
    std::vector<double> centre;
    for (int space = 0; space < 6; ++space)
    {
        CAPTURE(space);
        const Rig burst = Rig(ModuleType::bigair, { { "space", space }, { "mix", 1 } })(hiss(0.02, 4));
        double all = 0, half = 0, both = 0, ll = 0, rr = 0;
        for (float x : burst.l) all += (double) x * x;
        size_t i = 0;
        for (; half < all * 0.5; ++i) half += (double) burst.l[i] * burst.l[i];
        centre.push_back((double) i / kSr);
        for (size_t k = 0; k < burst.l.size(); ++k) both += (double) burst.l[k] * burst.r[k], ll += (double) burst.l[k] * burst.l[k], rr += (double) burst.r[k] * burst.r[k];
        CHECK(std::fabs(both) < 0.4 * std::sqrt(ll * rr));
        const Rig steady = Rig(ModuleType::bigair, { { "space", space }, { "mix", 1 } })(hiss(4, 4));
        const double level = loudness(steady.l, 3, 4) / loudness(hiss(4, 4), 3, 4);
        CHECK(level > 0.4);
        CHECK(level < 0.9);
    }
    CHECK(centre[0] < 0.08);          // a room answers at once
    CHECK(centre[1] > centre[2]);     // the hall takes longer than the plate
    CHECK(centre[4] > centre[1] * 2); // the cloud comes in slowly
    CHECK(centre[5] > 0.5);           // the bloom swells
    // GLOW: an octave above appears
    const Sound in = sine(440, 1, 2);
    const Sound plain = Rig(ModuleType::bigair, { { "space", 3 }, { "glow", 0 }, { "mix", 1 } })(in).l, shimmer = Rig(ModuleType::bigair, { { "space", 3 }, { "glow", 1 }, { "mix", 1 } })(in).l;
    CHECK(partial(shimmer, 880, 1, 1) > 20 * partial(plain, 880, 1, 1));
}

TEST_CASE("Plug spaces: Big Air: turning a knob or changing the space does not click")
{
    const struct { const char* id; double to; } moves[] = { { "space", 0 }, { "space", 2 }, { "space", 4 }, { "space", 5 }, { "size", 0 }, { "size", 1 }, { "pre", 0.2 }, { "sway", 1 }, { "tone", 0 }, { "mix", 0.2 } };
    for (const auto& m : moves)
    {
        CAPTURE(m.id);
        CAPTURE(m.to);
        Rig g(ModuleType::bigair, { { "mix", 1 }, { "glow", 0 } });
        const int k = g.index(m.id);
        const float from = g.p.v[(size_t) k];
        g.turn = [&m, k, from](double t, PlugParams& p) { p.v[(size_t) k] = t < 1.5 ? from : (float) m.to; };
        g(sine(90, 3, 3));
        CHECK(crackle(g.l, 1, 3) < 3e-4);
        CHECK(top(g.l) < 1.5f);
    }
}
