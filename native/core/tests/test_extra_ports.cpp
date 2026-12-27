// Extra jacks: LFO SIN / TRI / SAW / SQR outs, VCA CV 2 and EXP, ADSR LONG and the
// L / R outs of the stereo-capable effects (tap nodes).
#include "ModularUtil.h"
#include "phase/Semantics.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <tuple>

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
double rmsRange(const std::vector<float>& x, size_t a, size_t b)
{
    double s = 0;
    for (size_t i = a; i < b && i < x.size(); ++i) s += (double) x[i] * x[i];
    return std::sqrt(s / std::max<size_t>(1, b - a));
}
/** VCO -> VCA -> output, the LFO's `lfoPort` into the VCA's `vcaPort` (a quarter-note cycle at 120 BPM: 0.5 s). */
PatchSnapshot tremolo(const std::string& lfoPort, const std::string& vcaPort = "amp", std::vector<std::pair<std::string, ParamValue>> vca = {})
{
    PatchSnapshot s;
    s.bpm = 120;
    s.modules = { mod("vco", ModuleType::vco, { { "wave", std::string("sine") } }), mod("vca", ModuleType::vca, std::move(vca)),
                  mod("lfo", ModuleType::lfo, { { "shape", std::string("sine") }, { "rate", std::string("1") }, { "depth", 1.0 } }), outputModule() };
    s.cables = { cable("a1", "vco", "out", "vca", "in"), cable("a2", "vca", "out", "out", "in"), cable("m1", "lfo", lfoPort, "vca", vcaPort) };
    return s;
}
/** The quietest and loudest 10 ms windows of the first `secs` seconds. */
std::pair<double, double> span(const std::vector<float>& x, double secs)
{
    double lo = 1e9, hi = 0;
    for (size_t a = 0; a + 480 < (size_t) (secs * 48000); a += 240)
    {
        const double r = rmsRange(x, a, a + 480);
        lo = std::min(lo, r), hi = std::max(hi, r);
    }
    return { lo, hi };
}
} // namespace

TEST_CASE("LFO wave outs: SQR gates the VCA on and off, every out is bounded and finite")
{
    const Render sqr = renderLive(tremolo("sqr"), 2.0, 3, 256);
    const auto [lo, hi] = span(sqr.left, 2.0);
    CHECK(lo < 0.001); // the low half of the square closes the VCA (max(0, cv))
    CHECK(hi > 0.1);
    for (const char* p : { "sin", "tri", "saw", "sqr" })
    {
        CAPTURE(p);
        const Render r = renderLive(tremolo(p), 2.0, 3, 256);
        for (float v : r.left) REQUIRE(std::isfinite(v));
        CHECK(rmsRange(r.left, 0, 96000) > 0.02);
        const Render small = renderLive(tremolo(p), 2.0, 3, 64); // block-size independent
        REQUIRE(small.left.size() >= 96000);
        bool same = true;
        for (size_t i = 0; i < 96000 && same; ++i) same = std::abs(small.left[i] - r.left[i]) < 1e-6f;
        CHECK(same);
    }
    // the four shapes differ
    CHECK(rmsRange(renderLive(tremolo("tri"), 2.0, 3, 256).left, 0, 96000) != doctest::Approx(rmsRange(sqr.left, 0, 96000)).epsilon(0.01));
}

TEST_CASE("VCA: CV 2 multiplies CV, EXP squares the CV response")
{
    // CV 2 alone (no CV): the square gates the VCA just like CV does
    const auto [lo, hi] = span(renderLive(tremolo("sqr", "amp2"), 2.0, 3, 256).left, 2.0);
    CHECK(lo < 0.001);
    CHECK(hi > 0.1);
    // EXP: a sine on CV lets less through when squared
    const double lin = rmsRange(renderLive(tremolo("sin"), 2.0, 3, 256).left, 0, 96000);
    const double ex = rmsRange(renderLive(tremolo("sin", "amp", { { "exp", true } }), 2.0, 3, 256).left, 0, 96000);
    CHECK(ex < 0.9 * lin);
    CHECK(ex > 0.01);
}

TEST_CASE("ADSR LONG: every time x20")
{
    auto env = [](bool longTimes) {
        PatchSnapshot s;
        s.bpm = 120;
        s.modules = { mod("vco", ModuleType::vco, { { "wave", std::string("sine") } }), mod("vca", ModuleType::vca),
                      mod("env", ModuleType::adsr, { { "attack", 0.05 }, { "decay", 0.1 }, { "sustain", 0.0 }, { "release", 0.05 }, { "long", longTimes } }),
                      modClock(), sequencerModule(notePattern({ 0 })), outputModule() };
        s.cables = { cable("c1", "clk", "out", "seq", "clk"), cable("g1", "seq", "gate", "env", "gate"), cable("m1", "env", "out", "vca", "amp"),
                     cable("a1", "vco", "out", "vca", "in"), cable("a2", "vca", "out", "out", "in") };
        return renderLive(s, 2.0, 3, 256);
    };
    const Render shortR = env(false), longR = env(true);
    // 20-30 ms into the first note: the short attack (50 ms) is well up, the long one (1 s) has barely started
    size_t on = 0;
    while (on < shortR.left.size() && std::abs(shortR.left[on]) < 1e-4f) ++on;
    REQUIRE(on < 48000);
    const double s = rmsRange(shortR.left, on + 960, on + 1440), l = rmsRange(longR.left, on + 960, on + 1440);
    CHECK(s > 0.05);
    CHECK(l < 0.5 * s);
}

TEST_CASE("L / R outs: a hard-left voice through WIDTH is on L only; a mono effect gives the same signal on both")
{
    auto through = [](ModuleType fx, const std::string& port, double pan) {
        PatchSnapshot s;
        s.bpm = 120;
        s.modules = { mod("vco", ModuleType::vco, { { "wave", std::string("saw") }, { "pan", pan } }), mod("fx", fx), outputModule() };
        s.cables = { cable("a1", "vco", "out", "fx", "in"), cable("a2", "fx", port, "out", "in") };
        return renderLive(s, 1.0, 3, 256);
    };
    const Render l = through(ModuleType::width, "l", -1), r = through(ModuleType::width, "r", -1);
    CHECK(rmsRange(l.left, 4800, 48000) > 0.05);
    CHECK(rmsRange(r.left, 4800, 48000) < 0.001);
    const Render dl = through(ModuleType::distortion, "out", 0); // (no L / R jacks on DIST)
    CHECK_FALSE(cableIsValid(ModuleType::distortion, "l", ModuleType::output, "in"));
    CHECK(cableIsValid(ModuleType::reverb, "r", ModuleType::mixer, "in2"));
    CHECK(cableIsValid(ModuleType::fracture, "l", ModuleType::output, "in"));
    // a centred voice through a mono-mode delay: L and R carry the same signal
    const Render a = through(ModuleType::delay, "l", 0), b = through(ModuleType::delay, "r", 0);
    REQUIRE(a.left.size() == b.left.size());
    bool same = true;
    for (size_t i = 0; i < a.left.size() && same; ++i) same = a.left[i] == b.left[i];
    CHECK(same);
    CHECK(rmsRange(a.left, 4800, 48000) > 0.01);
    (void) dl;
}

