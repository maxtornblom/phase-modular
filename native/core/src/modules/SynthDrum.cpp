#include "SynthDrum.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace phase
{
namespace
{
constexpr double kTwoPi = 2 * std::numbers::pi;
constexpr double kFade = 0.005;                                         // stop / choke fade (s)
constexpr double kMetalRatios[6] = { 2, 3, 4.16, 5.43, 6.79, 8.21 };    // the 808 hat's six square waves
/** exp(-6.9 t / len): -60 dB after `len` seconds. */
inline double env(double t, double len) noexcept { return std::exp(-6.9 * t / std::max(0.001, len)); }
inline double sq(double ph) noexcept { return ph < 0.5 ? 1.0 : -1.0; }
inline void advance(double& ph, double f, double sr) noexcept
{
    ph += f / sr;
    ph -= std::floor(ph);
}
bool isKick(SynthDrumKind k) noexcept { return k == SynthDrumKind::hardkick || k == SynthDrumKind::deepkick; }
double metalDecay(MetalMode m, double d) noexcept
{
    switch (m)
    {
        case MetalMode::closed: return 0.02 + d * 0.12;
        case MetalMode::open: return 0.12 + d * 0.7;
        case MetalMode::ride: return 0.5 + d * 2.5;
        default: return 1.0 + d * 3.0;
    }
}
/** How long a hit can still be heard (the voice is freed after that). */
double length(const SynthDrumParams& p, MetalMode mode) noexcept
{
    switch (p.kind)
    {
        case SynthDrumKind::hardkick: return p.d + 0.05;
        case SynthDrumKind::deepkick: return p.d + 0.02;
        case SynthDrumKind::asnare: return p.b + 0.02;
        case SynthDrumKind::aclap: return 3 * (0.006 + p.c * 0.012) + p.b + 0.02;
        case SynthDrumKind::metal: return metalDecay(mode, p.b) + 0.02;
        case SynthDrumKind::fmdrum: return p.d + 0.02;
    }
    return 1;
}
} // namespace

void SynthDrumState::Svf::tick(double x, double g, double k, double& lo, double& bp, double& hi) noexcept
{
    const double a1 = 1 / (1 + g * (g + k)), a2 = g * a1, a3 = g * a2;
    const double v3 = x - ic2;
    const double v1 = a1 * ic1 + a2 * v3;
    const double v2 = ic2 + a2 * ic1 + a3 * v3;
    ic1 = 2 * v1 - ic1;
    ic2 = 2 * v2 - ic2;
    lo = v2;
    bp = v1;
    hi = x - k * v1 - v2;
}

double SynthDrumState::noise(uint32_t& x) noexcept
{
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return (double) x / 2147483648.0 - 1.0;
}

void SynthDrumState::trigger(const SynthDrumParams& p, double t, double vel, bool live) noexcept
{
    double cut = live && chokeAt > t ? chokeAt : 1e300;
    const bool kick = isKick(p.kind);
    for (Voice& v : voices)
    {
        if (!v.active) continue;
        // kicks are monophonic (a new hit cuts the last, no phase smear); a closed metal hit chokes an open one
        if (kick || (p.kind == SynthDrumKind::metal && p.metal == MetalMode::closed && v.mode == MetalMode::open))
        {
            if (live && v.start > t) cut = std::min(cut, v.start);
            else v.fadeAt = std::min(v.fadeAt, t);
        }
    }
    Voice* slot = nullptr;
    for (Voice& v : voices)
        if (!v.active) { slot = &v; break; }
    if (!slot)
    {
        slot = &voices[0];
        for (Voice& v : voices)
            if (v.start < slot->start) slot = &v;
    }
    *slot = Voice {};
    slot->active = true;
    slot->start = t;
    slot->fadeAt = cut;
    slot->vel = std::clamp(in.velAt(t, std::clamp(vel, 0.0, 1.0), &slot->accented), 0.0, 1.3); // (ACC may push it to 1.3)
    slot->pitch = in.pitchAt(t);
    slot->mode = p.metal;
    noise(rng);
    slot->noise = rng ? rng : 1;
    for (int i = 0; i < 8; ++i) slot->ph[i] = p.kind == SynthDrumKind::metal ? std::fabs(noise(slot->noise)) : 0.0; // metal: free-running squares
}

void SynthDrumState::choke(double t, bool live) noexcept
{
    chokeAt = std::max(chokeAt, t);
    for (Voice& v : voices)
        if (v.active && !(live && v.start > t)) v.fadeAt = std::min(v.fadeAt, t);
}

void SynthDrumState::accent(double t) noexcept
{
    in.onAccent(t);
    for (Voice& v : voices)
        if (v.active && !v.accented && std::fabs(v.start - t) < 0.02 && v.start >= renderedTo) // (not sounding yet)
        {
            v.vel = std::min(1.3, v.vel * 1.3);
            v.accented = true;
        }
}

double SynthDrumState::voiceSample(const SynthDrumParams& p, Voice& v, double t, double sr) noexcept
{
    double y = 0;
    switch (p.kind)
    {
        case SynthDrumKind::hardkick:
        {
            const double f = v.pitch * p.a * (1 + p.b * 7 * std::exp(-t / std::max(0.002, p.c)));
            advance(v.ph[0], f, sr);
            const double s = std::sin(kTwoPi * v.ph[0]);
            const double tail = std::tanh(s * (1 + p.e * 12));
            v.lp += (tail - v.lp) * (1 - std::exp(-kTwoPi * p.g / sr));
            const double w = std::clamp((t - p.f) / 0.004, 0.0, 1.0); // clean punch -> distorted tail
            const double click = p.b * noise(v.noise) * std::exp(-t / 0.0015) * 0.5;
            y = (s * (1 - w) + v.lp * w + click) * env(t, p.d);
            if (p.h > 0)
            {
                const double k = 1 + p.h * 5;
                y = std::clamp(y * k, -0.9, 0.9) / std::sqrt(k);
            }
            break;
        }
        case SynthDrumKind::deepkick:
        {
            const double f = v.pitch * p.a * (1 + p.b * 5 * std::exp(-t / std::max(0.002, p.c)));
            advance(v.ph[0], f, sr);
            const double attack = std::min(1.0, t / 0.002); // a 2 ms rise keeps the body round
            double lo, bp, hi;
            v.f1.tick(noise(v.noise), std::tan(std::numbers::pi * 3000 / sr), 1.0, lo, bp, hi);
            y = std::sin(kTwoPi * v.ph[0]) * attack * env(t, p.d) + p.e * bp * std::exp(-t / 0.002) * 0.8;
            if (p.f > 0) y = std::tanh(y * (1 + p.f * 6)) / std::tanh(1 + p.f * 6);
            break;
        }
        case SynthDrumKind::asnare:
        {
            const double f = v.pitch * p.a * (1 + p.e * 1.5 * std::exp(-t / 0.012));
            advance(v.ph[0], f, sr);
            advance(v.ph[1], f * 1.62, sr);
            const double body = (0.6 * std::sin(kTwoPi * v.ph[0]) + 0.4 * std::sin(kTwoPi * v.ph[1])) * env(t, p.b * 0.55);
            double lo, bp, hi;
            v.f1.tick(noise(v.noise), std::tan(std::numbers::pi * std::min(0.45 * sr, 1200 + p.d * 6000) / sr), 1.4, lo, bp, hi);
            y = body * (1 - 0.5 * p.c) + hi * env(t, p.b) * p.c * 0.8;
            break;
        }
        case SynthDrumKind::aclap:
        {
            const double gap = 0.006 + p.c * 0.012;
            double e = 0;
            for (int i = 0; i < 3; ++i)
                if (t >= i * gap) e += std::exp(-(t - i * gap) / 0.0035);
            if (t >= 3 * gap) e += (0.4 + p.d * 0.8) * env(t - 3 * gap, p.b);
            double lo, bp, hi;
            v.f1.tick(noise(v.noise), std::tan(std::numbers::pi * std::min(0.45 * sr, (700 + p.a * 2500) * v.pitch) / sr), 0.4, lo, bp, hi);
            y = bp * e * 1.2;
            break;
        }
        case SynthDrumKind::metal:
        {
            const double base = (180 + p.a * 520) * v.pitch;
            double m = 0;
            for (int i = 0; i < 6; ++i)
            {
                advance(v.ph[i], base * kMetalRatios[i], sr);
                m += sq(v.ph[i]);
            }
            const double grit = v.mode == MetalMode::crash ? 0.5 + 0.5 * p.d : p.d;
            const double x = m / 6 * (1 - grit) + noise(v.noise) * grit;
            double lo, bp, hi, lo2, bp2, hi2;
            v.f1.tick(x, std::tan(std::numbers::pi * std::min(0.45 * sr, 5000 + p.c * 10000) / sr), 0.8, lo, bp, hi); // TONE: 5-15 kHz
            v.f2.tick(bp, std::tan(std::numbers::pi * std::min(0.45 * sr, 6000.0) / sr), 1.4, lo2, bp2, hi2);
            y = hi2 * env(t, metalDecay(v.mode, p.b)) * 1.6;
            if (v.mode == MetalMode::ride) // the bell: two inharmonic partials
            {
                const double bell = (600 + p.a * 500) * v.pitch;
                advance(v.ph[6], bell, sr);
                advance(v.ph[7], bell * 1.52, sr);
                y += 0.25 * (std::sin(kTwoPi * v.ph[6]) + std::sin(kTwoPi * v.ph[7])) * std::exp(-t / 0.35);
            }
            break;
        }
        case SynthDrumKind::fmdrum:
        {
            const double f = v.pitch * p.a * (1 + p.e * 3 * std::exp(-t / 0.01));
            advance(v.ph[0], f, sr);
            advance(v.ph[1], f * p.c, sr);
            const double index = p.b * 10 * env(t, p.d * 0.5);
            y = std::sin(kTwoPi * v.ph[0] + index * std::sin(kTwoPi * v.ph[1])) * env(t, p.d);
            if (p.f > 0) y = std::tanh(y * (1 + p.f * 6)) / std::tanh(1 + p.f * 6);
            break;
        }
    }
    return y;
}

void SynthDrumState::render(const SynthDrumParams& p, float* out, int count, const TimeGrid& grid, int64_t f0) noexcept
{
    renderedTo = grid.at(f0 + count);
    std::fill(out, out + count, 0.0f);
    const double sr = grid.sr;
    for (Voice& v : voices)
    {
        if (!v.active) continue;
        const double len = length(p, v.mode);
        for (int i = 0; i < count; ++i)
        {
            const double now = grid.at(f0 + i);
            const double t = now - v.start;
            if (t < 0) continue;
            if (t > len || now > v.fadeAt + kFade)
            {
                v.active = false;
                break;
            }
            double s = voiceSample(p, v, t, sr) * v.vel * p.level;
            if (now > v.fadeAt) s *= 1 - (now - v.fadeAt) / kFade;
            out[i] += (float) (std::isfinite(s) ? s : 0.0);
        }
    }
}

void SynthDrumState::stopVoices(double now) noexcept
{
    for (Voice& v : voices)
    {
        if (!v.active) continue;
        if (now < 0 || v.start > now) v.active = false;
        else v.fadeAt = std::min(v.fadeAt, now);
    }
}

int SynthDrumState::activeVoices() const noexcept
{
    int n = 0;
    for (const Voice& v : voices) n += v.active ? 1 : 0;
    return n;
}
} // namespace phase
