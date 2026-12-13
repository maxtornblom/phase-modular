#include "phase/Rng.h"
#include "phase/Semantics.h"

#include <doctest/doctest.h>

using namespace phase;

TEST_CASE("Rng: mulberry32 u32 outputs match src/core/rng.ts (A1 reference vectors)")
{
    const uint32_t ref[3][5] = {
        { 2693262067u, 11749833u, 2265367787u, 4213581821u, 4159151403u },
        { 3153583793u, 1395857638u, 1225337227u, 2310499808u, 3759333107u },
        { 3093350482u, 166052715u, 1959330548u, 321813351u, 3277083196u },
    };
    for (uint32_t seed = 1; seed <= 3; ++seed)
    {
        Rng r(seed);
        for (int i = 0; i < 5; ++i) CHECK(r.nextU32() == ref[seed - 1][i]);
    }
}

TEST_CASE("Rng: next() doubles match vite-node output of the TS Rng")
{
    struct V
    {
        uint32_t seed;
        double v[5];
    };
    const V ref[] = {
        { 0, { 0.26642920868471265, 0.00032974570058286190, 0.22327202744781971, 0.14620214793831110, 0.46732782293111086 } },
        { 1, { 0.62707394058816135, 0.0027357211802154779, 0.52744703995995224, 0.98105096747167408, 0.96837789821438491 } },
        { 42, { 0.60110375192016363, 0.44829055899754167, 0.85246579349040985, 0.66973404143936932, 0.17481389874592423 } },
        { 3735928559u, { 0.94136961409822106, 0.26719574979506433, 0.77203335752710700, 0.35816076025366783, 0.47554167779162526 } },
        { 4294967295u, { 0.89642261411063373, 0.18947825673967600, 0.71565267816185951, 0.94405990932136774, 0.84523643157444894 } },
    };
    for (const V& x : ref)
    {
        Rng r(x.seed);
        for (double e : x.v) CHECK(r.next() == e); // exact: every output is k / 2^32
    }
    Rng a(7);
    const int ints[] = { 0, 0, 9, 6, 5 };
    for (int e : ints) CHECK(a.int_(0, 9) == e);
    Rng b(7);
    const uint32_t seeds[] = { 50271532u, 266108690u, 4195786334u };
    for (uint32_t e : seeds) CHECK(b.seed() == e);
}

TEST_CASE("stepFires: vectors from tests/core.test.ts and a seeded sequence")
{
    CHECK(stepFires(1, 0.3, 0, 0.99));
    CHECK_FALSE(stepFires(0.4, 0.3, 0, 0.0));
    CHECK(stepFires(0.4, 0.9, 0, 0.99));
    CHECK_FALSE(stepFires(0, 1, 1, 0));
    // TS: Rng(11), weights [1, .4, .7, .2] cycled, density .6, randomness .3 -> "10101010"
    Rng r(11);
    const double w[] = { 1, 0.4, 0.7, 0.2 };
    std::string s;
    for (int i = 0; i < 8; ++i) s += stepFires(w[i % 4], 0.6, 0.3, r.next()) ? '1' : '0';
    CHECK(s == "10101010");
}

TEST_CASE("humanize: rnd order (jitter first, velocity second) matches TS")
{
    Rng r(9);
    auto rnd = [&] { return r.next(); };
    const double ref[3][2] = { { 0.99704754339735957, 0.63316268393024799 },
                               { 0.99899694509878756, 0.63895234340243046 },
                               { 1.0021932831252460, 0.66498312441352758 } };
    for (int i = 0; i < 3; ++i)
    {
        const Humanized h = humanize(1.0, 0.8, 0.7, i == 1, rnd);
        CHECK(h.time == doctest::Approx(ref[i][0]).epsilon(1e-15));
        CHECK(h.vel == doctest::Approx(ref[i][1]).epsilon(1e-15));
    }
    int calls = 0;
    auto zero = [&] { ++calls; return 0.0; };
    CHECK(humanize(0.001, 1, 1, false, zero).time == 0.0); // clamped at 0
    CHECK(calls == 2);
}

TEST_CASE("semantics: chordRootAt, swingOffset, stepDur, songBarAt, gateTargetAt")
{
    const std::vector<int> prog { 0, 3, 4, 5 };
    const int64_t steps[] = { 0, 31, 32, 63, 64, 96, 127, 128, 200 };
    const int roots[] = { 0, 0, 3, 3, 4, 5, 5, 0, 4 };
    for (int i = 0; i < 9; ++i) CHECK(chordRootAt(prog, 2, steps[i]) == roots[i]);
    CHECK(chordRootAt({}, 2, 5) == 0);

    CHECK(swingOffset(3, 0.5, 0.125) == doctest::Approx(0.02625));
    CHECK(swingOffset(4, 0.5, 0.125) == 0);
    CHECK(stepDur(120) == doctest::Approx(0.125));

    SongSnapshot song;
    song.enabled = true;
    song.parts = { { "a", "A", 2, {} }, { "b", "B", 3, { "x" } } };
    const int64_t bars[] = { 0, 1, 4, 5, 6, -1, -6, 12 };
    const int64_t sb[] = { 3, 4, 2, 3, 4, 2, 2, 0 }; // TS songBarAt(song, bar, origin 2)
    for (int i = 0; i < 8; ++i) CHECK(songBarAt(song, bars[i], 2) == sb[i]);
    CHECK(gateTargetAt(song, "x", 2) == 0);
    CHECK(gateTargetAt(song, "x", 1) == 1);
    CHECK(gateTargetAt(song, "y", 2) == 1);
    song.enabled = false;
    CHECK(songBarAt(song, 3) == -1);
    CHECK(songBarAt(song, 3, 0, true) == 3);
    CHECK(gateTargetAt(song, "x", 2) == 1);
    song.enabled = true;
    song.parts.clear();
    CHECK_FALSE(songActive(song));
}

TEST_CASE("semantics: cableIsValid mirrors moduleSpecs port types")
{
    CHECK(cableIsValid(ModuleType::clock, "out", ModuleType::drums, "clk"));
    CHECK(cableIsValid(ModuleType::drums, "out", ModuleType::output, "in"));
    CHECK(cableIsValid(ModuleType::drums, "out", ModuleType::reverb, "in"));
    CHECK(cableIsValid(ModuleType::sequencer, "nout", ModuleType::drums, "trig"));
    CHECK(cableIsValid(ModuleType::lfo, "out", ModuleType::lowpass, "cut"));
    CHECK_FALSE(cableIsValid(ModuleType::lfo, "out", ModuleType::output, "in")); // mod -> audio
    CHECK_FALSE(cableIsValid(ModuleType::clock, "out", ModuleType::output, "in"));
    CHECK_FALSE(cableIsValid(ModuleType::drums, "clk", ModuleType::drums, "clk")); // wrong direction
    CHECK_FALSE(cableIsValid(ModuleType::drums, "out", ModuleType::output, "nope"));
    CHECK_FALSE(cableIsValid(ModuleType::unknown, "out", ModuleType::output, "in"));
    CHECK(moduleTypeFromName("flanger") == ModuleType::flanger);
    CHECK(std::string(moduleTypeName(ModuleType::sequencer)) == "sequencer");
    CHECK(moduleTypeFromName("bogus") == ModuleType::unknown);
}