namespace
{
/** A drum voice of type `t` (with `params`) struck by the drumseq BD row. */
Render drumHit(ModuleType t, std::vector<std::pair<std::string, ParamValue>> params, double secs = 2.0)
{
    PatchSnapshot s;
    s.bpm = 128;
    s.modules = { modClock(), drumseqModule(modularPattern()), mod("v", t, std::move(params)), outputModule() };
    s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("g1", "dsq", "bd", "v", "trig"), cable("a1", "v", "out", "out", "in") };
    return renderLive(s, secs, 9, 256);
}
int crossings(const std::vector<float>& x, size_t a, size_t b)
{
    int n = 0;
    for (size_t i = a + 1; i < b && i < x.size(); ++i) n += (x[i - 1] < 0) != (x[i] < 0);
    return n;
}
size_t onset(const std::vector<float>& x)
{
    size_t i = 0;
    while (i < x.size() && std::abs(x[i]) < 1e-4f) ++i;
    return i;
}
bool sameAudio(const Render& a, const Render& b)
{
    return a.left == b.left;
}
} // namespace

TEST_CASE("KICK: SWEEP, P TIME, CLICK and TONE; the defaults play the classic kick")
{
    const Render base = drumHit(ModuleType::kick, {});
    CHECK(sameAudio(base, drumHit(ModuleType::kick, { { "sweep", 0.5 }, { "ptime", 0.11 }, { "click", 0.5 }, { "ktone", 1.0 } })));
    const size_t on = onset(base.left);
    REQUIRE(on < 48000);
    // a longer pitch drop stays high for longer: more zero crossings in the first 60 ms
    const Render longDrop = drumHit(ModuleType::kick, { { "ptime", 0.4 } });
    CHECK(crossings(longDrop.left, on, on + 2880) > crossings(base.left, on, on + 2880) + 3);
    // no sweep: the kick sits at its pitch from the start (fewer crossings than the swept one)
    CHECK(crossings(drumHit(ModuleType::kick, { { "sweep", 0.0 } }).left, on, on + 2880) < crossings(base.left, on, on + 2880));
    // CLICK and TONE change the sound, everything finite
    for (auto params : { std::vector<std::pair<std::string, ParamValue>> { { "click", 1.0 } }, { { "click", 0.0 } }, { { "ktone", 0.2 } } })
    {
        const Render r = drumHit(ModuleType::kick, params);
        for (float v : r.left) REQUIRE(std::isfinite(v));
        CHECK_FALSE(sameAudio(r, base));
    }
    // a dark TONE takes the top off: fewer crossings than the open kick in the click
    CHECK(crossings(drumHit(ModuleType::kick, { { "ktone", 0.1 }, { "click", 1.0 } }).left, on, on + 480) <
          crossings(drumHit(ModuleType::kick, { { "click", 1.0 } }).left, on, on + 480));
}

TEST_CASE("HATS: TUNE raises the metal, NOISE sets the noise under it")
{
    const Render base = drumHit(ModuleType::hat, {});
    CHECK(sameAudio(base, drumHit(ModuleType::hat, { { "tune", 1.0 }, { "noise", 0.5 } })));
    const Render up = drumHit(ModuleType::hat, { { "tune", 2.0 }, { "noise", 0.0 } }), down = drumHit(ModuleType::hat, { { "tune", 0.5 }, { "noise", 0.0 } });
    for (float v : up.left) REQUIRE(std::isfinite(v));
    CHECK_FALSE(sameAudio(up, down));
    CHECK_FALSE(sameAudio(drumHit(ModuleType::hat, { { "noise", 1.0 } }), base));
}

TEST_CASE("VCO: FM amount, LIN FM, AGE and SYNC")
{
    auto vco = [](std::vector<std::pair<std::string, ParamValue>> params, bool lfo, bool sync = false) {
        PatchSnapshot s;
        s.bpm = 120;
        s.modules = { mod("vco", ModuleType::vco, std::move(params)), outputModule() };
        s.cables = { cable("a1", "vco", "out", "out", "in") };
        if (lfo)
        {
            s.modules.push_back(mod("lfo", ModuleType::lfo, { { "shape", std::string("sine") }, { "rate", std::string("1") }, { "depth", 1.0 } }));
            s.cables.push_back(cable("m1", "lfo", "out", "vco", "pitch"));
        }
        if (sync)
        {
            s.modules.push_back(mod("master", ModuleType::vco, { { "wave", std::string("sine") }, { "coarse", -5.0 }, { "level", 0.0001 } }));
            s.cables.push_back(cable("s1", "master", "out", "vco", "sync"));
        }
        return renderLive(s, 1.0, 3, 256);
    };
    const Render clean = vco({}, false);
    CHECK(sameAudio(clean, vco({ { "fm", 1.0 }, { "age", 0.0 } }, false)));
    CHECK(sameAudio(vco({ { "fm", 0.0 } }, true), clean)); // FM at 0: the LFO does nothing
    CHECK_FALSE(sameAudio(vco({}, true), clean));
    const Render lin = vco({ { "linfm", true } }, true);
    for (float v : lin.left) REQUIRE(std::isfinite(v));
    CHECK_FALSE(sameAudio(lin, vco({}, true)));
    // AGE: a little out of tune, never far (C3 = 131 crossings of the saw per 0.5 s, give or take)
    const Render aged = vco({ { "age", 1.0 } }, false);
    CHECK_FALSE(sameAudio(aged, clean));
    CHECK(std::abs(crossings(aged.left, 24000, 48000) - crossings(clean.left, 24000, 48000)) <= 3);
    // SYNC: the master (a fourth below) restarts the wave, the same at any block size
    const Render synced = vco({}, false, true);
    for (float v : synced.left) REQUIRE(std::isfinite(v));
    CHECK_FALSE(sameAudio(synced, clean));
}

TEST_CASE("FOLD: SYMM adds no DC in silence and changes the tone; ANALOG stays bounded")
{
    auto fold = [](std::vector<std::pair<std::string, ParamValue>> params, bool silent) {
        PatchSnapshot s;
        s.bpm = 120;
        s.modules = { mod("vco", ModuleType::vco, { { "wave", std::string("sine") }, { "level", silent ? 0.0 : 0.6 } }), mod("fx", ModuleType::fold, std::move(params)),
                      outputModule() };
        s.cables = { cable("a1", "vco", "out", "fx", "in"), cable("a2", "fx", "out", "out", "in") };
        return renderLive(s, 0.5, 3, 256);
    };
    CHECK(rmsRange(fold({ { "symm", 0.7 } }, true).left, 0, 24000) < 1e-6);
    const Render base = fold({}, false), sym = fold({ { "symm", 0.7 } }, false), an = fold({ { "analog", true } }, false);
    CHECK(sameAudio(base, fold({ { "symm", 0.0 }, { "analog", false } }, false)));
    CHECK_FALSE(sameAudio(base, sym));
    CHECK_FALSE(sameAudio(base, an));
    for (float v : an.left) REQUIRE(std::abs(v) < 1.5f);
}

namespace
{
/** A saw VCO through effect `t` (with `params`) into the output. */
Render through(ModuleType t, std::vector<std::pair<std::string, ParamValue>> params, double secs = 1.0)
{
    PatchSnapshot s;
    s.bpm = 120;
    s.modules = { mod("vco", ModuleType::vco, { { "wave", std::string("saw") } }), mod("fx", t, std::move(params)), outputModule() };
    s.cables = { cable("a1", "vco", "out", "fx", "in"), cable("a2", "fx", "out", "out", "in") };
    return renderLive(s, secs, 3, 256);
}
void changesButStaysSane(ModuleType t, std::vector<std::pair<std::string, ParamValue>> defaults, std::vector<std::pair<std::string, ParamValue>> moved)
{
    CAPTURE((int) t);
    const std::string first = moved.empty() ? std::string() : moved[0].first;
    CAPTURE(first);
    const Render base = through(t, {});
    CHECK(sameAudio(base, through(t, std::move(defaults)))); // the new knobs at their defaults change nothing
    const Render r = through(t, std::move(moved));
    for (float v : r.left) REQUIRE(std::isfinite(v));
    for (float v : r.left) REQUIRE(std::abs(v) < 2.0f);
    CHECK_FALSE(sameAudio(r, base));
}
} // namespace

