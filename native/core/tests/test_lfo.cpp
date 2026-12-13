// LFO module + mod-cable routing (port of LfoModule in src/engine/modules/control.ts and the `cut` / `pitch`
// inputs of bass / lead / pad). kLfoCases in gen_ts_tables.h are recorded from the real LfoModule.
#include "TestUtil.h"
#include "gen_ts_tables.h"
#include "modules/Lfo.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstring>
#include <numbers>
#include <string>

using namespace phase;
using namespace phase::test;

namespace
{
struct MockHost final : ModuleHost
{
    std::vector<std::pair<double, float>> act;
    void activity(uint32_t, double time, float v) noexcept override { act.emplace_back(time, v); }
    void note(uint32_t, double, uint8_t, float, float) noexcept override {}
    double sampleRate() const noexcept override { return 48000; }
    double now() const noexcept override { return 0; }
};

TimeGrid grid48()
{
    TimeGrid g;
    g.sr = 48000;
    g.invSr = 1.0 / 48000;
    return g;
}

/** Renders an LfoState chunk by chunk (kChunk frames), appending to `out`. */
struct LfoRig
{
    TimeGrid grid = grid48();
    LfoState st { 7 };
    std::vector<float> out;
    int64_t frame = 0;
    void renderUntil(double t)
    {
        float buf[kChunk];
        while (grid.at(frame) < t)
        {
            st.render(buf, kChunk, grid, frame);
            out.insert(out.end(), buf, buf + kChunk);
            frame += kChunk;
        }
    }
    int64_t firstFrameAt(double t) const
    {
        auto f = (int64_t) std::max(0.0, std::ceil(t * grid.sr) - 2);
        while (grid.at(f) < t) ++f;
        return f;
    }
};

const char* typeOf(LfoParams::Shape s)
{
    switch (s)
    {
        case LfoParams::Shape::sine: return "sine";
        case LfoParams::Shape::triangle: return "triangle";
        case LfoParams::Shape::square: return "square";
        case LfoParams::Shape::sawtooth: return "sawtooth";
        default: return "";
    }
}

/** Web Audio's built-in waveforms (sine-phase: 0 at phase 0 except square). */
double ideal(LfoParams::Shape s, double ph)
{
    switch (s)
    {
        case LfoParams::Shape::sine: return std::sin(2 * std::numbers::pi * ph);
        case LfoParams::Shape::triangle: return ph < 0.25 ? 4 * ph : ph < 0.75 ? 2 - 4 * ph : 4 * ph - 4;
        case LfoParams::Shape::square: return ph < 0.5 ? 1 : -1;
        default: return ph < 0.5 ? 2 * ph : 2 * ph - 2;
    }
}

ModuleSnapshot lfoModule(const std::string& shape, const std::string& rate, double depth, const std::string& id = "lfo")
{
    ModuleSnapshot m;
    m.id = id;
    m.type = ModuleType::lfo;
    m.params = { { "shape", shape }, { "rate", rate }, { "depth", depth } };
    return m;
}

ModuleSnapshot padModule(const std::string& id = "pad")
{
    ModuleSnapshot m;
    m.id = id;
    m.type = ModuleType::pad;
    m.params = { { "movement", std::string("sustain") }, { "voicing", std::string("seventh") }, { "wave", std::string("saw") },
                 { "octave", 3.0 }, { "detune", 12.0 }, { "attack", 0.05 }, { "release", 1.5 }, { "cutoff", 1400.0 },
                 { "res", 1.0 }, { "chorus", 0.0 }, { "space", 0.0 }, { "level", 0.45 } };
    return m;
}

/** clock -> <src> -> output, plus an LFO (always present, so handles / seeds match) cabled into `ports`. */
PatchSnapshot modPatch(const ModuleSnapshot& src, const ModuleSnapshot& lfo, const std::vector<std::string>& ports)
{
    PatchSnapshot s;
    s.bpm = 128;
    s.progression = { 0 };
    s.modules = { clockModule(), src, outputModule(), lfo };
    s.cables = { cable("c1", "clk", "out", src.id, "clk"), cable("c2", src.id, "out", "out", "in") };
    for (const auto& p : ports) s.cables.push_back(cable("m" + p, lfo.id, "out", src.id, p));
    return s;
}

double brightness(const std::vector<float>& x, size_t a, size_t b)
{
    double d = 0, e = 0;
    for (size_t i = a + 1; i < b && i < x.size(); ++i)
    {
        const double dx = (double) x[i] - x[i - 1];
        d += dx * dx;
        e += (double) x[i] * x[i];
    }
    return e > 0 ? std::sqrt(d / e) : 0;
}

/** Pearson correlation of per-beat brightness with the (sine) LFO value at each beat's centre. */
double brightnessLfoCorrelation(const Render& r, double bpm, double rateBeats)
{
    const double beat = 60 / bpm, f = bpm / 60 / rateBeats;
    std::vector<double> b, l;
    for (int k = 1;; ++k) // skip the first beat (attack)
    {
        const double t0 = r.startTime + k * beat;
        const auto a = (size_t) (t0 * r.sr), e = (size_t) ((t0 + beat) * r.sr);
        if (e > r.left.size()) break;
        b.push_back(brightness(r.left, a, e));
        l.push_back(std::sin(2 * std::numbers::pi * (t0 + beat / 2 - r.startTime) * f));
    }
    const size_t n = b.size();
    double mb = 0, ml = 0;
    const double dn = (double) n;
    for (size_t i = 0; i < n; ++i) mb += b[i] / dn, ml += l[i] / dn;
    double sbl = 0, sbb = 0, sll = 0;
    for (size_t i = 0; i < n; ++i)
    {
        sbl += (b[i] - mb) * (l[i] - ml);
        sbb += (b[i] - mb) * (b[i] - mb);
        sll += (l[i] - ml) * (l[i] - ml);
    }
    return sbb > 0 && sll > 0 ? sbl / std::sqrt(sbb * sll) : 0;
}

/** Engine render with `idle` seconds stopped before play() (lets the LFO depth glide settle). */
std::vector<float> renderIdleThenPlay(const PatchSnapshot& s, double idle, double seconds, int block = 256)
{
    Engine e;
    e.prepare(48000, block);
    e.seed(5);
    e.setSnapshot(s);
    std::vector<float> l((size_t) block), r((size_t) block), all;
    float* out[2] = { l.data(), r.data() };
    NoteBlock nb { nullptr, 0, 0 };
    const auto idleFrames = (int64_t) (idle * 48000), total = (int64_t) ((idle + seconds) * 48000);
    for (int64_t pos = 0; pos < total; pos += block)
    {
        if (pos == idleFrames / block * block) e.play();
        e.process(out, 2, block, nb);
        if (pos >= idleFrames) all.insert(all.end(), l.begin(), l.end());
        e.drainActivity([](const ActivityOut&) {});
        e.collectGarbage();
    }
    return all;
}
} // namespace

