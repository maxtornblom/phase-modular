// Four extra effects that have no Web Audio counterpart (so no parity with src/engine): wavefolder, three-band EQ,
// tempo-synced ducker (the "sidechain pump" without a sidechain cable) and tremolo. One class for all of them:
// ExtraParams says which, ExtraFxState holds the little state they need. All mono, in place, audio thread only.
#pragma once

#include "Tick.h"

#include <cstdint>

namespace phase
{
enum class ExtraKind : uint8_t { fold, eq, duck, tremolo, ringmod, transient };

/** Meaning of a..d per kind: fold (drive 1..12, mix), eq (low dB, mid dB, mid Hz, high dB), duck (depth 0..1,
 *  release s, beats between ducks, shape 0..1), tremolo (rate Hz, depth 0..1), ringmod (carrier Hz, mix),
 *  transient (attack -1..1, sustain -1..1). */
struct ExtraParams
{
    ExtraKind kind = ExtraKind::fold;
    double a = 0, b = 0, c = 0, d = 0;
};

class ExtraFxState
{
public:
    explicit ExtraFxState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;

    /** `buf` is the summed input and is processed in place for frames [f0, f0 + n). `bpm` and `startTime` (engine
     *  time of beat 0) give the duck its beat grid. */
    void process(const ExtraParams& p, float* buf, int n, const TimeGrid& grid, int64_t f0, double bpm, double startTime) noexcept;
    /** Tremolo in stereo mode: auto-pan. L gets the tremolo gain, R the one of the inverted LFO, so the level moves
     *  from side to side (the sum stays at 1 - depth / 2: no mid parity with the mono tremolo, by design). */
    void autoPan(const ExtraParams& p, float* l, float* r, int n, const TimeGrid& grid, int64_t f0) noexcept;

private:
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        float run(float x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return (float) y;
        }
    };
    void designEq(const ExtraParams& p, double sr) noexcept;

    double envFast = 0, envSlow = 0; // transient shaper envelope followers
    Biquad low, mid, high;
    ExtraParams eqFor;
    double eqSr = 0;
    bool eqReady = false;
};
} // namespace phase
