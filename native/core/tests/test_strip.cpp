// The mixer's channel strip (internal `strip` node): exact while neutral, stereo throughout, no steps when it is touched, and its meter.
#include "ModularUtil.h"
#include "modules/Strip.h"

#include <doctest/doctest.h>

#include <cmath>
#include <functional>
#include <tuple>

using namespace phase;
using namespace phase::test;

namespace
{
using Params = std::vector<std::pair<std::string, ParamValue>>;
ModuleSnapshot strip(const std::string& id, Params p = {})
{
    ModuleSnapshot m;
    m.id = id, m.type = ModuleType::strip, m.params = std::move(p);
    return m;
}
ModuleSnapshot fx(ModuleType t, const std::string& id, Params p = {})
{
    ModuleSnapshot m;
    m.id = id, m.type = t, m.params = std::move(p);
    return m;
}
/** osc -> chain... -> out */
PatchSnapshot line(std::vector<ModuleSnapshot> chain, double pan = 0, double freq = 220)
{
    PatchSnapshot s;
    s.bpm = 128;
    s.modules = { oscModule("osc", freq, 0.5) };
    setParam(s.modules[0], "pan", pan);
    std::string at = "osc";
    for (auto& m : chain)
    {
        s.cables.push_back(cable("to-" + m.id, at, "out", m.id, "in"));
        at = m.id;
        s.modules.push_back(std::move(m));
    }
    s.cables.push_back(cable("last", at, "out", "out", "in"));
    s.modules.push_back(outputModule());
    return s;
}
/** The sharpest corner of a signal from frame `a`: a step of height h shows as h, a 220 Hz tone as next to nothing. */
double corner(const std::vector<float>& x, size_t a = 0)
{
    double m = 0;
    for (size_t i = std::max<size_t>(a, 2); i < x.size(); ++i) m = std::max(m, std::fabs((double) x[i] - 2.0 * x[i - 1] + x[i - 2]));
    return m;
}
double level(const Render& r, bool right = false) { return rms(right ? r.right : r.left, r.left.size() / 2, r.left.size()); }
double db(double a, double b) { return 20 * std::log10(a / b); }

/** Plays `from`, sends `to` after 0.4 s and `from` again after 0.8 s (an undo). */
Render touched(const PatchSnapshot& from, const PatchSnapshot& to, const PatchSnapshot& back)
{
    int sent = 0;
    return renderLive(from, 1.3, 1, 256, [&](Engine& e, int64_t pos) {
        if (sent == 0 && pos > 19200) e.setSnapshot(to), sent = 1;
        if (sent == 1 && pos > 38400) e.setSnapshot(back), sent = 2;
    });
}
} // namespace

TEST_CASE("Strip: neutral, it changes no sample (mono, panned, stereo, and the pan a mono effect carries on)")
{
    const Params crush { { "bits", 6.0 }, { "mix", 1.0 } };
    for (const double pan : { 0.0, -0.6 })
    {
        CAPTURE(pan);
        const Render a = renderLive(line({}, pan), 0.4), b = renderLive(line({ strip("s") }, pan), 0.4);
        CHECK(a.left == b.left);
        CHECK(a.right == b.right);
        const Render c = renderLive(line({ fx(ModuleType::bitcrusher, "bit", crush) }, pan), 0.4),
                     d = renderLive(line({ strip("s"), fx(ModuleType::bitcrusher, "bit", crush) }, pan), 0.4);
        CHECK(c.left == d.left);
        CHECK(c.right == d.right);
        if (pan != 0) CHECK(d.left != d.right);
    }
    const auto wide = [] { return fx(ModuleType::chorus, "cho", { { "stereo", std::string("stereo") }, { "mix", 1.0 } }); };
    const Render a = renderLive(line({ wide() }), 0.4), b = renderLive(line({ wide(), strip("s") }), 0.4);
    REQUIRE(a.left != a.right);
    CHECK(a.left == b.left);
    CHECK(a.right == b.right);
}

TEST_CASE("Strip: one that nothing leaves is only a meter")
{
    PatchSnapshot s = line({});
    const Render plain = renderLive(s, 0.4);
    s.modules.push_back(strip("tap"));
    s.cables.push_back(cable("t", "osc", "out", "tap", "in"));
    float l = 0, r = 0;
    const Render tapped = renderLive(s, 0.4, 1, 256, [&](Engine& e, int64_t) {
        e.takeStripPeaks([&](const std::string& id, float a, float b) {
            CHECK(id == "tap");
            l = std::max(l, a), r = std::max(r, b);
        });
    });
    CHECK(plain.left == tapped.left);
    CHECK(l > 0.1f);
    CHECK(l == r);
}