TEST_CASE("LFO: shape, frequency, period steps and S&H values match the TS LfoModule (kLfoCases)")
{
    for (const auto& c : gen::kLfoCases)
    {
        const std::string name = std::string(c.shape) + " rate " + c.rate + " bpm " + std::to_string(c.bpm);
        CAPTURE(name);
        LfoParams p;
        p.shape = LfoParams::shapeOf(c.shape);
        p.rate = std::stod(c.rate);
        p.depth = 1;
        CHECK(std::string(typeOf(p.shape)) == c.type);
        if (p.shape != LfoParams::Shape::random)
        {
            CHECK(p.freq(c.bpm) == c.freq);       // exact: same expression
            CHECK(p.freq(c.bpm2) == c.glide);     // onGlobal glide target
            CHECK(c.glideTc == 0.05);
        }

        LfoRig rig;
        rig.st.seed(c.seed);
        MockHost host;
        rig.st.adopt(p, c.bpm, 0.5); // currentTime 0.5 in the recorder
        rig.st.start(p, c.bpm, 1);
        const double d16 = 60 / c.bpm / 4;
        std::vector<int> act;
        std::vector<double> shTimes;
        for (int g = 0; g < 64; ++g)
        {
            const double t = 1 + g * d16;
            rig.renderUntil(t - 0.02); // schedule ~20 ms ahead, as the engine does
            const size_t before = host.act.size();
            rig.st.onStep(p, Tick { g, g, t, d16 }, host);
            if (host.act.size() > before)
            {
                act.push_back(g);
                CHECK(host.act.back().first == t);
                if (p.shape == LfoParams::Shape::random) shTimes.push_back(t);
            }
        }
        rig.renderUntil(1 + 64 * d16 + 0.1);
        REQUIRE((int) act.size() == c.nAct);
        for (int k = 0; k < c.nAct; ++k) CHECK(act[(size_t) k] == c.act[k]);
        REQUIRE((int) shTimes.size() == c.nSh);
        for (int k = 0; k < c.nSh; ++k)
        {
            CHECK(shTimes[(size_t) k] == c.sh[k][1]);
            // value just before the next S&H event: the 4 ms setTargetAtTime has settled on the TS value
            const double tNext = k + 1 < c.nSh ? c.sh[k + 1][1] : c.sh[k][1] + std::max(1.0, std::floor(p.rate * 4 + 0.5)) * d16;
            const int64_t f = std::min(rig.firstFrameAt(tNext), (int64_t) rig.out.size()) - 1; // rate > 64 steps: end of render
            CAPTURE(k);
            CHECK(rig.out[(size_t) f] == doctest::Approx(c.sh[k][0]).epsilon(1e-5));
        }
    }
}

