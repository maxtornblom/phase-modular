// Plug modules in modules/PlugVoices.cpp.
#include "ModularUtil.h"
#include "modules/Plug.h"
#include "phase/Semantics.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string_view>

using namespace phase;
using namespace phase::test;

namespace
{
using Params = std::vector<std::pair<std::string, ParamValue>>;
using Cables = std::vector<CableSnapshot>;
using Audio = std::vector<float>;

ModuleSnapshot mod(const std::string& id, ModuleType t, Params p = {})
{
    ModuleSnapshot m;
    m.id = id;
    m.type = t;
    m.params = std::move(p);
    return m;
}
double power(const Audio& x, size_t from = 4800, size_t to = SIZE_MAX)
{
    double s = 0;
    to = std::min(to, x.size());
    for (size_t i = from; i < to; ++i) s += (double) x[i] * x[i];
    return std::sqrt(s / (double) std::max<size_t>(1, to - from));
}
double diff(const Audio& a, const Audio& b)
{
    double s = 0;
    for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) s += std::fabs((double) a[i] - b[i]);
    return s / (double) a.size();
}
/** Strength of one frequency (Goertzel). */
double tone(const Audio& x, double f, size_t from = 12000, size_t n = 48000)
{
    n = std::min(n, x.size() - from);
    double re = 0, im = 0;
    for (size_t i = 0; i < n; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos(6.283185307 * (double) i / (double) n), a = 6.283185307 * f * (double) i / 48000;
        re += w * x[from + i] * std::cos(a), im += w * x[from + i] * std::sin(a);
    }
    return std::sqrt(re * re + im * im) / (double) n;
}
/** Energy from lo to hi Hz, in steps of the given size. */
double energy(const Audio& x, double lo, double hi, double step = 5, size_t from = 12000, size_t n = 24000)
{
    double s = 0;
    for (double f = lo; f < hi; f += step) s += std::pow(tone(x, f, from, n), 2);
    return std::sqrt(s);
}
bool same(const Audio& a, const Audio& b) // (a render ends on a whole block: the lengths differ)
{
    const size_t n = std::min(a.size(), b.size());
    return n > 0 && std::equal(a.begin(), a.begin() + (std::ptrdiff_t) n, b.begin());
}

/** "t" (heard from `port`) with: clock, "dsq" gates, "saw" and "low" oscillators, "nz" noise, "lfo". */
Audio run(ModuleType t, Params p = {}, Cables extra = {}, const std::string& port = "out", double sec = 1.5, int block = 256)
{
    PatchSnapshot s;
    s.bpm = 120;
    s.modules = { modClock(), drumseqModule(modularPattern()), mod("saw", ModuleType::vco, { { "wave", std::string("saw") } }),
                  mod("nz", ModuleType::noise), mod("t", t, std::move(p)), outputModule(),
                  mod("lfo", ModuleType::lfo, { { "shape", std::string("sine") }, { "rate", std::string("1") }, { "depth", 1.0 } }) };
    s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("a2", "t", port, "out", "in") };
    for (auto& c : extra) s.cables.push_back(c);
    return renderLive(s, sec, 9, block).left;
}

