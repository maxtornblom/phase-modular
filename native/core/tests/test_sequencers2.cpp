// More sequencers and TWINDRUM: STEPSEQ, SEQ16, SLIDERSEQ, METROSEQ, QUANTIZER, COIN, TWINDRUM.
#include "ModularUtil.h"
#include "modules/Sequencers2.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace phase;
using namespace phase::test;

namespace
{
ModuleSnapshot mod(const std::string& id, ModuleType t, std::vector<std::pair<std::string, ParamValue>> params = {})
{
    ModuleSnapshot m;
    m.id = id;
    m.type = t;
    m.params = std::move(params);
    return m;
}
NotePattern line(std::initializer_list<Step> steps)
{
    NotePattern np;
    np.steps = steps;
    np.length = (int) np.steps.size();
    return np;
}
/** clock.s16 -> `g`; its CV / GATE play a VCO through an ADSR + VCA into the output. */
PatchSnapshot clocked(ModuleSnapshot g)
{
    PatchSnapshot s;
    s.bpm = 120; // a 16th = 0.125 s
    s.key = 0;
    s.modules = { modClock(), std::move(g), mod("vco", ModuleType::vco), mod("env", ModuleType::adsr), mod("vca", ModuleType::vca), outputModule() };
    s.cables = { cable("c1", "clk", "s16", "g", "clk"), cable("n1", "g", "cv", "vco", "note"), cable("n2", "g", "gate", "env", "gate"),
                 cable("m1", "env", "out", "vca", "amp"), cable("a1", "vco", "out", "vca", "in"), cable("a2", "vca", "out", "out", "in") };
    return s;
}
std::vector<int> midis(const Render& r)
{
    std::vector<int> m;
    for (const auto& n : r.notes) m.push_back((int) n.note.midi);
    return m;
}
double rmsAll(const std::vector<float>& x)
{
    double s = 0;
    for (size_t i = 2400; i < x.size(); ++i) s += (double) x[i] * x[i];
    return std::sqrt(s / std::max<size_t>(1, x.size() - 2400));
}
} // namespace

TEST_CASE("STEPSEQ: semitone steps + octave flags, rests, ratchets play twice, accents, VEL out; SEQ16 plays the plain line")
{
    ModuleSnapshot g = mod("g", ModuleType::stepseq, { { "length", 4.0 }, { "octave", 3.0 } });
    g.pattern = line({ Step { 1, 0, 0, 1, true, false }, Step { 0, 5, 0, 1, false, false }, Step { 1, 7, 1, 1, false, true }, Step { 1, 12, -1, 1, false, false } });
    const Render r = renderLive(clocked(g), 1.0, 3, 256);
    const std::vector<int> m = midis(r);
    REQUIRE(m.size() >= 4);
    // key C, octave 3 -> 48: 48, (rest), 48 + 7 + 12 = 67 twice (ratchet), 48 + 12 - 12 = 48
    CHECK(m[0] == 48);
    CHECK(m[1] == 67);
    CHECK(m[2] == 67);
    CHECK(m[3] == 48);
    CHECK(r.notes[0].note.velocity > r.notes[3].note.velocity); // the accent
    CHECK(rmsAll(r.left) > 0.005);
    ModuleSnapshot q = g;
    q.type = ModuleType::seq16;
    const std::vector<int> m16 = midis(renderLive(clocked(q), 1.0, 3, 256));
    REQUIRE(m16.size() >= 3);
    CHECK(m16[1] == 67);
    CHECK(m16[2] == 48); // no ratchet on SEQ16
    // CHANCE 0 plays nothing; SWING moves odd steps
    ModuleSnapshot c = g;
    c.params.push_back({ "chance", 0.0 });
    CHECK(renderLive(clocked(c), 1.0, 3, 256).notes.empty());
    ModuleSnapshot sw = g;
    sw.params.push_back({ "sswing", 1.0 });
    const Render rs = renderLive(clocked(sw), 1.0, 3, 256);
    REQUIRE(rs.notes.size() >= 4);
    CHECK(rs.notes[3].frame > r.notes[3].frame); // step 4 (odd) comes late; (notes: step 1, step 3 twice, step 4)
}