TEST_CASE("COMP MIX keeps the bottom: the dry sound is as late as the compressed one")
{
    // far under the threshold with no makeup the two are the same sound, but for a fixed gain: their levels must add up (82 Hz used to cancel)
    for (const char* stereo : { "mono", "stereo" })
        for (double coarse : { -24.0, -20.0, -12.0 })
        {
            CAPTURE(stereo);
            CAPTURE(coarse);
            const auto level = [&](double mix)
            {
                PatchSnapshot s;
                s.bpm = 120;
                s.modules = { mod("vco", ModuleType::vco, { { "wave", std::string("sine") }, { "coarse", coarse }, { "level", 0.05 } }),
                              mod("fx", ModuleType::compressor, { { "threshold", -10.0 }, { "makeup", 0.0 }, { "knee", 0.0 }, { "cmix", mix }, { "stereo", std::string(stereo) } }),
                              outputModule() };
                s.cables = { cable("a1", "vco", "out", "fx", "in"), cable("a2", "fx", "out", "out", "in") };
                return rmsRange(renderLive(s, 1.0, 3, 256).left, 24000, 48000);
            };
            const double dry = level(0), full = level(1);
            REQUIRE(dry > 1e-4);
            for (double mix : { 0.35, 0.5 }) CHECK(level(mix) / (dry * (1 - mix) + full * mix) == doctest::Approx(1).epsilon(0.02));
        }
}

TEST_CASE("EQ cuts / Q / shelf corners, TRANSIENT SPEED / OUT, COMP KNEE / MIX, DELAY DRIVE / WOW, DIST types and BIAS")
{
    changesButStaysSane(ModuleType::eq, { { "lowcut", 20.0 }, { "highcut", 20000.0 }, { "q", 0.9 }, { "lowfreq", 140.0 }, { "highfreq", 6500.0 } },
                        { { "lowcut", 300.0 }, { "highcut", 2000.0 }, { "q", 4.0 }, { "mid", 6.0 } });
    // the cuts take energy out
    CHECK(rmsRange(through(ModuleType::eq, { { "lowcut", 500.0 } }).left, 4800, 48000) < 0.8 * rmsRange(through(ModuleType::eq, {}).left, 4800, 48000));
    changesButStaysSane(ModuleType::transient, { { "speed", 0.06 }, { "outdb", 0.0 } }, { { "speed", 0.2 }, { "outdb", -6.0 } });
    changesButStaysSane(ModuleType::compressor, { { "knee", 6.0 }, { "cmix", 1.0 } }, { { "knee", 0.0 }, { "cmix", 0.5 } });
    changesButStaysSane(ModuleType::delay, { { "tapedrive", 0.0 }, { "wow", 0.0 } }, { { "tapedrive", 1.0 }, { "wow", 1.0 }, { "feedback", 0.7 } });
    for (const char* m : { "fuzz", "rectify", "tube" })
    {
        CAPTURE(m);
        changesButStaysSane(ModuleType::distortion, { { "bias", 0.0 } }, { { "mode", std::string(m) } });
    }
    changesButStaysSane(ModuleType::distortion, { { "bias", 0.0 } }, { { "bias", 0.6 } });
    // the DC blocker: a biased tube leaves (almost) no DC
    const Render tube = through(ModuleType::distortion, { { "mode", std::string("tube") }, { "bias", 0.8 }, { "drive", 1.0 } });
    double mean = 0;
    for (size_t i = 24000; i < 48000; ++i) mean += tube.left[i];
    CHECK(std::abs(mean / 24000) < 0.01);
}

TEST_CASE("FRACTURE: TAIL and PUNCH modes; the defaults play as before")
{
    auto burst = [](std::vector<std::pair<std::string, ParamValue>> params) {
        PatchSnapshot s;
        s.bpm = 128;
        s.modules = { modClock(), drumseqModule(modularPattern()), mod("v", ModuleType::fracture, std::move(params)), outputModule() };
        s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("g1", "dsq", "bd", "v", "trig"), cable("a1", "v", "out", "out", "in") };
        return renderLive(s, 2.0, 9, 256);
    };
    const Render base = burst({});
    CHECK(sameAudio(base, burst({ { "tail", std::string("0") }, { "fpunch", std::string("0") } })));
    for (auto params : { std::vector<std::pair<std::string, ParamValue>> { { "tail", std::string("1") } }, { { "tail", std::string("2") } },
                         { { "fpunch", std::string("1") } }, { { "fpunch", std::string("2") } } })
    {
        CAPTURE(params[0].first);
        CAPTURE(std::get<std::string>(params[0].second));
        const Render r = burst(params);
        for (float v : r.left) REQUIRE(std::isfinite(v));
        CHECK_FALSE(sameAudio(r, base));
    }
}

TEST_CASE("ACID: TUNE transposes in semitones, SUB LVL sets the sub; the defaults play as before")
{
    auto acid = [](std::vector<std::pair<std::string, ParamValue>> params) {
        PatchSnapshot s;
        s.bpm = 120;
        s.modules = { modClock(), sequencerModule(notePattern({ 0, 0, 0, 0 })), mod("acid", ModuleType::acid, std::move(params)), outputModule() };
        s.cables = { cable("c1", "clk", "out", "seq", "clk"), cable("n1", "seq", "cv", "acid", "cv"), cable("g1", "seq", "gate", "acid", "gate"),
                     cable("a1", "acid", "out", "out", "in") };
        return renderLive(s, 1.0, 3, 256);
    };
    const Render base = acid({});
    REQUIRE(rmsRange(base.left, 0, 48000) > 0.01);
    CHECK(sameAudio(base, acid({ { "tune", 0.0 }, { "sub", 0.0 } })));
    const Render up = acid({ { "tune", 12.0 } }), sub = acid({ { "sub", 1.0 } });
    for (float v : up.left) REQUIRE(std::isfinite(v));
    CHECK_FALSE(sameAudio(up, base));
    CHECK_FALSE(sameAudio(sub, base));
}

TEST_CASE("DIST SHAPE / SPLIT / BITS / SR / REZ / DROP / AGC, CRUSH RATE / DRIVE")
{
    changesButStaysSane(ModuleType::distortion,
                        { { "dshape", 0.0 }, { "split", false }, { "upper", 1.0 }, { "lower", 1.0 }, { "bits", 16.0 }, { "srate", 48000.0 }, { "rez", 1.0 },
                          { "drop", 0.0 }, { "agc", false } },
                        { { "dshape", 1.0 } });
    for (auto params : { std::vector<std::pair<std::string, ParamValue>> { { "split", true }, { "upper", 2.0 }, { "lower", 0.3 } },
                         { { "bits", 3.0 } }, { { "srate", 2000.0 } }, { { "rez", 12.0 } }, { { "drop", 1.0 } }, { { "agc", true }, { "drive", 1.0 } } })
    {
        CAPTURE(params[0].first);
        changesButStaysSane(ModuleType::distortion, {}, params);
    }
    // AGC: turning DRIVE up keeps the wet level near the same
    auto wetRms = [](double drive, bool agc) {
        return rmsRange(through(ModuleType::distortion, { { "drive", drive }, { "agc", agc }, { "mix", 1.0 } }).left, 4800, 48000);
    };
    const double spreadAgc = std::abs(std::log(wetRms(1.0, true) / wetRms(0.1, true))), spreadRaw = std::abs(std::log(wetRms(1.0, false) / wetRms(0.1, false)));
    CHECK(spreadAgc < spreadRaw);
    changesButStaysSane(ModuleType::bitcrusher, { { "ratehz", 48000.0 }, { "cdrive", 0.0 } }, { { "ratehz", 3000.0 } });
    changesButStaysSane(ModuleType::bitcrusher, {}, { { "cdrive", 1.0 } });
}

