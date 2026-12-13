// Lead synth. Note tables in gen_ts_tables.h come from running the real TS LeadModule.onClock.
#include "Denormals.h"
#include "TestUtil.h"
#include "gen_ts_tables.h"
#include "modules/Lead.h"
#include "phase/Semantics.h"
#include "phase/Theory.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

using namespace phase;
using namespace phase::test;

namespace
{
bool badSamples(const std::vector<float>& x)
{
    for (float v : x)
        if (!std::isfinite(v) || std::fpclassify(v) == FP_SUBNORMAL) return true;
    return false;
}

struct RecHost final : ModuleHost
{
    struct N { double time; int midi; double vel, dur; };
    double t = 0;
    std::vector<N> notes;
    void activity(uint32_t, double, float) noexcept override {}
    void note(uint32_t, double time, uint8_t midi, float vel, float dur) noexcept override { notes.push_back({ time, midi, vel, dur }); }
    double sampleRate() const noexcept override { return 48000; }
    double now() const noexcept override { return t; }
};

/** Clean single-voice params: sine, no osc B, no detune / LFO / filter envelope, level 1. */
LeadParams cleanParams()
{
    LeadParams p;
    p.wave = dsp::Osc::Wave::sine;
    p.hasWave2 = false;
    p.detune = 0;
    p.modDepth = 0;
    p.envAmt = 0;
    p.cutoff = 12000;
    p.res = 0;
    p.level = 1;
    return p;
}

/** Renders a LeadState directly; `events(state, now)` runs once per chunk. */
template <class F>
std::vector<float> renderState(LeadState& st, const LeadParams& p, double seconds, F&& events)
{
    DenormalGuard guard;
    TimeGrid grid;
    std::vector<float> out;
    float buf[kChunk];
    for (int64_t f = 0; f < (int64_t) (seconds * grid.sr); f += kChunk)
    {
        events(st, grid.at(f));
        st.render(p, buf, kChunk, grid, f);
        out.insert(out.end(), buf, buf + kChunk);
    }
    return out;
}

double peakAround(const std::vector<float>& x, double t, double win = 0.004, double sr = 48000)
{
    double m = 0;
    for (size_t i = (size_t) ((t - win / 2) * sr); i < (size_t) ((t + win / 2) * sr) && i < x.size(); ++i)
        m = std::max(m, (double) std::fabs(x[i]));
    return m;
}

double brightness(const std::vector<float>& x, size_t a, size_t b)
{
    double e = 0, d = 0;
    for (size_t i = a + 1; i < b; ++i)
    {
        e += (double) x[i] * x[i];
        d += (double) (x[i] - x[i - 1]) * (x[i] - x[i - 1]);
    }
    return std::sqrt(d / e);
}
} // namespace

TEST_CASE("Lead: notes per mode (melody/cell/riff/stab/arp up/down/updown/random) match the TS LeadModule")
{
    for (const gen::LeadCase* c : gen::kLeadCases)
    {
        LeadParams p;
        const std::string mode = c->mode, dir = c->arpDir;
        p.mode = mode == "arp" ? LeadParams::Mode::arp : mode == "stab" ? LeadParams::Mode::stab : LeadParams::Mode::melody;
        p.arpDir = dir == "down" ? LeadParams::ArpDir::down : dir == "updown" ? LeadParams::ArpDir::updown
                 : dir == "random" ? LeadParams::ArpDir::random : LeadParams::ArpDir::up;
        p.octave = c->octave;
        p.density = c->density;
        p.prob = c->prob;
        p.variation = c->variation;
        p.pattern.length = 16;
        for (int i = 0; i < 16; ++i)
        {
            const auto& e = c->steps[i];
            p.pattern.steps[(size_t) i] = Step { (float) e.w, e.deg, e.oct, e.len, e.acc, e.slide };
        }
        p.patternRev = 1;
        Harmony h;
        h.key = c->key;
        h.scale = &scaleById(c->scale);
        h.progression.assign(c->prog, c->prog + c->progN);
        h.barsPerChord = c->bpc;
        LeadState st(2);
        st.seed(c->seed);
        st.adopt(p, 0);
        RecHost host;
        const double dur = stepDur(128);
        for (int k = 0; k < 64; ++k)
        {
            host.t = 1 + k * dur - 0.02;
            st.onClock(p, h, Tick { k, k, 1 + k * dur, dur }, c->groove, host);
        }
        INFO("case " << c->name);
        REQUIRE(host.notes.size() == (size_t) c->nNotes);
        for (int i = 0; i < c->nNotes; ++i)
        {
            const auto& w = c->notes[i];
            const auto& g = host.notes[(size_t) i];
            INFO("note " << i << " tick " << w.tick);
            CHECK(g.midi == w.midi);
            CHECK(g.time == doctest::Approx(w.time).epsilon(1e-12));
            CHECK(g.vel == doctest::Approx(w.vel).epsilon(1e-6));
            CHECK(g.dur == doctest::Approx(w.dur).epsilon(1e-6));
        }
    }
}

