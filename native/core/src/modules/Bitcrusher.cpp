#include "Bitcrusher.h"

#include <algorithm>
#include <cmath>

namespace phase
{
namespace
{
double jsRound(double v) noexcept { return std::floor(v + 0.5); } // Math.round: halves toward +inf
float clampParam(double v, double lo, double hi) noexcept { return (float) std::clamp(v, lo, hi); }
} // namespace

void BitcrusherState::adopt(const BitcrusherParams& p, double now) noexcept
{
    if (applied && p == last) return; // TS update(): params unchanged -> no apply
    applied = true;
    last = p;
    // setValueAtTime(now): visible from the first quantum that starts at or after `now` (the next latch)
    if (std::isfinite(p.bits)) bitsV = p.bits;
    if (std::isfinite(p.rate)) downV = p.rate;
    if (std::isfinite(p.mix)) mixP.setTargetAtTime(p.mix, now, 0.02);
}

void BitcrusherState::crush(const float* in, float* out, int n, float bits, float down, float mix, double rateMul) noexcept
{
    const int d = std::max(1, (int) jsRound(down));
    const double m = mix;
    const double levels = std::pow(2.0, (double) bits - 1);
    const double rateHz = last.rateHz * rateMul, drive = std::clamp(last.drive, 0.0, 1.0), dt = 1.0 / std::max(1.0, sr);
    for (int i = 0; i < n; ++i)
    {
        const double x = in[i];
        const double xd = drive > 0 ? std::tanh(x * (1 + drive * 7)) : x; // DRIVE pushes the input into the crusher
        if (rateHz > 0) // RATE: a continuous sample rate (glides between rates, no integer steps)
        {
            ratePh += rateHz * dt;
            if (ratePh >= 1)
            {
                ratePh -= std::floor(ratePh);
                hold = jsRound(xd * levels) / levels;
            }
        }
        else if (count <= 0)
        {
            hold = jsRound(xd * levels) / levels;
            count = d;
        }
        --count;
        const double h = std::isnan(hold) ? 0 : hold; // `this.hold[c] || 0`
        out[i] = (float) (x * (1 - m) + h * m);
    }
}

void BitcrusherState::process(float* buf, int count_, const TimeGrid& grid, int64_t f0, const float* rateCv, const float* bitsCv) noexcept
{
    sr = grid.sr;
    float mb[kChunk];
    mixP.renderAt(mb, count_, [&](int i) { return grid.at(f0 + i); }, grid.invSr);
    int i = 0;
    while (i < count_)
    {
        const int64_t f = f0 + i;
        const int64_t phase = ((f % kQuantum) + kQuantum) % kQuantum;
        if (phase == 0 || !latched)
        {
            latched = true;
            kBits = clampParam(bitsV, 1, 16);
            kDown = clampParam(downV, 1, 64);
            kMix = clampParam(mb[i], 0, 1);
        }
        const int n = std::min(count_ - i, (int) (kQuantum - phase));
        if (rateCv || bitsCv) // the CV inputs, read at the start of each run
        {
            const double oct = rateCv ? std::clamp(rateCv[i] * 4.0 * last.cvAmt, -8.0, 8.0) : 0.0, mul = std::exp2(oct);
            const float bits = bitsCv ? std::clamp(kBits + bitsCv[i] * 8.0f, 1.0f, 16.0f) : kBits;
            crush(buf + i, buf + i, n, bits, std::clamp((float) (kDown / mul), 1.0f, 64.0f), kMix, mul);
        }
        else
            crush(buf + i, buf + i, n, kBits, kDown, kMix);
        i += n;
    }
}
} // namespace phase