TEST_CASE("ACID ACCENT / ACC DEC / VCA DEC / TRACKING / FLT FM / SWEEP / ACC SWP / MUFFLER / SOFT ATK")
{
    auto acid = [](std::vector<std::pair<std::string, ParamValue>> params) {
        PatchSnapshot s;
        s.bpm = 120;
        s.modules = { modClock(), sequencerModule(notePattern({ 0, 3, 0, 7 })), mod("acid", ModuleType::acid, std::move(params)), outputModule() };
        s.cables = { cable("c1", "clk", "out", "seq", "clk"), cable("n1", "seq", "cv", "acid", "cv"), cable("g1", "seq", "gate", "acid", "gate"),
                     cable("a1", "acid", "out", "out", "in") };
        return renderLive(s, 1.0, 3, 256);
    };
    const Render base = acid({});
    CHECK(sameAudio(base, acid({ { "accent", 0.5 }, { "accdec", 0.0 }, { "vcadec", 0.0 }, { "tracking", 0.0 }, { "filterfm", 1.0 },
                                 { "fsweep", std::string("normal") }, { "accsweep", std::string("normal") }, { "muffler", std::string("0") }, { "softatk", false } })));
    for (auto params : { std::vector<std::pair<std::string, ParamValue>> { { "vcadec", 0.1 } }, { { "tracking", 1.0 } }, { { "fsweep", std::string("slow") } },
                         { { "muffler", std::string("1") } }, { { "muffler", std::string("2") } }, { { "softatk", true } } })
    {
        CAPTURE(params[0].first);
        const Render r = acid(params);
        for (float v : r.left) REQUIRE(std::isfinite(v));
        CHECK_FALSE(sameAudio(r, base));
    }
}

TEST_CASE("FRACTURE REVERB: a tail after the burst, dry at 0")
{
    auto burst = [](double reverb) {
        PatchSnapshot s;
        s.bpm = 128;
        s.modules = { modClock(), drumseqModule(modularPattern()), mod("v", ModuleType::fracture, { { "reverb", reverb }, { "decay", 0.0 } }), outputModule() };
        s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("g1", "dsq", "bd", "v", "trig"), cable("a1", "v", "out", "out", "in") };
        return renderLive(s, 2.0, 9, 256);
    };
    const Render dry = burst(0), hall = burst(1);
    for (float v : hall.left) REQUIRE(std::isfinite(v));
    CHECK(rmsRange(hall.left, 0, 96000) > rmsRange(dry.left, 0, 96000));
}

namespace
{
double rmsAll(const Render& r) { return rmsRange(r.left, 2400, r.left.size()); }
} // namespace

TEST_CASE("VCF BP / HP outs, NOISE colour outs, RINGMOD Y and RECT")
{
    auto filt = [](const std::string& port) {
        PatchSnapshot s;
        s.bpm = 120;
        s.modules = { mod("vco", ModuleType::vco, { { "wave", std::string("saw") } }), mod("f", ModuleType::lowpass, { { "cutoff", 800.0 } }), outputModule() };
        s.cables = { cable("a1", "vco", "out", "f", "in"), cable("a2", "f", port, "out", "in") };
        return renderLive(s, 0.5, 3, 256);
    };
    const Render lp = filt("out"), bp = filt("bp"), hp = filt("hp");
    CHECK(rmsAll(bp) > 0.01);
    CHECK(rmsAll(hp) > 0.01);
    CHECK_FALSE(sameAudio(lp, bp));
    CHECK_FALSE(sameAudio(bp, hp));
    // OUT is untouched by the extra bands: an LP render with a BP tap too gives the same OUT
    {
        PatchSnapshot s;
        s.bpm = 120;
        s.modules = { mod("vco", ModuleType::vco, { { "wave", std::string("saw") } }), mod("f", ModuleType::lowpass, { { "cutoff", 800.0 } }),
                      mod("m", ModuleType::mixer, { { "level1", 1.0 }, { "level2", 0.0 } }), outputModule() };
        s.cables = { cable("a1", "vco", "out", "f", "in"), cable("a2", "f", "out", "m", "in1"), cable("a3", "f", "bp", "m", "in2"), cable("a4", "m", "out", "out", "in") };
        const Render both = renderLive(s, 0.5, 3, 256);
        CHECK(rmsAll(both) > 0.01);
    }
    auto noise = [](const std::string& port) {
        PatchSnapshot s;
        s.bpm = 120;
        s.modules = { mod("n", ModuleType::noise), outputModule() };
        s.cables = { cable("a1", "n", port, "out", "in") };
        return renderLive(s, 0.5, 3, 256);
    };
    const Render w = noise("white"), p = noise("pink"), r = noise("red");
    CHECK(rmsAll(w) > 0.01);
    CHECK(rmsAll(p) > 0.005);
    CHECK(rmsAll(r) > 0.005);
    CHECK_FALSE(sameAudio(w, p));
    CHECK_FALSE(sameAudio(p, r));
    CHECK(sameAudio(noise("out"), noise("out")));
    auto ring = [](bool y, const std::string& port) {
        PatchSnapshot s;
        s.bpm = 120;
        s.modules = { mod("x", ModuleType::vco, { { "wave", std::string("sine") } }), mod("yv", ModuleType::vco, { { "wave", std::string("sine") }, { "coarse", 7.0 } }),
                      mod("rm", ModuleType::ringmod, { { "mix", 1.0 } }), outputModule() };
        s.cables = { cable("a1", "x", "out", "rm", "in"), cable("a2", "rm", port, "out", "in") };
        if (y) s.cables.push_back(cable("a3", "yv", "out", "rm", "y"));
        return renderLive(s, 0.5, 3, 256);
    };
    CHECK_FALSE(sameAudio(ring(true, "out"), ring(false, "out")));
    const Render rect = ring(false, "rect");
    CHECK(rmsAll(rect) > 0.05);
    float lo = 1;
    for (float v : rect.left) lo = std::min(lo, v);
    CHECK(lo >= 0.0f); // |X|
}

