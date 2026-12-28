// Modular building blocks (native only, no Web Audio counterpart): VCO, ADSR and VCA.
//  - VCO: one oscillator (sine, triangle, saw, square with pulse width) played from note events on V/OCT (the pitch
//    of each note, with glide); PITCH adds exponential FM in cents (an LFO), PWM moves the pulse width.
//    Without a note cable it holds C3 + COARSE / FINE. Band-limited saw and square (polyBLEP).
//    FM scales the FM input; LIN FM makes it linear through-zero FM (FM tones stay in tune); AGE gives each VCO its own
//    slight detune and slow drift (0 = clean); audio on SYNC resets the wave on each rising zero crossing (hard sync).
//  - ADSR: an envelope (0..1 x DEPTH) on a mod output, opened by each gate event for its duration. A mod source,
//    rendered with the LFOs before the audio nodes.
//  - VCA: audio in -> out, gain = LEVEL, times the CV input (clamped at 0) when one is patched.
// Audio thread only; nothing allocates after construction.
#pragma once

#include "NoteEvent.h"
#include "Tick.h"

#include <cstdint>

namespace phase
{
struct VcoParams
{
    enum class Wave : uint8_t { sine, triangle, saw, square };
    Wave wave = Wave::saw;
    double coarse = 0, fine = 0, pw = 0.5, glide = 0, level = 0.6;
    double fm = 1, age = 0;     // FM amount (1: an LFO at depth 1 bends +-1 octave), AGE 0..1
    bool linFm = false;         // LIN FM: linear through-zero FM instead of exponential
    bool noteConnected = false; // V/OCT cabled: the oscillator is silent until the first note
};

class VcoState
{
public:
    explicit VcoState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;

    // --- audio thread ---
    void onNote(const NoteEvent& ev) noexcept;
    /** Mono output for frames [f0, f0 + count); `pitchCents` / `pwm` / `sync` are nullptr when nothing is patched.
     *  `sync` may be `out` (each sample is read before it is written). */
    void render(const VcoParams& p, float* out, int count, const TimeGrid& grid, int64_t f0, const float* pitchCents, const float* pwm,
                const float* sync = nullptr) noexcept;
    /** The last render's waves for the separate outputs: 0 sine, 1 triangle, 2 saw, 3 square, 4 a square an octave down (x LEVEL). */
    const float* wave(int k) const noexcept { return waves[k]; }

private:
    static constexpr int kQueue = 32;
    struct Pending { double time, midi; };
    Pending queue[kQueue] {};
    int nq = 0;
    bool started = false;  // a note has arrived
    double target = 48, cur = 48;
    double phase = 0;
    float prevSync = 0;
    float waves[5][kChunk] {};
    bool odd = false; // SUB: which half of its wave (it turns each time the wave comes round)
};

struct AdsrParams
{
    double attack = 0.01, decay = 0.2, sustain = 0.6, release = 0.3, depth = 1;
    bool longTimes = false; // LONG: every time x20
};

class AdsrState
{
public:
    explicit AdsrState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;

    // --- audio thread ---
    void onGate(const NoteEvent& ev) noexcept;
    /** `aCv` / `dCv`: the A CV / D CV inputs (nullptr = unpatched): attack / decay x 2^(2 cv), read per chunk. */
    void render(const AdsrParams& p, float* out, int count, const TimeGrid& grid, int64_t f0, const float* aCv = nullptr, const float* dCv = nullptr) noexcept;
    /** Transport stop: release now (now < 0: silent at once). */
    void stop(double now) noexcept;

private:
    static constexpr int kQueue = 32;
    struct Gate { double on, off; };
    Gate queue[kQueue] {};
    int nq = 0;
    bool open = false;
    double offAt = 0;
    double level = 0;
    enum class Stage : uint8_t { idle, attack, decay, sustain, release } stage = Stage::idle;
};

struct VcaParams
{
    double level = 1;
    bool exp = false; // EXP: the CV response is squared (exponential-ish), linear envelopes sound more natural
};
/** In place on `buf`: gain = level (x max(0, cv) when `cv` is patched, squared with EXP; x max(0, cv2) when CV 2 is patched). */
void vcaProcess(const VcaParams& p, float* buf, int count, const float* cv, const float* cv2 = nullptr) noexcept;
} // namespace phase
