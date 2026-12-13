// Chord pad (port of src/engine/modules/pad.ts). PadParams is compiled on the message thread and
// immutable; PadState is the persistent per-module DSP state, mutated only by the audio thread.
// Chain: chord voices (2 detuned oscs per tone, shared VCA) -> lowpass -> dry + chorus (two LFO-modulated
// delays) -> + space (convolution with the generated 4.5 s impulse) -> out gain -> song gate.
// The engine is mono: Web Audio's stereo chorus/convolver output is reproduced as its (L+R)/2 downmix.
#pragma once

#include "Bass.h" // Harmony
#include "Tick.h"
#include "Track.h"
#include "phase/Rng.h"
#include "phase/Theory.h"
#include "phase/dsp/Automation.h"
#include "phase/dsp/Biquad.h"
#include "phase/dsp/Convolver.h"
#include "phase/dsp/Osc.h"
#include "phase/dsp/VoicePool.h"

#include <array>
#include <memory>

namespace phase
{
constexpr int kPadMaxTones = 5; // ninth

struct PadParams
{
    enum class Movement : uint8_t { sustain, swell, pulse, stab }; // swell sequences exactly like sustain in TS
    Movement movement = Movement::sustain;
    int size = 4; // SIZES[voicing] ?? 4
    dsp::Osc::Wave wave = dsp::Osc::Wave::saw;
    double octave = 3, detune = 12, attack = 0.8, release = 1.5, cutoff = 1400, res = 1;
    double chorus = 0.5, space = 0.5, level = 0.45;
    bool noteConnected = false; // a cable feeds the `note` input: the pad does not self-sequence
};

/** Chord tones (MIDI) PadModule.chord plays for a chord root degree; returns the tone count. */
int padChordTones(const Harmony& h, int rootDeg, int size, double octave, double* midiOut) noexcept;

/** makeImpulse(ctx, 4.5, 0.6) at `sr`, ConvolverNode-normalized and downmixed to the mono response. */
std::shared_ptr<const dsp::ConvolverIR> makePadSpaceIR(double sr);

struct PadVoice
{
    bool active = false;
    uint64_t serial = 0;
    double start = 0, stopAt = 0;
    int n = 0;
    double freq[2 * kPadMaxTones] {};
    dsp::Osc osc[2 * kPadMaxTones];
    dsp::AutomatedParam vca { 1 };

    bool render(float* out, int count, const TimeGrid& grid, int64_t f0) noexcept;
};

class PadState : public TrackState
{
public:
    explicit PadState(uint32_t handle_) : TrackState(handle_)
    {
        lfo[0].reset(dsp::Osc::Wave::sine); // chorus LFOs run from creation (phase 0)
        lfo[1].reset(dsp::Osc::Wave::sine);
    }

    // --- message thread (not concurrent with process) ---
    void setSpaceIR(std::shared_ptr<const dsp::ConvolverIR> ir) { conv.setIR(std::move(ir)); }

    // --- audio thread ---
    void seed(uint32_t s) noexcept { rng = Rng(s); }
    void adopt(const PadParams& p, double now) noexcept;
    void onStart() noexcept
    {
        started = false;
        lastG = -1;
    }
    void onClock(const PadParams& p, const Harmony& h, const Tick& tick, double bpm, ModuleHost& host) noexcept;
    /** PadModule.onNote: the incoming pitch picks the chord root (midiToDegree at the pad's octave). */
    void onNote(const PadParams& p, const Harmony& h, const NoteEvent& ev, ModuleHost& host) noexcept;
    void chord(const PadParams& p, const Harmony& h, int rootDeg, double t, double dur, double vel, bool shortEnv,
               ModuleHost& host) noexcept;
    /** cutCents: summed `cut` modulation (filter detune, cents per sample) or nullptr (ModRouting.h). */
    void render(const PadParams& p, float* out, int count, const TimeGrid& grid, int64_t f0,
                const float* cutCents = nullptr) noexcept;
    void stopVoices(double now) noexcept;
    int activeVoices() const noexcept { return pool.activeCount(); }

    /** Test/diagnostic log of the last kLog chords (no allocation). */
    struct ChordLog
    {
        double time, dur, vel;
        int root, n;
        bool shortEnv;
        double midi[kPadMaxTones];
        double attack, release, peak, hold, stopAt;
        dsp::AutomatedParam env; // copy of the chord VCA automation as scheduled
    };
    static constexpr int kLog = 256;
    uint64_t chordCount = 0;
    const ChordLog& logAt(uint64_t i) const noexcept { return log[(size_t) (i % kLog)]; }

private:
    Rng rng;
    bool started = false;
    int64_t lastG = -1;
    dsp::VoicePool<PadVoice, 16> pool;
    std::array<ChordLog, kLog> log {};

    dsp::AutomatedParam ffreq { 350 }, fq { 1 };                       // BiquadFilterNode defaults
    dsp::AutomatedParam chorusG { 1 }, depthG { 1 }, spaceG { 1 }, outG { 1 }; // GainNode defaults
    dsp::Biquad filter;
    float lastF = -1, lastQ = -1, lastDet = 0;
    dsp::Osc lfo[2];
    static constexpr int kDelayLen = 16384; // > 0.05 s (DelayNode max) at 192 kHz
    std::array<float, kDelayLen> dline[2] {};
    int dw = 0;
    dsp::ConvolverState conv;
    float voiceBuf[kChunk] {};
};
} // namespace phase
