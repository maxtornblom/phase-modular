// Three free-running generators (no clock, no notes, they sound as long as they are cabled): noise, a plain
// oscillator with a pitch input, and a drone that holds a note of the patch's key. No Web Audio counterpart.
#pragma once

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
    void render(const ToneParams& p, float* out, int n, const TimeGrid& grid, int64_t f0, int key, const float* cutCents, const float* pitchCents) noexcept;

private:
    dsp::WhiteNoise white;
    dsp::Osc osc[3];
    dsp::Osc::Wave oscWave = dsp::Osc::Wave::saw;
    bool oscReady = false;
    double pink[7] = {}, brown = 0, lp = 0;
};
} // namespace phase
