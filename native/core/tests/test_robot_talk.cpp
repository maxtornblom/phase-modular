// ROBOT TALK: every word sounds and ends, the four words and their order, SAY, WORD CV, SING.
#include "ModularUtil.h"
#include "modules/Plug.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <string>

using namespace phase;
using namespace phase::test;

namespace
{
struct Voice
{
    std::shared_ptr<PlugState> st = makePlug(ModuleType::robottalk, 7);
    PlugParams p;
    TimeGrid grid;
    int64_t f = 0;
    int done = 0;
    float cv = 0;
    bool cvPatched = false;
    int block = 128;

    Voice()
    {
        const PlugDef* d = plugDef(ModuleType::robottalk);
        for (int i = 0; i < d->count; ++i) p.v[(size_t) i] = (float) d->params[i].def;
        st->seed(5);
    }
    void set(const std::string& id, double x)
    {
        const PlugDef* d = plugDef(ModuleType::robottalk);
        for (int i = 0; i < d->count; ++i) if (id == d->params[i].id) { p.v[(size_t) i] = (float) x; return; }
        FAIL("no knob ", id);
    }
    void note(double midi = 45, double dur = 0.1, int port = 0) { st->onEvent(port, NoteEvent { grid.at(f), midi, 1, dur, false, false }); }
    std::vector<float> run(double seconds)
    {
        std::vector<float> out;
        for (int left = (int) (seconds * 48000); left > 0;)
        {
            const int n = std::min(block, left);
            float buf[128] {}, c[128];
            std::fill(c, c + 128, cv);
            PlugIo io;
            io.l = buf, io.n = n, io.grid = &grid, io.f0 = f;
            if (cvPatched) io.cv[0] = c;
            st->clearGates();
            st->process(p, io);
            done += st->gateCount();
            out.insert(out.end(), buf, buf + n);
            f += n, left -= n;
        }
        return out;
    }
};
double level(const std::vector<float>& x) { return rms(x, 0, x.size()); }
double spoken(const std::vector<float>& x) // seconds until it is quiet for good
{
    size_t last = 0;
    for (size_t i = 0; i < x.size(); ++i) if (std::fabs(x[i]) > 0.003f) last = i;
    return (double) last / 48000;
}
} // namespace

TEST_CASE("ROBOT TALK: every word is said and ends, at any pitch, speed and size")
{
    REQUIRE(robotTalkWords() == 36);
    std::string all;
    std::set<std::string> texts;
    for (int k = 0; k < robotTalkWords(); ++k) all += (k ? "|" : "") + std::string(robotTalkWord(k)), texts.insert(robotTalkWord(k));
    CHECK(all == plugDef(ModuleType::robottalk)->params[0].options); // the selects name the words that are said
    CHECK((int) texts.size() == robotTalkWords());
    for (int k = 0; k < robotTalkWords(); ++k)
    {
        CAPTURE(robotTalkWord(k));
        for (const auto& [midi, speed, head] : { std::tuple { 45.0, 1.0, 0.5 }, std::tuple { 24.0, 0.4, 1.0 }, std::tuple { 84.0, 2.5, 0.0 } })
        {
            Voice v;
            v.set("word1", k), v.set("tspeed", speed), v.set("head", head), v.set("hoarse", speed > 2 ? 1 : 0);
            CHECK(level(v.run(0.1)) == 0);
            v.note(midi);
            const auto x = v.run(4);
            CHECK(level(x) > 0.002);
            CHECK(std::all_of(x.begin(), x.end(), [](float s) { return std::isfinite(s) && std::fabs(s) <= 1.0f; }));
            CHECK(spoken(x) > 0.05);
            CHECK(spoken(x) < 2.6);
            CHECK(v.done == 1);
            CHECK(std::fabs(x.back()) < 1e-3);
        }
    }
}

TEST_CASE("ROBOT TALK: the four words in turn, the first alone, by WORD CV; SAY speaks and NOTE then only tunes")
{
    auto alone = [](int word) { Voice v; v.set("word1", word); v.note(); return spoken(v.run(2)); };
    auto set4 = [](Voice& v) { v.set("word1", 0), v.set("word2", 28), v.set("word3", 9), v.set("word4", 21); }; // one, electric, no, computer
    const double want[4] = { alone(0), alone(28), alone(9), alone(21) };
    Voice next;
    set4(next);
    for (int k = 0; k < 6; ++k) { CAPTURE(k); next.note(); CHECK(spoken(next.run(2)) == doctest::Approx(want[k % 4]).epsilon(0.05)); }
    Voice first;
    set4(first), first.set("worder", 2);
    for (int k = 0; k < 3; ++k) { first.note(); CHECK(spoken(first.run(2)) == doctest::Approx(want[0]).epsilon(0.05)); }
    Voice pick;
    set4(pick), pick.cvPatched = true;
    for (int k : { 3, 1, 0, 2 }) { CAPTURE(k); pick.cv = (float) k / 4 + 0.1f; pick.note(); CHECK(spoken(pick.run(2)) == doctest::Approx(want[k]).epsilon(0.05)); }
    Voice say;
    say.p.patched = 2;
    say.note();
    CHECK(level(say.run(1)) == 0); // a note alone says nothing
    say.note(45, 0.1, 1);
    CHECK(level(say.run(1)) > 0.004);
}

TEST_CASE("ROBOT TALK: SING holds the vowel as long as the note; the block size changes nothing")
{
    auto word = [](double sing, double dur, int block = 128) { Voice v; v.block = block; v.set("sing", sing); v.note(45, dur); return v.run(3); };
    CHECK(spoken(word(0, 2)) == doctest::Approx(spoken(word(0, 0.1))).epsilon(0.02));
    CHECK(spoken(word(1, 2)) > 1.8);
    CHECK(spoken(word(1, 2)) < 2.5);
    CHECK(word(1, 1, 128) == word(1, 1, 37));
}
