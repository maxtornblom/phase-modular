#include "Generators.h"

#include "phase/Theory.h"

#include <algorithm>
#include <cmath>

namespace phase
{
namespace
{
/** The step of `tick` within a loop of `len` steps (a reset makes the next tick step 0). */
int stepOf(const Tick& tick, int len, int64_t& stepBase, bool& resetPending) noexcept
{
    const int64_t idx = tick.index < 0 ? 0 : tick.index;
    if (resetPending)
    {
        resetPending = false;
        stepBase = idx;
    }
    return (int) ((((idx - stepBase) % len) + len) % len);
}
} // namespace

bool EuclidState::hit(const EuclidParams& p, int64_t i) noexcept
{
    const int n = std::clamp(p.steps, 1, 32), k = std::clamp(p.pulses, 0, n);
    const int64_t j = ((i + p.rotate) % n + n) % n;
    return (j * k) % n < k; // Bresenham: k hits spread evenly over n steps (3 of 8 = x..x..x.)
}

void EuclidState::onClock(const EuclidParams& p, const Tick& tick, ModuleHost& host) noexcept
{
    const int s = stepOf(tick, std::clamp(p.steps, 1, 32), stepBase, resetPending);
    const NoteEvent ev { tick.time, 60, 0.9, tick.dur * 0.5, false, false };
    if (hit(p, s))
    {
        if (rng.next() >= p.prob) return; // (drawn on hits only)
        host.emitNotePort(handle, 0, ev); // TRIG
        bool first = true;
        for (int i = 0; i < s && first; ++i) first = !hit(p, i);
        if (first) host.emitNotePort(handle, 2, ev); // ACC: the first hit of the round
        host.activity(handle, ev.time, (float) s);
    }
    else host.emitNotePort(handle, 1, ev); // INV
}

void RandomState::seed(uint32_t s) noexcept
{
    rng = Rng(s);
    for (int i = 0; i < kSteps; ++i)
    {
        value[i] = rng.next();
        roll[i] = rng.next();
    }
}

void RandomState::onClock(const RandomParams& p, const Harmony& h, const Tick& tick, ModuleHost& host) noexcept
{
    const int s = stepOf(tick, std::clamp(p.length, 2, kSteps), stepBase, resetPending);
    if (rng.next() < p.change) // this step is rewritten as it comes round
    {
        value[s] = rng.next();
        roll[s] = rng.next();
    }
    if (nGlides < kGlides) glides[nGlides++] = { tick.time, std::max(1e-3, tick.dur), value[s] * 2 - 1 }; // SMTH: every step, gated or not
    if (roll[s] >= p.gate) return;
    const double span = std::clamp(p.range, 0.0, 1.0);
    const double midi = p.quant ? degreeToMidi(h.key, *h.scale, (int) std::lround(value[s] * span * 21), p.octave) // up to 3 octaves of degrees
                                : 12 * (p.octave + 1) + h.key + std::lround(value[s] * span * 36);
    const NoteEvent ev { tick.time, midi, 0.8, tick.dur * 0.5, false, false };
    host.note(handle, ev.time, (uint8_t) std::clamp(std::round(midi), 0.0, 127.0), (float) ev.vel, (float) ev.dur);
    host.emitNotePort(handle, 0, ev); // CV
    host.emitNotePort(handle, 1, ev); // GATE
    host.activity(handle, ev.time, (float) s);
}
void RandomState::renderSmooth(float* out, int count, const TimeGrid& grid, int64_t f0) noexcept
{
    for (int i = 0; i < count; ++i)
    {
        const double t = grid.at(f0 + i);
        auto cur = [&] {
            const double x = std::clamp((t - smT0) / smDur, 0.0, 1.0);
            return smFrom + (smTo - smFrom) * x * x * (3 - 2 * x);
        };
        while (nGlides > 0 && glides[0].time <= t)
        {
            smFrom = cur(); // from wherever the glide is
            smTo = glides[0].to, smT0 = glides[0].time, smDur = glides[0].dur;
            std::move(glides + 1, glides + nGlides, glides);
            --nGlides;
        }
        out[i] = (float) cur();
    }
}
} // namespace phase
