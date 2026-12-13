// Per-voice white noise (uniform -1..1) from a seeded Rng. Replaces the shared 2 s Math.random buffer
// played from a random offset (drumVoices.ts noiseSrc / util.ts makeNoise): same distribution, no repeats.
#pragma once

#include "../Rng.h"

namespace phase::dsp
{
class WhiteNoise
{
public:
    void seed(uint32_t s) noexcept { rng = Rng(s); }
    float next() noexcept { return (float) (rng.next() * 2 - 1); }

private:
    Rng rng;
};
} // namespace phase::dsp