/** The module alone, without the engine. */
struct Bare
{
    std::shared_ptr<PlugState> s;
    PlugParams p;
    TimeGrid grid;
    std::array<const float*, kPlugCv> cv {};
    double bpm = 120;
    explicit Bare(ModuleType t) : s(makePlug(t, 7))
    {
        const PlugDef* d = plugDef(t);
        for (int k = 0; k < d->count; ++k) p.v[(size_t) k] = (float) d->params[k].def;
        grid.sr = 48000;
    }
    void note(int port, double at, double midi, double dur = 0.1)
    {
        NoteEvent e;
        e.time = at, e.midi = midi, e.vel = 1, e.dur = dur;
        s->onEvent(port, e);
    }
    /** `in` and `voice` may be empty (unpatched). Returns out, or a tap. */
    Audio render(double sec, const Audio& in = {}, const Audio& voice = {}, int tap = -1, int block = 128)
    {
        const size_t n = (size_t) (sec * 48000);
        Audio out(n);
        float l[kPlugBlock];
        for (size_t at = 0; at < n; at += (size_t) block)
        {
            PlugIo io;
            io.n = (int) std::min<size_t>((size_t) block, n - at);
            for (int i = 0; i < io.n; ++i) l[i] = in.empty() ? 0.0f : in[at + (size_t) i];
            io.l = l, io.side = voice.empty() ? nullptr : voice.data() + at, io.wired = !in.empty(), io.cv = cv, io.grid = &grid, io.f0 = (int64_t) at, io.bpm = bpm;
            for (auto& c : io.cv)
                if (c) c += at;
            s->process(p, io);
            for (int i = 0; i < io.n; ++i) out[at + (size_t) i] = tap < 0 ? l[i] : s->tap(tap)[i];
        }
        return out;
    }
};
Audio sine(double f, double amp, double sec)
{
    Audio x((size_t) (sec * 48000));
    for (size_t i = 0; i < x.size(); ++i) x[i] = (float) (amp * std::sin(6.283185307 * f * (double) i / 48000));
    return x;
}
Audio saw(double f, double amp, double sec)
{
    Audio x((size_t) (sec * 48000));
    for (size_t i = 0; i < x.size(); ++i) x[i] = (float) (amp * (2 * std::fmod(f * (double) i / 48000, 1.0) - 1));
    return x;
}
const double kC4 = 261.6256;
} // namespace