TEST_CASE("LFO waveforms: Web Audio shapes, phase 0 on the play start, tempo-synced period exact")
{
    using S = LfoParams::Shape;
    for (S shape : { S::sine, S::triangle, S::sawtooth, S::square })
        for (const char* rate : { "0.25", "1", "4", "16" })
            for (double bpm : { 90.0, 128.0, 174.0 })
            {
                CAPTURE(typeOf(shape));
                CAPTURE(rate);
                CAPTURE(bpm);
                LfoParams p;
                p.shape = shape;
                p.rate = std::stod(rate);
                p.depth = 1; // gain glides 1 -> 1: exactly 1
                LfoRig rig;
                rig.st.adopt(p, bpm, 0);     // free-running from 0 ...
                rig.st.start(p, bpm, 0.3);   // ... restarted (phase 0) on the downbeat at 0.3
                const double f = bpm / 60 / p.rate;
                const double end = 0.3 + 1.25 / f;
                rig.renderUntil(end);
                // before the restart: the first source, started at 0
                CHECK(rig.out[100] == doctest::Approx(ideal(shape, std::fmod(100 * f / 48000, 1.0))).epsilon(1e-5));
                const int64_t k0 = rig.firstFrameAt(0.3);
                const double inc = f / 48000;
                int checked = 0;
                double maxErr = 0;
                const int64_t kEnd = rig.firstFrameAt(end);
                for (int64_t k = k0; k < kEnd; ++k)
                {
                    const double ph = std::fmod((double) (k - k0) * inc, 1.0);
                    if (shape == S::square || shape == S::sawtooth) // PolyBLEP smooths +-1 sample at the jumps
                    {
                        const double dj = std::min({ std::fabs(ph - 0.5), ph, 1 - ph });
                        if (dj < 2 * inc) continue;
                    }
                    maxErr = std::max(maxErr, std::fabs(rig.out[(size_t) k] - ideal(shape, ph)));
                    ++checked;
                }
                CHECK(checked > 1000);
                CHECK(maxErr < 2e-5);
                // one full period later the waveform is back at phase 0 (period = rate beats exactly)
                const int64_t kp = k0 + (int64_t) std::llround(48000 / f);
                CHECK(rig.out[(size_t) kp + 3] == doctest::Approx(rig.out[(size_t) k0 + 3]).epsilon(1e-3));
            }
}

TEST_CASE("LFO: BPM / rate change glides the frequency (tc 50 ms) with a continuous phase")
{
    LfoParams p;
    p.rate = 0.25; // 1/16: 8.533 Hz at 128 BPM
    p.depth = 1;
    LfoRig rig;
    rig.st.adopt(p, 128, 0);
    rig.renderUntil(1.0);
    rig.st.adopt(p, 160, rig.grid.at(rig.frame)); // Engine.update: onGlobal
    const int64_t kc = rig.frame;
    rig.renderUntil(2.5);
    double maxStep = 0;
    for (int64_t k = kc - 50; k < kc + 50; ++k) maxStep = std::max(maxStep, (double) std::fabs(rig.out[(size_t) k + 1] - rig.out[(size_t) k]));
    CHECK(maxStep < 2 * std::numbers::pi * 10.7 / 48000 * 1.01); // no phase jump (max sine slope)
    // after ~10 time constants: zero crossings spaced at the new frequency
    std::vector<int64_t> up;
    for (int64_t k = rig.firstFrameAt(1.6); k < (int64_t) rig.out.size() - 1; ++k)
        if (rig.out[(size_t) k] < 0 && rig.out[(size_t) k + 1] >= 0) up.push_back(k);
    REQUIRE(up.size() >= 3);
    const double period = (double) (up.back() - up.front()) / (double) (up.size() - 1) / 48000;
    CHECK(1 / period == doctest::Approx(160.0 / 60 / 0.25).epsilon(1e-3));
}

