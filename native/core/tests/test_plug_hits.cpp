// Plug modules in modules/PlugHits.cpp.
#include "ModularUtil.h"
#include "modules/Plug.h"
#include "phase/Semantics.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>

using namespace phase;
using namespace phase::test;

namespace
{
using Audio = std::vector<float>;
struct Ev { int port; double at, midi, dur; };

/** The module alone, without the engine. */
struct Bare
{
    std::shared_ptr<PlugState> s;
    PlugParams p;
    TimeGrid grid;
    const PlugDef* d;
    std::array<const float*, kPlugCv> cv {};
    std::vector<Ev> events;
    Audio in;
    int tap = -1;
    std::array<int, 2> gates {};
    explicit Bare(ModuleType t) : s(makePlug(t, 7)), d(plugDef(t))
    {
        for (int k = 0; k < d->count; ++k) p.v[(size_t) k] = (float) d->params[k].def;
        grid.sr = 48000;
    }
    Bare& set(const std::string& id, double value)
    {
        for (int k = 0; k < d->count; ++k)
            if (id == d->params[k].id) p.v[(size_t) k] = (float) value;
        return *this;
    }
    Bare& on(int port, double at, double midi = 60, double dur = 0.1)
    {
        events.push_back({ port, at, midi, dur });
        return *this;
    }
    Audio render(double sec, int block = 128)
    {
        const size_t n = (size_t) (sec * 48000);
        Audio out(n);
        float l[kPlugBlock];
        std::stable_sort(events.begin(), events.end(), [](const Ev& a, const Ev& b) { return a.at < b.at; });
        size_t next = 0;
        for (size_t at = 0; at < n;)
        {
            PlugIo io;
            io.n = (int) std::min<size_t>((size_t) std::min(block, kPlugBlock), n - at);
            // (the engine renders 128 at most: a bigger block is several calls)
            for (; next < events.size() && events[next].at < (double) (at + (size_t) io.n) / 48000; ++next)
            {
                NoteEvent e;
                e.time = events[next].at, e.midi = events[next].midi, e.vel = 1, e.dur = events[next].dur;
                s->onEvent(events[next].port, e);
            }
            for (int i = 0; i < io.n; ++i) l[i] = at + (size_t) i < in.size() ? in[at + (size_t) i] : 0.0f;
            io.l = l, io.wired = ! in.empty(), io.cv = cv, io.grid = &grid, io.f0 = (int64_t) at;
            for (auto& c : io.cv)
                if (c) c += at;
            s->clearGates();
            s->process(p, io);
            for (int i = 0; i < s->gateCount(); ++i) ++gates[(size_t) s->gates()[i].port];
            for (int i = 0; i < io.n; ++i) out[at + (size_t) i] = tap < 0 ? l[i] : s->tap(tap)[i];
            at += (size_t) io.n;
        }
        return out;
    }
};

double rms(const Audio& x, double from = 0, double to = 1e9)
{
    const size_t a = (size_t) (from * 48000), b = std::min(x.size(), (size_t) (std::min(to, 1e5) * 48000));
    double s = 0;
    for (size_t i = a; i < b; ++i) s += (double) x[i] * x[i];
    return std::sqrt(s / (double) std::max<size_t>(1, b - a));
}
double peak(const Audio& x)
{
    double m = 0;
    for (float v : x) m = std::isfinite(v) ? std::max(m, std::fabs((double) v)) : 1e9;
    return m;
}
double diff(const Audio& a, const Audio& b)
{
    double s = 0;
    for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) s += std::fabs((double) a[i] - b[i]);
    return s / (double) a.size();
}
double step(const Audio& x, double from = 0, double to = 1e9) // the largest jump between two samples
{
    double m = 0;
    const size_t b = std::min(x.size(), (size_t) (std::min(to, 1e5) * 48000));
    for (size_t i = std::max<size_t>(1, (size_t) (from * 48000)); i < b; ++i) m = std::max(m, std::fabs((double) x[i] - x[i - 1]));
    return m;
}
double tone(const Audio& x, double f, double from, double sec)
{
    const size_t a = (size_t) (from * 48000), n = std::min((size_t) (sec * 48000), x.size() - a);
    double re = 0, im = 0;
    for (size_t i = 0; i < n; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos(6.283185307 * (double) i / (double) n), ang = 6.283185307 * f * (double) i / 48000;
        re += w * x[a + i] * std::cos(ang), im += w * x[a + i] * std::sin(ang);
    }
    return std::sqrt(re * re + im * im) / (double) n;
}
/** How far (cents) the strongest partial within a semitone of `f` is from it. */
double cents(const Audio& x, double f, double from = 0.03, double sec = 0.5)
{
    double best = 0, at = 0;
    for (int c = -90; c <= 90; ++c)
    {
        const double a = tone(x, f * std::exp2(c / 1200.0), from, sec);
        if (a > best) best = a, at = c;
    }
    return at;
}
double hzOf(double midi) { return 440 * std::exp2((midi - 69) / 12); }
Audio wave(double sec, double value)
{
    return Audio((size_t) (sec * 48000), (float) value);
}