TEST_CASE("Lead: engine NoteOut on the grid at groove 0; audio onsets on the grid; song mute; note cable")
{
    NotePattern np = notePattern({ 0, 2, 4, 7, 4, 2, 0, -1 });
    PatchSnapshot s = leadPatch(np);
    const double dur = stepDur(128);
    const Render r = renderLive(s, 32 * dur + 0.1, 4);
    REQUIRE(r.notes.size() >= 32);
    for (int g = 0; g < 32; ++g)
    {
        const auto& n = r.notes[(size_t) g];
        CHECK(std::llabs(n.frame - std::llround((r.startTime + g * dur) * r.sr)) <= 1);
        CHECK(n.note.velocity == doctest::Approx(0.8).epsilon(1e-6));
        CHECK(n.note.durationSec == doctest::Approx(dur * 0.9).epsilon(1e-6));
    }
    CHECK(r.notes[0].note.midi == (int) degreeToMidi(9, scaleById("minor"), 0, 4)); // default A minor
    int acts = 0;
    for (const auto& id : r.activityIds) acts += id == "led";
    CHECK(acts >= 32);

    // 8th notes with a short release: silence before each onset, sound within 3 ms after it
    NotePattern gp = notePattern({ 0, 0, 4, 0, 2, 0, 7, 0 });
    for (int i = 1; i < 8; i += 2) gp.steps[(size_t) i].w = 0;
    PatchSnapshot o = leadPatch(gp);
    setParam(o.modules[1], "release", 0.01);
    setParam(o.modules[1], "modDepth", 0.0);
    const Render ro = renderLive(o, 4.0, 4);
    CHECK_FALSE(badSamples(ro.left));
    for (int g = 0; g < 24; g += 2)
    {
        const double T = ro.startTime + g * dur;
        size_t i = (size_t) ((T - 0.002) * ro.sr);
        CHECK(std::fabs(ro.left[i]) < 1e-3f);
        while (std::fabs(ro.left[i]) < 0.005f) ++i;
        CHECK(std::fabs((double) i / ro.sr - T) <= 0.003);
    }

    PatchSnapshot m = leadPatch(notePattern({ 0, 2, 4, 2 }));
    m.song.enabled = true;
    m.song.parts = { { "a", "A", 1, {} }, { "b", "B", 1, { "led" } } };
    const Render rm = renderLive(m, 3 * 16 * dur, 2);
    const double bar = 16 * dur;
    const auto at = [&](double t) { return (size_t) ((rm.startTime + t) * rm.sr); };
    CHECK(rms(rm.left, at(0.1), at(bar - 0.02)) > 0.01);
    CHECK(rms(rm.left, at(bar + 0.01), at(2 * bar - 0.02)) < 1e-4);
    CHECK(rms(rm.left, at(2 * bar + 0.05), at(3 * bar - 0.02)) > 0.01);

    PatchSnapshot n = leadPatch(np);
    n.modules.push_back(leadModule(notePattern({ 0 }), "l2"));
    n.cables.push_back(cable("c3", "l2", "nout", "led", "note"));
    const Render rn = renderLive(n, 1.0, 2);
    CHECK(rn.notes.empty());
    CHECK(rms(rn.left, 0, rn.left.size()) == 0);
}

