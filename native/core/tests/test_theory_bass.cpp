// Theory mirror + bass module. Reference tables in gen_ts_tables.h are generated from the TS spec.
#include "Denormals.h"
#include "TestUtil.h"
#include "gen_ts_tables.h"
#include "modules/Bass.h"
#include "modules/NoteRuntime.h"
#include "phase/Semantics.h"
#include "phase/Theory.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstring>

using namespace phase;
using namespace phase::test;

namespace
{
bool hasBadSamples(const std::vector<float>& x)
{
    for (float v : x)
        if (!std::isfinite(v) || std::fpclassify(v) == FP_SUBNORMAL) return true;
    return false;
}

std::vector<int> bassDeg() { return std::vector<int>(std::begin(gen::kBassDeg), std::end(gen::kBassDeg)); }
std::vector<int> bassOct() { return std::vector<int>(std::begin(gen::kBassOct), std::end(gen::kBassOct)); }

struct MockHost final : ModuleHost
{
    double t = 0;
    int notes = 0;
    void activity(uint32_t, double, float) noexcept override {}
    void note(uint32_t, double, uint8_t, float, float) noexcept override { ++notes; }
    double sampleRate() const noexcept override { return 48000; }
    double now() const noexcept override { return t; }
};

/** Renders BassState directly (no engine) for `seconds`; `events(state, time)` is called per chunk. */
template <class F>
std::vector<float> renderState(BassState& st, const BassParams& p, double seconds, F&& events)
{
    DenormalGuard guard; // as Engine::process
    TimeGrid grid;
    std::vector<float> out;
    float buf[kChunk];
    const auto total = (int64_t) (seconds * grid.sr);
    for (int64_t f = 0; f < total; f += kChunk)
    {
        events(st, grid.at(f));
        st.render(p, buf, kChunk, grid, f);
        out.insert(out.end(), buf, buf + kChunk);
    }
    return out;
}

/** Mean frequency from rising zero crossings in [a, b) seconds. */
double zcFreq(const std::vector<float>& x, double a, double b, double sr = 48000)
{
    const auto i0 = (size_t) (a * sr), i1 = std::min(x.size(), (size_t) (b * sr));
    double first = -1, last = -1;
    int n = 0;
    for (size_t i = i0 + 1; i < i1; ++i)
        if (x[i - 1] < 0 && x[i] >= 0)
        {
            const double frac = x[i - 1] / (double) (x[i - 1] - x[i]);
            const double pos = (double) (i - 1) + frac;
            if (first < 0) first = pos;
            else ++n;
            last = pos;
        }
    return n > 0 ? n * sr / (last - first) : 0;
}

BassParams cleanParams()
{
    BassParams p;
    p.wave = dsp::Osc::Wave::sine;
    p.sub = 0;
    p.envAmt = 0;
    p.cutoff = 8000;
    p.res = 0;
    p.drive = 0; // no curve: identity shaper
    p.level = 1;
    p.glide = 0.2;
    return p;
}
} // namespace

TEST_CASE("Theory: degreeToMidi / degreeToSemis / midiToDegree / scaleLength / midiToHz / chordRootAt match TS")
{
    for (const auto& c : gen::kDegCases)
    {
        const Scale& s = scaleById(c.scale);
        INFO(c.scale << " key " << c.key << " deg " << c.degree << " oct " << c.octave);
        CHECK(degreeToMidi(c.key, s, c.degree, c.octave) == c.midi);
        CHECK(degreeToSemis(s, c.degree) == c.semis);
        CHECK(midiToDegree(c.key, s, c.midi + (c.degree & 1), c.octave) == c.back);
    }
    for (const auto& c : gen::kLenCases) CHECK(scaleLength(scaleById(c.scale)) == c.n);
    for (const auto& h : gen::kHz) CHECK(midiToHz(h[0]) == doctest::Approx(h[1]).epsilon(1e-14));
    const std::vector<int> prog { 0, 5, 3, 4 };
    for (const auto& r : gen::kRoots) CHECK(chordRootAt(prog, r[0], r[1]) == r[2]);
}

