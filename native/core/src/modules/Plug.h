// Plug modules: self-contained sounds, effects and modulators that share one socket in the engine. A module here is a
// PlugState plus a row in the table of Plug.cpp (its knobs in order); its ports come from Semantics.cpp:
//   note / gate / clock inputs -> onEvent(port, ...), numbered together in port order. A clock input gets one event per
//                          pulse, its dur the time to the next pulse of that clock (swing included)
//   mod inputs          -> io.cv[0..4], in port order (null = nothing patched)
//   `in`                -> io.l / io.r (processed in place), any other audio input -> io.side
//   `out` / `l` / `r`   -> io.l / io.r; every further audio or mod output is a tap, numbered in port order
//   note / gate outputs -> gateOut(port, ...), numbered in port order. They are made while rendering, so the engine
//                          delivers them kChunk samples later: at the same sample whatever the block size or module order.
#pragma once

#include "NoteEvent.h"
#include "Tick.h"
#include "phase/PatchSnapshot.h"

#include <array>
#include <cstdint>
#include <memory>
#include <string_view>

namespace phase
{
constexpr int kPlugParams = 24, kPlugCv = 5, kPlugTaps = 4, kPlugBlock = 128, kPlugGates = 4;

struct PlugParamDef
{
    const char* id;
    double def;
    const char* options = nullptr; // a select's values, "a|b|c": the param is the index
};
struct PlugDef
{
    ModuleType type;
    bool modSource; // rendered with the LFOs: `out` is a modulation signal
    bool stereo;
    const PlugParamDef* params;
    int count;
};
/** The table row of a plug module, null for every other type. */
const PlugDef* plugDef(ModuleType t) noexcept;

/** ROBOT TALK: a typed text. One byte a sound (its place in the table of PlugSpeech.cpp plus 1; +128 = held), 0 after each word. */
struct SpokenText
{
    static constexpr int kBytes = 288, kWords = 16; // (16 words of 16 sounds)
    std::array<uint8_t, kBytes> bytes {};
    std::array<uint16_t, kWords> start {};
    int words = 0;
};
/** Sounds as src/core/speech.ts writes them: "hh ax l 'oh ow/r 'oh ow b aa t". What is not a sound is left out. */
SpokenText readSpeech(std::string_view text) noexcept;

struct PlugParams
{
    std::array<float, kPlugParams> v {};
    std::shared_ptr<const SpokenText> text; // null for all but ROBOT TALK with a text
    uint32_t patched = 0; // bit per note / gate / clock input with a cable
};

struct PlugIo
{
    float* l = nullptr;
    float* r = nullptr; // null for a mono module
    const float* side = nullptr;
    bool wired = false; // a cable in `in`
    std::array<const float*, kPlugCv> cv {};
    int n = 0;
    const TimeGrid* grid = nullptr;
    int64_t f0 = 0;
    double bpm = 120;
};

class PlugState
{
public:
    explicit PlugState(uint32_t h) : handle(h), rng(h * 2654435761u ^ 0x9e3779b9u) {}
    virtual ~PlugState() = default;
    virtual void process(const PlugParams& p, PlugIo& io) noexcept = 0;

    void onEvent(int port, const NoteEvent& ev) noexcept;
    void seed(uint32_t s) noexcept { rng = s ? s : 1; }
    /** Play from the top: the first step is at `at`. */
    void start(double at) noexcept { onStart(at); }
    /** Forget the events that have not sounded yet. */
    void stop() noexcept { nq = 0; onStop(); }
    struct GateOut { int64_t frame; double midi, vel, dur; int port; };
    /** The gates of the last process() call. */
    const GateOut* gates() const noexcept { return made.data(); }
    int gateCount() const noexcept { return nMade; }
    void clearGates() noexcept { nMade = 0; }
    /** What the module's display shows, if that is not its output (audio thread, the last process() call). */
    virtual const float* shown() const noexcept { return nullptr; }
    const float* tap(int k) const noexcept { return taps[(size_t) (k < kPlugTaps ? k : 0)].data(); }

protected:
    struct Event { double time, midi, vel, dur; int port; };
    virtual void onStart(double) noexcept {}
    virtual void onStop() noexcept {}
    /** Sends an event out of note / gate output `port` at `frame` of this block, `dur` seconds long. One less than
     *  kGateGap frames after the last on that port is dropped. */
    void gateOut(int port, int64_t frame, double midi, double vel, double dur) noexcept;
    /** Takes the next event due by `t` (at the same time: the lowest port first). */
    bool due(double t, Event& e) noexcept;
    double unit() noexcept // 0..1
    {
        rng ^= rng << 13, rng ^= rng >> 17, rng ^= rng << 5;
        return rng / 4294967296.0;
    }
    double bi() noexcept { return unit() * 2 - 1; }

    uint32_t handle, rng;
    std::array<std::array<float, kPlugBlock>, kPlugTaps> taps {};

private:
    static constexpr int kGateGap = 32;
    std::array<Event, 32> queue {}; // in the order due() hands them out
    int nq = 0;
    std::array<GateOut, kPlugGates * (kPlugBlock / kGateGap + 1)> made {};
    int nMade = 0;
    std::array<int64_t, kPlugGates> lastGate { INT64_MIN / 2, INT64_MIN / 2, INT64_MIN / 2, INT64_MIN / 2 };
};

/** A new state for a plug module (message thread: it may allocate). */
std::shared_ptr<PlugState> makePlug(ModuleType t, uint32_t handle);

// The modules that live in their own files: PlugMods.cpp, PlugVoices.cpp, PlugSpaces.cpp, PlugHits.cpp, PlugTape.cpp, PlugLab.cpp.
std::shared_ptr<PlugState> makeFunnel(uint32_t handle);
std::shared_ptr<PlugState> makeGateRule(uint32_t handle);
std::shared_ptr<PlugState> makeFourHills(uint32_t handle);
std::shared_ptr<PlugState> makeStagePath(uint32_t handle);
std::shared_ptr<PlugState> makeGargle(uint32_t handle);
std::shared_ptr<PlugState> makeFoldPair(uint32_t handle);
std::shared_ptr<PlugState> makeVoicePrint(uint32_t handle);
std::shared_ptr<PlugState> makeStairwell(uint32_t handle);
std::shared_ptr<PlugState> makeFrost(uint32_t handle);
std::shared_ptr<PlugState> makeBigAir(uint32_t handle);
std::shared_ptr<PlugState> makeHowl(uint32_t handle);
std::shared_ptr<PlugState> makeChimeBox(uint32_t handle);
std::shared_ptr<PlugState> makePitchDust(uint32_t handle);
std::shared_ptr<PlugState> makeWarmWash(uint32_t handle);
std::shared_ptr<PlugState> makeRoundTape(uint32_t handle);
std::shared_ptr<PlugState> makeThreeMoons(uint32_t handle);
std::shared_ptr<PlugState> makeBinder(uint32_t handle);
std::shared_ptr<PlugState> makeCloudLab(uint32_t handle);
std::shared_ptr<PlugState> makeStumble(uint32_t handle);
std::shared_ptr<PlugState> makeSendSteps(uint32_t handle);
std::shared_ptr<PlugState> makeRobotTalk(uint32_t handle);
/** The words ROBOT TALK knows, in the order of its selects. */
int robotTalkWords() noexcept;
const char* robotTalkWord(int k) noexcept;

/** For tests: when set, sees every event that reaches a plug module (called where the event is scheduled). */
extern void (*plugEventProbe)(int port, const NoteEvent& ev);
} // namespace phase