Bare howl(const std::vector<std::pair<std::string, double>>& knobs = {}, double midi = 45, bool acc = false)
{
    Bare b(ModuleType::howl);
    for (auto& [id, v] : knobs) b.set(id, v);
    b.p.patched = 1 | 2 | (acc ? 4u : 0u);
    for (double t = 0.1; t < 1.9; t += 0.5)
    {
        b.on(0, t, midi).on(1, t, 60, 0.3);
        if (acc) b.on(2, t, 60, 0.3);
    }
    return b;
}
/** A strum every 0.4 s, going round four notes. */
Bare chime(int model, const std::vector<std::pair<std::string, double>>& knobs = {}, bool strum = true)
{
    Bare b(ModuleType::chimebox);
    b.set("model", model);
    for (auto& [id, v] : knobs) b.set(id, v);
    b.p.patched = strum ? 3u : 2u;
    const int notes[4] = { 48, 55, 60, 63 };
    for (int k = 0; k < 8; ++k)
    {
        b.on(1, 0.05 + 0.4 * k, notes[k % 4]);
        if (strum) b.on(0, 0.05 + 0.4 * k);
    }
    return b;
}
const char* const kModel[7] = { "bars", "sympathy", "string", "fm", "chord", "strung", "ensemble" };
enum { kBars, kSympathy, kString, kFm, kChord, kStrung, kEnsemble };
} // namespace