TEST_CASE("Strip: the meter reads the highest sample of each side, after gain and pan, and starts over when read")
{
    PatchSnapshot s = line({ strip("s", { { "gain", 0.5 }, { "pan", -1.0 } }) });
    Engine e;
    e.prepare(48000, 480);
    e.setSnapshot(s);
    e.play();
    std::vector<float> a(480), b(480);
    float* out[2] = { a.data(), b.data() };
    std::vector<NoteOut> nb(16);
    NoteBlock notes { nb.data(), 16, 0 };
    float top = 0, l = 0, r = 0;
    const auto read = [&] { e.takeStripPeaks([&](const std::string&, float x, float y) { l = x, r = y; }); };
    for (int i = 0; i < 20; ++i)
    {
        e.process(out, 2, 480, notes);
        for (float x : a) top = std::max(top, std::fabs(x));
    }
    read();
    REQUIRE(top > 0.05f);
    CHECK(l == doctest::Approx(top / (0.8 * 0.8)).epsilon(0.02)); // (the output has the master volume on it)
    CHECK(r == 0);
    read();
    CHECK(l == 0);
}

TEST_CASE("Strip: gain, EQ, low cut and pan do what they say, from the first frame on")
{
    const auto at = [&](double hz, Params p) { return level(renderLive(line({ strip("s", std::move(p)) }, 0, hz), 0.5)); };
    CHECK(db(at(220, { { "gain", 0.5 } }), at(220, {})) == doctest::Approx(-6.02).epsilon(0.01));
    CHECK(db(at(30, { { "low", 9.0 } }), at(30, {})) == doctest::Approx(9).epsilon(0.05));
    CHECK(db(at(3000, { { "low", 9.0 } }), at(3000, {})) == doctest::Approx(0).epsilon(0.1));
    CHECK(db(at(2000, { { "mid", -8.0 }, { "midfreq", 2000.0 } }), at(2000, {})) == doctest::Approx(-8).epsilon(0.05));
    CHECK(db(at(60, { { "lowcut", 240.0 } }), at(60, {})) < -20);
    CHECK(db(at(3000, { { "lowcut", 240.0 } }), at(3000, {})) > -0.2);
    const Render right = renderLive(line({ strip("s", { { "pan", 1.0 } }) }), 0.3);
    CHECK(level(right) == 0);
    CHECK(level(right, true) > 0.05);
    // an export is right at once: no glide in from neutral
    const Render half = renderLive(line({ strip("s", { { "gain", 0.5 } }) }), 0.1), full = renderLive(line({ strip("s") }), 0.1);
    for (size_t i = 0; i < 600; ++i) REQUIRE(half.left[i] == doctest::Approx(0.5 * full.left[i]).epsilon(1e-4));
}

TEST_CASE("Strip: a stereo sound stays stereo through all sections")
{
    const auto wide = [] { return fx(ModuleType::chorus, "cho", { { "stereo", std::string("stereo") }, { "mix", 1.0 } }); };
    const Render r = renderLive(line({ wide(), strip("s", { { "low", 6.0 }, { "high", -6.0 }, { "lowcut", 60.0 }, { "comp", 0.6 }, { "gain", 0.7 } }) }), 0.5);
    double side = 0;
    for (size_t i = r.left.size() / 2; i < r.left.size(); ++i) side = std::max(side, std::fabs((double) r.left[i] - r.right[i]));
    CHECK(side > 0.005);
}

TEST_CASE("Strip: the compressor evens out levels, and the fader before it does not change that")
{
    const auto at = [&](double oscLevel, Params p) {
        PatchSnapshot s = line({ strip("s", std::move(p)) });
        setParam(s.modules[0], "level", oscLevel);
        return level(renderLive(s, 1.0));
    };
    const Params squeeze { { "comp", 0.7 } };
    const double loud = at(0.8, squeeze), soft = at(0.2, squeeze);
    CHECK(db(at(0.8, {}), at(0.2, {})) > 11);
    CHECK(db(loud, soft) < 6);
    CHECK(db(loud, soft) > 0);
    // half the fader, twice the ears: the same squeeze, 6 dB lower
    CHECK(db(at(0.4, { { "comp", 0.7 }, { "sens", 2.0 } }), loud) == doctest::Approx(-6.02).epsilon(0.02));
}