TEST_CASE("Lead: ADSR shape (attack ramp, decay to sustain, release, stop), dur < attack")
{
    LeadParams p = cleanParams();
    p.attack = 0.1;
    p.decay = 0.2;
    p.sustain = 0.5;
    p.release = 0.3;
    LeadState st(2);
    st.adopt(p, 0);
    const double t0 = 0.05;
    const auto x = renderState(st, p, 1.5, [&](LeadState& s, double now) {
        if (now == 0) s.voice(p, t0, 69, 1, 0.5, true, now);
    });
    CHECK_FALSE(badSamples(x));
    const double peak = 0.35; // vel * 0.35
    CHECK(peakAround(x, t0 - 0.01) == 0);
    CHECK(peakAround(x, t0 + 0.05) == doctest::Approx(peak * 0.5).epsilon(0.05));
    CHECK(peakAround(x, t0 + 0.1) == doctest::Approx(peak).epsilon(0.04));
    CHECK(peakAround(x, t0 + 0.1 + 0.0667) == doctest::Approx(peak * (0.5 + 0.5 * std::exp(-1))).epsilon(0.04));
    CHECK(peakAround(x, t0 + 0.49) == doctest::Approx(peak * 0.5).epsilon(0.03));
    CHECK(peakAround(x, t0 + 0.5 + 0.1) == doctest::Approx(peak * 0.5 * std::exp(-1)).epsilon(0.05));
    const double stop = t0 + 0.5 + 0.3 * 1.6 + 0.05;
    CHECK(peakAround(x, stop - 0.01) > 0);
    CHECK(peakAround(x, stop + 0.01) == 0);
    CHECK(st.activeVoices() == 0);

    // dur shorter than attack: the release starts at the end of the attack ramp
    LeadState s2(3);
    s2.adopt(p, 0);
    const auto y = renderState(s2, p, 0.6, [&](LeadState& s, double now) {
        if (now == 0) s.voice(p, t0, 69, 1, 0.02, true, now);
    });
    CHECK(peakAround(y, t0 + 0.1) == doctest::Approx(peak).epsilon(0.04));
    CHECK(peakAround(y, t0 + 0.1 + 0.2) == doctest::Approx(peak * std::exp(-2)).epsilon(0.08));

    // mono: the next note cuts a still-held one (6 ms), a stab (poly) does not
    LeadState s3(4);
    s3.adopt(p, 0);
    p.attack = 0.005;
    const auto z = renderState(s3, p, 0.6, [&](LeadState& s, double now) {
        if (now == 0)
        {
            s.voice(p, 0.05, 57, 1, 0.4, true, now);
            s.voice(p, 0.25, 69, 1, 0.2, true, now);
        }
    });
    CHECK(s3.activeVoices() <= 1);
    CHECK(peakAround(z, 0.35, 0.02) == doctest::Approx(0.35 * (0.5 + 0.5 * std::exp(-0.095 / (0.2 / 3)))).epsilon(0.06));
}

TEST_CASE("Lead: FM brightens the spectrum; fmAmt 0 == no FM; FM / LFO pitch extremes stay finite")
{
    auto patch = [](double fm) {
        PatchSnapshot s = leadPatch(notePattern({ 0, 2, 4, 2 }));
        ModuleSnapshot& m = s.modules[1];
        setParam(m, "wave", std::string("sine"));
        setParam(m, "wave2", std::string("none"));
        setParam(m, "cutoff", 12000.0);
        setParam(m, "envAmt", 0.0);
        setParam(m, "modDepth", 0.0);
        setParam(m, "sustain", 1.0);
        if (fm >= 0) setParam(m, "fmAmt", fm);
        else
            m.params.erase(std::remove_if(m.params.begin(), m.params.end(), [](auto& kv) { return kv.first == "fmAmt"; }),
                           m.params.end());
        return s;
    };
    const Render a = renderLive(patch(0), 2.0, 5), b = renderLive(patch(-1), 2.0, 5), c = renderLive(patch(0.0009), 2.0, 5);
    CHECK(a.left == b.left);
    CHECK(a.left == c.left);
    const Render f = renderLive(patch(0.6), 2.0, 5);
    CHECK_FALSE(badSamples(f.left));
    const size_t i0 = (size_t) (0.3 * 48000), i1 = (size_t) (1.8 * 48000);
    const double b0 = brightness(a.left, i0, i1), b1 = brightness(f.left, i0, i1);
    CHECK(b1 > b0 * 1.5);
    CHECK(rms(f.left, i0, i1) > 0.02);

    PatchSnapshot x = patch(1.0);
    setParam(x.modules[1], "fmRatio", 8.0);
    setParam(x.modules[1], "res", 20.0);
    setParam(x.modules[1], "modDest", std::string("pitch"));
    setParam(x.modules[1], "modDepth", 1.0);
    setParam(x.modules[1], "modRate", 12.0);
    setParam(x.modules[1], "octave", 6.0);
    const Render rx = renderLive(x, 2.0, 5);
    CHECK_FALSE(badSamples(rx.left));
    CHECK(rms(rx.left, i0, i1) > 0.01);
    CHECK(rx.left != f.left);
}

