// Plug modules (modules/Plug.h): every one renders sane sound, its knobs and inputs do something, and it does what it says.
#include "ModularUtil.h"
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
const ModuleType kAll[] = { ModuleType::swarm, ModuleType::waveshelf, ModuleType::choir, ModuleType::weather, ModuleType::hertz,
                            ModuleType::ceiling, ModuleType::fourheads, ModuleType::graincloud, ModuleType::risefall, ModuleType::roamer };
ModuleSnapshot mod(const std::string& id, ModuleType t, Params p = {})
{
    ModuleSnapshot m;
    m.id = id;
    m.type = t;
    m.params = std::move(p);
    return m;
}
double rms(const std::vector<float>& x, size_t from = 4800, size_t to = SIZE_MAX)
{
    double s = 0;
    to = std::min(to, x.size());
    for (size_t i = from; i < to; ++i) s += (double) x[i] * x[i];
    return std::sqrt(s / (double) std::max<size_t>(1, to - from));
}
void sane(const Render& r)
{
    bool ok = true;
    float top = 0;
    for (const auto* c : { &r.left, &r.right })
        for (float v : *c) ok = ok && std::isfinite(v), top = std::max(top, std::fabs(v));
    CHECK(ok);
    CHECK(top < 4.0f);
}
/** The module "t" with a saw VCO into `in` when it has one; a modulator opens a VCA on that saw instead. "lfo", "dsq" (gates) and "seq" (notes) are there to patch. */
Render run(ModuleType t, Params p = {}, std::vector<CableSnapshot> extra = {}, const std::string& out = "out", double sec = 1.5)
{
    const bool modulator = plugDef(t)->modSource;
    PatchSnapshot s;
    s.bpm = 120;
    s.modules = { modClock(), drumseqModule(modularPattern()), mod("saw", ModuleType::vco, { { "wave", std::string("saw") } }), mod("t", t, std::move(p)), outputModule(),
                  mod("lfo", ModuleType::lfo, { { "shape", std::string("sine") }, { "rate", std::string("1") }, { "depth", 1.0 } }), mod("rnd", ModuleType::random), mod("amp", ModuleType::vca) };
    s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("c2", "clk", "s16", "rnd", "clk") };
    if (modulator) s.cables.insert(s.cables.end(), { cable("a1", "saw", "out", "amp", "in"), cable("a2", "t", out, "amp", "amp"), cable("a3", "amp", "out", "out", "in") });
    else
    {
        if (portDef(t, "in", PortDir::in)) s.cables.push_back(cable("a1", "saw", "out", "t", "in"));
        s.cables.push_back(cable("a2", "t", out, "out", "in"));
    }
    for (auto& c : extra) s.cables.push_back(c);
    return renderLive(s, sec, 9, 256);
}
/** As run(), but only the module that output `port` plays is heard. */
Render playing(ModuleType t, Params p, std::vector<CableSnapshot> extra, const std::string& port, ModuleType target, const std::string& in)
{
    PatchSnapshot s;
    s.bpm = 120;
    s.modules = { modClock(), drumseqModule(modularPattern()), mod("t", t, std::move(p)), mod("k", target), outputModule(), mod("lfo", ModuleType::lfo), mod("rnd", ModuleType::random) };
    s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("c2", "clk", "s16", "rnd", "clk"), cable("a1", "t", port, "k", in), cable("a2", "k", "out", "out", "in") };
    for (auto& c : extra) s.cables.push_back(c);
    return renderLive(s, 1.5, 9, 256);
}
/** Strength of one frequency (Goertzel), over a second. */
double tone(const std::vector<float>& x, double f, size_t from = 12000, size_t n = 48000)
{
    n = std::min(n, x.size() - from);
    double re = 0, im = 0;
    for (size_t i = 0; i < n; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos(6.283185307 * (double) i / (double) n), a = 6.283185307 * f * (double) i / 48000;
        re += w * x[from + i] * std::cos(a), im += w * x[from + i] * std::sin(a);
    }
    return 4 * std::sqrt(re * re + im * im) / (double) n;
}
} // namespace