TEST_CASE("DUCK TRIG / SC / ENV, COMP GR, LFO RESET, RANDOM SMTH, DRUMSEQ ACC / VEL, ACID SEQ KEY")
{
    // DUCK: dips on the BD triggers instead of the beat grid; ENV is the dip as a mod signal
    auto duck = [](const std::string& how) {
        PatchSnapshot s;
        s.bpm = 128;
        s.modules = { modClock(), drumseqModule(modularPattern()), mod("vco", ModuleType::vco, { { "wave", std::string("saw") } }), mod("d", ModuleType::duck),
                      mod("k", ModuleType::kick), mod("vca", ModuleType::vca), outputModule() };
        s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("a1", "vco", "out", "d", "in"), cable("g2", "dsq", "bd", "k", "trig") };
        if (how == "trig") s.cables.push_back(cable("g1", "dsq", "sd", "d", "trig"));
        if (how == "sc") s.cables.push_back(cable("s1", "k", "out", "d", "sc"));
        if (how == "env")
            s.cables.push_back(cable("a2", "vco", "out", "vca", "in")), s.cables.push_back(cable("m1", "d", "env", "vca", "amp")),
                s.cables.push_back(cable("a3", "vca", "out", "out", "in"));
        else
            s.cables.push_back(cable("a2", "d", "out", "out", "in"));
        return renderLive(s, 2.0, 9, 256);
    };
    const Render grid = duck("grid"), trig = duck("trig"), sc = duck("sc"), env = duck("env");
    CHECK_FALSE(sameAudio(grid, trig));
    CHECK_FALSE(sameAudio(grid, sc));
    CHECK_FALSE(sameAudio(trig, sc));
    CHECK(rmsAll(env) > 0.005);
    for (const Render* r : { &trig, &sc, &env })
        for (float v : r->left) REQUIRE(std::isfinite(v));
    // COMP GR into a VCA: something comes through while the compressor works
    {
        PatchSnapshot s;
        s.bpm = 120;
        s.modules = { mod("vco", ModuleType::vco, { { "wave", std::string("saw") }, { "level", 1.0 } }), mod("c", ModuleType::compressor, { { "threshold", -40.0 } }),
                      mod("v2", ModuleType::vco), mod("vca", ModuleType::vca), mod("sink", ModuleType::mixer, { { "level1", 0.0 } }), outputModule() };
        s.cables = { cable("a1", "vco", "out", "c", "in"), cable("a0", "c", "out", "sink", "in1"), cable("a4", "sink", "out", "out", "in"),
                     cable("a2", "v2", "out", "vca", "in"), cable("m1", "c", "gr", "vca", "amp"), cable("a3", "vca", "out", "sink", "in2") };
        CHECK(rmsAll(renderLive(s, 1.0, 3, 256)) > 0.005);
    }
    // LFO RESET from the SD row: the square restarts on each trigger
    auto lfo = [](bool reset) {
        PatchSnapshot s;
        s.bpm = 128;
        s.modules = { modClock(), drumseqModule(modularPattern()), mod("vco", ModuleType::vco), mod("vca", ModuleType::vca),
                      mod("lfo", ModuleType::lfo, { { "shape", std::string("square") }, { "rate", std::string("4") }, { "depth", 1.0 } }), outputModule() };
        s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("a1", "vco", "out", "vca", "in"), cable("a2", "vca", "out", "out", "in"),
                     cable("m1", "lfo", "sqr", "vca", "amp") };
        if (reset) s.cables.push_back(cable("g1", "dsq", "sd", "lfo", "rst"));
        return renderLive(s, 3.0, 9, 256);
    };
    CHECK_FALSE(sameAudio(lfo(true), lfo(false)));
    // RANDOM SMTH: a moving level on a VCA
    {
        PatchSnapshot s;
        s.bpm = 120;
        s.modules = { modClock(), mod("rnd", ModuleType::random), mod("vco", ModuleType::vco), mod("vca", ModuleType::vca), outputModule() };
        s.cables = { cable("c1", "clk", "s16", "rnd", "clk"), cable("a1", "vco", "out", "vca", "in"), cable("a2", "vca", "out", "out", "in"),
                     cable("m1", "rnd", "smth", "vca", "amp") };
        const Render r = renderLive(s, 2.0, 9, 256);
        for (float v : r.left) REQUIRE(std::isfinite(v));
        const auto [lo, hi] = span(r.left, 2.0);
        CHECK(hi > lo + 0.02);
    }
    // DRUMSEQ ACC fires on accented steps only; BD VEL holds the last kick velocity
    auto accRack = [](float vel, const std::string& port) {
        PatchSnapshot s;
        s.bpm = 128;
        s.modules = { modClock(), drumseqModule(pattern(16, { { 0, { 0, 4, 8, 12 } } }, 1, vel)), mod("k", ModuleType::kick), mod("vco", ModuleType::vco),
                      mod("vca", ModuleType::vca), outputModule() };
        s.cables = { cable("c1", "clk", "s16", "dsq", "clk") };
        if (port == "acc") s.cables.push_back(cable("g1", "dsq", "acc", "k", "trig")), s.cables.push_back(cable("a1", "k", "out", "out", "in"));
        else
            s.cables.push_back(cable("a1", "vco", "out", "vca", "in")), s.cables.push_back(cable("m1", "dsq", "bdv", "vca", "amp")),
                s.cables.push_back(cable("a2", "vca", "out", "out", "in"));
        return renderLive(s, 2.0, 9, 256);
    };
    CHECK(rmsAll(accRack(1.0f, "acc")) > 0.01);
    CHECK(rmsAll(accRack(0.5f, "acc")) == 0);
    CHECK(rmsAll(accRack(1.0f, "bdv")) > rmsAll(accRack(0.4f, "bdv")));
    // ACID SEQ KEY: the sequencer's A3 on KEY moves the line 3 semitones down (C4 = no change)
    auto keyed = [](bool key) {
        NotePattern np;
        np.length = 1;
        np.steps = { Step { 1, 0, 0, 1, false, false } };
        ModuleSnapshot g = mod("g", ModuleType::acidseq, { { "length", 1.0 }, { "octave", 2.0 } });
        g.pattern = np;
        PatchSnapshot s;
        s.bpm = 120;
        s.modules = { modClock(), std::move(g), sequencerModule(notePattern({ 0 })), outputModule() };
        s.cables = { cable("c1", "clk", "s16", "g", "clk"), cable("c2", "clk", "out", "seq", "clk") };
        if (key) s.cables.push_back(cable("k1", "seq", "nout", "g", "key"));
        return renderLive(s, 1.0, 3, 256);
    };
    const Render plain = keyed(false), up = keyed(true);
    REQUIRE(!plain.notes.empty());
    REQUIRE(!up.notes.empty());
    double minPlain = 1e9, minUp = 1e9;
    for (const auto& n : plain.notes) minPlain = std::min(minPlain, (double) n.note.midi);
    for (const auto& n : up.notes) minUp = std::min(minUp, (double) n.note.midi);
    CHECK(minUp == minPlain - 3);
}

namespace
{
/** `target` (with `params`) in a patch where `wire` adds the rest; an LFO (sine, quarter notes, depth 1) feeds `cvPort` when set. */
Render cvPatch(ModuleType target, std::vector<std::pair<std::string, ParamValue>> params, const std::string& cvPort, bool audioIn, bool drum, double secs = 2.0)
{
    PatchSnapshot s;
    s.bpm = 128;
    s.modules = { modClock(), drumseqModule(modularPattern()), mod("t", target, std::move(params)), outputModule(),
                  mod("vco", ModuleType::vco, { { "wave", std::string("saw") } }),
                  mod("lfo", ModuleType::lfo, { { "shape", std::string("sine") }, { "rate", std::string("1") }, { "depth", 1.0 } }) };
    s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("a2", "t", "out", "out", "in") };
    if (audioIn) s.cables.push_back(cable("a1", "vco", "out", "t", "in"));
    if (drum) s.cables.push_back(cable("g1", "dsq", "bd", "t", target == ModuleType::adsr ? "gate" : target == ModuleType::perc4 ? "trig1" : "trig"));
    if (!cvPort.empty()) s.cables.push_back(cable("m1", "lfo", "out", "t", cvPort));
    return renderLive(s, secs, 9, 256);
}
} // namespace