TEST_CASE("Lead: deterministic per seed, block-size independent; seeds differ with prob/variation")
{
    NotePattern np = notePattern({ 0, 2, 4, 7, 4, 2, 0, -1, 0, 4, 2, 7, 9, 7, 4, 2 }, {}, 0.7f);
    for (const char* mode : { "melody", "arp", "stab" })
    {
        PatchSnapshot s = leadPatch(np, mode);
        setParam(s.modules[1], "arpDir", std::string("random"));
        setParam(s.modules[1], "prob", 0.4);
        setParam(s.modules[1], "variation", 1.0);
        setParam(s.modules[1], "fmAmt", 0.3);
        s.groove = 0.5;
        s.progression = { 0, 5, 3, 4 };
        s.barsPerChord = 1;
        const Render a = renderLive(s, 4.0, 9, 256), b = renderLive(s, 4.0, 9, 64), c = renderLive(s, 4.0, 9, 333);
        const Render d = renderLive(s, 4.0, 10, 256);
        INFO("mode " << mode);
        CHECK_FALSE(badSamples(a.left));
        CHECK(rms(a.left, 0, a.left.size()) > 0.01);
        REQUIRE(a.left.size() <= b.left.size());
        CHECK(std::memcmp(a.left.data(), b.left.data(), a.left.size() * sizeof(float)) == 0);
        const size_t m = std::min(a.left.size(), c.left.size());
        CHECK(std::memcmp(a.left.data(), c.left.data(), m * sizeof(float)) == 0);
        CHECK(a.left != d.left);
    }
}

TEST_CASE("Lead: WAV lead + bass + drums, 8 bars")
{
    PatchSnapshot full = basicPatch(fourOnFloor(), 0.7, 0.2, 0.3);
    NotePattern bp = notePattern({ 0, 0, 7, 0, 3, 0, 5, 7, 0, 0, 10, 0, 3, 5, 0, -2 }, { 0, 0, 0, 0, 0, 0, 0, 1 });
    const float bw[16] = { 0, 0, 1, 0.4f, 0, 0, 1, 0.6f, 0, 0, 1, 0.3f, 0, 0.5f, 1, 0.7f };
    for (int i = 0; i < 16; ++i)
    {
        bp.steps[(size_t) i].w = bw[i];
        bp.steps[(size_t) i].acc = i % 4 == 2;
        bp.steps[(size_t) i].slide = i == 6 || i == 13;
    }
    full.modules.push_back(bassModule(bp, "bas", 0.7, 0.15, 0.3));
    full.cables.push_back(cable("c3", "clk", "out", "bas", "clk"));
    full.cables.push_back(cable("c4", "bas", "out", "out", "in"));
    // lead: a cell figure (TS generateLead 'cell' shape: locked to the bar, accents on beats)
    NotePattern lp = notePattern({ 0, 4, 7, 4, 0, 2, 4, 2, 0, 4, 7, 4, 7, 4, 2, 4 }, { 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0 });
    for (int i = 0; i < 16; ++i)
    {
        lp.steps[(size_t) i].w = i % 2 == 0 ? 1.0f : 0.6f;
        lp.steps[(size_t) i].acc = i % 4 == 0;
    }
    ModuleSnapshot lead = leadModule(lp, "led", "cell", 0.8, 0.1, 0.2);
    setParam(lead, "octave", 5.0);
    setParam(lead, "fmAmt", 0.15);
    setParam(lead, "level", 0.4);
    full.modules.push_back(lead);
    full.cables.push_back(cable("c5", "clk", "out", "led", "clk"));
    full.cables.push_back(cable("c6", "led", "out", "out", "in"));
    full.progression = { 0, 5, 3, 4 };
    full.barsPerChord = 2;
    full.groove = 0.4;
    const double bar = 16 * stepDur(128);
    const Render fr = renderLive(full, 8 * bar + 0.5, 7);
    CHECK_FALSE(badSamples(fr.left));
    CHECK(writeWav16(outPath("lead_bass_drums_8bars.wav"), fr.left, fr.right, 48000));
}
