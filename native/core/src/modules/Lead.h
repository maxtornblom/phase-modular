// Lead synth (port of src/engine/modules/lead.ts). LeadParams is compiled on the message thread and
// immutable; LeadState is the persistent per-module DSP state, mutated only by the audio thread.
// Chain: voices (osc A [+ osc B], optional sine FM modulator, ADSR VCA) -> shared lowpass (envelope on
// frequency, LFO on detune) -> amp gain (level) -> song gate. LFO -> pitch goes to every oscillator's detune.
#pragma once

#include "Bass.h" // Harmony
#include "NoteRuntime.h"
#include "Tick.h"
#include "Track.h"
#include "phase/Theory.h"
#include "phase/dsp/Automation.h"
#include "phase/dsp/Biquad.h"
#include "phase/dsp/Osc.h"
#include "phase/dsp/VoicePool.h"

namespace phase
{
struct LeadParams
{
    enum class Mode : uint8_t { melody, arp, stab }; // riff / cell / unknown play as melody (only the pattern differs)
    enum class ArpDir : uint8_t { up, down, updown, random };
    Mode mode = Mode::melody;
    ArpDir arpDir = ArpDir::up;
    dsp::Osc::Wave wave = dsp::Osc::Wave::saw;
    bool hasWave2 = true; // wave2 != 'none'
    dsp::Osc::Wave wave2 = dsp::Osc::Wave::square;
    double density = 0.5, prob = 0.2, variation = 0.25, octave = 4, detune = 8;
    double attack = 0.005, decay = 0.25, sustain = 0.4, release = 0.2;
    double cutoff = 2400, res = 3, envAmt = 0.4;
    double modRate = 4, modDepth = 0.1;
    bool modPitch = false; // modDest == 'pitch' (else cutoff)
    double fmAmt = 0, fmRatio = 2, level = 0.55;
    StepPattern pattern;
    uint32_t patternRev = 0;
    bool noteConnected = false; // a cable feeds the `note` input: the lead does not self-sequence
};

struct LeadVoice
{
    bool active = false;
    uint64_t serial = 0;

    double start = 0;
    double stopAt = 0; // source stop time (the last stop() call wins)
    double freq = 0;
    double detA = 1, detB = 1; // 2^(cents/1200) of the static -det/2, +det/2 detunes
    float gainA = 1, gainB = 0;
    bool hasB = false;
    bool fm = false;
    double modFreq = 0, fmDepth = 0; // freq * fmRatio; fmAmt * freq * 3 (Hz added to the carriers)
    dsp::AutomatedParam vca;
    dsp::Osc oscA, oscB, mod;

    /** Accumulate into out; pf = per-sample pitch factor (LFO -> detune). Returns false once stopped. */
    bool render(float* out, const float* pf, int count, const TimeGrid& grid, int64_t f0) noexcept
    {
        float g[kChunk];
        const double dt = grid.invSr;
        auto T = [&](int i) { return grid.at(f0 + i); };
        vca.renderAt(g, count, T, dt);
        for (int i = 0; i < count; ++i)
        {
            const double t = T(i);
            if (t < start || t >= stopAt) continue;
            const double p = pf[i];
            const double f = fm ? freq + mod.tick(modFreq * p, dt) * fmDepth : freq;
            float s = oscA.tick(f * detA * p, dt) * gainA;
            if (hasB) s += oscB.tick(f * detB * p, dt) * gainB;
            out[i] += s * g[i];
        }
        return grid.at(f0 + count) < stopAt;
    }
};

class LeadState : public TrackState
{
public:
    explicit LeadState(uint32_t handle_) : TrackState(handle_) {}

    // --- audio thread ---
    void seed(uint32_t s) noexcept { rng = Rng(s); }
    /** EngineModule.apply for a newly adopted graph (`now` = engine time at adoption). */
    void adopt(const LeadParams& p, double now) noexcept;
    void onClock(const LeadParams& p, const Harmony& h, const Tick& tick, double groove, ModuleHost& host) noexcept;
    /** cutCents / pitchCents: summed `cut` (filter detune) / `pitch` (pitchBus) modulation in cents per
     *  sample, or nullptr (ModRouting.h). */
    void render(const LeadParams& p, float* out, int count, const TimeGrid& grid, int64_t f0,
                const float* cutCents = nullptr, const float* pitchCents = nullptr) noexcept;
    /** EngineModule.onStop + LeadModule.onStop. */
    void stopVoices(double now) noexcept;
    int activeVoices() const noexcept { return pool.activeCount(); }

    /** LeadModule.onNote: a note arriving on the `note` input (octave shifted, mono voice, re-emitted). */
    void onNote(const LeadParams& p, const NoteEvent& ev, ModuleHost& host) noexcept;
    /** LeadModule.filterEnv (times in engine seconds). */
    void filterEnv(const LeadParams& p, double t, bool accent) noexcept;
    /** LeadModule.voice. */
    void voice(const LeadParams& p, double time, double midi, double vel, double dur, bool mono, double now) noexcept;

private:
    Rng rng;
    NoteRuntime rt;
    uint32_t runtimeRev = 0;
    bool applied = false;
    double lastCutoff = 0;
    double nowT = 0;
    int64_t arpIdx = 0;
    dsp::VoicePool<LeadVoice, 64> pool; // a stab is 3 voices per step with up to ~3.3 s release tails
    LeadVoice* monoV = nullptr;
    uint64_t monoSerial = 0;
    double monoEnd = 0;
    LeadVoice* prevV = nullptr; // the mono note before monoV
    uint64_t prevSerial = 0;
    double prevEnd = 0;
    /** The mono note scheduled ahead that a live one (isLive) at `t` plays up to, or null. */
    LeadVoice* ahead(double t) const noexcept { return monoV && monoV->active && monoV->serial == monoSerial && monoV->start > t && isLive(t, nowT) ? monoV : nullptr; }

    dsp::AutomatedParam ffreq { 350 }; // BiquadFilterNode.frequency default
    dsp::AutomatedParam fq { 1 };      // BiquadFilterNode.Q default
    dsp::Biquad filter;
    float lastF = -1, lastQ = -1;
    double lastDet = 0;
    // GainNode / OscillatorNode defaults, gliding (glideTo, tc 15 ms) toward the params in render()
    double ampGain = 1, lfoFreq = 440, lfoGain = 1;
    dsp::Osc lfo; // started at module creation, free running
    float voiceBuf[kChunk] {};
};
} // namespace phase
