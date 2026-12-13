// Shared helpers for the phase_core tests.
#pragma once

#include "phase/Engine.h"
#include "phase/PatchSnapshot.h"
#include "phase/WavWriter.h"

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#ifndef PHASE_TEST_OUTPUT_DIR
#define PHASE_TEST_OUTPUT_DIR "."
#endif

namespace phase::test
{
inline ModuleSnapshot clockModule(const std::string& id = "clk", const std::string& rate = "1", bool run = true)
{
    ModuleSnapshot m;
    m.id = id;
    m.type = ModuleType::clock;
    m.params = { { "rate", rate }, { "run", run } };
    return m;
}

/** Drum pattern with the given lanes' weights (velocity 1 where w > 0). */
inline DrumPattern pattern(int length, std::initializer_list<std::pair<int, std::vector<int>>> lanes, float w = 1, float v = 1)
{
    DrumPattern p;
    p.length = length;
    for (const auto& [lane, steps] : lanes)
        for (int s : steps)
        {
            p.lanes[(size_t) lane].w[(size_t) s] = w;
            p.lanes[(size_t) lane].v[(size_t) s] = v;
        }
    return p;
}

inline DrumPattern fourOnFloor()
{
    DrumPattern p = pattern(16, { { 0, { 0, 4, 8, 12 } }, { 1, { 4, 12 } }, { 3, { 2, 6, 10, 14 } } });
    for (int s = 0; s < 16; ++s) // weak 16th hats for density/prob to act on
        if (p.lanes[3].w[(size_t) s] == 0)
        {
            p.lanes[3].w[(size_t) s] = 0.4f;
            p.lanes[3].v[(size_t) s] = 0.5f;
        }
    p.lanes[4].w[14] = 0.6f; // open hat
    p.lanes[5].w[7] = 0.5f;  // perc
    p.lanes[2].w[12] = 0.7f; // clap
    return p;
}

inline ModuleSnapshot drumsModule(const DrumPattern& p, const std::string& id = "drm", double density = 1, double prob = 0,
                                  double variation = 0)
{
    ModuleSnapshot m;
    m.id = id;
    m.type = ModuleType::drums;
    m.params = { { "style", std::string("four") }, { "density", density }, { "prob", prob }, { "variation", variation },
                 { "level", 0.85 },  { "kickLevel", 0.9 },  { "kickTune", 50.0 },  { "kickDecay", 0.45 },
                 { "kickDrive", 0.2 }, { "snareLevel", 0.6 }, { "snareTone", 0.5 }, { "clapLevel", 0.55 },
                 { "hatLevel", 0.5 },  { "hatDecay", 0.3 },   { "hatTone", 0.5 },   { "ohhLevel", 0.45 },
                 { "percLevel", 0.45 }, { "percTune", 0.5 } };
    m.pattern = p;
    return m;
}

inline void setParam(ModuleSnapshot& m, const std::string& k, ParamValue v)
{
    for (auto& [key, val] : m.params)
        if (key == k)
        {
            val = v;
            return;
        }
    m.params.emplace_back(k, v);
}

/** Melodic pattern: every step plays (w = 1) with the given degrees / octaves. */
inline NotePattern notePattern(const std::vector<int>& deg, const std::vector<int>& oct = {}, float w = 1)
{
    NotePattern p;
    p.length = (int) deg.size();
    for (size_t i = 0; i < deg.size(); ++i)
    {
        Step st;
        st.w = w;
        st.deg = deg[i];
        st.oct = i < oct.size() ? oct[i] : 0;
        p.steps.push_back(st);
    }
    return p;
}

inline ModuleSnapshot bassModule(const NotePattern& p, const std::string& id = "bas", double density = 1, double prob = 0,
                                 double variation = 0)
{
    ModuleSnapshot m;
    m.id = id;
    m.type = ModuleType::bass;
    m.params = { { "style", std::string("offbeat") }, { "wave", std::string("saw") }, { "density", density },
                 { "prob", prob },     { "variation", variation }, { "octave", 1.0 },  { "sub", 0.4 },
                 { "cutoff", 600.0 },  { "res", 4.0 },  { "envAmt", 0.5 },  { "decay", 0.2 },
                 { "drive", 0.3 },     { "glide", 0.04 }, { "level", 0.8 } };
    m.pattern = p;
    return m;
}

inline ModuleSnapshot outputModule(const std::string& id = "out")
{
    ModuleSnapshot m;
    m.id = id;
    m.type = ModuleType::output;
    return m;
}

inline CableSnapshot cable(const std::string& id, const std::string& fm, const std::string& fp, const std::string& tm,
                           const std::string& tp)
{
    return CableSnapshot { id, { fm, fp }, { tm, tp } };
}

/** clock -> drums -> output. */
inline PatchSnapshot basicPatch(const DrumPattern& p, double density = 1, double prob = 0, double variation = 0)
{
    PatchSnapshot s;
    s.bpm = 128;
    s.modules = { clockModule(), drumsModule(p, "drm", density, prob, variation), outputModule() };
    s.cables = { cable("c1", "clk", "out", "drm", "clk"), cable("c2", "drm", "out", "out", "in") };
    return s;
}

/** clock -> bass -> output. */
inline PatchSnapshot bassPatch(const NotePattern& p, double density = 1, double prob = 0, double variation = 0)
{
    PatchSnapshot s;
    s.bpm = 128;
    s.modules = { clockModule(), bassModule(p, "bas", density, prob, variation), outputModule() };
    s.cables = { cable("c1", "clk", "out", "bas", "clk"), cable("c2", "bas", "out", "out", "in") };
    return s;
}

inline ModuleSnapshot leadModule(const NotePattern& p, const std::string& id = "led", const std::string& mode = "melody",
                                 double density = 1, double prob = 0, double variation = 0)
{
    ModuleSnapshot m;
    m.id = id;
    m.type = ModuleType::lead;
    m.params = { { "mode", mode },        { "arpDir", std::string("up") }, { "wave", std::string("saw") },
                 { "wave2", std::string("square") }, { "density", density }, { "prob", prob },
                 { "variation", variation }, { "octave", 4.0 },  { "detune", 8.0 },   { "attack", 0.005 },
                 { "decay", 0.25 },     { "sustain", 0.4 },  { "release", 0.2 },  { "cutoff", 2400.0 },
                 { "res", 3.0 },        { "envAmt", 0.4 },   { "modRate", 4.0 },  { "modDepth", 0.1 },
                 { "modDest", std::string("cutoff") }, { "fmAmt", 0.0 }, { "fmRatio", 2.0 }, { "level", 0.55 } };
    m.pattern = p;
    return m;
}

/** clock -> lead -> output. */
inline PatchSnapshot leadPatch(const NotePattern& p, const std::string& mode = "melody")
{
    PatchSnapshot s;
    s.bpm = 128;
    s.modules = { clockModule(), leadModule(p, "led", mode), outputModule() };
    s.cables = { cable("c1", "clk", "out", "led", "clk"), cable("c2", "led", "out", "out", "in") };
    return s;
}

inline ModuleSnapshot sequencerModule(const NotePattern& p, const std::string& id = "seq", const std::string& mode = "melodic",
                                      double density = 1, double prob = 0, double evolve = 0)
{
    ModuleSnapshot m;
    m.id = id;
    m.type = ModuleType::sequencer;
    m.params = { { "length", std::to_string(p.length) }, { "mode", mode }, { "density", density }, { "prob", prob },
                 { "evolve", evolve }, { "range", 7.0 }, { "octave", 3.0 }, { "gate", 0.6 } };
    m.pattern = p;
    return m;
}

struct NoteAt
{
    int64_t frame;
    NoteOut note;
};

struct Render
{
    double sr = 48000;
    std::vector<float> left, right;
    std::vector<NoteAt> notes;
    std::vector<ActivityOut> activity;
    std::vector<std::string> activityIds;
    double startTime = 0;
};

/** Module tests assert on the raw mix: the master chain (6 ms lookahead, filters, limiter) is off unless a test
 *  turns it on (Engine::setMasterBypassForTests(false), see the master bus case in test_engine.cpp). */
inline const bool kMasterBypassed = (Engine::setMasterBypassForTests(true), true);

/** Live-engine render: prepare, seed, snapshot, play, then `seconds` of audio in `block`-frame calls. */
template <class PerBlock>
inline Render renderLive(const PatchSnapshot& s, double seconds, uint64_t seed, int block, PerBlock&& perBlock,
                         double sr = 48000)
{
    Render r;
    r.sr = sr;
    Engine e;
    e.prepare(sr, block);
    e.seed(seed);
    e.setSnapshot(s);
    e.play();
    const auto total = (int64_t) std::llround(seconds * sr);
    std::vector<float> l((size_t) block), rr((size_t) block);
    float* out[2] = { l.data(), rr.data() };
    std::vector<NoteOut> nb(1024);
    NoteBlock notes { nb.data(), (int) nb.size(), 0 };
    for (int64_t pos = 0; pos < total; pos += block)
    {
        perBlock(e, pos);
        e.process(out, 2, block, notes);
        for (int i = 0; i < notes.count; ++i) r.notes.push_back({ pos + notes.data[i].sampleOffset, notes.data[i] });
        r.left.insert(r.left.end(), l.begin(), l.end());
        r.right.insert(r.right.end(), rr.begin(), rr.end());
        e.drainActivity([&](const ActivityOut& a) {
            r.activity.push_back(a);
            std::string id;
            e.handleToId(a.moduleHandle, id);
            r.activityIds.push_back(id);
        });
        e.collectGarbage();
        if (pos == 0) r.startTime = e.transport().startTime;
    }
    return r;
}

inline Render renderLive(const PatchSnapshot& s, double seconds, uint64_t seed = 1, int block = 256, double sr = 48000)
{
    return renderLive(s, seconds, seed, block, [](Engine&, int64_t) {}, sr);
}

inline double rms(const std::vector<float>& x, size_t a, size_t b)
{
    b = std::min(b, x.size());
    if (b <= a) return 0;
    double s = 0;
    for (size_t i = a; i < b; ++i) s += (double) x[i] * x[i];
    return std::sqrt(s / (double) (b - a));
}

inline std::string outPath(const std::string& name) { return std::string(PHASE_TEST_OUTPUT_DIR) + "/" + name; }
} // namespace phase::test