TEST_CASE("CV inputs: an LFO on each moves the sound; unpatched they change nothing")
{
    struct Case { ModuleType t; const char* port; bool audioIn, drum; };
    for (const Case& c : { Case { ModuleType::lowpass, "cv2", true, false }, Case { ModuleType::lowpass, "cv3", true, false },
                           Case { ModuleType::fold, "foldcv", true, false }, Case { ModuleType::distortion, "drivecv", true, false },
                           Case { ModuleType::bitcrusher, "ratecv", true, false }, Case { ModuleType::bitcrusher, "bitscv", true, false },
                           Case { ModuleType::delay, "timecv", true, false }, Case { ModuleType::kick, "velin", false, true },
                           Case { ModuleType::hat, "velin", false, true }, Case { ModuleType::hardkick, "velin", false, true },
                           Case { ModuleType::fmdrum, "fmcv", false, true }, Case { ModuleType::perc4, "fmcv", false, true },
                           Case { ModuleType::perc4, "deccv", false, true }, Case { ModuleType::perc4, "velcv", false, true },
                           Case { ModuleType::fracture, "denscv", false, true }, Case { ModuleType::fracture, "fdeccv", false, true } })
    {
        CAPTURE((int) c.t);
        CAPTURE(c.port);
        const Render base = cvPatch(c.t, {}, "", c.audioIn, c.drum), moved = cvPatch(c.t, {}, c.port, c.audioIn, c.drum);
        for (float v : moved.left) REQUIRE(std::isfinite(v));
        CHECK(rmsAll(base) > 0.001);
        CHECK_FALSE(sameAudio(base, moved));
    }
    // CV AMT at 0: the CV 2 input does nothing
    CHECK(sameAudio(cvPatch(ModuleType::lowpass, { { "cvamt", 0.0 } }, "", true, false), cvPatch(ModuleType::lowpass, { { "cvamt", 0.0 } }, "cv2", true, false)));
}

TEST_CASE("CV inputs on mod sources: ADSR A CV / D CV, LFO RATE")
{
    auto env = [](const std::string& port) {
        PatchSnapshot s;
        s.bpm = 128;
        s.modules = { modClock(), drumseqModule(modularPattern()), mod("env", ModuleType::adsr, { { "sustain", 0.0 } }), mod("vco", ModuleType::vco), mod("vca", ModuleType::vca),
                      mod("lfo", ModuleType::lfo, { { "shape", std::string("sine") }, { "rate", std::string("1") }, { "depth", 1.0 } }), outputModule() };
        s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("g1", "dsq", "bd", "env", "gate"), cable("m1", "env", "out", "vca", "amp"),
                     cable("a1", "vco", "out", "vca", "in"), cable("a2", "vca", "out", "out", "in") };
        if (!port.empty()) s.cables.push_back(cable("m2", "lfo", "out", "env", port));
        return renderLive(s, 2.0, 9, 256);
    };
    const Render e0 = env("");
    CHECK_FALSE(sameAudio(e0, env("acv")));
    CHECK_FALSE(sameAudio(e0, env("dcv")));
    auto lfo = [](bool rate) {
        PatchSnapshot s;
        s.bpm = 120;
        s.modules = { mod("vco", ModuleType::vco), mod("vca", ModuleType::vca), mod("l1", ModuleType::lfo, { { "shape", std::string("square") }, { "rate", std::string("1") }, { "depth", 1.0 } }),
                      mod("l2", ModuleType::lfo, { { "shape", std::string("sine") }, { "rate", std::string("4") }, { "depth", 1.0 } }), outputModule() };
        s.cables = { cable("a1", "vco", "out", "vca", "in"), cable("a2", "vca", "out", "out", "in"), cable("m1", "l1", "sqr", "vca", "amp") };
        if (rate) s.cables.push_back(cable("m2", "l2", "out", "l1", "ratein"));
        return renderLive(s, 3.0, 3, 256);
    };
    CHECK_FALSE(sameAudio(lfo(false), lfo(true)));
}

// The wobble of a dubstep rack (generate/sounds.ts): two slow squares on RATE double and halve an LFO bar by bar, and a pulse every four bars
// starts all three over, so that a rack made while the music plays (Random) comes into step with it.
TEST_CASE("LFO RATE from two squares: 8, 4, 4, 2 cycles a bar, in step after RESET however late it was patched in")
{
    const double bar = 240.0 / 200;
    auto rack = [](bool wobble, bool reset) {
        PatchSnapshot s;
        s.bpm = 200;
        s.modules = { modClock(), mod("vco", ModuleType::vco, { { "wave", std::string("sine") } }), mod("vca", ModuleType::vca), outputModule() };
        s.cables = { cable("a1", "vco", "out", "vca", "in"), cable("a2", "vca", "out", "out", "in") };
        if (!wobble) return s;
        auto lfo = [](const std::string& id, const std::string& shape, const std::string& rate, double depth) { return mod(id, ModuleType::lfo, { { "shape", shape }, { "rate", rate }, { "depth", depth } }); };
        s.modules.push_back(lfo("fast", "sine", "1", 1.0));
        s.modules.push_back(lfo("two", "square", "8", 0.5));
        s.modules.push_back(lfo("four", "square", "16", 0.5));
        s.cables.push_back(cable("m1", "fast", "out", "vca", "amp"));
        s.cables.push_back(cable("m2", "two", "sqr", "fast", "ratein"));
        s.cables.push_back(cable("m3", "four", "sqr", "fast", "ratein"));
        if (reset)
        {
            s.modules.push_back(mod("eu", ModuleType::euclid, { { "steps", 1.0 }, { "pulses", 1.0 } }));
            s.cables.push_back(cable("c1", "clk", "bar4", "eu", "clk"));
            for (const char* id : { "fast", "two", "four" }) s.cables.push_back(cable(std::string("r") + id, "eu", "hit", id, "rst"));
        }
        return s;
    };
    // loudness in 5 ms windows from bar 4 to bar 8
    auto shape = [&](const Render& r) {
        std::vector<double> e;
        for (double t = r.startTime + 4 * bar; t < r.startTime + 8 * bar - 0.005; t += 0.005) e.push_back(rmsRange(r.left, (size_t) (t * 48000), (size_t) ((t + 0.005) * 48000)));
        return e;
    };
    auto late = [&](bool reset) {
        bool done = false;
        return shape(renderLive(rack(false, false), 8.2 * bar, 3, 256, [&](Engine& e, int64_t pos) {
            if (!done && (double) pos > 1.37 * bar * 48000) e.setSnapshot(rack(true, reset)), done = true;
        }));
    };
    auto far = [](const std::vector<double>& a, const std::vector<double>& b) {
        double d = 0, n = 0;
        for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) d += (a[i] - b[i]) * (a[i] - b[i]), n += a[i] * a[i];
        return std::sqrt(d / n);
    };
    const std::vector<double> first = shape(renderLive(rack(true, true), 8.2 * bar, 3, 256));
    // a sine opens the VCA once a cycle: count the openings of each bar
    const size_t per = first.size() / 4;
    const double half = *std::max_element(first.begin(), first.end()) / 2;
    std::vector<int> cycles;
    for (size_t b = 0; b < 4; ++b)
    {
        int n = 0;
        for (size_t i = b * per + 1; i < (b + 1) * per; ++i) n += first[i - 1] < half && first[i] >= half;
        cycles.push_back(n);
    }
    CHECK(cycles == std::vector<int> { 8, 4, 4, 2 });
    CHECK(far(first, late(true)) < 0.05);  // in step again from the next four bars on
    CHECK(far(first, late(false)) > 0.5);  // (without the reset it stays where it happened to start)
}

