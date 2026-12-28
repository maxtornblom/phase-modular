// Bassline generator (port of src/engine/modules/bass.ts). BassParams is compiled on the message thread
// and immutable; BassState is the persistent per-module DSP state, mutated only by the audio thread.
// Chain: voices (osc + sine sub, VCA) -> shared lowpass (envelope on frequency) -> soft shaper (2x) ->
// post gain -> song gate.
#pragma once

#include "NoteRuntime.h"
#include "Tick.h"
#include "Track.h"
#include "phase/Theory.h"
#include "phase/dsp/Automation.h"
#include "phase/dsp/Biquad.h"
#include "phase/dsp/Osc.h"
#include "phase/dsp/VoicePool.h"
#include "phase/dsp/WaveShaper.h"

#include <limits>
#include <memory>
#include <vector>

namespace phase
{
/** Patch-level harmony read by melodic modules (EnginePatch key/scale/harmony). */
struct Harmony
{
    int key = 9;
    const Scale* scale = &kScales[0];
    std::vector<int> progression { 0 };
    int barsPerChord = 2;
};

struct BassParams
{
    dsp::Osc::Wave wave = dsp::Osc::Wave::saw;
    double density = 0.6, prob = 0.15, variation = 0.2, octave = 1, sub = 0.4;
    double cutoff = 600, res = 4, envAmt = 0.5, decay = 0.2, drive = 0.3, glide = 0.04, level = 0.8;
    // ACID (native) extras, all neutral at their defaults: ACCENT (accented notes: env x (1 + accent), louder above 0.5),
    // ACC DEC (filter decay of accented notes, 0 = DECAY), VCA DEC (volume decay while held, 0 = held), TRACKING (the
    // cutoff follows the pitch), FILTER FM (scales the CUT input), SWEEP / ACC SWP (filter decay x2 slow .. x0.5 fast),
    // MUFFLER (0 off, 1 soft, 2 heavy output stage), SOFT ATK (a 20 ms attack)
    double accent = 0.5, accDec = 0, vcaDec = 0, tracking = 0, filterFm = 1, sweep = 1, accSweep = 1;
    int muffler = 0;
    bool softAtk = false;
    StepPattern pattern; // length 0 = no (notes) pattern
    uint32_t patternRev = 0;
    bool noteConnected = false; // a cable feeds the `note` input: the bass does not self-sequence
    std::shared_ptr<const std::vector<float>> curve; // shaperCurve(drive, 'soft')
};

struct BassVoice
{
    bool active = false;
    uint64_t serial = 0;

    double start = 0;
    double end = 0;     // BassVoice.end in TS (note end, moved by slides)
    double stopAt = 0;  // osc/sub stop time (Web Audio: the last stop() call wins)
    double subGain = 0;
    dsp::AutomatedParam freq; // osc frequency; the sub runs at exactly half
    dsp::AutomatedParam vca;
    dsp::Osc osc, sub;

    /** Accumulate into out; returns false once the sources have stopped. */
    bool render(float* out, int count, const TimeGrid& grid, int64_t f0) noexcept
    {
        float fr[kChunk], g[kChunk];
        const double dt = grid.invSr;
        auto T = [&](int i) { return grid.at(f0 + i); };
        freq.renderAt(fr, count, T, dt);
        vca.renderAt(g, count, T, dt);
        for (int i = 0; i < count; ++i)
        {
            const double t = T(i);
            if (t < start || t >= stopAt) continue;
            const double f = fr[i];
            const float s = osc.tick(f, dt) + (float) (sub.tick(f * 0.5, dt) * subGain);
            out[i] += s * g[i];
        }
        return grid.at(f0 + count) < stopAt;
    }
};

class BassState : public TrackState
{
public:
    explicit BassState(uint32_t handle_) : TrackState(handle_) {}

    // --- audio thread ---
    void seed(uint32_t s) noexcept { rng = Rng(s); }
    /** EngineModule.apply for a newly adopted graph (`now` = engine time at adoption). */
    void adopt(const BassParams& p, double now) noexcept;
    void onClock(const BassParams& p, const Harmony& h, const Tick& tick, double groove, ModuleHost& host) noexcept;
    /** BassModule.onNote: a note arriving on the `note` input (octave shifted, played, re-emitted). */
    void onNote(const BassParams& p, const NoteEvent& ev, ModuleHost& host) noexcept;
    /** Acid with ACC or SLIDE patched: a note waits until the chunk it starts in, so that it knows every accent and slide sent for its
     *  time, whichever came first; `playHeld` (start of each chunk) plays those due before `until`. */
    void hold(const NoteEvent& ev) noexcept;
    void mark(const NoteEvent& gate, bool slide) noexcept;
    void playHeld(const BassParams& p, double until, ModuleHost& host) noexcept;
    /** BassModule.play (times in engine seconds). */
    void play(const BassParams& p, double time, double midi, double vel, double dur, bool slide, bool accent,
              double now) noexcept;
    /** cutCents: summed `cut` modulation (filter detune, cents per sample) or nullptr (ModRouting.h). */
    void render(const BassParams& p, float* out, int count, const TimeGrid& grid, int64_t f0,
                const float* cutCents = nullptr) noexcept;
    /** EngineModule.onStop + BassModule.onStop. */
    void stopVoices(double now) noexcept;
    int activeVoices() const noexcept { return pool.activeCount(); }
    const NoteRuntime& runtime() const noexcept { return rt; }

private:
    BassVoice* live(BassVoice* v, uint64_t serial) const noexcept { return v && v->active && v->serial == serial ? v : nullptr; }
    static constexpr int kHeld = 32;
    struct Mark { double on = 0, off = 0; bool slide = false; };
    NoteEvent held[kHeld] {};
    Mark marks[kHeld] {};
    int nHeld = 0, nMarks = 0;
    void sound(const BassParams& p, const NoteEvent& ev, double now, ModuleHost& host) noexcept;
    void release(BassVoice& v, double t) noexcept;
    void stopAt(BassVoice& v, double t) noexcept;
    void cut(BassVoice& v, double t) noexcept; // the next note takes over
    BassVoice& strike(const BassParams& p, double t, double freq, double vel, double dur) noexcept;

    Rng rng;
    NoteRuntime rt;
    uint32_t runtimeRev = 0;
    bool applied = false;
    double lastCutoff = 0;
    double nowT = 0; // engine time of the current scheduling pass
    dsp::VoicePool<BassVoice, 16> pool;
    BassVoice* slideV = nullptr;
    uint64_t slideSerial = 0;
    BassVoice* lastV = nullptr;
    uint64_t lastSerial = 0;

    dsp::AutomatedParam ffreq { 350 }; // BiquadFilterNode.frequency default
    dsp::AutomatedParam fq { 1 };      // BiquadFilterNode.Q default
    dsp::Biquad filter;
    float lastF = -1, lastQ = -1, lastDet = 0;
    dsp::Oversampler2x shaper { dsp::Oversampler2x::kChromium2x }; // bass.ts oversample '2x'
    double postGain = 1; // GainNode default 1, glides to level * (1 - drive * 0.45)
    double mufflerLp = 0; // MUFFLER 2: its low-pass state
    float voiceBuf[kChunk] {};
};
} // namespace phase