TEST_CASE("Plug hits: registered")
{
    const struct { ModuleType type; const char* name; bool mod, stereo; int knobs, ports; } all[] = {
        { ModuleType::howl, "howl", false, false, 12, 5 },
        { ModuleType::chimebox, "chimebox", false, false, 9, 10 },
        { ModuleType::threemoons, "threemoons", true, false, 4, 9 },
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

TEST_CASE("Howl: follows notes, waits for a gate, accent and dive")
{
    for (double midi : { 33.0, 45.0, 57.0 })
    {
        CAPTURE(midi);
        const Audio x = howl({ { "detune", 0 }, { "cutoff", 6000 }, { "res", 0.1 }, { "fenv", 0 } }, midi).render(1.0);
        CHECK(std::fabs(cents(x, hzOf(midi), 0.12, 0.25)) <= 8);
    }
    Bare wait(ModuleType::howl);
    wait.p.patched = 2;
    wait.on(1, 0.5, 60, 0.2);
    const Audio w = wait.render(1.2);
    CHECK(rms(w, 0, 0.499) == 0);
    CHECK(rms(w, 0.51, 0.69) > 0.05);
    CHECK(rms(w, 1.0, 1.2) < 1e-4);
    Bare drone(ModuleType::howl);
    const double level = rms(drone.render(2.0));
    std::printf("howl rms: drone %.3f, played %.3f\n", level, rms(howl().render(2.0), 0.1, 0.4));
    CHECK(level > 0.05);
    CHECK(level < 0.3);

    const Audio plain = howl().render(1.0), strong = howl({}, 45, true).render(1.0);
    CHECK(rms(strong, 0.1, 0.4) > 1.25 * rms(plain, 0.1, 0.4));

    const std::vector<std::pair<std::string, double>> open { { "detune", 0 }, { "cutoff", 8000 }, { "res", 0 }, { "fenv", 0 }, { "dive", 1 }, { "decay", 0.3 } };
    const Audio dive = howl(open, 45).render(0.5);
    const auto crossings = [&](double from) {
        int n = 0;
        for (size_t i = (size_t) (from * 48000); i < (size_t) ((from + 0.04) * 48000); ++i) n += dive[i - 1] < 0 && dive[i] >= 0;
        return n;
    };
    CHECK(crossings(0.102) > crossings(0.36));
    CHECK(std::fabs(cents(dive, hzOf(45), 0.45, 0.049)) <= 40);
}

TEST_CASE("Howl: bounded, every knob heard, same at every block size")
{
    const Audio base = howl({ { "fmamt", 0.3 }, { "ring", 0.2 } }).render(1.0);
    const struct { const char* id; double v; } knobs[] = { { "tune", 7 }, { "detune", 0.9 }, { "fmamt", 0.9 }, { "ring", 0.9 }, { "ratio", 3.1 }, { "cutoff", 300 },
                                                           { "res", 1 }, { "drive", 1 }, { "fenv", 1 }, { "decay", 0.05 }, { "dive", 1 }, { "thru", 1 } };
    for (auto& k : knobs)
    {
        CAPTURE(k.id);
        CHECK(diff(base, howl({ { "fmamt", 0.3 }, { "ring", 0.2 }, { k.id, k.v } }).render(1.0)) > 1e-3);
    }
    const Audio cv = wave(1.0, 0.4);
    Bare moved = howl({ { "fmamt", 0.3 }, { "ring", 0.2 } });
    moved.cv[0] = cv.data();
    CHECK(diff(base, moved.render(1.0)) > 1e-3);

    for (double cutoff : { 60.0, 700.0, 14000.0 })
        for (double drive : { 0.0, 1.0 })
            for (double extreme : { 0.0, 1.0 })
            {
                const Audio x = howl({ { "res", 1 }, { "cutoff", cutoff }, { "drive", drive }, { "fmamt", extreme }, { "ring", extreme }, { "thru", extreme },
                                       { "fenv", extreme }, { "dive", extreme }, { "detune", extreme }, { "ratio", 8 }, { "tune", 24 } }, 96, true).render(1.0);
                CAPTURE(cutoff);
                CAPTURE(drive);
                CHECK(peak(x) <= 1.0);
            }
    const Audio scream = howl({ { "res", 1 }, { "cutoff", 1500 }, { "fenv", 0 } }).render(1.0), calm = howl({ { "res", 0 }, { "cutoff", 1500 }, { "fenv", 0 } }).render(1.0);
    CHECK(tone(scream, 1500, 0.12, 0.25) > 3 * tone(calm, 1500, 0.12, 0.25));

    for (int block : { 32, 100, 512, 1000 })
    {
        CAPTURE(block);
        CHECK(howl({ { "dive", 0.5 } }).render(1.0, block) == howl({ { "dive", 0.5 } }).render(1.0));
    }
}

TEST_CASE("Chime Box: seven models, in tune and apart")
{
    std::array<Audio, 7> heard;
    for (int m = 0; m < 7; ++m)
    {
        CAPTURE(m);
        for (double midi : { 36.0, 48.0, 60.0, 72.0, 84.0 })
        {
            CAPTURE(midi);
            Bare b(ModuleType::chimebox);
            b.set("model", m).set("damp", 0.3);
            b.p.patched = 2;
            b.on(1, 0.01, midi, 0.8);
            const Audio x = b.render(0.8);
            const double off = cents(x, hzOf(midi));
            CHECK(std::fabs(off) <= 10);
        }
        const Audio x = chime(m).render(3.2);
        Bare other = chime(m);
        other.tap = 0;
        const Audio aux = other.render(3.2);
        std::printf("chimebox %-8s rms out %.3f aux %.3f peak %.2f\n", kModel[m], rms(x), rms(aux), peak(x));
        CHECK(rms(x) > 0.05);
        CHECK(rms(x) < 0.3);
        CHECK(rms(aux) > 0.02);
        CHECK(diff(x, aux) > 0.01);
        heard[(size_t) m] = x;
    }
    for (int a = 0; a < 7; ++a)
        for (int b = 0; b < a; ++b)
        {
            CAPTURE(a);
            CAPTURE(b);
            CHECK(diff(heard[(size_t) a], heard[(size_t) b]) > 0.02);
        }
}

TEST_CASE("Chime Box: damp, poly, what strikes, and no clicks")
{
    for (int m = 0; m < 7; ++m)
    {
        CAPTURE(m);
        const auto once = [m](double damp) {
            Bare b(ModuleType::chimebox);
            b.set("model", m).set("damp", damp);
            b.p.patched = 3;
            b.on(1, 0.01, 60).on(0, 0.01);
            return b.render(1.5);
        };
        CHECK(rms(once(0.1), 0.8, 1.2) > 4 * rms(once(0.8), 0.8, 1.2));

        const auto two = [m](double poly) {
            Bare b(ModuleType::chimebox);
            b.set("model", m).set("damp", 0.2).set("poly", poly);
            b.p.patched = 2;
            b.on(1, 0.01, 48).on(1, 0.3, 61);
            return b.render(1.0);
        };
        CHECK(tone(two(1), hzOf(48), 0.4, 0.4) > 4 * tone(two(0), hzOf(48), 0.4, 0.4));

        // voices taken over while they ring: no jump bigger than the sound makes anyway
        Bare busy(ModuleType::chimebox);
        busy.set("model", m).set("damp", 0.1).set("poly", 0).set("bright", 0.2);
        busy.p.patched = 2;
        busy.on(1, 0.01, 48).on(1, 0.51, 55);
        const Audio x = busy.render(1.0);
        CHECK(step(x, 0.508, 0.525) < 1.5 * step(x, 0.005, 0.1)); // (no more than an ordinary attack)
    }
    Bare quiet(ModuleType::chimebox);
    CHECK(peak(quiet.render(0.5)) == 0);
    Bare waits = chime(kBars);
    waits.events.clear();
    waits.on(1, 0.1, 60); // a new note alone does not strike when strum has a cable
    CHECK(peak(waits.render(0.5)) == 0);

    for (int m = 0; m < 7; ++m) // a sound at `in` strikes and rings
    {
        CAPTURE(m);
        Bare b(ModuleType::chimebox);
        b.set("model", m);
        b.in = Audio(48000, 0.0f);
        uint32_t r = 1;
        for (size_t i = 4800; i < 5280; ++i) r = r * 1664525 + 1013904223, b.in[i] = (float) ((r >> 16) / 65535.0 - 0.5);
        const Audio x = b.render(1.0);
        CHECK(rms(x, 0, 0.09) < 1e-4);
        CHECK(rms(x, 0.1, 0.3) > 0.003);
        CHECK(peak(x) <= 1.0);
    }
}

TEST_CASE("Chime Box: every knob and cv heard, finite, same at every block size")
{
    const Audio cv = wave(3.2, 0.3);
    for (int m = 0; m < 7; ++m)
    {
        CAPTURE(m);
        const Audio base = chime(m, { { "fmamt", 0.02 } }).render(1.6);
        for (const char* id : { "poly", "coarse", "struct", "bright", "damp", "pos", "fx" })
        {
            const std::string knob = id;
            if (knob == "fx" && m != kStrung && m != kEnsemble) continue;
            CAPTURE(knob);
            CHECK(diff(base, chime(m, { { "fmamt", 0.02 }, { knob, knob == "poly" ? 0.0 : knob == "coarse" ? 5.0 : 0.95 } }).render(1.6)) > 5e-4);
        }
        for (int k = 0; k < 5; ++k)
        {
            CAPTURE(k);
            Bare b = chime(m, { { "fmamt", 0.02 } });
            b.cv[(size_t) k] = cv.data();
            CHECK(diff(base, b.render(1.6)) > 5e-4);
        }
        for (double e : { 0.0, 1.0 })
        {
            const std::vector<std::pair<std::string, double>> all { { "struct", e }, { "bright", e }, { "damp", 0 }, { "pos", e }, { "fx", 1 }, { "coarse", e > 0 ? 24 : -24 }, { "poly", 2 } };
            const Audio x = chime(m, all).render(3.2);
            CHECK(peak(x) <= 1.0);
        }
        for (int block : { 32, 100, 512, 1000 })
        {
            CAPTURE(block);
            CHECK(chime(m).render(1.0, block) == chime(m).render(1.0));
        }
    }
    Bare change = chime(kString);
    Audio a = change.render(0.5);
    change.set("model", kFm);
    CHECK(peak(change.render(0.5)) <= 1.0);
}

TEST_CASE("Three Moons: keeps moving inside its box")
{
    for (double chaos : { 0.0, 0.4, 1.0 })
        for (int seat : { 1, 6, 11, 16 })
        {
            CAPTURE(chaos);
            CAPTURE(seat);
            Bare b(ModuleType::threemoons);
            b.set("chaos", chaos).set("seat", seat).set("speed", 0.6);
            const Audio x = b.render(600);
            CHECK(peak(x) <= 1.0);
            double least = 1e9, most = 0;
            for (int w = 0; w < 20; ++w)
            {
                const size_t a = (size_t) w * 30 * 48000, n = 30 * 48000;
                float lo = 1, hi = -1;
                for (size_t i = a; i < a + n; ++i) lo = std::min(lo, x[i]), hi = std::max(hi, x[i]);
                least = std::min(least, (double) (hi - lo)), most = std::max(most, step(x, w * 30.0, w * 30.0 + 30));
            }
            size_t pinned = 0;
            for (float v : x) pinned += std::fabs(v) > 0.999f;
            CHECK(pinned < x.size() / 20);
            CHECK(least > 0.2);
            CHECK(most < 0.01);
            CHECK(b.gates[0] > 0);
            CHECK(b.gates[1] > 0);
            if (chaos == 0.4) std::printf("moons seat %2d: swing %.2f rms %.2f, %d hits, %d crosses in 10 min, %.1f%% at the rail\n", seat, least, rms(x), b.gates[0], b.gates[1], 100.0 * (double) pinned / (double) x.size());
        }
}

TEST_CASE("Three Moons: seat, rst, speed, depth, outputs")
{
    const auto moons = [](const std::string& id = "seat", double v = 1, int tap = -1) {
        Bare b(ModuleType::threemoons);
        b.set(id, v);
        b.tap = tap;
        return b;
    };
    const Audio base = moons().render(8);
    for (auto [id, v] : { std::pair<const char*, double> { "seat", 2 }, { "speed", 0.7 }, { "chaos", 0.9 }, { "depth", 0.3 } })
    {
        CAPTURE(id);
        CHECK(diff(base, moons(id, v).render(8)) > 0.02);
    }
    for (int tap = 0; tap < 4; ++tap)
    {
        CAPTURE(tap);
        const Audio x = moons("seat", 1, tap).render(8);
        CHECK(diff(base, x) > 0.02);
        CHECK(peak(x) <= 1.0);
        CHECK(rms(x) > 0.02);
    }
    Bare again = moons();
    again.on(0, 48007.0 / 48000);
    const Audio twice = again.render(3);
    CHECK(std::equal(twice.begin() + 48007, twice.end(), base.begin()));
    const Audio cv = wave(8, 0.3);
    Bare faster = moons();
    faster.cv[0] = cv.data();
    CHECK(diff(base, faster.render(8)) > 0.02);
    for (int block : { 32, 100, 512, 1000 })
    {
        CAPTURE(block);
        CHECK(moons().render(4, block) == moons().render(4));
    }
}

TEST_CASE("Plug hits: cost")
{
    const auto cost = [](const char* name, Bare b) {
        const double sec = 20;
        const auto from = std::chrono::steady_clock::now();
        b.render(sec);
        const double pct = 100 * std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count() / sec;
        std::printf("cpu %-18s %.3f %%\n", name, pct);
    };
    Bare h(ModuleType::howl);
    h.set("fmamt", 0.5).set("ring", 0.5);
    cost("howl", h);
    for (int m = 0; m < 7; ++m)
    {
        Bare b(ModuleType::chimebox);
        b.set("model", m).set("poly", 2).set("damp", 0).set("fx", 1);
        b.p.patched = 2;
        for (int k = 0; k < 80; ++k) b.on(1, 0.25 * k, 36 + 5 * (k % 4));
        cost(kModel[m], b);
    }
    cost("threemoons", Bare(ModuleType::threemoons).set("speed", 1));
}