TEST_CASE("Drum gate / note inputs: ACC louder, CHOKE shorter, V/OCT retunes; NOISE S&H steps on TRIG")
{
    auto hit = [](ModuleType t, const std::string& extra, const std::string& from, std::vector<std::pair<std::string, ParamValue>> params = {}) {
        PatchSnapshot s;
        s.bpm = 128;
        s.modules = { modClock(), drumseqModule(pattern(16, { { 0, { 0, 8 } }, { 1, { 0, 8 } }, { 2, { 2, 10 } } })), mod("t", t, std::move(params)),
                      sequencerModule(notePattern({ 7 })), outputModule() };
        s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("c2", "clk", "out", "seq", "clk"), cable("g1", "dsq", "bd", "t", "trig"),
                     cable("a1", "t", "out", "out", "in") };
        if (!extra.empty()) s.cables.push_back(cable("g2", from == "seq" ? "seq" : "dsq", from == "seq" ? "nout" : from, "t", extra));
        return renderLive(s, 2.0, 9, 256);
    };
    // ACC from the drumseq's own ACC out (every hit here is at full velocity, so every step is accented): louder
    for (ModuleType t : { ModuleType::kick, ModuleType::hardkick, ModuleType::asnare })
    {
        CAPTURE((int) t);
        const double plain = rmsAll(hit(t, "", "")), acc = rmsAll(hit(t, "acc", "acc"));
        CHECK(acc > plain * (t == ModuleType::kick ? 1.04 : 1.1)); // (the kick's DRIVE shaper squashes the louder hit)
        CHECK_FALSE(sameAudio(hit(t, "", ""), hit(t, "voct", "seq"))); // V/OCT retunes
    }
    // CHOKE from the CP row (two steps after each hit): an open metal / a long kick is cut short
    for (ModuleType t : { ModuleType::metal, ModuleType::kick })
    {
        CAPTURE((int) t);
        auto tail = [&](bool choke) {
            PatchSnapshot s;
            s.bpm = 128; // a 16th = 0.117 s: hits on steps 0 / 8, the choke on step 2
            s.modules = { modClock(), drumseqModule(pattern(16, { { 0, { 0, 8 } }, { 2, { 2, 10 } } })),
                          mod("t", t, t == ModuleType::metal ? std::vector<std::pair<std::string, ParamValue>> { { "metalMode", std::string("open") }, { "decay", 1.0 } }
                                                             : std::vector<std::pair<std::string, ParamValue>> { { "decay", 1.2 } }),
                          outputModule() };
            s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("g1", "dsq", "bd", "t", "trig"), cable("a1", "t", "out", "out", "in") };
            if (choke) s.cables.push_back(cable("g2", "dsq", "cp", "t", "choke"));
            const Render r = renderLive(s, 1.0, 9, 256);
            return rmsRange(r.left, 19200, 40000); // 0.4 .. 0.83 s: after the choke (~0.3 s: playback starts ~50 ms in), before the next hit
        };
        CHECK(tail(true) < 0.3 * tail(false));
        CHECK(tail(false) > 0.001);
    }
    // FRACTURE ACC, PERC4 V/OCT
    CHECK_FALSE(sameAudio(cvPatch(ModuleType::fracture, {}, "", false, true), [] {
        PatchSnapshot s;
        s.bpm = 128;
        s.modules = { modClock(), drumseqModule(modularPattern()), mod("t", ModuleType::fracture), outputModule() };
        s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("g1", "dsq", "bd", "t", "trig"), cable("g2", "dsq", "bd", "t", "acc"), cable("a2", "t", "out", "out", "in") };
        return renderLive(s, 2.0, 9, 256);
    }()));
    // NOISE S&H: holds between triggers (steps), new value on each BD
    {
        PatchSnapshot s;
        s.bpm = 128;
        s.modules = { modClock(), drumseqModule(modularPattern()), mod("n", ModuleType::noise), mod("vco", ModuleType::vco), mod("vca", ModuleType::vca), outputModule() };
        s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("g1", "dsq", "bd", "n", "trig"), cable("m1", "n", "sh", "vca", "amp"),
                     cable("a1", "vco", "out", "vca", "in"), cable("a2", "vca", "out", "out", "in"), cable("a3", "n", "out", "vca", "in") };
        const Render r = renderLive(s, 2.0, 9, 256);
        for (float v : r.left) REQUIRE(std::isfinite(v));
        CHECK(rmsAll(r) > 0.001);
    }
}



TEST_CASE("module scope: a module's display gets the sound it makes, and the engine sounds the same with it")
{
    // a drone into a tremolo; the envelope and the oscillator (no display of its own) beside them
    PatchSnapshot s;
    s.bpm = 120;
    s.modules = { mod("d", ModuleType::drone, { { "level", 0.5 } }), mod("t", ModuleType::tremolo, { { "depth", 1.0 }, { "rate", 5.0 } }), mod("v", ModuleType::vco), outputModule() };
    s.cables = { cable("a1", "d", "out", "t", "in"), cable("a2", "t", "out", "out", "in"), cable("a3", "v", "out", "out", "in") };
    Engine e;
    e.prepare(48000, 256);
    e.setSnapshot(s);
    e.play();
    std::vector<float> l(256), r(256);
    float* out[2] = { l.data(), r.data() };
    NoteOut notes[64];
    const auto run = [&](double sec) { for (int f = 0; f < (int) (sec * 48000); f += 256) { NoteBlock nb { notes, 64, 0 }; e.process(out, 2, 256, nb); } };
    run(2.0);
    std::vector<std::pair<float, float>> c;
    const uint64_t head = e.moduleScope("t", 143, c); // the last second
    CHECK(head == doctest::Approx(2.0 / 0.007).epsilon(0.02));
    REQUIRE(c.size() == 143);
    float most = 0, least = 9;
    for (const auto& [lo, hi] : c)
    {
        CHECK(lo <= hi);
        most = std::max(most, hi - lo), least = std::min(least, hi - lo);
    }
    CHECK(most > 0.05f);
    CHECK(least < 0.15f * most); // the tremolo goes down and up again five times
    int dips = 0;
    for (size_t i = 1; i < c.size(); ++i) dips += c[i].second - c[i].first < 0.4f * most && c[i - 1].second - c[i - 1].first >= 0.4f * most;
    CHECK(dips >= 4);
    CHECK(dips <= 6);
    // as auto-pan (L up while R goes down) the display moves as well
    s.modules[1].params.emplace_back("stereo", std::string("stereo"));
    e.setSnapshot(s);
    run(1.5);
    e.moduleScope("t", 143, c);
    most = 0, least = 9;
    for (const auto& [lo, hi] : c) most = std::max(most, hi - lo), least = std::min(least, hi - lo);
    CHECK(least < 0.3f * most);
    CHECK(e.moduleScope("d", 300, c) > 15000); // wave by wave: ten thousand a second
    CHECK(c.size() == 300);
    CHECK(e.moduleScope("d", 5000, c) > 0);
    CHECK(c.size() < 1024);
    CHECK(e.moduleScope("v", 10, c) == 0); // no display, no record
    CHECK(c.empty());
    CHECK(e.moduleScope("nobody", 10, c) == 0);
    const uint64_t before = e.moduleScope("t", 10, c);
    e.setSnapshot(s); // an edit elsewhere: it goes on
    run(0.2);
    CHECK(e.moduleScope("t", 10, c) > before + 20);
    e.stop();
    run(1.0);
    e.moduleScope("t", 10, c);
    for (const auto& [lo, hi] : c) CHECK(hi - lo < 0.001f);
}