TEST_CASE("plug voices: registered")
{
    const struct { ModuleType type; const char* name; bool mod, stereo; } all[] = {
        { ModuleType::gargle, "gargle", false, false },
        { ModuleType::foldpair, "foldpair", false, false },
        { ModuleType::voiceprint, "voiceprint", false, false },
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

TEST_CASE("Plug voices: level, block size and repeatability")
{
    const Cables voice { cable("v1", "nz", "out", "t", "voice") };
    std::printf("plug voices rms swarm (to compare): %.3f\n", power(run(ModuleType::swarm)));
    for (ModuleType t : { ModuleType::gargle, ModuleType::foldpair, ModuleType::voiceprint })
    {
        CAPTURE((int) t);
        std::printf("plug voices bare %d: %.3f\n", (int) t, power(Bare(t).render(2.0, {}, t == ModuleType::voiceprint ? saw(130, 0.5, 2.0) : Audio {})));
        Cables wires = t == ModuleType::voiceprint ? Cables { cable("v1", "saw", "out", "t", "voice") } : Cables {};
        const Audio a = run(t, {}, wires);
        std::printf("plug voices rms %d: %.3f\n", (int) t, power(a));
        CHECK(power(a) > 0.05);
        CHECK(power(a) < 0.3);
        CHECK(same(a, run(t, {}, wires)));
        for (int block : { 32, 100, 128, 512, 1000 })
        {
            CAPTURE(block);
            CHECK(same(a, run(t, {}, wires, "out", 1.5, block)));
        }
    }
    // the same with everything patched: gates, cv and a carrier that move
    const Cables all { cable("g", "dsq", "pc", "t", "gate"), cable("w", "lfo", "out", "t", "wobcv"), cable("x", "lfo", "out", "t", "vowelcv") };
    const Cables fold { cable("w", "lfo", "out", "t", "fmcv"), cable("x", "lfo", "out", "t", "foldcv") };
    const Cables print { cable("i", "saw", "out", "t", "in"), cable("v1", "nz", "out", "t", "voice") };
    for (int block : { 32, 100, 512, 1000 })
    {
        CAPTURE(block);
        CHECK(same(run(ModuleType::gargle, { { "wobshape", std::string("sh") } }, all, "out", 1.0, 128), run(ModuleType::gargle, { { "wobshape", std::string("sh") } }, all, "out", 1.0, block)));
        for (const char* port : { "out", "aout", "bout" })
            CHECK(same(run(ModuleType::foldpair, { { "sync", true }, { "age", 1.0 } }, fold, port, 1.0, 128), run(ModuleType::foldpair, { { "sync", true }, { "age", 1.0 } }, fold, port, 1.0, block)));
        CHECK(same(run(ModuleType::voiceprint, {}, print, "out", 1.0, 128), run(ModuleType::voiceprint, {}, print, "out", 1.0, block)));
    }
}

TEST_CASE("Plug voices: every knob and cv input changes the output")
{
    const Audio voice = saw(130, 0.5, 1.0), held = Audio(48000, 0.6f);
    for (ModuleType t : { ModuleType::gargle, ModuleType::foldpair, ModuleType::voiceprint })
    {
        CAPTURE((int) t);
        const bool print = t == ModuleType::voiceprint;
        auto go = [&](int knob, float value, int cv) {
            Bare m(t);
            if (knob >= 0) m.p.v[(size_t) knob] = value;
            if (cv >= 0) m.cv[(size_t) cv] = held.data();
            return m.render(1.0, {}, print ? voice : Audio {});
        };
        const Audio base = go(-1, 0, -1);
        const PlugDef* d = plugDef(t);
        for (int k = 0; k < d->count; ++k)
        {
            CAPTURE(d->params[k].id);
            const std::string_view id = d->params[k].id;
            float other = (float) d->params[k].def * 0.5f + 0.45f;
            if (id == "coarse" || id == "ratiob" || id == "formant") other = 5;
            if (id == "ratio") other = 3;
            if (id == "wobrate" || id == "wobshape") other = 4;
            if (id == "sync") other = 1;
            if (id == "fallms") other = 180;
            CHECK(diff(base, go(k, other, -1)) > 1e-4);
        }
        for (int c = 0; c < (print ? 0 : 2); ++c)
        {
            CAPTURE(c);
            CHECK(diff(base, go(-1, 0, c)) > 1e-3);
        }
    }
}

TEST_CASE("Plug voices: finite and bounded at the extremes")
{
    const Audio loud = saw(97, 4.0, 0.5), wild = sine(3, 5.0, 0.5);
    for (ModuleType t : { ModuleType::gargle, ModuleType::foldpair, ModuleType::voiceprint })
    {
        CAPTURE((int) t);
        const PlugDef* d = plugDef(t);
        for (int pass = 0; pass < 2; ++pass)
            for (double note : { 0.0, 127.0 })
            {
                Bare m(t);
                for (int k = 0; k < d->count; ++k)
                {
                    const std::string_view id = d->params[k].id;
                    double lo = 0, hi = 1;
                    if (id == "coarse") lo = -24, hi = 24;
                    if (id == "ratiob") lo = -24, hi = 36;
                    if (id == "ratio") hi = 3;
                    if (id == "wobrate") hi = 7;
                    if (id == "wobshape") hi = 5;
                    if (id == "formant") lo = -12, hi = 12;
                    if (id == "fallms") lo = 5, hi = 200;
                    if (id == "level") hi = 2;
                    m.p.v[(size_t) k] = (float) (pass ? hi : lo);
                }
                if (t != ModuleType::voiceprint) m.cv[0] = m.cv[1] = wild.data();
                m.note(0, 0, note);
                const Audio x = m.render(0.5, t == ModuleType::voiceprint ? loud : Audio {}, loud);
                bool ok = true;
                for (float v : x) ok = ok && std::isfinite(v) && std::fabs(v) < 4;
                CHECK(ok);
            }
    }
}

TEST_CASE("Plug Gargle: pitch, vowel, wobble and gate")
{
    auto plain = [](Bare& m) { m.p.v[1] = 0, m.p.v[3] = 0, m.p.v[5] = 0, m.p.v[8] = 0, m.p.v[10] = 0, m.p.v[9] = 0; };
    { // V/OCT: a cable waits for its first note, then follows it
        Bare a(ModuleType::gargle), b(ModuleType::gargle);
        plain(a), plain(b);
        a.p.patched = b.p.patched = 1;
        CHECK(power(Bare(a).render(0.2), 0) == 0);
        a.note(0, 0, 48), b.note(0, 0, 55);
        const Audio x = a.render(1.5), y = b.render(1.5);
        CHECK(tone(x, 130.81) > 10 * tone(x, 196.0));
        CHECK(tone(y, 196.0) > 10 * tone(y, 130.81));
    }
    { // the vowel moves the energy up
        Bare a(ModuleType::gargle), b(ModuleType::gargle);
        a.p.v[5] = b.p.v[5] = 0, a.p.v[8] = b.p.v[8] = 0, a.p.v[9] = b.p.v[9] = 0;
        a.p.v[4] = 0, b.p.v[4] = 1;
        const Audio x = a.render(1.0), y = b.render(1.0);
        CHECK(energy(y, 2000, 2600) / energy(y, 600, 1000) > 3 * energy(x, 2000, 2600) / energy(x, 600, 1000));
    }
    { // the wobble: a cycle per beat at the default, two per beat at 1/8, and it follows the tempo
        for (const auto& [rate, bpm, period] : { std::tuple { 1, 120.0, 0.5 }, std::tuple { 0, 120.0, 0.25 }, std::tuple { 1, 90.0, 2.0 / 3 } })
        {
            Bare m(ModuleType::gargle);
            m.p.v[5] = 1, m.p.v[6] = (float) rate, m.p.v[8] = 0, m.bpm = bpm;
            const Audio x = m.render(4.0);
            Audio level; // one value per 10 ms
            Audio edge(x.size()); // the brightness: what a sample-to-sample difference keeps
            for (size_t i = 1; i < x.size(); ++i) edge[i] = x[i] - x[i - 1];
            for (size_t i = 0; i + 480 <= x.size(); i += 480) level.push_back((float) power(edge, i, i + 480));
            double mean = 0, best = 0, at = 0;
            for (float v : level) mean += v / (double) level.size();
            for (double f = 0.5; f < 8; f += 0.01)
            {
                double re = 0, im = 0;
                for (size_t i = 0; i < level.size(); ++i)
                    re += (level[i] - mean) * std::cos(6.283185307 * f * (double) i * 0.01), im += (level[i] - mean) * std::sin(6.283185307 * f * (double) i * 0.01);
                if (re * re + im * im > best) best = re * re + im * im, at = f;
            }
            CAPTURE(rate);
            CAPTURE(bpm);
            CHECK(at == doctest::Approx(1 / period).epsilon(0.03));
        }
    }
    { // drones when GATE is unpatched; with a cable it sounds only while a gate lasts
        CHECK(power(Bare(ModuleType::gargle).render(1.0), 24000) > 0.05);
        Bare m(ModuleType::gargle);
        m.p.patched = 2;
        m.note(1, 0.2, 60, 0.2);
        const Audio x = m.render(1.0);
        CHECK(power(x, 0, 9500) == 0);
        CHECK(power(x, 10000, 19000) > 0.05);
        CHECK(power(x, 36000) < 1e-4);
    }
}

TEST_CASE("Plug Fold Pair: notes, folding, sync and taps")
{
    { // A and B each follow their own note
        Bare m(ModuleType::foldpair);
        m.p.v[1] = 0, m.p.v[2] = 0, m.p.v[3] = 0, m.p.patched = 3;
        m.note(0, 0, 57), m.note(1, 0, 64);
        Bare n = m;
        n.s = makePlug(ModuleType::foldpair, 7), n.note(0, 0, 57), n.note(1, 0, 64);
        const Audio a = m.render(1.5, {}, {}, 0), b = n.render(1.5, {}, {}, 1);
        CHECK(tone(a, 220) > 30 * tone(a, 329.63));
        CHECK(tone(b, 329.63) > 30 * tone(b, 220));
    }
    { // B alone leaves A where it was
        Bare m(ModuleType::foldpair);
        m.p.v[2] = 0, m.p.v[3] = 0, m.p.patched = 2;
        m.note(1, 0, 72);
        const Audio a = m.render(1.5, {}, {}, 0);
        CHECK(tone(a, kC4) > 30 * tone(a, kC4 * 2));
    }
    { // more fold, more harmonics
        double last = -1;
        for (float fold : { 0.0f, 0.3f, 0.6f, 1.0f })
        {
            Bare m(ModuleType::foldpair);
            m.p.v[2] = 0, m.p.v[3] = fold;
            const Audio a = m.render(1.5, {}, {}, 0);
            const double now = energy(a, 4 * kC4, 24 * kC4, kC4);
            CAPTURE(fold);
            CHECK(now > last);
            last = now;
        }
    }
    { // sync: B takes A's period
        Bare off(ModuleType::foldpair), on(ModuleType::foldpair);
        off.p.v[1] = on.p.v[1] = 9, on.p.v[5] = 1;
        const Audio x = off.render(1.5, {}, {}, 1), y = on.render(1.5, {}, {}, 1);
        const double fb = kC4 * std::exp2(9 / 12.0);
        CHECK(tone(x, fb) > 30 * tone(x, kC4));
        CHECK(tone(y, kC4) > 0.02);
    }
    { // AOUT and BOUT through the engine
        const Audio a = run(ModuleType::foldpair, {}, {}, "aout"), b = run(ModuleType::foldpair, {}, {}, "bout"), mix = run(ModuleType::foldpair);
        CHECK(power(a) > 0.05);
        CHECK(power(b) > 0.05);
        CHECK(diff(a, b) > 0.05);
        CHECK(diff(a, mix) > 0.01);
    }
}

TEST_CASE("Plug Voice Print: the voice shapes the carrier")
{
    const Audio carrier = saw(55, 0.5, 1.5);
    auto quiet = [](Bare& m) { m.p.v[3] = 0; };
    { // nothing without a voice, patched or not
        Bare a(ModuleType::voiceprint), b(ModuleType::voiceprint);
        CHECK(power(a.render(1.0, carrier), 0) < 1e-9);
        CHECK(power(b.render(1.0, {}, Audio(48000, 0.0f)), 0) < 1e-9);
    }
    double lowOut = 0, highOut = 0;
    { // the output's energy sits where the voice's does
        Bare a(ModuleType::voiceprint), b(ModuleType::voiceprint);
        quiet(a), quiet(b);
        const Audio x = a.render(1.5, carrier, sine(330, 0.4, 1.5)), y = b.render(1.5, carrier, sine(2500, 0.4, 1.5));
        lowOut = energy(x, 250, 450) / energy(x, 2000, 3100);
        highOut = energy(y, 250, 450) / energy(y, 2000, 3100);
        CHECK(lowOut > 8);
        CHECK(highOut < 0.2);
    }
    { // formant moves it
        Bare a(ModuleType::voiceprint);
        quiet(a), a.p.v[0] = 12;
        const Audio x = a.render(1.5, carrier, sine(500, 0.4, 1.5));
        Bare b(ModuleType::voiceprint);
        quiet(b);
        const Audio y = b.render(1.5, carrier, sine(500, 0.4, 1.5));
        CHECK(energy(x, 850, 1200) > 5 * energy(y, 850, 1200));
        CHECK(energy(y, 400, 620) > 5 * energy(x, 400, 620));
    }
    { // noise for a carrier when IN has no cable, and DRY lets the voice through
        Bare a(ModuleType::voiceprint);
        const Audio x = a.render(1.0, {}, saw(130, 0.5, 1.0));
        CHECK(power(x) > 0.02);
        Bare b(ModuleType::voiceprint);
        b.p.v[3] = 0, b.p.v[4] = 1, b.p.v[5] = 1;
        const Audio y = b.render(1.0, Audio(48000, 1e-30f), sine(330, 0.3, 1.0));
        CHECK(tone(y, 330, 0) > 0.05);
    }
}

TEST_CASE("Plug voices: cpu" * doctest::skip())
{
    const Audio carrier = saw(55, 0.5, 30), voice = saw(130, 0.5, 30);
    for (ModuleType t : { ModuleType::gargle, ModuleType::foldpair, ModuleType::voiceprint, ModuleType::swarm, ModuleType::graincloud })
    {
        double best = 1e9;
        for (int pass = 0; pass < 5; ++pass)
        {
            Bare m(t);
            const auto from = std::chrono::steady_clock::now();
            const Audio out(48000 * 30);
            float l[128], r[128];
            double sum = 0;
            for (size_t at = 0; at + 128 <= out.size(); at += 128)
            {
                PlugIo io;
                io.n = 128, io.grid = &m.grid, io.f0 = (int64_t) at;
                for (int i = 0; i < 128; ++i) l[i] = r[i] = carrier[at + (size_t) i];
                io.l = l, io.r = plugDef(t)->stereo ? r : nullptr, io.side = voice.data() + at, io.wired = true;
                m.s->process(m.p, io);
                sum += l[0];
            }
            CHECK(std::isfinite(sum));
            best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count());
        }
        std::printf("cpu %d: %.3f %% of a core\n", (int) t, best / 30 * 100);
    }
}