TEST_CASE("Strip: touching it, and undoing that while it plays, makes no step")
{
    // the live patch: the strip is only a meter until it is touched, then it stays in the signal
    PatchSnapshot tap = line({});
    tap.modules.push_back(strip("s"));
    tap.cables.push_back(cable("t", "osc", "out", "s", "in"));
    const double calm = corner(renderLive(tap, 1.0).left, 4000);
    const double step = 0.2; // what an unglided change would show (the tone is at 0.3 or so)
    for (const Params& p : { Params { { "gain", 0.0 } }, Params { { "gain", 2.0 } }, Params { { "low", 12.0 } }, Params { { "mid", -12.0 }, { "midfreq", 220.0 } }, Params { { "high", 12.0 } },
                             Params { { "lowcut", 500.0 } }, Params { { "lowcut", 21.0 } }, Params { { "comp", 1.0 } }, Params { { "pan", 1.0 } },
                             Params { { "low", -12.0 }, { "lowcut", 120.0 }, { "comp", 0.5 }, { "gain", 1.5 }, { "pan", -0.5 } } })
    {
        CAPTURE(p[0].first);
        const Render r = touched(tap, line({ strip("s", p) }), line({ strip("s") }));
        const double worst = std::max(corner(r.left, 4000), corner(r.right, 4000));
        CAPTURE(worst);
        CHECK(worst < calm + 0.02 * step);
        // back at neutral it is the straight signal again (a compressor's release takes a moment)
        const Render same = renderLive(tap, 1.3);
        double off = 0;
        for (size_t i = r.left.size() - 2000; i < r.left.size(); ++i) off = std::max(off, std::fabs((double) r.left[i] - same.left[i]));
        CHECK(off < 0.02);
    }
}

TEST_CASE("Strip: the song turns its knobs, without steps")
{
    const auto song = [](const std::string& param, double from, double to, bool behind = false) {
        PatchSnapshot s = line(behind ? std::vector<ModuleSnapshot> { strip("s"), fx(ModuleType::distortion, "d", { { "drive", 0.0 }, { "mix", 0.0 } }) } : std::vector<ModuleSnapshot> { strip("s") });
        s.song.enabled = true;
        SongPartSnapshot part;
        part.bars = 2;
        s.song.parts.push_back(part);
        AutoPointSnapshot a, b;
        a.step = 0, a.v = from, b.step = 16, b.v = to;
        s.song.automation.push_back({ "s", param, { a, b } });
        return renderLive(s, 3.4);
    };
    PatchSnapshot still = line({ strip("s") });
    const Render plain = renderLive(still, 3.4);
    const double calm = corner(plain.left, 4000);
    const auto part = [](const std::vector<float>& x, double from, double to) { return rms(x, (size_t) (from * 48000), (size_t) (to * 48000)); };
    const double loud = part(plain.left, 2.2, 3.2);

    const Render gain = song("gain", 1, 0.25); // a bar is 1.875 s
    CHECK(db(part(gain.left, 0.02, 0.1), loud) > -1);
    CHECK(db(part(gain.left, 2.2, 3.2), loud) == doctest::Approx(-12.04).epsilon(0.01));
    CHECK(corner(gain.left, 4000) < calm + 0.004);

    const Render low = song("low", 0, -12); // the shelf: a 220 Hz tone loses a part of it
    CHECK(db(part(low.left, 2.2, 3.2), loud) < -2);
    CHECK(corner(low.left, 4000) < calm + 0.004);

    const Render cut = song("lowcut", 20, 500);
    CHECK(db(part(cut.left, 2.2, 3.2), loud) < -10);

    for (const bool behind : { false, true }) // (true: a mono effect after it keeps the place)
    {
        CAPTURE(behind);
        const Render pan = song("pan", -1, 1, behind); // from one side to the other, although the knob itself is in the middle
        CHECK(part(pan.left, 0.05, 0.1) > 4 * part(pan.right, 0.05, 0.1));
        CHECK(part(pan.right, 2.2, 3.2) > 50 * part(pan.left, 2.2, 3.2));
    }
}