TEST_CASE("SLIDERSEQ: sliders snap to semitones, gates rest, FWD / PEN / RND orders")
{
    ModuleSnapshot g = mod("g", ModuleType::sliderseq, { { "length", 4.0 }, { "s1", 0.0 }, { "s2", 0.5 }, { "s3", 1.0 }, { "s4", 0.25 }, { "g4", false } });
    const std::vector<int> fwd = midis(renderLive(clocked(g), 1.0, 3, 256));
    REQUIRE(fwd.size() >= 6);
    CHECK(fwd[0] == 48);
    CHECK(fwd[1] == 54); // half of one octave = 6 semitones
    CHECK(fwd[2] == 60);
    CHECK(fwd[3] == 48); // step 4 rests: the loop starts again
    ModuleSnapshot pen = g;
    pen.params.push_back({ "order", std::string("pen") });
    const std::vector<int> p = midis(renderLive(clocked(pen), 1.0, 3, 256));
    REQUIRE(p.size() >= 5);
    CHECK(p[3] == 60); // 1 2 3 (4 rests) 3 2 1 ...
    ModuleSnapshot rnd = g;
    rnd.params.push_back({ "order", std::string("rnd") });
    CHECK(midis(renderLive(clocked(rnd), 1.0, 3, 256)) != fwd);
}

TEST_CASE("METROSEQ: pulse counts, gate modes, skips, STAGE pulses")
{
    ModuleSnapshot g = mod("g", ModuleType::metroseq, { { "stages", 3.0 }, { "p1", 0.0 }, { "p2", 3.0 }, { "p3", 7.0 }, { "pl1", 2.0 }, { "pl2", 3.0 },
                                                         { "md2", std::string("repeat") }, { "md3", std::string("rest") } });
    const std::vector<int> m = midis(renderLive(clocked(g), 1.2, 3, 256));
    // stage 1 (hold, 2 pulses): one note; stage 2 (repeat, 3 pulses): three; stage 3 rests; again
    REQUIRE(m.size() >= 5);
    CHECK(m[0] == 48);
    CHECK(m[1] == 51);
    CHECK(m[2] == 51);
    CHECK(m[3] == 51);
    CHECK(m[4] == 48);
    ModuleSnapshot sk = g;
    sk.params.push_back({ "sk2", true });
    const std::vector<int> s = midis(renderLive(clocked(sk), 1.2, 3, 256));
    REQUIRE(s.size() >= 2);
    CHECK(s[1] == 48); // stage 2 skipped, 3 rests: stage 1 again
}

