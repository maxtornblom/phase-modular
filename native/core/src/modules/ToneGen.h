// Three free-running generators (no clock, no notes, they sound as long as they are cabled): noise, a plain
// oscillator with a pitch input, and a drone that holds a note of the patch's key. No Web Audio counterpart.
#pragma once

#include "NoteEvent.h"
#include "Tick.h"
#include "phase/dsp/Noise.h"
#include "phase/dsp/Osc.h"

#include <cstdint>

namespace phase
{
enum class ToneKind : uint8_t { noise, osc, drone };

/** Meaning of a..e per kind: noise (colour 0 white / 1 pink / 2 brown, cutoff Hz, level), osc (Hz, fine cents,
 *  level), drone (semitones above the key note, octave offset, detune cents, cutoff Hz, level). */
struct ToneParams
{
    ToneKind kind = ToneKind::noise;
    dsp::Osc::Wave wave = dsp::Osc::Wave::saw;
    double a = 0, b = 0, c = 0, d = 0, e = 0;
};

class ToneGenState
{
public:
    explicit ToneGenState(uint32_t handle_) : handle(handle_) { white.seed(handle_ * 2654435761u + 12345u); }
    const uint32_t handle;

    /** Fills `out` for frames [f0, f0 + n). `key` is the patch's key (0..11); cutCents / pitchCents are the summed mod
     *  inputs in cents (nullptr = nothing patched). */
    /** `in`: noise IN (the S&H source; nullptr = unpatched: white noise). */
    void render(const ToneParams& p, float* out, int n, const TimeGrid& grid, int64_t f0, int key, const float* cutCents, const float* pitchCents,
                const float* in = nullptr) noexcept;
    /** Noise: the last render's WHITE (0), PINK (1) and RED (2) outs, raw (no TONE), x LEVEL, and S&H (3, a mod signal). */
    const float* colour(int k) const noexcept { return cols[k]; }
    /** Noise TRIG: S&H takes a new sample at `t`. */
    void trigger(double t) noexcept
    {
        if (nTrig < kTrig) queueInsert(trigs, nTrig, t);
    }

private:
    dsp::WhiteNoise white;
    dsp::Osc osc[3];
    dsp::Osc::Wave oscWave = dsp::Osc::Wave::saw;
    bool oscReady = false;
    double pink[7] = {}, brown = 0, lp = 0;
    float cols[4][kChunk] {};
    static constexpr int kTrig = 16;
    double trigs[kTrig] {};
    int nTrig = 0;
    float held = 0; // S&H
};
} // namespace phase