TEST_CASE("Master: the song turns its knobs, without steps, whatever the block size")
{
    struct MasterOn // (the tests leave it out)
    {
        MasterOn() { Engine::setMasterBypassForTests(false); }
        ~MasterOn() { Engine::setMasterBypassForTests(true); }
    } on;
    const auto song = [](std::vector<AutoLaneSnapshot> lanes, double volume = 0.8, double freq = 220) {
        PatchSnapshot s = line({}, 0, freq);
        s.master.volume = volume;
        s.song.enabled = true;
        SongPartSnapshot part;
        part.bars = 2;
        s.song.parts.push_back(part);
        s.song.automation = std::move(lanes);
        return s;
    };
    const auto ramp = [](const std::string& param, double from, double to) {
        AutoPointSnapshot a, b;
        a.step = 0, a.v = from, b.step = 16, b.v = to;
        return AutoLaneSnapshot { "strip:master", param, { a, b } };
    };
    const auto part = [](const Render& r, double from, double to) { return rms(r.left, (size_t) (from * 48000), (size_t) (to * 48000)); };
    const Render plain = renderLive(song({}), 3.4);
    const double calm = corner(plain.left, 4000), loud = part(plain, 2.2, 3.2);

    const Render down = renderLive(song({ ramp("volume", 0.8, 0.2) }), 3.4); // (the volume counts squared)
    CHECK(db(part(down, 0.05, 0.1), part(plain, 0.05, 0.1)) > -1.5);
    CHECK(db(part(down, 2.2, 3.2), loud) == doctest::Approx(-24.08).epsilon(0.02));
    CHECK(corner(down.left, 4000) < calm + 0.004);

    CHECK(db(part(renderLive(song({ ramp("lowcut", 10, 400) }, 0.8, 110), 3.4), 2.2, 3.2), part(renderLive(song({}, 0.8, 110), 3.4), 2.2, 3.2)) < -12);
    const Render low = renderLive(song({ ramp("highcut", 20000, 1000) }, 0.8, 4000), 3.4);
    CHECK(db(part(low, 2.2, 3.2), part(low, 0.1, 0.2)) < -15);
    CHECK(corner(renderLive(song({ ramp("drive", 0, 1), ramp("glue", 0, 1) }), 3.4).left, 4000) < calm + 0.02);

    const auto apart = [&](const PatchSnapshot& p) {
        const Render a = renderLive(p, 3, 1, 64), b = renderLive(p, 3, 1, 1024);
        double off = 0;
        for (size_t i = 0; i < std::min(a.left.size(), b.left.size()); ++i) off = std::max(off, std::fabs((double) a.left[i] - b.left[i]));
        return off;
    };
    for (const auto& l : { ramp("volume", 0.2, 0.9), ramp("lowcut", 10, 200), ramp("highcut", 20000, 2000), ramp("drive", 0, 0.5), ramp("glue", 0, 1) }) { CAPTURE(l.param); CHECK(apart(song({ l })) == 0); }

    // a knob turned while it plays does not bring the others back
    int sent = 0;
    const PatchSnapshot quiet = song({ { "strip:master", "volume", { { 0, 0.1, false } } } });
    PatchSnapshot turned = quiet;
    turned.master.glue = 0.41;
    const Render held = renderLive(quiet, 3.0, 1, 256, [&](Engine& e, int64_t pos) {
        if (sent == 0 && pos > 48000) e.setSnapshot(turned), sent = 1;
    });
    double peak = 0, usual = 0;
    for (size_t k = 24000; k < 95000; ++k) peak = std::max(peak, std::fabs((double) held.left[k])), usual = std::max(usual, std::fabs((double) plain.left[k]));
    CHECK(sent == 1);
    CHECK(peak < 0.02 * usual);
}

TEST_CASE("Automation: what is read while rendering turns on the same sample whatever the block size, strip, plug module and master alike")
{
    const double bar = 60.0 / 128 * 4;
    PatchSnapshot s;
    s.bpm = 128;
    s.modules = { fx(ModuleType::swarm, "sw", {}), strip("s"), outputModule() };
    s.cables = { cable("a", "sw", "out", "s", "in"), cable("b", "s", "out", "out", "in") };
    s.song.enabled = true;
    SongPartSnapshot part;
    part.bars = 4;
    s.song.parts.push_back(part);
    const Render dry = renderLive(s, 2.4, 1, 128);
    double first = 0;
    for (const auto& [module, param, usual] : { std::tuple { "s", "gain", 1.0 }, std::tuple { "sw", "level", 0.6 }, std::tuple { "strip:master", "volume", 0.8 } })
    {
        CAPTURE(module);
        PatchSnapshot q = s;
        setParam(q.modules[0], "level", 0.6), q.master.volume = 0.8;
        const Render ref = renderLive(q, 2.4, 1, 128);
        q.song.automation = { { module, param, { { 0, usual, true }, { 16, 0, false } } } };
        const Render whole = renderLive(q, 2.4, 1, 128);
        size_t i = 72000;
        while (i < whole.left.size() && std::fabs(whole.left[i] - ref.left[i]) < 1e-6) ++i;
        const double at = (double) i / 48000 - 0.08 - bar; // (playing starts after 80 ms)
        CAPTURE(at);
        CHECK(at > -0.0125);
        CHECK(at < -0.010);
        if (first == 0) first = at;
        CHECK(at == doctest::Approx(first).epsilon(0.1));
        for (int block : { 64, 100, 480, 1024 })
        {
            CAPTURE(block);
            const Render o = renderLive(q, 2.4, 1, block);
            double off = 0;
            for (size_t k = 0; k < std::min(o.left.size(), whole.left.size()); ++k) off = std::max(off, std::fabs((double) o.left[k] - whole.left[k]));
            CHECK(off == 0);
        }
    }
}