TEST_CASE("QUANTIZER: notes snap to the scale; a CV becomes notes; TRIG samples; COIN splits the triggers")
{
    CHECK(QuantizerState::quantize(QuantizerParams { 1, 0, 0, false }, 61) == 60); // C major: C# -> C (ties down)
    CHECK(QuantizerState::quantize(QuantizerParams { 1, 0, 0, false }, 63) == 62);
    CHECK(QuantizerState::quantize(QuantizerParams { 5, 2, 1, false }, 61) == 72); // D minor pent (D F G A C): C# -> C, + 1 octave
    // a sequencer's notes through a minor-pentatonic quantizer: all in the scale
    {
        PatchSnapshot s;
        s.bpm = 120;
        s.modules = { modClock(), mod("r", ModuleType::random, { { "quant", false } }), mod("q", ModuleType::quantizer, { { "qscale", std::string("minpent") } }),
                      mod("vco", ModuleType::vco), outputModule() };
        s.cables = { cable("c1", "clk", "s16", "r", "clk"), cable("n1", "r", "cv", "q", "note"), cable("n2", "q", "cv", "vco", "note"), cable("a1", "vco", "out", "out", "in") };
        const Render r = renderLive(s, 2.0, 3, 256);
        int qs = 0;
        for (const auto& n : r.notes)
        {
            const int pc = ((int) n.note.midi % 12 + 12) % 12;
            if (n.note.midi > 0) qs += (pc == 0 || pc == 3 || pc == 5 || pc == 7 || pc == 10) ? 1 : 0;
        }
        CHECK(qs > 4);
    }
    // an LFO on CV: a run of notes
    {
        PatchSnapshot s;
        s.bpm = 120;
        s.modules = { mod("lfo", ModuleType::lfo, { { "shape", std::string("triangle") }, { "rate", std::string("4") }, { "depth", 1.0 } }),
                      mod("q", ModuleType::quantizer, { { "qscale", std::string("major") } }), mod("vco", ModuleType::vco), outputModule() };
        s.cables = { cable("m1", "lfo", "out", "q", "qcv"), cable("n2", "q", "cv", "vco", "note"), cable("a1", "vco", "out", "out", "in") };
        const Render r = renderLive(s, 2.0, 3, 256);
        CHECK(r.notes.size() > 5);
        CHECK(rmsAll(r.left) > 0.01);
    }
    // COIN: PROB 0 all to A, 1 all to B
    auto coin = [](double prob, const std::string& port) {
        PatchSnapshot s;
        s.bpm = 128;
        s.modules = { modClock(), drumseqModule(modularPattern()), mod("c", ModuleType::coin, { { "prob", prob } }), mod("k", ModuleType::kick), outputModule() };
        s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("g1", "dsq", "ch", "c", "trig"), cable("g2", "c", port, "k", "trig"), cable("a1", "k", "out", "out", "in") };
        return rmsAll(renderLive(s, 2.0, 9, 256).left);
    };
    CHECK(coin(0, "a") > 0.01);
    CHECK(coin(0, "b") == 0);
    CHECK(coin(1, "b") > 0.01);
    CHECK(coin(1, "a") == 0);
    CHECK(coin(0.5, "a") > 0.005);
}

TEST_CASE("TWINDRUM: every drum mode plays on its OUT, envelope / LFO on MOD, CV moves knob 1, the same at any block size")
{
    auto twin = [](const std::string& modeA, const std::string& port, bool cv = false, int block = 256) {
        PatchSnapshot s;
        s.bpm = 128;
        s.modules = { modClock(), drumseqModule(modularPattern()), mod("t", ModuleType::twindrum, { { "modea", modeA }, { "modeb", modeA }, { "a1", modeA == "lfo" ? 0.9 : 0.4 } }), mod("vco", ModuleType::vco),
                      mod("vca", ModuleType::vca), outputModule(), mod("lfo", ModuleType::lfo, { { "shape", std::string("sine") }, { "rate", std::string("1") }, { "depth", 1.0 } }) };
        s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("g1", "dsq", "bd", "t", "triga"), cable("g2", "dsq", "sd", "t", "trigb") };
        if (port == "moda" || port == "modb")
            s.cables.push_back(cable("m1", "t", port, "vca", "amp")), s.cables.push_back(cable("a1", "vco", "out", "vca", "in")), s.cables.push_back(cable("a2", "vca", "out", "out", "in"));
        else
            s.cables.push_back(cable("a1", "t", port, "out", "in"));
        if (cv) s.cables.push_back(cable("m2", "lfo", "out", "t", "cva"));
        return renderLive(s, 2.0, 9, block);
    };
    for (std::string m : { "bd", "sd", "hh", "fm" })
    {
        CAPTURE(m);
        const Render a = twin(m, "out"), b = twin(m, "outb");
        for (float v : a.left) REQUIRE(std::isfinite(v));
        CHECK(rmsAll(a.left) > 0.005);
        CHECK(rmsAll(b.left) > 0.005);
        CHECK(a.left != b.left);
        CHECK(a.left != twin(m, "out", true).left);
        const Render small = twin(m, "out", false, 64);
        bool same = true;
        for (size_t i = 0; i < 96000 && same; ++i) same = small.left[i] == a.left[i];
        CHECK(same);
    }
    for (std::string m : { "env", "lfo" })
    {
        CAPTURE(m);
        CHECK(rmsAll(twin(m, "out").left) == 0); // no audio in these modes
        CHECK(rmsAll(twin(m, "moda").left) > 0.005);
    }
}
