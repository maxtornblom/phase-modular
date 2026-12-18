// Builders for modular-workflow patches (clock outs, drumseq, drum voices, mixer, acid) shared by the
// modular tests and the alloc guard. Patches are plain PatchSnapshots, as the other tests build them.
#pragma once

#include "TestUtil.h"

#include <string>

namespace phase::test
{
inline ModuleSnapshot modClock(const std::string& id = "clk", int resetEvery = 0)
{
    ModuleSnapshot m = clockModule(id);
    m.params.emplace_back("resetEvery", std::to_string(resetEvery)); // select values are strings
    return m;
}

inline ModuleSnapshot drumseqModule(const DrumPattern& p, const std::string& id = "dsq", double density = 1, double prob = 0,
                                    double variation = 0)
{
    ModuleSnapshot m;
    m.id = id;
    m.type = ModuleType::drumseq;
    m.params = { { "style", std::string("four") }, { "density", density }, { "prob", prob }, { "variation", variation } };
    m.pattern = p;
    return m;
}

/** kick / snare / clap / hat / perc with the TS param keys. */
inline ModuleSnapshot voiceModule(ModuleType t, const std::string& id, const std::string& hatMode = "closed")
{
    ModuleSnapshot m;
    m.id = id;
    m.type = t;
    switch (t)
    {
        case ModuleType::kick: m.params = { { "tune", 50.0 }, { "decay", 0.45 }, { "drive", 0.2 }, { "level", 0.9 } }; break;
        case ModuleType::snare: m.params = { { "tone", 0.5 }, { "level", 0.6 } }; break;
        case ModuleType::clap: m.params = { { "level", 0.55 } }; break;
        case ModuleType::hat:
            m.params = { { "mode", hatMode }, { "decay", 0.3 }, { "tone", 0.5 }, { "level", 0.5 } };
            break;
        default: m.params = { { "tune", 0.5 }, { "level", 0.45 } }; break;
    }
    return m;
}

inline ModuleSnapshot mixerModule(const std::string& id = "mix", std::initializer_list<double> levels = {}, double master = 1)
{
    ModuleSnapshot m;
    m.id = id;
    m.type = ModuleType::mixer;
    int k = 1;
    for (double l : levels) m.params.emplace_back("level" + std::to_string(k++), l);
    for (; k <= 6; ++k) m.params.emplace_back("level" + std::to_string(k), 0.8);
    m.params.emplace_back("master", master);
    return m;
}

inline ModuleSnapshot acidModule(const std::string& id = "acd")
{
    ModuleSnapshot m;
    m.id = id;
    m.type = ModuleType::acid;
    m.params = { { "wave", std::string("saw") }, { "cutoff", 500.0 }, { "res", 8.0 }, { "envAmt", 0.6 }, { "decay", 0.25 },
                 { "drive", 0.4 }, { "glide", 0.06 }, { "level", 0.75 } };
    return m;
}

inline ModuleSnapshot oscModule(const std::string& id = "osc", double freq = 220, double level = 0.5)
{
    ModuleSnapshot m;
    m.id = id;
    m.type = ModuleType::osc;
    m.params = { { "wave", std::string("sine") }, { "freq", freq }, { "fine", 0.0 }, { "level", level } };
    return m;
}

/** Kick 0 4 8 12, snare 4 12, closed hat 2 6 10 14, open hat 15, clap 12, perc 7 (all w = 1, v = 1). */
inline DrumPattern modularPattern()
{
    return pattern(16, { { 0, { 0, 4, 8, 12 } }, { 1, { 4, 12 } }, { 2, { 12 } }, { 3, { 2, 6, 10, 14 } }, { 4, { 15 } }, { 5, { 7 } } });
}

/** clock.s16 -> drumseq -> kick / snare / clap / hat (closed) / hat (open) / perc -> mixer -> output. */
inline PatchSnapshot drumRackPatch(const DrumPattern& p, const std::string& clockOut = "s16")
{
    PatchSnapshot s;
    s.bpm = 128;
    s.modules = { modClock(),
                  drumseqModule(p),
                  voiceModule(ModuleType::kick, "kck"),
                  voiceModule(ModuleType::snare, "snr"),
                  voiceModule(ModuleType::clap, "clp"),
                  voiceModule(ModuleType::hat, "hhc", "closed"),
                  voiceModule(ModuleType::hat, "hho", "open"),
                  voiceModule(ModuleType::perc, "prc"),
                  mixerModule("mix", { 1, 1, 1, 1, 1, 1 }, 1),
                  outputModule() };
    s.cables = { cable("c1", "clk", clockOut, "dsq", "clk"),
                 cable("g1", "dsq", "bd", "kck", "trig"), cable("g2", "dsq", "sd", "snr", "trig"),
                 cable("g3", "dsq", "cp", "clp", "trig"), cable("g4", "dsq", "ch", "hhc", "trig"),
                 cable("g5", "dsq", "oh", "hho", "trig"), cable("g6", "dsq", "pc", "prc", "trig"),
                 cable("a1", "kck", "out", "mix", "in1"), cable("a2", "snr", "out", "mix", "in2"),
                 cable("a3", "clp", "out", "mix", "in3"), cable("a4", "hhc", "out", "mix", "in4"),
                 cable("a5", "hho", "out", "mix", "in5"), cable("a6", "prc", "out", "mix", "in6"),
                 cable("a7", "mix", "out", "out", "in") };
    return s;
}

/** clock.out -> sequencer.clk; sequencer.cv / .gate -> acid -> output. */
inline PatchSnapshot acidPatch(const NotePattern& p, bool cv = true, bool gate = true)
{
    PatchSnapshot s;
    s.bpm = 128;
    s.modules = { modClock(), sequencerModule(p), acidModule(), outputModule() };
    s.cables = { cable("c1", "clk", "out", "seq", "clk"), cable("a1", "acd", "out", "out", "in") };
    if (cv) s.cables.push_back(cable("n1", "seq", "cv", "acd", "cv"));
    if (gate) s.cables.push_back(cable("n2", "seq", "gate", "acd", "gate"));
    return s;
}

/** Engine-time of a NoteOut (frame / sr, the timeline renderLive starts at 0). */
inline double noteTime(const Render& r, const NoteAt& n) { return (double) n.frame / r.sr; }
} // namespace phase::test

namespace phase::test
{
/** Handle the engine gives module `id` of this patch (handles are assigned in first-compile order). */
inline uint32_t handleIn(const PatchSnapshot& s, const std::string& id)
{
    Engine e;
    e.prepare(48000, 256);
    e.setSnapshot(s);
    return e.handleOf(id);
}

/** Engine times of the NoteOuts module `id` produced (in order). */
inline std::vector<double> noteTimesOf(const PatchSnapshot& s, const Render& r, const std::string& id)
{
    const uint32_t h = handleIn(s, id);
    std::vector<double> t;
    for (const NoteAt& n : r.notes)
        if (n.note.sourceHandle == h) t.push_back(noteTime(r, n));
    return t;
}
} // namespace phase::test