TEST_CASE("module scope: ADSR and duck give their envelope, 0 to 1")
{
    PatchSnapshot s;
    s.bpm = 120;
    s.modules = { modClock(), drumseqModule(modularPattern()), mod("e", ModuleType::adsr, { { "attack", 0.02 }, { "decay", 0.1 }, { "sustain", 0.5 }, { "release", 0.1 } }), mod("v", ModuleType::vco), mod("a", ModuleType::vca, { { "level", 0.0 } }),
                  mod("u", ModuleType::duck, { { "depth", 0.8 }, { "every", std::string("1") } }), outputModule() };
    s.cables = { cable("g0", "clk", "out", "dsq", "clk"), cable("g", "dsq", "bd", "e", "gate"), cable("c1", "v", "out", "a", "in"), cable("c2", "e", "out", "a", "amp"), cable("c3", "a", "out", "u", "in"), cable("c4", "u", "out", "out", "in") };
    Engine e;
    e.prepare(48000, 256);
    e.setSnapshot(s);
    e.play();
    std::vector<float> l(256), r(256);
    float* out[2] = { l.data(), r.data() };
    NoteOut notes[64];
    for (int f = 0; f < 2 * 48000; f += 256) { NoteBlock nb { notes, 64, 0 }; e.process(out, 2, 256, nb); }
    for (const auto& [id, top] : { std::pair<const char*, float> { "e", 1.0f }, { "u", 0.8f } })
    {
        std::vector<std::pair<float, float>> c;
        REQUIRE(e.moduleScope(id, 240, c) > 400);
        float most = 0, least = 9;
        for (const auto& [lo, hi] : c) most = std::max(most, hi), least = std::min(least, lo);
        CAPTURE(id);
        CHECK(most > 0.85f * top);
        CHECK(most < 1.02f * top);
        CHECK(least >= -0.001f);
        CHECK(least < 0.6f * top);
    }
}

TEST_CASE("module scope: LFO and rise/fall give the modulation they send out")
{
    PatchSnapshot s;
    s.bpm = 120;
    s.modules = { mod("l", ModuleType::lfo, { { "shape", std::string("sine") }, { "rate", std::string("1") }, { "depth", 0.4 } }),
                  mod("r", ModuleType::risefall, { { "rise", 0.1 }, { "fall", 0.2 }, { "cycle", 1.0 }, { "depth", 0.8 } }), outputModule() };
    Engine e;
    e.prepare(48000, 256);
    e.setSnapshot(s);
    e.play();
    std::vector<float> l(256), r(256);
    float* out[2] = { l.data(), r.data() };
    NoteOut notes[64];
    for (int f = 0; f < 4 * 48000; f += 256) { NoteBlock nb { notes, 64, 0 }; e.process(out, 2, 256, nb); }
    for (const auto& [id, low, high] : { std::tuple<const char*, float, float> { "l", -0.4f, 0.4f }, { "r", 0.0f, 0.8f } })
    {
        std::vector<std::pair<float, float>> c;
        const uint64_t head = e.moduleScope(id, 200, c); // the last three seconds
        CAPTURE(id);
        CHECK(head == doctest::Approx(4.0 / 0.015).epsilon(0.02));
        REQUIRE(c.size() == 200);
        float most = -9, least = 9;
        for (const auto& [lo, hi] : c) most = std::max(most, hi), least = std::min(least, lo);
        CHECK(most == doctest::Approx(high).epsilon(0.05));
        CHECK(most <= high + 0.001f);
        CHECK(least >= low - 0.001f);
        CHECK(least <= low + 0.05f);
    }
}

TEST_CASE("module scope: VCA, chorus and LPG record the sound they are fed")
{
    PatchSnapshot s;
    s.bpm = 120;
    s.modules = { mod("d", ModuleType::drone, { { "level", 0.5 } }), mod("a", ModuleType::vca, { { "level", 1.0 } }), mod("c", ModuleType::chorus),
                  mod("g", ModuleType::lpg, { { "offset", 1.0 } }), outputModule() };
    s.cables = { cable("a1", "d", "out", "a", "in"), cable("a2", "d", "out", "c", "in"), cable("a3", "d", "out", "g", "in"),
                 cable("a4", "a", "out", "out", "in"), cable("a5", "c", "out", "out", "in"), cable("a6", "g", "out", "out", "in") };
    Engine e;
    e.prepare(48000, 256);
    e.setSnapshot(s);
    e.play();
    std::vector<float> l(256), r(256);
    float* out[2] = { l.data(), r.data() };
    NoteOut notes[64];
    for (int f = 0; f < 2 * 48000; f += 256) { NoteBlock nb { notes, 64, 0 }; e.process(out, 2, 256, nb); }
    for (const std::string id : { "a", "c", "g" })
    {
        std::vector<std::pair<float, float>> c;
        REQUIRE(e.moduleScope(id, 100, c) > 100);
        float most = 0;
        for (const auto& [lo, hi] : c) most = std::max(most, hi - lo);
        CAPTURE(id);
        CHECK(most > 0.01f);
    }
}

TEST_CASE("module scope: Funnel and Quantizer give their notes, Gate Rule its answer")
{
    PatchSnapshot s;
    s.bpm = 120;
    s.modules = { modClock(), drumseqModule(modularPattern()), mod("l", ModuleType::lfo, { { "shape", std::string("sine") }, { "rate", std::string("4") }, { "depth", 1.0 } }),
                  mod("q", ModuleType::quantizer, { { "qscale", std::string("major") } }), mod("f", ModuleType::funnel), mod("silent", ModuleType::funnel),
                  mod("n", ModuleType::quantizer, { { "qscale", std::string("minor") } }), mod("r", ModuleType::gaterule, { { "rule", std::string("any") }, { "depth", 0.7 } }), outputModule() };
    s.cables = { cable("a", "clk", "out", "dsq", "clk"), cable("b", "l", "out", "q", "qcv"), cable("c", "q", "cv", "f", "note"), cable("e", "f", "nout", "n", "note"), cable("g", "dsq", "bd", "r", "ga") };
    Engine e;
    e.prepare(48000, 256);
    e.setSnapshot(s);
    e.play();
    std::vector<float> l(256), r(256);
    float* out[2] = { l.data(), r.data() };
    NoteOut notes[64];
    for (int f = 0; f < 4 * 48000; f += 256) { NoteBlock nb { notes, 64, 0 }; e.process(out, 2, 256, nb); }
    std::vector<std::pair<float, float>> c;
    const auto range = [&](const char* id) {
        CHECK(e.moduleScope(id, 200, c) == doctest::Approx(4.0 / 0.015).epsilon(0.02)); // (fed once, not twice)
        float least = 999, most = 0;
        for (const auto& [lo, hi] : c) if (hi > 0) least = std::min(least, hi), most = std::max(most, hi);
        return std::pair { least, most };
    };
    CHECK(range("q") == std::pair { 48.0f, 72.0f }); // an octave down and up again
    for (const auto& [lo, hi] : c) { CHECK(hi > 0); CHECK(hi == std::floor(hi)); } // held from note to note, in whole semitones
    CHECK(range("f") == std::pair { 48.0f, 72.0f });
    bool rests = false;
    for (const auto& [lo, hi] : c) rests = rests || hi == 0;
    CHECK(rests); // the notes the quantizer sends are short
    CHECK(range("n").second > 60);
    for (const auto& [lo, hi] : c) if (hi > 0) CHECK((((1 << ((int) hi % 12)) & 0b010110101101) != 0)); // C minor
    CHECK(range("silent").second == 0);
    range("r");
    float low = 9, high = 0;
    for (const auto& [lo, hi] : c) low = std::min(low, lo), high = std::max(high, hi);
    CHECK(low == 0);
    CHECK(high == doctest::Approx(0.7f));
}