TEST_CASE("Plug modules: sane sound, the same every time, and every knob and input changes it")
{
    for (ModuleType t : kAll)
    {
        CAPTURE(std::string(moduleTypeName(t)));
        const PlugDef& d = *plugDef(t);
        // a patch in which every knob has something to work on
        Params live;
        std::vector<CableSnapshot> wires;
        if (t == ModuleType::waveshelf) live = { { "sub", 0.3 } }, wires = { cable("m1", "lfo", "out", "t", "fmcv"), cable("m2", "lfo", "out", "t", "wavecv"), cable("m3", "lfo", "out", "t", "shelfcv") };
        if (t == ModuleType::choir) live = { { "blendw", 0.6 } };
        if (t == ModuleType::weather) live = { { "density", 0.9 } };
        if (t == ModuleType::hertz) live = { { "down", 0.3 } };
        if (t == ModuleType::risefall) wires = { cable("m1", "dsq", "ch", "t", "trig") };
        if (t == ModuleType::roamer) live = { { "roam", 0.95 } };
        const Render base = run(t, live, wires);
        sane(base);
        CHECK(rms(base.left) > 0.003);
        CHECK(run(t, live, wires).left == base.left);
        for (int i = 0; i < d.count; ++i)
        {
            const PlugParamDef& k = d.params[i];
            CAPTURE(std::string(k.id));
            Params p = live;
            std::erase_if(p, [&](const auto& e) { return e.first == k.id; });
            if (k.options)
            {
                std::string_view rest = k.options;
                int n = 0;
                for (std::string_view one; !rest.empty(); ++n)
                {
                    const size_t cut = rest.find('|');
                    one = rest.substr(0, cut), rest = cut == std::string_view::npos ? std::string_view {} : rest.substr(cut + 1);
                    if (n == (int) k.def) continue;
                    Params q = p;
                    q.emplace_back(k.id, std::string(one));
                    const Render r = run(t, q, wires);
                    sane(r);
                    CHECK(r.left != base.left);
                }
                continue;
            }
            p.emplace_back(k.id, k.def > 0.5 ? 0.0 : k.def < 0 ? -9.0 : 1.0);
            const Render r = run(t, p, wires);
            sane(r);
            CHECK((r.left != base.left || r.right != base.right));
        }
        const PortList l = modulePorts(t);
        for (int i = 0; i < l.count; ++i)
        {
            const PortDef& q = l.ports[i];
            CAPTURE(std::string(q.id));
            const std::string id = q.id;
            if (q.dir == PortDir::out)
            {
                if (id == "out") continue;
                if (q.type == SignalType::gate || q.type == SignalType::note) // a trigger or a pitch: heard through the module it plays
                {
                    const bool gate = q.type == SignalType::gate;
                    const Render r = playing(t, live, wires, id, gate ? ModuleType::kick : ModuleType::vco, gate ? "trig" : "note");
                    sane(r);
                    CHECK(rms(r.left) > 0.001);
                    continue;
                }
                const Render r = run(t, live, wires, id);
                sane(r);
                CHECK(rms(r.left) > 0.001);
            }
            else if (q.type != SignalType::audio && std::none_of(wires.begin(), wires.end(), [&](const CableSnapshot& c) { return c.to.port == id; }))
            {
                auto w = wires;
                w.push_back(q.type == SignalType::mod ? cable("x", "lfo", "out", "t", id) : q.type == SignalType::gate ? cable("x", "dsq", "ch", "t", id) : cable("x", "rnd", "cv", "t", id));
                const Render r = run(t, live, w);
                sane(r);
                CHECK((r.left != base.left || r.right != base.right));
            }
        }
    }
}

TEST_CASE("Swarm and Slow Choir are wide, and narrow at SPREAD 0")
{
    for (ModuleType t : { ModuleType::swarm, ModuleType::choir })
    {
        const Render wide = run(t, { { "spread", 1.0 } }), mono = run(t, { { "spread", 0.0 } });
        std::vector<float> a(wide.left.size()), b(a.size());
        for (size_t i = 0; i < a.size(); ++i) a[i] = wide.left[i] - wide.right[i], b[i] = mono.left[i] - mono.right[i];
        CHECK(rms(a) > 0.2 * rms(wide.left));
        CHECK(rms(b) < 1e-5);
    }
}

TEST_CASE("Hertz Shift moves a tone by hertz: up on UP, down on DOWN, the other side at least 30 dB lower")
{
    auto shifted = [](const char* port) {
        PatchSnapshot s;
        s.bpm = 120;
        s.modules = { oscModule("osc", 1000, 0.3), mod("t", ModuleType::hertz, { { "lin", true }, { "shift", 0.1 } }), outputModule() }; // 0.1 of 2 kHz
        s.cables = { cable("a", "osc", "out", "t", "in"), cable("b", "t", port, "out", "in") };
        return renderLive(s, 1.5, 9, 256).left;
    };
    const auto up = shifted("upout"), down = shifted("downout");
    CHECK(tone(up, 1200) > 30 * tone(up, 800));
    CHECK(tone(down, 800) > 30 * tone(down, 1200));
}