TEST_CASE("LFO S&H: one held value per period, deterministic per seed")
{
    LfoParams p;
    p.shape = LfoParams::Shape::random;
    p.rate = 1; // a quarter note: every 4 steps
    p.depth = 1;
    auto run = [&](uint32_t seed) {
        LfoRig rig;
        rig.st.seed(seed);
        MockHost host;
        rig.st.adopt(p, 120, 0);
        rig.st.start(p, 120, 0.1);
        for (int g = 0; g < 64; ++g)
        {
            const double t = 0.1 + g * 0.125;
            rig.renderUntil(t - 0.02);
            rig.st.onStep(p, Tick { g, g, t, 0.125 }, host);
        }
        rig.renderUntil(8.2);
        CHECK(host.act.size() == 16);
        std::vector<float> held; // value at the end of each period
        for (int k = 1; k <= 16; ++k) held.push_back(rig.out[(size_t) rig.firstFrameAt(0.1 + k * 0.5) - 1]);
        return std::make_pair(rig.out, held);
    };
    const auto a = run(42), b = run(42), c = run(43);
    CHECK(a.first == b.first);
    CHECK(a.first != c.first);
    for (size_t k = 1; k < a.second.size(); ++k) CHECK(a.second[k] != a.second[k - 1]);
    for (float v : a.second) CHECK(std::fabs(v) <= 1.0f);
    // held: flat within a period once the 4 ms glide has settled
    CHECK(a.first[(size_t) (0.1 * 48000 + 0.2 * 48000)] == doctest::Approx(a.first[(size_t) (0.1 * 48000 + 0.45 * 48000)]).epsilon(1e-6));
}

TEST_CASE("LFO -> cut: bass / lead / pad brightness follows the LFO cycle")
{
    const ModuleSnapshot lfo = lfoModule("sine", "16", 1.0); // 16 beats per cycle, full depth (+-2 octaves)
    NotePattern flat = notePattern(std::vector<int>(16, 0));
    ModuleSnapshot lead = leadModule(flat, "led", "melody");
    setParam(lead, "modDepth", 0.0); // the lead's own LFO would mask the effect
    const ModuleSnapshot srcs[] = { bassModule(flat), lead, padModule() };
    for (const ModuleSnapshot& src : srcs)
    {
        CAPTURE(src.id);
        const Render mod = renderLive(modPatch(src, lfo, { "cut" }), 15.2);
        const Render dry = renderLive(modPatch(src, lfo, {}), 15.2);
        CHECK(rms(mod.left, 0, mod.left.size()) > 0.01);
        const double cm = brightnessLfoCorrelation(mod, 128, 16), cd = brightnessLfoCorrelation(dry, 128, 16);
        MESSAGE(src.id << ": corr(brightness, lfo) modulated " << cm << ", unpatched " << cd);
        CHECK(cm > 0.8);
        CHECK(std::fabs(cd) < 0.5);
    }
}

TEST_CASE("LFO -> lead pitch: +-1 octave at full depth")
{
    NotePattern flat = notePattern(std::vector<int>(16, 0));
    ModuleSnapshot lead = leadModule(flat, "led", "melody");
    setParam(lead, "modDepth", 0.0);
    setParam(lead, "wave2", std::string("none"));
    setParam(lead, "wave", std::string("sine"));
    const Render r = renderLive(modPatch(lead, lfoModule("square", "4", 1.0), { "pitch" }), 4.0);
    // square LFO: +1 (one octave up) for the first 2 beats of each bar, -1 for the last 2
    auto crossings = [&](double t0, double t1) {
        int n = 0;
        for (auto k = (size_t) (t0 * 48000); k < (size_t) (t1 * 48000); ++k) n += r.left[k] < 0 && r.left[k + 1] >= 0;
        return n;
    };
    const double beat = 60.0 / 128, s = r.startTime;
    const int up = crossings(s + 0.2 * beat, s + 1.8 * beat), down = crossings(s + 2.2 * beat, s + 3.8 * beat);
    MESSAGE("zero crossings up " << up << ", down " << down);
    CHECK((double) up / down == doctest::Approx(4.0).epsilon(0.1));
}