TEST_CASE("Strip: the sound does not depend on how the frames are cut up")
{
    TimeGrid grid;
    grid.sr = 48000, grid.invSr = 1.0 / 48000;
    StripParams from, to;
    to.gain = 0.4, to.pan = 0.6, to.lowcut = 200, to.low = 9, to.mid = -7, to.midfreq = 500, to.high = 5, to.comp = 0.8;
    const auto play = [&](int chunk) {
        StripState st(1);
        std::vector<float> l(9600), r(9600);
        for (size_t i = 0; i < l.size(); ++i) l[i] = r[i] = (float) (0.5 * std::sin(0.03 * (double) i) + 0.2 * std::sin(0.41 * (double) i));
        const int turns[] = { 0, 2005, 6001, 9600 };
        for (int part = 0; part < 3; ++part)
            for (int f = turns[part]; f < turns[part + 1];)
            {
                const int n = std::min(chunk, turns[part + 1] - f);
                st.process(part == 1 ? to : from, l.data() + f, r.data() + f, true, n, grid, f);
                f += n;
            }
        l.insert(l.end(), r.begin(), r.end());
        return l;
    };
    const auto ref = play(128);
    for (int chunk : { 1, 16, 37, 100, 512 }) CHECK(play(chunk) == ref);
}

TEST_CASE("Automation: a plug module keeps knowing which of its inputs have a cable")
{
    PatchSnapshot s;
    s.bpm = 128;
    s.modules = { fx(ModuleType::sequencer, "seq"), fx(ModuleType::swarm, "sw"), outputModule() };
    s.cables = { cable("a", "seq", "nout", "sw", "note"), cable("b", "sw", "out", "out", "in") };
    s.song.enabled = true;
    SongPartSnapshot part;
    part.bars = 4;
    s.song.parts.push_back(part);
    CHECK(rms(renderLive(s, 1.5).left, 9600, 72000) < 1e-6); // the sequencer plays nothing: neither does it
    s.song.automation = { { "sw", "level", { { 0, 0.6, false } } } };
    CHECK(rms(renderLive(s, 1.5).left, 9600, 72000) < 1e-6);
}

TEST_CASE("Strip: a send that joins while playing comes in from silence, in an export it is there at once")
{
    const auto patch = [](bool send) {
        PatchSnapshot s = line({});
        if (!send) return s;
        s.modules.push_back(strip("send", { { "gain", 1.0 }, { "fade", true } }));
        s.cables.push_back(cable("a", "osc", "out", "send", "in"));
        s.cables.push_back(cable("b", "send", "out", "out", "in"));
        return s;
    };
    const double calm = corner(renderLive(patch(false), 1.0).left, 4000);
    int sent = 0;
    const Render r = renderLive(patch(false), 1.0, 1, 256, [&](Engine& e, int64_t pos) {
        if (!sent && pos > 19200) e.setSnapshot(patch(true)), sent = 1;
    });
    CHECK(corner(r.left, 4000) < 2 * calm + 0.004);
    CHECK(level(r) == doctest::Approx(2 * level(renderLive(patch(false), 1.0))).epsilon(0.02));
    const Render once = renderLive(patch(true), 0.1), plain = renderLive(patch(false), 0.1);
    for (size_t i = 0; i < 600; ++i) REQUIRE(once.left[i] == doctest::Approx(2.0 * plain.left[i]).epsilon(1e-4));
}

TEST_CASE("Strip: a broken sample does not silence the channel for good")
{
    StripState s(1);
    StripParams p;
    p.low = 6, p.lowcut = 100, p.comp = 0.5;
    TimeGrid grid;
    std::vector<float> x(kChunk);
    float last = 0;
    for (int c = 0; c < 200; ++c)
    {
        for (int i = 0; i < kChunk; ++i) x[(size_t) i] = 0.3f * std::sin(0.1f * (float) (c * kChunk + i));
        if (c == 50) x[7] = std::nanf("");
        s.process(p, x.data(), nullptr, false, kChunk, grid, c * kChunk);
        last = 0;
        for (float v : x) last = std::max(last, std::fabs(v));
    }
    CHECK(std::isfinite(x.back()));
    CHECK(last > 0.05f);
}
