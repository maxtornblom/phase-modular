#include "Lfo.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>

namespace phase
{
namespace
{
dsp::Osc::Wave waveOf(LfoParams::Shape s) noexcept
{
    switch (s)
    {
        case LfoParams::Shape::sine: return dsp::Osc::Wave::sine;
        case LfoParams::Shape::triangle: return dsp::Osc::Wave::triangle;
        case LfoParams::Shape::square: return dsp::Osc::Wave::square;
        default: return dsp::Osc::Wave::saw;
    }
}
} // namespace

LfoParams::Shape LfoParams::shapeOf(const char* name) noexcept
{
    if (std::strcmp(name, "random") == 0) return Shape::random;
    if (std::strcmp(name, "sine") == 0) return Shape::sine;
    if (std::strcmp(name, "triangle") == 0) return Shape::triangle;
    if (std::strcmp(name, "square") == 0) return Shape::square;
    return Shape::sawtooth; // oscType: 'saw' / 'sawtooth' / anything else
}

void LfoState::build(const LfoParams& p, double bpm, double at, bool keepLater) noexcept
{
    // a source built to start at or after `at` is stopped before it starts: it never plays
    while (nq > 0 && (keepLater ? queue[nq - 1].at == at : queue[nq - 1].at >= at)) --nq;
    if (nq == kQueue) --nq;
    const double f = p.freq(bpm);
    // `frequency.value = NaN` would throw in Web Audio: hold 0 Hz
    const Restart r { at, p.shape == LfoParams::Shape::random, waveOf(p.shape), std::isfinite(f) ? f : 0 };
    queueInsert(queue, nq, r, &Restart::at);
    if (r.random)
    {
        // fresh ConstantSourceNode: offset 0 from `at`; S&H targets scheduled for >= at follow it
        if (!keepLater) offset.cancelScheduledValues(at);
        offset.setValueAtTime(0, at);
    }
}

void LfoState::glideFreq(const LfoParams& p, double bpm, double now) noexcept
{
    if (builtRandom()) return; // onGlobal only touches an OscillatorNode
    const double f = p.freq(bpm);
    if (!std::isfinite(f)) return; // glideTo ignores non-finite values
    if (nq)
    {
        queue[nq - 1].freq = f; // the new oscillator has not started yet: it starts at the new frequency
        return;
    }
    freq.cancelScheduledValues(now);
    freq.setTargetAtTime(f, now, 0.05);
}

void LfoState::adopt(const LfoParams& p, double bpm, double now) noexcept
{
    if (!applied || !(p == last)) // EngineModule.update skips apply while the params are unchanged
    {
        if (!applied || p.shape != last.shape) build(p, bpm, now);
        else if (!(p.rate == last.rate)) glideFreq(p, bpm, now);
        if (std::isfinite(p.depth))
        {
            gain.cancelScheduledValues(now);
            gain.setTargetAtTime(p.depth, now, 0.03);
        }
    }
    if (applied && bpm != lastBpm) glideFreq(p, bpm, now); // Engine.update: onGlobal on a BPM change
    applied = true;
    last = p;
    lastBpm = bpm;
}

void LfoState::onStep(const LfoParams& p, const Tick& tick, ModuleHost& host) noexcept
{
    const double per = std::max(1.0, std::floor(p.rate * 4 + 0.5)); // Math.max(1, Math.round(rate * 4))
    if (!std::isfinite(per) || std::fmod((double) tick.globalStep, per) != 0) return;
    if (builtRandom()) offset.setTargetAtTime(rng.next() * 2 - 1, tick.time, 0.004);
    host.activity(handle, tick.time, 0);
}

void LfoState::renderSource(float* v, int count, const TimeGrid& grid, int64_t f0, int off) noexcept
{
    if (count <= 0) return;
    const double dt = grid.invSr;
    auto T = [&](int i) { return grid.at(f0 + i); };
    float fr[kChunk];
    freq.renderAt(fr, count, T, dt);
    if (rateCv_)
        for (int i = 0; i < count; ++i) fr[i] *= (float) std::exp2(std::clamp((double) rateCv_[off + i], -6.0, 6.0));
    for (int i = 0; i < count; ++i) // the four wave outs: naive shapes from one phase (Web Audio wave starts)
    {
        const double ph = wph;
        waves[0][off + i] = (float) std::sin(2 * std::numbers::pi * ph);
        waves[1][off + i] = (float) (ph < 0.25 ? 4 * ph : ph < 0.75 ? 2 - 4 * ph : 4 * ph - 4);
        waves[2][off + i] = (float) (ph < 0.5 ? 2 * ph : 2 * ph - 2);
        waves[3][off + i] = ph < 0.5 ? 1.0f : -1.0f;
        if (std::isfinite(fr[i])) wph += fr[i] * dt;
        wph -= std::floor(wph);
    }
    if (random)
    {
        offset.renderAt(v, count, T, dt);
        return;
    }
    for (int i = 0; i < count; ++i) v[i] = osc.tick(fr[i], dt);
}

void LfoState::render(float* out, int count, const TimeGrid& grid, int64_t f0, const float* rateCv) noexcept
{
    rateCv_ = rateCv;
    float g[kChunk], v[kChunk];
    gain.renderAt(g, count, [&](int i) { return grid.at(f0 + i); }, grid.invSr);
    int i0 = 0;
    while (nq > 0)
    {
        int k = i0; // first frame of the next queued source (it replaces the running one from there)
        while (k < count && grid.at(f0 + k) < queue[0].at) ++k;
        if (k == count) break;
        renderSource(v + i0, k - i0, grid, f0 + i0, i0);
        random = queue[0].random;
        wph = 0;
        osc.reset(queue[0].wave);
        freq.reset(queue[0].freq);
        for (int j = 1; j < nq; ++j) queue[j - 1] = queue[j];
        --nq;
        i0 = k;
    }
    renderSource(v + i0, count - i0, grid, f0 + i0, i0);
    for (int i = 0; i < count; ++i) out[i] = v[i] * g[i];
    for (auto& w : waves)
        for (int i = 0; i < count; ++i) w[i] *= g[i];
}
} // namespace phase
