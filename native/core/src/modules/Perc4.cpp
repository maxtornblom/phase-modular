#include "Perc4.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace phase
{
namespace
{
constexpr double kTwoPi = 2 * std::numbers::pi;
constexpr double kFade = 0.004;
/** VARI character sets: per voice the modulator ratio, a length factor and its share of the noise. */
struct Character { double ratio[4], len[4], noise[4]; };
constexpr Character kSets[8] = {
    { { 1.0, 1.5, 2.0, 3.0 }, { 1.0, 0.8, 0.6, 0.4 }, { 0.2, 0.3, 0.5, 0.8 } },   // toms to blips
    { { 1.41, 2.76, 3.9, 5.4 }, { 0.7, 0.6, 0.9, 1.2 }, { 0.1, 0.2, 0.2, 0.4 } }, // metal
    { { 0.5, 1.0, 1.5, 2.0 }, { 1.4, 1.0, 0.8, 0.5 }, { 0.0, 0.1, 0.3, 0.6 } },   // deep and round
    { { 3.5, 7.1, 1.3, 9.2 }, { 0.3, 0.2, 0.5, 0.15 }, { 0.5, 0.7, 0.3, 0.9 } },  // zaps and clicks
    { { 1.0, 1.0, 2.0, 2.0 }, { 1.2, 0.6, 1.2, 0.6 }, { 0.3, 0.6, 0.3, 0.6 } },   // pairs
    { { 2.0, 3.0, 4.0, 6.0 }, { 0.5, 0.5, 0.5, 0.5 }, { 0.0, 0.0, 0.0, 0.0 } },   // pure bells
    { { 0.7, 1.9, 2.3, 4.7 }, { 1.0, 0.4, 0.7, 0.3 }, { 0.8, 0.4, 0.9, 0.2 } },   // noisy
    { { 1.0, 2.01, 2.99, 4.02 }, { 2.0, 1.5, 1.0, 0.7 }, { 0.1, 0.1, 0.2, 0.3 } }, // long and tonal
};
} // namespace

void Perc4State::trigger(int k, const NoteEvent& ev, bool live) noexcept
{
    if (k < 0 || k > 3) return;
    Voice n; // replaces the playing hit at its start time (render)
    n.active = true;
    n.start = ev.time;
    n.vel = std::clamp(in.velAt(ev.time, std::clamp(ev.vel, 0.0, 1.0)), 0.0, 1.3);
    n.pitch = in.pitchAt(ev.time);
    noiseState ^= noiseState << 13;
    noiseState ^= noiseState >> 17;
    noiseState ^= noiseState << 5;
    n.nz = noiseState ? noiseState : 1;
    n.live = live;
    Voice* q = pending[k];
    int& nq = nPending[k];
    if (!live) nq = (int) (std::remove_if(q, q + nq, [](const Voice& x) { return !x.live; }) - q);
    if (nq == kPending) std::move(q + 1, q + kPending, q), --nq;
    queueInsert(q, nq, n, &Voice::start);
}

void Perc4State::render(const Perc4Params& pp, float* out, int count, const TimeGrid& grid, int64_t f0, const float* fmCv, const float* decCv) noexcept
{
    Perc4Params p = pp; // (the CV inputs move FM / DECAY for this chunk)
    if (fmCv) p.fm += fmCv[0];
    if (decCv) p.decay += decCv[0];
    const Character& c = kSets[std::clamp(p.vari, 0, 7)];
    const double sr = grid.sr;
    std::fill(out, out + count, 0.0f);
    for (int k = 0; k < 4; ++k)
    {
        float* ch = chan[k];
        std::fill(ch, ch + count, 0.0f);
        const double f0Hz = p.tune * std::pow(2.0, std::clamp(p.spread, 0.0, 1.0) * k);
        const double len = (0.02 * std::pow(2.0, std::clamp(p.decay, 0.0, 1.0) * 6)) * c.len[k];
        for (int i = 0; i < count; ++i)
        {
            const double now = grid.at(f0 + i);
            while (nPending[k] > 0 && now >= pending[k][0].start) // the queued hit starts here
            {
                v[k] = pending[k][0];
                std::move(pending[k] + 1, pending[k] + nPending[k], pending[k]);
                --nPending[k];
            }
            Voice& x = v[k];
            if (!x.active) continue;
            const double t = now - x.start;
            if (t < 0) continue;
            if (t > len * 1.2 + 0.01 || now > x.fadeAt + kFade)
            {
                x.active = false;
                continue;
            }
            // pitch bend during the hit: left falls from above, right rises from below
            const double b = std::clamp(p.bend, -1.0, 1.0), be = std::exp(-t / 0.06);
            const double f = x.pitch * f0Hz * (b < 0 ? 1 + -b * 3 * be : 1 - b * 0.5 * be);
            x.mph += f * c.ratio[k] / sr;
            x.mph -= std::floor(x.mph);
            x.cph += f / sr;
            x.cph -= std::floor(x.cph);
            const double env = std::exp(-6.9 * t / len), modEnv = std::exp(-6.9 * t / (len * 0.6));
            const double mod = std::sin(kTwoPi * x.mph + std::clamp(p.fdbk, 0.0, 1.0) * 1.5 * x.prevMod);
            x.prevMod = mod;
            x.nz ^= x.nz << 13;
            x.nz ^= x.nz >> 17;
            x.nz ^= x.nz << 5;
            const double nz = (double) x.nz / 2147483648.0 - 1.0;
            const double nmix = std::clamp(p.noise, 0.0, 1.0) * c.noise[k];
            double y = std::sin(kTwoPi * x.cph + std::clamp(p.fm, 0.0, 1.0) * 8 * modEnv * mod) * (1 - nmix) + nz * nmix;
            y *= env * x.vel * p.level * std::min(1.0, t / 0.0005);
            if (now > x.fadeAt) y *= 1 - (now - x.fadeAt) / kFade;
            ch[i] = (float) (std::isfinite(y) ? y : 0.0);
        }
        for (int i = 0; i < count; ++i) out[i] += ch[i];
    }
    for (int i = 0; i < count; ++i) out[i] = (float) std::tanh(out[i] * 0.8); // MIX: all four, softly limited
}

void Perc4State::stop(double now) noexcept
{
    for (int k = 0; k < 4; ++k)
    {
        nPending[k] = 0;
        if (now < 0) v[k].active = false;
        else if (v[k].active) v[k].fadeAt = std::min(v[k].fadeAt, now);
    }
}

int Perc4State::activeVoices() const noexcept
{
    int n = 0;
    for (const Voice& x : v) n += x.active ? 1 : 0;
    return n;
}
} // namespace phase