TEST_CASE("NoteRuntime.evolve: same Rng stream -> identical result to the TS NoteRuntime")
{
    StepPattern base;
    base.length = 16;
    for (int i = 0; i < 16; ++i)
    {
        const auto& e = gen::kEvolveBase[i];
        base.steps[(size_t) i] = Step { (float) e.w, e.deg, e.oct, e.len, e.acc, e.slide };
    }
    struct Case { unsigned seed; double amt; const gen::EvStep* want; double next; };
    const Case cases[] = { { gen::kEvolveSeedA, gen::kEvolveAmtA, gen::kEvolveA, gen::kEvolveNextA },
                           { gen::kEvolveSeedB, gen::kEvolveAmtB, gen::kEvolveB, gen::kEvolveNextB },
                           { gen::kEvolveSeedC, gen::kEvolveAmtC, gen::kEvolveC, gen::kEvolveNextC } };
    for (const Case& c : cases)
    {
        Rng rng(c.seed);
        NoteRuntime rt;
        rt.reset(base);
        for (int k = 0; k < 40; ++k) rt.evolve(c.amt, base, rng);
        for (int i = 0; i < 16; ++i)
        {
            const Step& s = rt.step(i);
            INFO("seed " << c.seed << " step " << i);
            CHECK(s.w == doctest::Approx(c.want[i].w).epsilon(1e-6));
            CHECK(s.deg == c.want[i].deg);
            CHECK(s.oct == c.want[i].oct);
            CHECK(s.len == c.want[i].len);
            CHECK(s.acc == c.want[i].acc);
            CHECK(s.slide == c.want[i].slide);
        }
        CHECK(rng.next() == c.next); // same number of draws
    }
    // amount 0: no draws, no change
    Rng rng(1);
    NoteRuntime rt;
    rt.reset(base);
    rt.evolve(0, base, rng);
    CHECK(rng.next() == Rng(1).next());
}

TEST_CASE("Bass: MIDI notes through key/scale/chordRootAt match TS; NoteOut on the grid at groove 0")
{
    for (const auto& c : gen::kBassCases)
    {
        PatchSnapshot s = bassPatch(notePattern(bassDeg(), bassOct()));
        s.key = c.key;
        s.scale = c.scale;
        s.progression.assign(c.prog, c.prog + c.progN);
        s.barsPerChord = c.bpc;
        setParam(s.modules[1], "octave", (double) c.octave);
        const double dur = stepDur(128);
        const Render r = renderLive(s, 64 * dur + 0.1, 4);
        const auto& notes = r.notes; // only the bass emits notes
        INFO("scale " << std::string(c.scale));
        REQUIRE(notes.size() >= 64);
        for (int g = 0; g < 64; ++g)
        {
            CHECK(notes[(size_t) g].note.midi == c.midi[g]);
            const double T = r.startTime + g * dur;
            CHECK(std::llabs(notes[(size_t) g].frame - std::llround(T * r.sr)) <= 1);
            CHECK(notes[(size_t) g].note.durationSec == doctest::Approx(dur * 0.85).epsilon(1e-6));
            CHECK(notes[(size_t) g].note.velocity == doctest::Approx(0.72).epsilon(1e-6));
        }
    }
}

