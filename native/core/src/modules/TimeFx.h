// Shared pieces of the delay-based effects (Delay, Chorus, Flanger; src/engine/modules/effects.ts):
// WetDry's equal-power dry/wet gains and glideTo(). See Delay.h for the feedback-cycle semantics.
#pragma once

#include "phase/dsp/Automation.h"

#include <cmath>
#include <numbers>

namespace phase
{
/** glideTo (src/engine/synth/util.ts): cancelScheduledValues(now) + setTargetAtTime(v, now, tc); NaN is ignored. */
inline void fxGlide(dsp::AutomatedParam& a, double v, double now, double tc = 0.015) noexcept
{
    if (!std::isfinite(v)) return;
    a.cancelScheduledValues(now);
    a.setTargetAtTime(v, now, tc);
}

/** WetDry: in -> dry -> out, in -> (wet chain) -> wet -> out; setMix = equal-power [cos, sin](mix * pi / 2). */
struct WetDryGains
{
    dsp::AutomatedParam dry { 1 }, wet { 1 }; // GainNode defaults

    void setMix(double mix, double now, double wetBoost = 1) noexcept
    {
        fxGlide(dry, std::cos(mix * std::numbers::pi / 2), now);
        fxGlide(wet, std::sin(mix * std::numbers::pi / 2) * wetBoost, now);
    }
};
} // namespace phase
