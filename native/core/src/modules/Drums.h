// Drum machine (port of src/engine/modules/drums.ts). DrumsParams is compiled on the message thread and
// immutable; DrumsState is the persistent per-module DSP state, mutated only by the audio thread.
#pragma once

#include "DrumVoice.h"
#include "Tick.h"
#include "phase/PatchSnapshot.h"
#include "phase/Rng.h"
#include "phase/dsp/Automation.h"
#include "phase/dsp/VoicePool.h"
#include "phase/dsp/WaveShaper.h"

#include <memory>
#include <vector>

namespace phase
{
enum LaneIdx : int { kKick = 0, kSnare = 1, kClap = 2, kChh = 3, kOhh = 4, kPerc = 5 };

struct DrumsParams
{
    double density = 0.6, prob = 0.2, variation = 0.3, level = 0.85;
    double laneLevel[kDrumLanes] = { 0.9, 0.6, 0.55, 0.5, 0.45, 0.45 }; // kick snare clap hat ohh perc
    double kickTune = 50, kickDecay = 0.45, kickDrive = 0.2;
    double snareTone = 0.5, hatDecay = 0.3, hatTone = 0.5, percTune = 0.5;
    bool hasPattern = false;
    DrumPattern pattern; // length clamped to 1..kMaxSteps
    uint32_t patternRev = 0;
    std::shared_ptr<const std::vector<float>> kickCurve; // shaperCurve(kickDrive * 0.6, 'soft')
};

/** Callbacks into the engine (audio thread). */
struct ModuleHost
{
    virtual void activity(uint32_t handle, double time, float value) noexcept = 0;
    virtual void note(uint32_t handle, double time, uint8_t midi, float vel, float durationSec) noexcept = 0;
    virtual double sampleRate() const noexcept = 0;

protected:
    ~ModuleHost() = default;
};

class DrumsState
{
public:
    explicit DrumsState(uint32_t handle_) : handle(handle_) {}

    const uint32_t handle;

    // --- audio thread ---
    void seed(uint32_t s) noexcept { rng = Rng(s); }
    /** Called when a graph carrying `p` is adopted. */
    void adopt(const DrumsParams& p) noexcept;
    void onClock(const DrumsParams& p, const Tick& tick, double groove, ModuleHost& host) noexcept;
    void trigger(const DrumsParams& p, int lane, double t, double vel, ModuleHost& host) noexcept;
    /** Mono output (lanes -> gains -> kick shaper -> level -> song gate) for count <= kChunk frames. */
    void render(const DrumsParams& p, float* out, int count, const TimeGrid& grid, int64_t f0) noexcept;
    /** EngineModule.onStop: voices that have started fade out; voices not yet started are dropped. */
    void stopVoices(double now) noexcept;
    int activeVoices() const noexcept { return pool.activeCount(); }

    // song mute gate (owned by the engine's bar logic)
    dsp::AutomatedParam gate { 1 };
    int gateTarget = 1;
    bool seen = false; // set once the audio thread has adopted this state

private:
    void vary(const DrumsParams& p, int64_t bar) noexcept;

    Rng rng;
    dsp::VoicePool<DrumVoice, 64> pool;
    DrumPattern runtime;
    bool hasRuntime = false;
    uint32_t runtimeRev = 0;
    DrumVoice* openHat = nullptr;
    uint64_t openHatSerial = 0;
    double laneGain[kDrumLanes] = { 1, 1, 1, 1, 1, 1 }; // GainNode default 1, glides to the param
    double outGain = 1;
    dsp::Oversampler2x shaper;
    float laneBuf[kDrumLanes][kChunk] {};
};
} // namespace phase
