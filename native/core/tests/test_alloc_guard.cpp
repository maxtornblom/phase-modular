// Replaces the global allocator (every operator new/delete form, malloc-backed so ASan stays consistent)
// and counts allocations while armed around Engine::process(). Must stay at zero.
#include "ModularUtil.h"
#include "TestUtil.h"
#include "modules/Plug.h"
#include "phase/Semantics.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <new>

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete" // free() is the matching deallocator here
#endif

namespace
{
std::atomic<bool> armed { false };
std::atomic<long> allocations { 0 };
std::atomic<long> frees { 0 };

void release(void* p) noexcept
{
    if (p && armed.load(std::memory_order_relaxed)) frees.fetch_add(1, std::memory_order_relaxed);
    std::free(p);
}

void* allocate(std::size_t n, std::size_t align = 0)
{
    if (armed.load(std::memory_order_relaxed)) allocations.fetch_add(1, std::memory_order_relaxed);
    if (n == 0) n = 1;
    void* p = nullptr;
    if (align > alignof(std::max_align_t))
    {
        if (posix_memalign(&p, align, n) != 0) p = nullptr;
    }
    else
        p = std::malloc(n);
    return p;
}
} // namespace

void* operator new(std::size_t n)
{
    if (void* p = allocate(n)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n)
{
    if (void* p = allocate(n)) return p;
    throw std::bad_alloc();
}
void* operator new(std::size_t n, const std::nothrow_t&) noexcept { return allocate(n); }
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept { return allocate(n); }
void* operator new(std::size_t n, std::align_val_t a)
{
    if (void* p = allocate(n, (std::size_t) a)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n, std::align_val_t a)
{
    if (void* p = allocate(n, (std::size_t) a)) return p;
    throw std::bad_alloc();
}
void* operator new(std::size_t n, std::align_val_t a, const std::nothrow_t&) noexcept { return allocate(n, (std::size_t) a); }
void* operator new[](std::size_t n, std::align_val_t a, const std::nothrow_t&) noexcept { return allocate(n, (std::size_t) a); }
void operator delete(void* p) noexcept { release(p); }
void operator delete[](void* p) noexcept { release(p); }
void operator delete(void* p, std::size_t) noexcept { release(p); }
void operator delete[](void* p, std::size_t) noexcept { release(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { release(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { release(p); }
void operator delete(void* p, std::align_val_t) noexcept { release(p); }
void operator delete[](void* p, std::align_val_t) noexcept { release(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { release(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { release(p); }
void operator delete(void* p, std::align_val_t, const std::nothrow_t&) noexcept { release(p); }
void operator delete[](void* p, std::align_val_t, const std::nothrow_t&) noexcept { release(p); }

using namespace phase;
using namespace phase::test;

TEST_CASE("process() performs zero heap allocations/frees (play, graph swaps, song, stop, notes)")
{
    {
        // sanity: the counter works
        static int* volatile probe = nullptr; // escapes, so the new-expression cannot be elided
        armed = true;
        probe = new int(3);
        armed = false;
        delete probe;
        CHECK(allocations.load() == 1);
        allocations = 0;
        frees = 0;
    }
    PatchSnapshot s = basicPatch(fourOnFloor(), 0.8, 0.4, 1.0);
    s.groove = 1;
    s.swing = 0.3;
    s.song.enabled = true;
    s.song.parts = { { "a", "A", 1, {} }, { "b", "B", 1, { "drm", "bas" } } };
    {
        NotePattern bp = notePattern({ 0, 3, -2, 7, 0, 5, 2, 9 }, { 0, 1, 0, 0, 1, 0, 0, 0 }, 0.7f);
        for (int i = 0; i < 8; ++i)
        {
            bp.steps[(size_t) i].slide = i % 3 == 1;
            bp.steps[(size_t) i].acc = i % 2 == 0;
            bp.steps[(size_t) i].len = 1 + i % 3;
        }
        s.modules.push_back(bassModule(bp, "bas", 0.8, 0.4, 1.0));
        s.cables.push_back(cable("c3", "clk", "out", "bas", "clk"));
        s.cables.push_back(cable("c4", "bas", "out", "out", "in"));
        s.progression = { 0, 5, 3, 4 };
        s.barsPerChord = 1;
    }
    const size_t leadIdx = s.modules.size(); // lead (FM on, all modes / arp directions cycled below)
    {
        s.modules.push_back(leadModule(notePattern({ 0, 2, 4, 7, 4, 2, 0, -1 }, {}, 0.8f), "led", "stab", 0.9, 0.3, 1.0));
        setParam(s.modules[leadIdx], "fmAmt", 0.5);
        s.cables.push_back(cable("c5", "clk", "out", "led", "clk"));
        s.cables.push_back(cable("c6", "led", "out", "out", "in"));
        s.song.parts[1].muted.push_back("led");
    }
    const size_t padIdx = s.modules.size(); // pad with chorus + space (partitioned convolution), knob edits below
    {
        ModuleSnapshot pad;
        pad.id = "pad";
        pad.type = ModuleType::pad;
        pad.params = { { "movement", std::string("pulse") }, { "voicing", std::string("ninth") }, { "chorus", 0.8 },
                       { "space", 0.7 } };
        s.modules.push_back(pad);
        s.cables.push_back(cable("c7", "clk", "out", "pad", "clk"));
        s.cables.push_back(cable("c8", "pad", "out", "out", "in"));
    }
    const size_t seqIdx = s.modules.size(); // sequencers -> note-routed lead / bass (feedback loop) / drums trig
    {
        s.modules.push_back(sequencerModule(notePattern({ 0, 4, 2, 7, -1, 5, 3, 9 }, { 0, 1 }, 0.7f), "seq", "melodic", 0.9, 0.4, 1.0));
        s.modules.push_back(sequencerModule(notePattern({ 0, 3, 1, 5, 2, 4 }, {}, 0.8f), "sqd", "drums", 0.9, 0.4, 1.0));
        s.modules.push_back(leadModule(notePattern({ 0 }), "l2"));
        s.modules.push_back(bassModule(notePattern({ 0 }), "b2"));
        for (const char* to : { "seq", "sqd" }) s.cables.push_back(cable(std::string("k") + to, "clk", "out", to, "clk"));
        s.cables.push_back(cable("n1", "seq", "nout", "l2", "note"));
        s.cables.push_back(cable("n2", "seq", "nout", "b2", "note"));
        s.cables.push_back(cable("n3", "l2", "nout", "b2", "note")); // feedback loop, cut by the depth guard
        s.cables.push_back(cable("n4", "b2", "nout", "l2", "note"));
        s.cables.push_back(cable("n5", "sqd", "nout", "drm", "trig"));
        s.cables.push_back(cable("n6", "l2", "out", "out", "in"));
        s.cables.push_back(cable("n7", "b2", "out", "out", "in"));
    }
    int seqNotes = 0, routedNotes = 0;
    const size_t lfoIdx = s.modules.size(); // LFO into every mod input (shape / rate / depth edits below)
    {
        ModuleSnapshot lfo;
        lfo.id = "lfo";
        lfo.type = ModuleType::lfo;
        lfo.params = { { "shape", std::string("random") }, { "rate", std::string("0.5") }, { "depth", 0.6 } };
        s.modules.push_back(lfo);
        s.cables.push_back(cable("m1", "lfo", "out", "bas", "cut"));
        s.cables.push_back(cable("m2", "lfo", "out", "led", "cut"));
        s.cables.push_back(cable("m3", "lfo", "out", "led", "pitch"));
        s.cables.push_back(cable("m4", "lfo", "out", "pad", "cut"));
    }
    const size_t fxIdx = s.modules.size(); // delay / chorus / flanger (knob + ping-pong edits below)
    {
        for (auto [id, t] : { std::pair { "dly", ModuleType::delay }, { "cho", ModuleType::chorus }, { "flg", ModuleType::flanger } })
        {
            ModuleSnapshot fx;
            fx.id = id;
            fx.type = t;
            fx.params = { { "feedback", 0.9 }, { "mix", 0.6 } };
            s.modules.push_back(fx);
            s.cables.push_back(cable(std::string("x") + id, id, "out", "out", "in"));
        }
        s.cables.push_back(cable("xi1", "drm", "out", "dly", "in"));
        s.cables.push_back(cable("xi2", "pad", "out", "cho", "in"));
        s.cables.push_back(cable("xi3", "bas", "out", "flg", "in"));
    }
    { // scenes: variants of the drums and bass (other patterns, knobs, kick curve); song part B plays scene 2, A ramps into 1
        SceneSnapshot a, b;
        ModuleSnapshot drm1 = drumsModule(pattern(16, { { 0, { 0, 6, 10 } }, { 3, { 4, 12 } } }), "drm", 0.6, 0.3, 0.5);
        setParam(drm1, "kickDrive", 0.9);
        ModuleSnapshot bas1 = bassModule(notePattern({ 0, 7, 3 }, { 0, 1 }, 0.9f), "bas", 0.7, 0.2, 0.4);
        setParam(bas1, "cutoff", 2000.0);
        a.modules = { drm1 };
        b.modules = { drm1, bas1 };
        s.scenes = { a, b };
        s.song.parts[0].ramp = { { 8, 1 } };
        s.song.parts[1].scene = 2;
    }
    Engine e;
    e.prepare(48000, 480);
    e.seed(3);
    e.setSnapshot(s);
    e.play();
    std::vector<float> l(480), r(480);
    float* out[2] = { l.data(), r.data() };
    std::vector<NoteOut> nb(256);
    NoteBlock notes { nb.data(), (int) nb.size(), 0 };
    long total = 0, totalFrees = 0;
    int noteCount = 0, bassNotes = 0, leadNotes = 0;
    int padChords = 0, lfoPulses = 0;
    for (int i = 0; i < 3000; ++i)
    {
        if (i % 97 == 0) // pad knob edits, applied by the setSnapshot below
        {
            setParam(s.modules[padIdx], "space", (i % 3) * 0.4);
            setParam(s.modules[padIdx], "chorus", (i % 4) * 0.3);
            setParam(s.modules[padIdx], "movement", std::string(i % 2 ? "sustain" : "pulse"));
            setParam(s.modules[seqIdx], "mode", std::string((i / 97) % 3 ? "melodic" : "rhythmic"));
            setParam(s.modules[seqIdx], "gate", 0.3 + (i % 4) * 0.4);
            setParam(s.modules[seqIdx + 1], "evolve", (i % 3) * 0.5);
        }
        if (i % 97 == 0) // knob edit -> new graph (allocates on this "message thread", not in process)
        {
            setParam(s.modules[1], "kickDrive", (i % 5) * 0.2);
            setParam(s.modules[1], "level", 0.5 + (i % 3) * 0.1);
            setParam(s.modules[3], "cutoff", 300.0 + (i % 4) * 200);
            setParam(s.modules[3], "drive", (i % 3) * 0.3);
            static const char* const modes[] = { "stab", "arp", "melody", "cell" };
            static const char* const dirs[] = { "up", "down", "updown", "random" };
            setParam(s.modules[leadIdx], "mode", std::string(modes[(i / 97) % 4]));
            setParam(s.modules[leadIdx], "arpDir", std::string(dirs[(i / 388) % 4]));
            setParam(s.modules[leadIdx], "modDest", std::string((i / 97) % 2 ? "pitch" : "cutoff"));
            setParam(s.modules[leadIdx], "fmAmt", (i / 97) % 3 ? 0.5 : 0.0);
            setParam(s.modules[leadIdx], "cutoff", 800.0 + (i % 5) * 900);
            static const char* const shapes[] = { "random", "sine", "square", "sawtooth", "triangle" };
            setParam(s.modules[lfoIdx], "shape", std::string(shapes[(i / 97) % 5]));
            setParam(s.modules[lfoIdx], "rate", std::string((i / 97) % 2 ? "0.25" : "1"));
            setParam(s.modules[lfoIdx], "depth", (i % 3) * 0.4);
            setParam(s.modules[fxIdx], "time", std::string((i / 97) % 2 ? "0.25" : "1.5"));
            setParam(s.modules[fxIdx], "pingpong", (i / 97) % 3 != 0);
            setParam(s.modules[fxIdx], "tone", 800.0 + (i % 4) * 2000);
            setParam(s.modules[fxIdx + 1], "rate", 0.2 + (i % 5));
            setParam(s.modules[fxIdx + 1], "depth", (i % 3) * 0.5);
            setParam(s.modules[fxIdx + 2], "depth", (i % 4) * 0.3);
            setParam(s.modules[fxIdx + 2], "feedback", (i % 2) * 0.95);
            s.bpm = 120 + (i % 4) * 5;
            e.setSnapshot(s);
        }
        if (i == 1500) e.stop();
        if (i == 1600) e.play();
        if (i == 2000) e.setOutputLevel(0.7f);
        armed = true;
        e.process(out, 2, (i % 7 == 0) ? 333 : 480, notes); // odd block sizes too
        armed = false;
        total += allocations.exchange(0);
        totalFrees += frees.exchange(0);
        noteCount += notes.count;
        for (int k = 0; k < notes.count; ++k)
            if (notes.data[k].sourceHandle == 5) ++bassNotes; // handles by module order: clk 2, drm 3, out 4, bas 5
        std::string id;
        for (int k = 0; k < notes.count; ++k)
        {
            if (!e.handleToId(notes.data[k].sourceHandle, id)) continue;
            if (id == "led") ++leadNotes;
            else if (id == "seq" || id == "sqd") ++seqNotes;
            else if (id == "l2" || id == "b2") ++routedNotes;
        }
        e.drainActivity([&](const ActivityOut& a) {
            const bool known = e.handleToId(a.moduleHandle, id);
            padChords += known && id == "pad" ? 1 : 0;
            lfoPulses += known && id == "lfo" ? 1 : 0;
        });
        e.collectGarbage();
    }
    CHECK(total == 0);
    CHECK(totalFrees == 0); // graphs are retired to the message thread, never freed in process()
    CHECK(noteCount > 100);
    CHECK(bassNotes > 50);
    CHECK(leadNotes > 50);
    CHECK(padChords > 20);
    CHECK(seqNotes > 100);
    CHECK(routedNotes > 7 * 50); // each melodic sequencer note fans out through the lead <-> bass loop
    CHECK(lfoPulses > 100);
}

TEST_CASE("process() performs zero heap allocations/frees with lowpass / highpass / distortion / bitcrusher / compressor (knob edits, LFO -> cut)")
{
    PatchSnapshot s = basicPatch(fourOnFloor(), 0.8, 0.4, 1.0);
    s.modules.push_back(bassModule(notePattern({ 0, 3, -2, 7, 0, 5, 2, 9 }), "bas"));
    auto fx = [&](ModuleType t, const char* id) {
        ModuleSnapshot m;
        m.id = id;
        m.type = t;
        s.modules.push_back(m);
        return s.modules.size() - 1;
    };
    const size_t lp = fx(ModuleType::lowpass, "lpf"), hp = fx(ModuleType::highpass, "hpf");
    const size_t ds = fx(ModuleType::distortion, "dst"), bc = fx(ModuleType::bitcrusher, "bit");
    const size_t cp = fx(ModuleType::compressor, "cmp");
    ModuleSnapshot lfo;
    lfo.id = "lfo";
    lfo.type = ModuleType::lfo;
    lfo.params = { { "shape", std::string("sine") }, { "rate", std::string("1") }, { "depth", 0.8 } };
    s.modules.push_back(lfo);
    s.cables = { cable("c1", "clk", "out", "drm", "clk"), cable("c2", "clk", "out", "bas", "clk"),
                 cable("a1", "drm", "out", "dst", "in"), cable("a2", "bas", "out", "dst", "in"),
                 cable("a3", "dst", "out", "lpf", "in"), cable("a4", "lpf", "out", "hpf", "in"),
                 cable("a5", "hpf", "out", "bit", "in"), cable("a6", "bit", "out", "cmp", "in"),
                 cable("a7", "cmp", "out", "out", "in"),
                 cable("m1", "lfo", "out", "lpf", "cut"), cable("m2", "lfo", "out", "hpf", "cut") };
    Engine e;
    e.prepare(48000, 480);
    e.seed(5);
    e.setSnapshot(s);
    e.play();
    std::vector<float> l(480), r(480);
    float* out[2] = { l.data(), r.data() };
    std::vector<NoteOut> nb(256);
    NoteBlock notes { nb.data(), (int) nb.size(), 0 };
    long total = 0, totalFrees = 0;
    double energy = 0;
    static const char* const modes[] = { "soft", "hard", "fold" };
    for (int i = 0; i < 1500; ++i)
    {
        if (i % 53 == 0) // knob edits -> new graph (allocates on this "message thread", not in process)
        {
            setParam(s.modules[lp], "cutoff", 300.0 + (i % 7) * 1500);
            setParam(s.modules[lp], "res", (i % 5) * 4.0);
            setParam(s.modules[hp], "cutoff", 20.0 + (i % 4) * 300);
            setParam(s.modules[hp], "res", (i % 3) * 6.0);
            setParam(s.modules[ds], "mode", std::string(modes[(i / 53) % 3]));
            setParam(s.modules[ds], "drive", (i % 6) * 0.2);
            setParam(s.modules[ds], "tone", 300.0 + (i % 4) * 3000);
            setParam(s.modules[ds], "mix", (i % 5) * 0.25);
            setParam(s.modules[ds], "level", 0.3 + (i % 3) * 0.3);
            setParam(s.modules[bc], "bits", 1.0 + (i % 16));
            setParam(s.modules[bc], "rate", 1.0 + (i % 40));
            setParam(s.modules[bc], "mix", (i % 4) * 0.33);
            setParam(s.modules[cp], "threshold", -50.0 + (i % 6) * 8);
            setParam(s.modules[cp], "ratio", 1.0 + (i % 5) * 4);
            setParam(s.modules[cp], "attack", 0.001 + (i % 3) * 0.05);
            setParam(s.modules[cp], "release", 0.02 + (i % 4) * 0.2);
            setParam(s.modules[cp], "makeup", (i % 7) * 3.0);
            e.setSnapshot(s);
        }
        if (i == 700) e.stop();
        if (i == 760) e.play();
        armed = true;
        e.process(out, 2, (i % 7 == 0) ? 333 : 480, notes);
        armed = false;
        total += allocations.exchange(0);
        totalFrees += frees.exchange(0);
        for (float v : l) energy += (double) v * v;
        e.drainActivity([](const ActivityOut&) {});
        e.collectGarbage();
    }
    CHECK(total == 0);
    CHECK(totalFrees == 0);
    CHECK(energy > 1.0);
}

TEST_CASE("process() performs zero heap allocations/frees with the modular rack (clock outs, rst, drumseq, voices, mixer, acid)")
{
    PatchSnapshot s = drumRackPatch(fourOnFloor());
    s.modules[0] = modClock("clk", 2);
    setParam(s.modules[1], "density", 0.8);
    setParam(s.modules[1], "prob", 0.4);
    setParam(s.modules[1], "variation", 1.0);
    s.modules.push_back(sequencerModule(notePattern({ 0, 3, -2, 7, 0, 5, 2, 9 }), "seq", "melodic", 0.8, 0.3, 0.5));
    s.modules.push_back(acidModule("acd"));
    s.modules.push_back(mixerModule("mx2", { 1, 0.7 }, 0.9));
    ModuleSnapshot lfo;
    lfo.id = "lfo";
    lfo.type = ModuleType::lfo;
    lfo.params = { { "shape", std::string("sine") }, { "rate", std::string("1") }, { "depth", 0.8 } };
    s.modules.push_back(lfo);
    ModuleSnapshot rf; // a fast EOC: gates are held all the time
    rf.id = "rf";
    rf.type = ModuleType::risefall;
    rf.params = { { "rise", 0.001 }, { "fall", 0.001 }, { "cycle", true } };
    s.modules.push_back(rf);
    s.cables.pop_back(); // mix -> out goes through mx2 instead
    for (const CableSnapshot& c : { cable("r1", "clk", "rst", "dsq", "rst"), cable("r2", "clk", "rst", "seq", "rst"),
                                    cable("c2", "clk", "t8", "seq", "clk"), cable("n1", "seq", "cv", "acd", "cv"),
                                    cable("n2", "seq", "gate", "acd", "gate"), cable("n3", "seq", "gate", "kck", "trig"),
                                    cable("m1", "lfo", "out", "acd", "cut"), cable("b1", "mix", "out", "mx2", "in1"),
                                    cable("b2", "acd", "out", "mx2", "in2"), cable("b3", "mx2", "out", "out", "in"),
                                    cable("e1", "rf", "eoc", "kck", "trig"), cable("e2", "rf", "eoc", "acd", "gate") })
        s.cables.push_back(c);
    Engine e;
    e.prepare(48000, 480);
    e.seed(9);
    e.setSnapshot(s);
    e.play();
    std::vector<float> l(480), r(480);
    float* out[2] = { l.data(), r.data() };
    std::vector<NoteOut> nb(256);
    NoteBlock notes { nb.data(), (int) nb.size(), 0 };
    long total = 0, totalFrees = 0, noteCount = 0;
    double energy = 0;
    static const char* const outs[] = { "s16", "s8", "t16", "out" };
    for (int i = 0; i < 1500; ++i)
    {
        if (i % 61 == 0) // knob edits / repatching -> new graph (allocates here, on the "message thread")
        {
            setParam(s.modules[8], "level1", 0.2 + (i % 5) * 0.2);
            setParam(s.modules[2], "tune", 40.0 + (i % 7) * 10);
            setParam(s.modules[5], "mode", std::string((i / 61) % 2 ? "open" : "closed"));
            setParam(s.modules[0], "resetEvery", std::to_string(1 << ((i / 61) % 4)));
            setParam(s.modules[11], "cutoff", 200.0 + (i % 9) * 300);
            s.cables[0].from.port = outs[(i / 61) % 4];
            e.setSnapshot(s);
        }
        if (i == 700) e.stop();
        if (i == 760) e.play();
        if (i == 1100) e.play(true);
        armed = true;
        e.process(out, 2, (i % 7 == 0) ? 333 : 480, notes);
        armed = false;
        total += allocations.exchange(0);
        totalFrees += frees.exchange(0);
        noteCount += notes.count;
        for (float v : l) energy += (double) v * v;
        e.drainActivity([](const ActivityOut&) {});
        e.collectGarbage();
    }
    CHECK(total == 0);
    CHECK(totalFrees == 0);
    CHECK(noteCount > 300);
    CHECK(energy > 1.0);
}

TEST_CASE("process() performs zero heap allocations/frees with stereo (source pan, mixer pan, stereo into effects, graph swaps)")
{
    Engine::setMasterBypassForTests(false); // the stereo master chain too
    PatchSnapshot s;
    s.bpm = 126;
    s.modules = { clockModule(),
                  drumsModule(fourOnFloor()),
                  bassModule(notePattern({ 0, 2, 4, 1 })),
                  leadModule(notePattern({ 0, 4, 2, 5 })),
                  oscModule("osc", 330, 0.3),
                  mixerModule("mix", { 0.8, 0.8, 0.8 }, 0.9),
                  outputModule() };
    ModuleSnapshot rev;
    rev.id = "rev";
    rev.type = ModuleType::reverb;
    rev.params = { { "size", 1.0 } };
    s.modules.push_back(rev);
    s.cables = { cable("c1", "clk", "out", "drm", "clk"), cable("c2", "clk", "out", "bas", "clk"),
                 cable("c3", "clk", "out", "led", "clk"), cable("a1", "drm", "out", "mix", "in1"),
                 cable("a2", "bas", "out", "mix", "in2"), cable("a3", "osc", "out", "mix", "in3"),
                 cable("a4", "led", "out", "rev", "in"),  cable("a5", "rev", "out", "out", "in"),
                 cable("a6", "mix", "out", "out", "in"),  cable("a7", "led", "out", "mix", "in4") };
    Engine e;
    e.prepare(48000, 480);
    e.seed(5);
    e.setSnapshot(s);
    e.play();
    std::vector<float> l(480), r(480);
    float* out[2] = { l.data(), r.data() };
    std::vector<NoteOut> nb(256);
    NoteBlock notes { nb.data(), (int) nb.size(), 0 };
    long total = 0, totalFrees = 0;
    double energy = 0, diff = 0;
    for (int i = 0; i < 1200; ++i)
    {
        if (i % 53 == 0) // pan edits flip modules between mono and stereo: new buffer layouts on every swap
        {
            const int k = i / 53;
            setParam(s.modules[1], "pan", k % 3 == 0 ? 0.0 : -0.6);
            setParam(s.modules[2], "pan", k % 2 ? 0.4 : 0.0);
            setParam(s.modules[3], "pan", (k % 5) * 0.4 - 0.8);
            setParam(s.modules[4], "pan", k % 4 == 1 ? 1.0 : 0.0);
            setParam(s.modules[5], "pan1", k % 2 ? -1.0 : 0.3);
            setParam(s.modules[5], "pan3", k % 3 ? 0.7 : 0.0);
            e.setSnapshot(s);
        }
        if (i == 600) e.stop();
        if (i == 650) e.play();
        armed = true;
        e.process(out, 2, (i % 7 == 0) ? 333 : 480, notes);
        armed = false;
        total += allocations.exchange(0);
        totalFrees += frees.exchange(0);
        for (size_t j = 0; j < l.size(); ++j)
        {
            energy += (double) l[j] * l[j];
            diff += std::fabs((double) l[j] - r[j]);
        }
        e.drainActivity([](const ActivityOut&) {});
        e.collectGarbage();
    }
    Engine::setMasterBypassForTests(true);
    CHECK(total == 0);
    CHECK(totalFrees == 0);
    CHECK(energy > 1.0);
    CHECK(diff > 1.0); // it really rendered stereo
}

TEST_CASE("process() performs zero heap allocations/frees with stereo effects and width (mode toggles, size / knob edits, graph swaps)")
{
    Engine::setMasterBypassForTests(false);
    auto fx = [](const char* id, ModuleType t, std::vector<std::pair<std::string, ParamValue>> p) {
        ModuleSnapshot m;
        m.id = id;
        m.type = t;
        m.params = std::move(p);
        return m;
    };
    PatchSnapshot s;
    s.bpm = 124;
    s.modules = { clockModule(),
                  drumsModule(fourOnFloor()),
                  leadModule(notePattern({ 0, 4, 2, 5 })),
                  oscModule("osc", 330, 0.3),
                  fx("dly", ModuleType::delay, { { "stereo", std::string("stereo") } }),
                  fx("cho", ModuleType::chorus, { { "stereo", std::string("stereo") } }),
                  fx("fla", ModuleType::flanger, { { "stereo", std::string("stereo") } }),
                  fx("rev", ModuleType::reverb, { { "size", 1.0 }, { "stereo", std::string("stereo") } }),
                  fx("trm", ModuleType::tremolo, { { "stereo", std::string("stereo") } }),
                  fx("cmp", ModuleType::compressor, { { "stereo", std::string("stereo") } }),
                  fx("wid", ModuleType::width, { { "width", 1.6 }, { "haas", 8.0 } }),
                  fx("wd2", ModuleType::width, { { "width", 0.4 } }),
                  outputModule() };
    s.cables = { cable("c1", "clk", "out", "drm", "clk"), cable("c2", "clk", "out", "led", "clk"),
                 cable("a1", "drm", "out", "dly", "in"),  cable("a2", "dly", "out", "cho", "in"),
                 cable("a3", "cho", "out", "fla", "in"),  cable("a4", "fla", "out", "rev", "in"),
                 cable("a5", "rev", "out", "wid", "in"),  cable("a6", "wid", "out", "out", "in"),
                 cable("b1", "led", "out", "trm", "in"),  cable("b2", "trm", "out", "cmp", "in"),
                 cable("b3", "cmp", "out", "out", "in"),  cable("b4", "osc", "out", "wd2", "in"),
                 cable("b5", "wd2", "out", "dly", "in") };
    Engine e;
    e.prepare(48000, 480);
    e.seed(9);
    e.setSnapshot(s);
    e.play();
    std::vector<float> l(480), r(480);
    float* out[2] = { l.data(), r.data() };
    std::vector<NoteOut> nb(256);
    NoteBlock notes { nb.data(), (int) nb.size(), 0 };
    long total = 0, totalFrees = 0;
    double energy = 0, diff = 0;
    for (int i = 0; i < 1200; ++i)
    {
        if (i % 47 == 0 && i > 0) // stereo <-> mono toggles, reverb size changes (debounced swaps), knob edits, pans
        {
            const int k = i / 47;
            const std::string mode = k % 3 == 2 ? "mono" : "stereo";
            for (int m = 4; m <= 9; ++m) setParam(s.modules[(size_t) m], "stereo", (m + k) % 4 == 0 ? std::string("mono") : mode);
            setParam(s.modules[7], "size", 0.8 + 0.3 * (k % 4));
            setParam(s.modules[10], "width", (k % 5) * 0.5);
            setParam(s.modules[10], "haas", (k % 4) * 9.0);
            setParam(s.modules[10], "bassHz", 80.0 + 40 * (k % 3));
            setParam(s.modules[11], "width", k % 2 ? 2.0 : 0.0);
            setParam(s.modules[3], "pan", k % 2 ? -0.5 : 0.0);
            setParam(s.modules[4], "pingpong", k % 2 == 0);
            e.setSnapshot(s);
        }
        if (i == 600) e.stop();
        if (i == 650) e.play();
        armed = true;
        e.process(out, 2, (i % 7 == 0) ? 333 : 480, notes);
        armed = false;
        total += allocations.exchange(0);
        totalFrees += frees.exchange(0);
        for (size_t j = 0; j < l.size(); ++j)
        {
            energy += (double) l[j] * l[j];
            diff += std::fabs((double) l[j] - r[j]);
        }
        e.drainActivity([](const ActivityOut&) {});
        e.collectGarbage();
    }
    Engine::setMasterBypassForTests(true);
    CHECK(total == 0);
    CHECK(totalFrees == 0);
    CHECK(energy > 1.0);
    CHECK(diff > 1.0);
}

TEST_CASE("process() performs zero heap allocations/frees with knob automation (frames, scenes, pan, graph swaps, stop / play)")
{
    auto fx = [](const char* id, ModuleType t, std::vector<std::pair<std::string, ParamValue>> p) {
        ModuleSnapshot m;
        m.id = id;
        m.type = t;
        m.params = std::move(p);
        return m;
    };
    PatchSnapshot s;
    s.bpm = 170; // fast loops: many frame swaps and wraps
    s.modules = { clockModule(),
                  drumsModule(fourOnFloor()),
                  bassModule(notePattern({ 0, 3, 5, 7 }), "bas"),
                  leadModule(notePattern({ 0, 4, 2, 5 })),
                  oscModule("osc", 330, 0.3),
                  fx("lfo", ModuleType::lfo, { { "shape", std::string("sine") }, { "rate", std::string("2") }, { "depth", 0.5 } }),
                  fx("flt", ModuleType::lowpass, { { "cutoff", 1200.0 } }),
                  fx("dst", ModuleType::distortion, { { "drive", 0.4 } }),
                  fx("bit", ModuleType::bitcrusher, {}),
                  fx("dly", ModuleType::delay, { { "mix", 0.3 } }),
                  fx("rev", ModuleType::reverb, { { "size", 1.0 }, { "mix", 0.3 } }),
                  mixerModule("mix", { 0.8, 0.8 }),
                  outputModule() };
    s.cables = { cable("c1", "clk", "out", "drm", "clk"), cable("c2", "clk", "out", "bas", "clk"), cable("c3", "clk", "out", "led", "clk"),
                 cable("a1", "bas", "out", "flt", "in"),  cable("a2", "flt", "out", "dst", "in"),  cable("a3", "dst", "out", "mix", "in1"),
                 cable("a4", "led", "out", "bit", "in"),  cable("a5", "bit", "out", "dly", "in"),  cable("a6", "dly", "out", "rev", "in"),
                 cable("a7", "rev", "out", "mix", "in2"), cable("a8", "mix", "out", "out", "in"),  cable("a9", "drm", "out", "out", "in"),
                 cable("a10", "osc", "out", "out", "in"), cable("m1", "lfo", "out", "flt", "cut") };
    s.song.enabled = true;
    s.song.parts = { { "a", "A", 1, {}, 0, {} }, { "b", "B", 1, { "drm" }, 1, {} } };
    SceneSnapshot sc;
    sc.modules = { bassModule(notePattern({ 0, 7, 3 }), "bas", 0.7, 0.2, 0.4) };
    s.scenes = { sc };
    const double end = 32;
    s.song.automation = { { "osc", "level", { { 0, 0 }, { end, 0.6 } } },
                          { "flt", "cutoff", { { 0, 300 }, { end / 2, 5000 }, { end, 300 } } },
                          { "dst", "drive", { { 0, 0 }, { end, 1 } } },
                          { "bas", "cutoff", { { 0, 200 }, { end, 2000 } } },
                          { "bas", "drive", { { 0, 0.1, true }, { end / 2, 0.8 } } },
                          { "drm", "kickDrive", { { 0, 0 }, { end, 1 } } },
                          { "drm", "level", { { 0, 0.4 }, { end, 0.9 } } },
                          { "led", "pan", { { 0, -1 }, { end, 1 } } },     // stereo + carried through the bitcrusher
                          { "mix", "pan2", { { 0, 0.8 }, { end, -0.8 } } },
                          { "lfo", "depth", { { 0, 0 }, { end, 1 } } },
                          { "dly", "mix", { { 0, 0.6 }, { end, 0 } } },
                          { "rev", "mix", { { 0, 0 }, { end, 0.5 } } } };
    Engine e;
    e.prepare(48000, 480);
    e.seed(4);
    e.setSnapshot(s);
    CHECK(e.automationStats().frames > 100);
    e.play();
    std::vector<float> l(480), r(480);
    float* out[2] = { l.data(), r.data() };
    std::vector<NoteOut> nb(256);
    NoteBlock notes { nb.data(), (int) nb.size(), 0 };
    long total = 0, totalFrees = 0;
    double energy = 0, diff = 0;
    for (int i = 0; i < 1500; ++i)
    {
        if (i % 97 == 0 && i > 0) // knob edits: a new graph (new frames) mid-song
        {
            setParam(s.modules[4], "freq", 200.0 + 20 * (i % 5));
            s.song.automation[1].points[1].v = 2000.0 + 300 * (i % 7);
            e.setSnapshot(s);
        }
        if (i == 700) e.stop();
        if (i == 760) e.play(true); // resume mid-song
        if (i == 1100) e.stop();
        if (i == 1150) e.play();
        armed = true;
        e.process(out, 2, (i % 7 == 0) ? 333 : 480, notes);
        armed = false;
        total += allocations.exchange(0);
        totalFrees += frees.exchange(0);
        for (size_t j = 0; j < l.size(); ++j)
        {
            energy += (double) l[j] * l[j];
            diff += std::fabs((double) l[j] - r[j]);
        }
        e.drainActivity([](const ActivityOut&) {});
        e.collectGarbage();
    }
    CHECK(total == 0);
    CHECK(totalFrees == 0);
    CHECK(energy > 1.0);
    CHECK(diff > 1.0); // the pan lanes make it stereo
}

TEST_CASE("process() performs zero heap allocations/frees in every plug module (all inputs cabled, each option of its first selector)")
{
    for (int k = 0; k < (int) ModuleType::unknown; ++k)
    {
        const ModuleType t = (ModuleType) k;
        const PlugDef* d = plugDef(t);
        if (!d) continue;
        CAPTURE(std::string(moduleTypeName(t)));
        const auto module = [](const char* id, ModuleType type) {
            ModuleSnapshot m;
            m.id = id, m.type = type;
            return m;
        };
        PatchSnapshot s;
        s.bpm = 120;
        s.modules = { modClock(), drumseqModule(modularPattern()), module("saw", ModuleType::vco), module("lfo", ModuleType::lfo), module("rnd", ModuleType::random), module("t", t), outputModule() };
        s.cables = { cable("c1", "clk", "s16", "dsq", "clk"), cable("c2", "clk", "s16", "rnd", "clk") };
        const PortList l = modulePorts(t);
        for (int i = 0; i < l.count; ++i)
        {
            const std::string id = l.ports[i].id, name = "p" + std::to_string(i);
            if (l.ports[i].dir == PortDir::out)
            {
                if (id == "out" && !d->modSource) s.cables.push_back(cable(name, "t", "out", "out", "in"));
                continue;
            }
            switch (l.ports[i].type)
            {
                case SignalType::audio: s.cables.push_back(cable(name, "saw", "out", "t", id)); break;
                case SignalType::mod: s.cables.push_back(cable(name, "lfo", "out", "t", id)); break;
                case SignalType::gate: s.cables.push_back(cable(name, "dsq", "ch", "t", id)); break;
                case SignalType::clock: s.cables.push_back(cable(name, "clk", "t16", "t", id)); break;
                default: s.cables.push_back(cable(name, "rnd", "cv", "t", id)); break;
            }
        }
        std::vector<ParamValue> options { 0.0 };
        const PlugParamDef* first = std::find_if(d->params, d->params + d->count, [](const PlugParamDef& q) { return q.options != nullptr; });
        if (first != d->params + d->count)
        {
            options.clear();
            const std::string all = first->options;
            for (size_t from = 0; from <= all.size();)
            {
                const size_t cut = std::min(all.find('|', from), all.size());
                options.push_back(all.substr(from, cut - from)), from = cut + 1;
            }
            s.modules[5].params = { { first->id, options[0] } };
        }
        Engine e;
        e.prepare(48000, 480);
        e.setSnapshot(s);
        e.play();
        std::vector<float> a(480), b(480);
        float* out[2] = { a.data(), b.data() };
        std::vector<NoteOut> nb(256);
        NoteBlock notes { nb.data(), (int) nb.size(), 0 };
        for (const ParamValue& o : options)
        {
            if (first != d->params + d->count) s.modules[5].params[0].second = o, e.setSnapshot(s);
            for (int i = 0; i < 60; ++i) // 0.6 s
            {
                armed = true;
                e.process(out, 2, (i % 7 == 0) ? 333 : 480, notes);
                armed = false;
                e.drainActivity([](const ActivityOut&) {});
                e.collectGarbage();
            }
        }
        CHECK(allocations.exchange(0) == 0);
        CHECK(frees.exchange(0) == 0);
    }
}

TEST_CASE("process() performs zero heap allocations/frees in the mixer's strips (meters, all sections, sends, graph swaps)")
{
    const auto module = [](const char* id, ModuleType type, std::vector<std::pair<std::string, ParamValue>> params = {}) {
        ModuleSnapshot m;
        m.id = id, m.type = type, m.params = std::move(params);
        return m;
    };
    PatchSnapshot s;
    s.bpm = 120;
    s.modules = { module("osc", ModuleType::osc), outputModule(), module("strip:osc", ModuleType::strip), module("strip:rack:main", ModuleType::strip) };
    s.cables = { cable("a", "osc", "out", "out", "in"), cable("b", "osc", "out", "strip:osc", "in"), cable("c", "osc", "out", "strip:rack:main", "in") };
    PatchSnapshot used = s;
    used.modules[2].params = { { "gain", 0.7 }, { "pan", 0.4 }, { "lowcut", 90.0 }, { "low", 4.0 }, { "mid", -3.0 }, { "high", 2.0 }, { "comp", 0.6 } };
    used.modules.push_back(module("send", ModuleType::strip, { { "gain", 0.5 }, { "fade", true } }));
    used.modules.push_back(module("bus", ModuleType::reverb, { { "mix", 1.0 }, { "stereo", std::string("stereo") } }));
    used.cables = { cable("a", "strip:osc", "out", "out", "in"), cable("b", "osc", "out", "strip:osc", "in"), cable("c", "strip:osc", "out", "strip:rack:main", "in"),
                    cable("d", "strip:osc", "out", "send", "in"), cable("e", "send", "out", "bus", "in"), cable("f", "bus", "out", "out", "in") };
    Engine e;
    e.prepare(48000, 480);
    e.setSnapshot(s);
    e.play();
    std::vector<float> a(480), b(480);
    float* out[2] = { a.data(), b.data() };
    std::vector<NoteOut> nb(16);
    NoteBlock notes { nb.data(), (int) nb.size(), 0 };
    for (int i = 0; i < 120; ++i)
    {
        if (i % 30 == 15) e.setSnapshot(i % 60 == 15 ? used : s);
        armed = true;
        e.process(out, 2, (i % 7 == 0) ? 333 : 480, notes);
        armed = false;
        e.takeStripPeaks([](const std::string&, float, float) {});
        e.drainActivity([](const ActivityOut&) {});
        e.collectGarbage();
    }
    CHECK(allocations.exchange(0) == 0);
    CHECK(frees.exchange(0) == 0);
}