TEST_CASE("LFO at depth 0: patched output is bit-identical to unpatched (after the 1 -> 0 depth glide)")
{
    // GainNode depth starts at 1 and glides to 0 (tc 30 ms), as in Web Audio; 2.5 s stopped lets it reach
    // a level where 2^(cents / 1200) == 1.0 exactly (filters see zero input while stopped).
    PatchSnapshot s;
    s.bpm = 128;
    s.progression = { 0, 5, 3, 4 };
    s.barsPerChord = 1;
    NotePattern pat = notePattern({ 0, 3, -2, 7, 0, 5, 2, 9 });
    s.modules = { clockModule(), bassModule(pat), leadModule(pat), padModule(), outputModule(), lfoModule("sine", "1", 0.0) };
    s.cables = { cable("c1", "clk", "out", "bas", "clk"), cable("c2", "bas", "out", "out", "in"),
                 cable("c3", "clk", "out", "led", "clk"), cable("c4", "led", "out", "out", "in"),
                 cable("c5", "clk", "out", "pad", "clk"), cable("c6", "pad", "out", "out", "in") };
    const std::vector<float> dry = renderIdleThenPlay(s, 2.5, 7.5);
    for (const auto& [m, port] : { std::pair { "bas", "cut" }, { "led", "cut" }, { "led", "pitch" }, { "pad", "cut" } })
        s.cables.push_back(cable(std::string("m") + m + port, "lfo", "out", m, port));
    const std::vector<float> wet = renderIdleThenPlay(s, 2.5, 7.5);
    CHECK(rms(dry, 0, dry.size()) > 0.01);
    REQUIRE(dry.size() == wet.size());
    CHECK(std::memcmp(dry.data(), wet.data(), dry.size() * sizeof(float)) == 0);
}

TEST_CASE("LFO + mod routing: deterministic and block-size independent; seeds change S&H")
{
    NotePattern pat = notePattern({ 0, 3, -2, 7, 0, 5, 2, 9 });
    PatchSnapshot s = modPatch(bassModule(pat), lfoModule("random", "0.5", 0.7), { "cut" });
    s.modules.push_back(lfoModule("triangle", "2", 0.5, "lfo2"));
    s.cables.push_back(cable("m2", "lfo2", "out", "bas", "cut"));  // two LFOs sum into one input
    s.cables.push_back(cable("m3", "lfo2", "out", "bas", "cut"));  // duplicate cable: one connection
    const Render a = renderLive(s, 6, 9, 256), b = renderLive(s, 6, 9, 333), c = renderLive(s, 6, 9, 64);
    CHECK(rms(a.left, 0, a.left.size()) > 0.01);
    auto same = [](const Render& x, const Render& y) { // renders are rounded up to whole blocks
        const size_t m = std::min(x.left.size(), y.left.size());
        return std::memcmp(x.left.data(), y.left.data(), m * sizeof(float)) == 0;
    };
    CHECK(same(a, b));
    CHECK(same(a, c));
    CHECK(same(a, renderLive(s, 6, 9, 256)));
    // only the LFO seed matters for this comparison: the bass pattern has prob 0 / variation 0
    CHECK(!same(a, renderLive(s, 6, 10, 256)));
    int lfoActs = 0;
    for (const auto& id : a.activityIds) lfoActs += id == "lfo";
    CHECK(lfoActs >= 20); // an activity pulse per 1/8 period
}

TEST_CASE("WAV: LFO sweeping the bass cutoff over drums, 8 bars")
{
    NotePattern pat = notePattern({ 0, 0, 7, 0, 3, 0, 5, 0, 0, 0, 7, 0, 10, 0, 5, 3 }, { 0, 0, 0, 1, 0, 0, 0, 1 });
    ModuleSnapshot bass = bassModule(pat);
    setParam(bass, "res", 10.0);
    PatchSnapshot s = modPatch(bass, lfoModule("triangle", "16", 0.8), { "cut" });
    s.modules.push_back(drumsModule(fourOnFloor()));
    s.cables.push_back(cable("d1", "clk", "out", "drm", "clk"));
    s.cables.push_back(cable("d2", "drm", "out", "out", "in"));
    const Render r = renderLive(s, 8 * 4 * 60.0 / 128 + 0.5, 4);
    CHECK(rms(r.left, 0, r.left.size()) > 0.02);
    CHECK(writeWav16(outPath("lfo_bass_cutoff_drums_8bars.wav"), r.left, r.right, 48000));
}
