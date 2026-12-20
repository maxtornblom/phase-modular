// ACIDSEQ, CHORDARP and CHANCESEQ: pattern sequencers played from a clock.
#include "ModularUtil.h"
#include "phase/Theory.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace phase;
using namespace phase::test;

namespace
{
ModuleSnapshot seqMod(const std::string& id, ModuleType t, std::vector<std::pair<std::string, ParamValue>> params)
{
    ModuleSnapshot m;
    m.id = id;
    m.type = t;
    m.params = std::move(params);
    return m;
}
PatchSnapshot clocked(ModuleSnapshot g)
{
    PatchSnapshot s;
    s.bpm = 120; // 1/16 = 0.125 s
    s.modules = { modClock(), std::move(g), outputModule() };
    s.cables = { cable("c1", "clk", "s16", "g", "clk") };
    return s;
}
} // namespace

TEST_CASE("Acid Seq: notes are key + semitone + octave flags, rests are silent, slides hold the gate, accents are louder")
{
    NotePattern np;
    np.length = 4;
    np.steps = { Step { 1, 0, 0, 1, true, false }, Step { 0, 5, 0, 1, false, false }, Step { 1, 7, 1, 1, false, true }, Step { 1, 12, -1, 1, false, false } };
    ModuleSnapshot g = seqMod("g", ModuleType::acidseq, { { "length", 4.0 }, { "octave", 2.0 } });
    g.pattern = np;
    const Render r = renderLive(clocked(g), 2.0, 3, 256);
    REQUIRE(r.notes.size() >= 9);
    // key A (9), octave 2 -> base 45: steps play 45, (rest), 45 + 7 + 12 = 64, 45 + 12 - 12 = 45
    const int expect[3] = { 45, 64, 45 };
    for (size_t i = 0; i < 9; ++i) CHECK(r.notes[i].note.midi == expect[i % 3]);
    CHECK(r.notes[0].note.velocity > r.notes[2].note.velocity);       // the accented step
    CHECK(r.notes[1].note.durationSec > 2 * r.notes[0].note.durationSec); // the slide step holds into the next
}

TEST_CASE("Chord Arp: the grid picks chord notes of the patch progression; the chord moves on after EVERY loops")
{
    DrumPattern grid;
    grid.length = 16;
    for (int i = 0; i < 4; ++i) grid.lanes[0].w[(size_t) i] = 1;     // R on steps 0-3
    grid.lanes[2].w[4] = 1;                                           // 5 on step 4, steps 5-7 rest
    ModuleSnapshot g = seqMod("g", ModuleType::chordarp, { { "arpLen", 8.0 }, { "every", 1.0 } });
    g.pattern = grid;
    PatchSnapshot s = clocked(g);
    s.progression = { 0, 3 }; // i, iv
    const Render r = renderLive(s, 2.2, 3, 256);
    REQUIRE(r.notes.size() >= 10);
    const Scale& minor = scaleById("minor");
    const int i0 = (int) degreeToMidi(9, minor, 0, 3), v0 = (int) degreeToMidi(9, minor, 4, 3), i1 = (int) degreeToMidi(9, minor, 3, 3);
    // loop 1 (chord i): R R R R 5, loop 2 (chord iv): R ...
    CHECK(r.notes[0].note.midi == i0);
    CHECK(r.notes[3].note.midi == i0);
    CHECK(r.notes[4].note.midi == v0);
    CHECK(r.notes[5].note.midi == i1);
    CHECK(r.notes.size() % 5 <= 4); // 5 notes per 8-step loop (3 rests)
}

TEST_CASE("Chance Seq: LOOP 1 locks the line, LOOP 0 keeps changing it")
{
    auto line = [](double loop) {
        const Render r = renderLive(clocked(seqMod("g", ModuleType::chanceseq, { { "loop", loop }, { "length", 4.0 }, { "xspread", 1.0 } })), 4.0, 3, 256);
        std::vector<int> m;
        for (const auto& n : r.notes) m.push_back(n.note.midi);
        return m;
    };
    const std::vector<int> locked = line(1), free = line(0);
    REQUIRE(locked.size() >= 24);
    for (size_t i = 4; i < locked.size(); ++i) CHECK(locked[i] == locked[i - 4]);
    int differs = 0;
    for (size_t i = 4; i < free.size(); ++i) differs += free[i] != free[i - 4];
    CHECK(differs > (int) free.size() / 2);
}
