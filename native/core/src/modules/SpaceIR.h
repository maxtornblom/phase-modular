// makeImpulse (src/engine/synth/util.ts) as a mono ConvolverIR: stereo decaying noise, ConvolverNode-normalized
// and downmixed to the response of the mono engine. Used by the pad `space` and the reverb module.
#pragma once

#include "phase/dsp/Convolver.h"

#include <cstdint>
#include <memory>

namespace phase
{
/** Message thread (allocates). Math.random() is a fixed-seed Rng, so the IR is deterministic per `seed`. */
/** `channel` -1: the mono downmix (IR0 + IR1) / 2; 0 / 1: that channel of the stereo response alone (same scale). */
std::shared_ptr<const dsp::ConvolverIR> makeSpaceIR(double sr, double seconds, double damp, uint32_t seed, int channel = -1);
} // namespace phase
