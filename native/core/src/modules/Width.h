// Stereo width (native only, no Web Audio counterpart). Mid / side on the stereo input (a mono input is L == R):
//   M = (L + R) / 2, S = (L - R) / 2, S' = min(w, 1) * S + max(w - 1, 0) * HP(S),  L = M + S', R = M - S'.
//  - width 1 is the identity (bit for bit: the input passes through), 0 is mono (L == R == M), 2 is wide: the side
//    above bassHz is doubled while the side below it stays as it was (HP: 2nd-order Butterworth highpass at bassHz
//    on the side only), so widening never pushes the bass out of the centre. The mid is never touched.
//  - haas (ms, 0..30): R is delayed by that much afterwards (precedence effect: widens a mono input, which has no
//    side to widen). 0 = no delay (exact pass-through).
//  - width and haas glide 15 ms (a new module starts at its values). Always stereo out. Audio thread only; nothing allocates after construction.
#pragma once

#include "Tick.h"
#include "TimeFx.h"
#include "phase/dsp/Biquad.h"
#include "phase/dsp/DelayLine.h"

#include <cstdint>

namespace phase
{
struct WidthParams
{
    static constexpr double kMaxHaas = 30; // ms
    double width = 1, bassHz = 120, haas = 0;
};

class WidthState
{
public:
    explicit WidthState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;

    // --- audio thread ---
    void adopt(const WidthParams& p, double now) noexcept;
    /** In place on the stereo pair (L = l, R = r) for frames [f0, f0 + count). */
    void process(float* l, float* r, int count, const TimeGrid& grid, int64_t f0) noexcept;

private:
    void adoptBass(const WidthParams& p) noexcept;

    bool applied = false;
    dsp::AutomatedParam width { 1 }, haas { 0 }; // haas in seconds
    dsp::Biquad hp; // side highpass at bassHz
    double hpHz = -1, hpSr = 0;
    double bassHz = 120;
    dsp::DelayLine line { WidthParams::kMaxHaas / 1000 + 0.001 };
};
} // namespace phase
