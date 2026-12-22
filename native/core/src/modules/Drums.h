// Drum machine (port of src/engine/modules/drums.ts). DrumsParams is compiled on the message thread and
// immutable; DrumsState is the persistent per-module DSP state, mutated only by the audio thread.
#pragma once

#include "DrumVoice.h"
#include "DrumInputs.h"
#include "Tick.h"
#include "Track.h"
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
    double kickSweep = 6, kickPTime = 0.11, kickClick = 0.35, kickToneHz = 0; // KICK module: SWEEP, P TIME, CLICK, TONE (0: no low-pass)
    double hatTune = 1, hatNoise = 0.5;                                        // HATS module: TUNE, NOISE
    bool hasPattern = false;
    DrumPattern pattern; // length clamped to 1..kMaxSteps
    uint32_t patternRev = 0;
    std::shared_ptr<const std::vector<float>> kickCurve; // shaperCurve(kickDrive * 0.6, 'soft')
};

class DrumsState : public TrackState
{
public:
    explicit DrumsState(uint32_t handle_) : TrackState(handle_) {}

    // --- audio thread ---
    void seed(uint32_t s) noexcept { rng = Rng(s); }
    /** Called when a graph carrying `p` is adopted. */
    void adopt(const DrumsParams& p) noexcept;
    void onClock(const DrumsParams& p, const Tick& tick, double groove, ModuleHost& host) noexcept;
    void trigger(const DrumsParams& p, int lane, double t, double vel, ModuleHost& host) noexcept;
    /** CHOKE (the KICK / HATS modules): every voice fades out from `t` (`live`, see isLive: but not the hits scheduled after it). */
    void choke(double t, bool live = false) noexcept;
    DrumInputs in; // the KICK / HATS modules' V/OCT, VEL and ACC inputs (unused by the drum machine)
    /** DrumsModule.onNote (`trig` input): DRUM_MIDI reverse lookup, unknown pitches play the perc lane. */
    void onNote(const DrumsParams& p, const NoteEvent& ev, ModuleHost& host) noexcept;
    static int laneForMidi(double midi) noexcept;
    /** Mono output (lanes -> gains -> kick shaper -> level -> song gate) for count <= kChunk frames. */
    void render(const DrumsParams& p, float* out, int count, const TimeGrid& grid, int64_t f0) noexcept;
    /** EngineModule.onStop: voices that have started fade out; voices not yet started are dropped. */
    void stopVoices(double now) noexcept;
    int activeVoices() const noexcept { return pool.activeCount(); }

private:
    void vary(const DrumsParams& p, int64_t bar) noexcept;

    Rng rng;
    dsp::VoicePool<DrumVoice, 64> pool;
    DrumPattern runtime;
    bool hasRuntime = false;
    uint32_t runtimeRev = 0;
    DrumVoice* openHat = nullptr;
    uint64_t openHatSerial = 0;
    double chokeAt = -1e300; // the latest CHOKE
    double laneGain[kDrumLanes] = { 1, 1, 1, 1, 1, 1 }; // GainNode default 1, glides to the param
    double outGain = 1;
    dsp::Oversampler2x shaper { dsp::Oversampler2x::kChromium2x }; // drums.ts kickShaper '2x'
    float laneBuf[kDrumLanes][kChunk] {};
};
} // namespace phase