TEST_CASE("Bass: audio onsets follow the grid; renders, no NaN/denormals; block-size independent; seeds")
{
    NotePattern p = notePattern({ 0, 0, 3, 0, 5, 0, 7, 3 }, {}, 1);
    for (int i = 1; i < 8; i += 2) p.steps[(size_t) i].w = 0; // 8th notes: gaps between notes
    PatchSnapshot s = bassPatch(p);
    const Render a = renderLive(s, 4.0, 9, 256);
    CHECK_FALSE(hasBadSamples(a.left));
    CHECK(rms(a.left, 0, a.left.size()) > 0.02);
    // first onset after each grid time, within 2 ms (4 ms attack ramp + 15-sample oversampler latency)
    const double dur = stepDur(128);
    for (int g = 0; g < 24; g += 2)
    {
        const double T = a.startTime + g * dur;
        size_t i = (size_t) ((T - 0.003) * a.sr);
        CHECK(std::fabs(a.left[i]) < 0.02f); // previous note has been released
        while (std::fabs(a.left[i]) < 0.01f) ++i;
        CHECK(std::fabs((double) i / a.sr - (T + dsp::Oversampler2x::kChromium2x / a.sr)) <= 0.002); // bass shaper: 128 frames as Chromium
    }
    const Render b = renderLive(s, 4.0, 9, 64);
    const Render c = renderLive(s, 4.0, 9, 333);
    REQUIRE(a.left.size() <= b.left.size());
    CHECK(std::memcmp(a.left.data(), b.left.data(), a.left.size() * sizeof(float)) == 0);
    const size_t m = std::min(a.left.size(), c.left.size());
    CHECK(std::memcmp(a.left.data(), c.left.data(), m * sizeof(float)) == 0);

    // evolve deterministic per seed (variation 1), different seed differs
    PatchSnapshot v = bassPatch(notePattern(bassDeg(), bassOct()), 0.7, 0.5, 1.0);
    const Render v1 = renderLive(v, 8.0, 21), v2 = renderLive(v, 8.0, 21), v3 = renderLive(v, 8.0, 22);
    CHECK(v1.left == v2.left);
    auto seq = [](const Render& r) {
        std::vector<int> x;
        for (const auto& n : r.notes) x.push_back(n.note.midi * 100000 + (int) (n.frame % 100000));
        return x;
    };
    CHECK(seq(v1) == seq(v2));
    CHECK(seq(v1) != seq(v3));
    CHECK(v1.left != v3.left);
}

TEST_CASE("Bass: glide/slide moves pitch continuously; a non-slide note jumps")
{
    for (bool slide : { true, false })
    {
        BassParams p = cleanParams();
        BassState st(2);
        st.adopt(p, 0);
        MockHost host;
        int voicesAt035 = -1;
        const auto x = renderState(st, p, 0.75, [&](BassState& s, double now) {
            if (voicesAt035 < 0 && now >= 0.35) voicesAt035 = s.activeVoices();
            host.t = now;
            if (now <= 0.05 && now + kChunk / 48000.0 > 0.05) s.play(p, 0.05, 45, 1, 0.25, slide, false, now); // A2 110 Hz
            if (now <= 0.3 && now + kChunk / 48000.0 > 0.3) s.play(p, 0.3, 57, 1, 0.4, false, false, now);    // A3 220 Hz
        });
        CHECK_FALSE(hasBadSamples(x));
        const double f0 = zcFreq(x, 0.15, 0.29);
        const double f1 = zcFreq(x, 0.31, 0.34);
        const double f2 = zcFreq(x, 0.34, 0.38);
        const double f3 = zcFreq(x, 0.6, 0.69);
        CHECK(f0 == doctest::Approx(110).epsilon(0.01));
        CHECK(f3 == doctest::Approx(220).epsilon(0.01));
        if (slide)
        {
            // tc = glide / 3 = 67 ms: pitch is in between and still rising shortly after the slide starts
            CHECK(f1 > 120);
            CHECK(f1 < 175);
            CHECK(f2 > f1);
            CHECK(f2 < 205);
            CHECK(voicesAt035 == 1); // one voice, retargeted
        }
        else
        {
            CHECK(f1 == doctest::Approx(220).epsilon(0.02));
            CHECK(f2 == doctest::Approx(220).epsilon(0.01));
        }
    }
}