TEST_CASE("Ceiling never lets the sound past CEIL")
{
    for (double knee : { 0.0, 0.5, 1.0 })
    {
        const Render r = run(ModuleType::ceiling, { { "drivedb", 24.0 }, { "knee", knee }, { "ceil", -12.0 } });
        float top = 0;
        for (float v : r.left) top = std::max(top, std::fabs(v));
        CHECK(top <= std::pow(10, -12 / 20.0) * 1.03);
        CHECK(top > 0.15);
    }
}

TEST_CASE("Four Heads: a hit comes back one head space later, and THROW only lets gated sound in")
{
    auto echo = [](Params p, bool thrown) {
        PatchSnapshot s;
        s.bpm = 120;
        DrumPattern pat = modularPattern();
        for (auto& lane : pat.lanes) lane.w.fill(0);
        pat.lanes[0].w[0] = 1, pat.lanes[0].v[0] = 1; // one kick a bar
        s.modules = { modClock(), drumseqModule(pat), mod("k", ModuleType::kick), mod("t", ModuleType::fourheads, std::move(p)), outputModule() };
        s.cables = { cable("c", "clk", "s16", "dsq", "clk"), cable("g", "dsq", "bd", "k", "trig"), cable("a", "k", "out", "t", "in"), cable("b", "t", "wet", "out", "in") };
        if (thrown) s.cables.push_back(cable("x", "dsq", "oh", "t", "throw")); // (a lane that never plays)
        return renderLive(s, 1.9, 9, 256).left;
    };
    const Params one { { "head1", true }, { "head2", false }, { "head3", false }, { "speed", 1.0 }, { "feedback", 0.0 }, { "wow", 0.0 } }; // sync, half a beat = 0.25 s
    const auto x = echo(one, false);
    size_t first = 0;
    while (first < x.size() && std::fabs(x[first]) < 0.02f) ++first;
    CHECK((double) first / 48000 == doctest::Approx(0.25 + 0.05).epsilon(0.25)); // (the clock starts a moment after play)
    CHECK(rms(echo(one, true), 0) < 1e-6);
}

TEST_CASE("Grain Cloud goes on when the recording is frozen")
{
    const Render r = run(ModuleType::graincloud, { { "mix", 1.0 } }, { cable("f", "dsq", "bd", "t", "frz") });
    sane(r);
    CHECK(rms(r.left, 48000) > 0.01);
}

TEST_CASE("Rise Fall: CYCLE runs by itself at RISE + FALL, a trigger runs it once, IN glides")
{
    auto env = [](Params p, std::vector<CableSnapshot> w) { return run(ModuleType::risefall, std::move(p), std::move(w), "out", 2.0).left; };
    CHECK(rms(env({}, {})) < 1e-6); // at rest nothing comes out
    CHECK(rms(env({ { "cycle", true } }, {})) > 0.02);
    CHECK(rms(env({}, { cable("g", "dsq", "bd", "t", "trig") })) > 0.02);
    const auto slow = env({ { "rise", 1.0 }, { "fall", 1.0 } }, { cable("s", "lfo", "out", "t", "slew") }), fast = env({ { "rise", 0.001 }, { "fall", 0.001 } }, { cable("s", "lfo", "out", "t", "slew") });
    CHECK(rms(slow) < rms(fast));
}

TEST_CASE("Wave Shelf stays in tune and free of aliasing at the top")
{
    PatchSnapshot s;
    s.bpm = 120;
    s.modules = { mod("t", ModuleType::waveshelf, { { "coarse", 24.0 }, { "wavepos", 1.0 } }), outputModule() }; // a square two octaves over C4
    s.cables = { cable("b", "t", "out", "out", "in") };
    const auto x = renderLive(s, 1.5, 9, 256).left;
    const double f = 440 * std::pow(2, (84 - 69) / 12.0);
    CHECK(tone(x, f) > 0.1);
    CHECK(tone(x, f * 3) > 0.02);
    CHECK(tone(x, 48000 - f * 23) < 0.004 * tone(x, f)); // where the 23rd partial would fold back to
}
