// makeImpulse (src/engine/synth/util.ts) as a mono ConvolverIR: stereo decaying noise, ConvolverNode-normalized
// and downmixed to the response of the mono engine. Used by the pad `space` and the reverb module.
#pragma once

#include "phase/dsp/Convolver.h"

#include <cstdint>
#include <memory>

namespace phase
{
/** Message thread (allocates). Math.random() is a fixed-seed Rng, so the IR is deterministic per `seed`. */
std::shared_ptr<const dsp::ConvolverIR> makeSpaceIR(double sr, double seconds, double damp, uint32_t seed);
} // namespace phase