TEST_CASE("Bass: accent raises level and filter brightness")
{
    auto run = [](double vel, bool accent) {
        BassParams p;
        p.cutoff = 300;
        p.envAmt = 0.5;
        p.decay = 0.3;
        p.drive = 0;
        BassState st(2);
        st.adopt(p, 0);
        const auto x = renderState(st, p, 0.25, [&](BassState& s, double now) {
            if (now == 0) s.play(p, 0.01, 45, vel, 0.2, false, accent, now);
        });
        double peak = 0, e = 0, d = 0;
        for (size_t i = 1; i < x.size(); ++i)
        {
            peak = std::max(peak, (double) std::fabs(x[i]));
            e += (double) x[i] * x[i];
            d += (double) (x[i] - x[i - 1]) * (x[i] - x[i - 1]);
        }
        return std::pair<double, double> { peak, std::sqrt(d / e) }; // brightness proxy
    };
    const auto plain = run(0.72, false), acc = run(1, true), accSameVel = run(0.72, true);
    CHECK(acc.first > plain.first * 1.2);
    CHECK(accSameVel.second > plain.second * 1.05); // envelope amount x1.5 opens the filter further
}

TEST_CASE("Bass: song-muted part is silent; note input cabled -> no self-sequencing; WAV bass + drums")
{
    PatchSnapshot s = bassPatch(notePattern(bassDeg(), bassOct()));
    s.song.enabled = true;
    s.song.parts = { { "a", "A", 1, {} }, { "b", "B", 1, { "bas" } } };
    const Render r = renderLive(s, 4 * 16 * stepDur(128), 2);
    const double bar = 16 * stepDur(128);
    const auto at = [&](double t) { return (size_t) ((r.startTime + t) * r.sr); };
    CHECK(rms(r.left, at(0.1), at(bar - 0.02)) > 0.02);
    CHECK(rms(r.left, at(bar + 0.01), at(2 * bar - 0.02)) < 1e-4);
    CHECK(rms(r.left, at(2 * bar + 0.05), at(3 * bar - 0.02)) > 0.02);

    PatchSnapshot n = bassPatch(notePattern(bassDeg()));
    n.modules.push_back(bassModule(notePattern({ 0 }), "b2"));
    n.cables.push_back(cable("c3", "b2", "nout", "bas", "note"));
    const Render rn = renderLive(n, 1.0, 2);
    CHECK(rn.notes.empty());
    CHECK(rms(rn.left, 0, rn.left.size()) == 0);

    // listenable: 8 bars bass + drums, with slides, accents and some evolution
    NotePattern bp = notePattern({ 0, 0, 7, 0, 3, 0, 5, 7, 0, 0, 10, 0, 3, 5, 0, -2 }, { 0, 0, 0, 0, 0, 0, 0, 1 });
    const float w[16] = { 0, 0, 1, 0.4f, 0, 0, 1, 0.6f, 0, 0, 1, 0.3f, 0, 0.5f, 1, 0.7f };
    for (int i = 0; i < 16; ++i)
    {
        bp.steps[(size_t) i].w = w[i];
        bp.steps[(size_t) i].acc = i % 4 == 2;
        bp.steps[(size_t) i].slide = i == 6 || i == 13;
    }
    PatchSnapshot full = basicPatch(fourOnFloor(), 0.7, 0.2, 0.3);
    full.modules.push_back(bassModule(bp, "bas", 0.7, 0.15, 0.3));
    full.cables.push_back(cable("c3", "clk", "out", "bas", "clk"));
    full.cables.push_back(cable("c4", "bas", "out", "out", "in"));
    full.progression = { 0, 5, 3, 4 };
    full.barsPerChord = 2;
    full.groove = 0.4;
    const Render fr = renderLive(full, 8 * bar + 0.5, 7);
    CHECK_FALSE(hasBadSamples(fr.left));
    CHECK(writeWav16(outPath("bass_drums_8bars.wav"), fr.left, fr.right, 48000));
}
