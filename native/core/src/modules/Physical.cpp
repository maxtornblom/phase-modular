#include "Physical.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace phase
{
namespace
{
constexpr double kTwoPi = 2 * std::numbers::pi;
inline uint32_t xorshift(uint32_t& x) noexcept
{
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return x;
}
inline double bipolar(uint32_t& x) noexcept { return (double) xorshift(x) / 2147483648.0 - 1.0; }
/** Mode ratios: STRUCT 0 a string (harmonics), 0.5 a stiff bar, 1 a bell; in between the ratios blend geometrically. */
double ratio(double structure, int k) noexcept
{
    static constexpr double kBell[16] = { 0.5, 1.0, 1.19, 1.5, 2.0, 2.5, 2.67, 3.0, 4.0, 4.2, 5.4, 6.0, 6.8, 8.0, 9.5, 11.0 };
    const double str = k + 1.0;
    const double bar = std::pow((2.0 * (k + 1) + 1) / 3.0, 2.0);
    const double s = std::clamp(structure, 0.0, 1.0);
    if (s < 0.5)
    {
        const double w = s * 2;
        return std::pow(str, 1 - w) * std::pow(bar, w);
    }
    const double w = s * 2 - 1;
    return std::pow(bar, 1 - w) * std::pow(kBell[k], w);
}
} // namespace

void ResonatorState::strike(double time, double vel) noexcept
{
    if (nq == kQueue) return;
    queueInsert(hits, nq, { time, vel }, &Hit::time);
}

void ResonatorState::onNote(const NoteEvent& ev) noexcept
{
    if (nn == kQueue) return;
    queueInsert(notes, nn, { ev.time, ev.midi }, &Note::time);
}

void ResonatorState::process(const ResonatorParams& p, float* buf, int count, const TimeGrid& grid, int64_t f0) noexcept
{
    const double sr = grid.sr;
    // a note that arrives in this chunk retunes it from the chunk start (16 modes: coefficients per chunk)
    const double tEnd = grid.at(f0 + count);
    while (nn > 0 && notes[0].time < tEnd)
    {
        midi = notes[0].midi;
        std::move(notes + 1, notes + nn, notes);
        --nn;
    }
    const double base = midi >= 0 ? 440 * std::pow(2.0, (midi - 69) / 12) * (p.freq / 220) : p.freq;
    double c[kModes], rr[kModes], g[kModes];
    const double bright = std::clamp(p.bright, 0.0, 1.0);
    for (int k = 0; k < kModes; ++k)
    {
        const double f = base * ratio(p.structure, k);
        if (f <= 10 || f >= 0.45 * sr)
        {
            g[k] = 0, c[k] = 0, rr[k] = 0;
            continue;
        }
        const double t = std::max(0.02, p.decay) * std::pow(k + 1.0, -(1 - bright) * 0.9);
        const double r = std::exp(-6.9 / (t * sr));
        c[k] = 2 * r * std::cos(kTwoPi * f / sr);
        rr[k] = r * r;
        g[k] = (1 - r) * std::pow(k + 1.0, -(1.2 - bright)) * 6;
    }
    for (int i = 0; i < count; ++i)
    {
        const double now = grid.at(f0 + i);
        while (nq > 0 && hits[0].time <= now) // a strike: a 2 ms noise click into every mode
        {
            clickLeft = 0.002 * sr;
            clickVel = std::clamp(hits[0].vel, 0.0, 1.0);
            std::move(hits + 1, hits + nq, hits);
            --nq;
        }
        double x = buf[i];
        if (clickLeft > 0)
        {
            x += bipolar(noise) * clickVel * (clickLeft / (0.002 * sr)) * 4;
            clickLeft -= 1;
        }
        double y = 0;
        for (int k = 0; k < kModes; ++k)
        {
            if (g[k] == 0) continue;
            const double v = c[k] * y1[k] - rr[k] * y2[k] + g[k] * x;
            y2[k] = y1[k];
            y1[k] = std::isfinite(v) ? v : 0;
            y += y1[k];
        }
        buf[i] = (float) std::tanh(y * p.level);
    }
}

double FractureState::next() noexcept { return (double) xorshift(rng) / 4294967296.0; }

void FractureState::trigger(double time, double vel, bool live) noexcept
{
    Burst* slot = &bursts[0];
    for (Burst& b : bursts)
        if (!b.active) { slot = &b; break; }
        else if (b.start < slot->start) slot = &b;
    *slot = Burst { time, std::clamp(vel, 0.0, 1.0), true, 22, time };
    if (!live) pendingThump = time, pendingThumpVel = std::clamp(vel, 0.0, 1.0);
    else if (nThumps < kThumps) queueInsert(liveThumps, nThumps, { time, std::clamp(vel, 0.0, 1.0) }, &Thump::time);
}

void FractureState::render(const FractureParams& pp, float* l, float* r, int count, const TimeGrid& grid, int64_t f0, const float* densCv,
                           const float* decCv) noexcept
{
    FractureParams p = pp; // (DENS CV / DEC CV move DENSITY / DECAY for this chunk)
    if (densCv) p.density += densCv[0];
    if (decCv) p.decay += decCv[0];
    const double sr = grid.sr;
    const double burstLen = 0.05 + std::clamp(p.decay, 0.0, 1.0) * 1.5;
    const double rate = 5 * std::pow(2.0, std::clamp(p.density, 0.0, 1.0) * 6); // 5 .. 320 particles a second
    static constexpr double kLen[8] = { 0.001, 0.004, 0.03, 0.012, 0.006, 0.08, 0.02, 0.15 };
    const int surface = std::clamp(p.surface, 0, 7);
    auto spawn = [&](double amp) {
        for (Particle& q : parts)
        {
            if (q.active) continue;
            const double spreadOct = (next() - 0.5) * std::clamp(p.spread, 0.0, 1.0) * (p.punch == 1 ? 0.5 : 3); // PUNCH 1: close to FREQ
            const double pitch = p.freq * std::pow(2.0, spreadOct);
            const double pan = (next() - 0.5) * 2 * std::clamp(p.spread, 0.0, 1.0);
            const double th = (pan + 1) * std::numbers::pi / 4;
            q = Particle { true, 0, kLen[surface] * (0.5 + next()), std::min(pitch, 0.4 * sr), 0, amp * (0.5 + 0.5 * next()), std::cos(th), std::sin(th),
                           (uint32_t) (next() * 4294967295.0) | 1u, 0, 0 };
            return;
        }
    };
    for (int i = 0; i < count; ++i)
    {
        const double now = grid.at(f0 + i);
        for (Burst& b : bursts)
        {
            if (!b.active) continue;
            const double age = now - b.start;
            if (age < 0) continue;
            if (!b.checked) // ACC (it may arrive just after the trigger): looked at once, when the burst starts
            {
                b.vel = std::min(1.3, in.velAt(b.start, b.vel));
                b.checked = true;
            }
            if (age >= burstLen || b.left <= 0)
            {
                b.active = false;
                continue;
            }
            while (b.left > 0 && b.nextAt <= now)
            {
                const double fade = 1 - age / burstLen;
                // TAIL 0: later particles are quieter; 1: quieter and rarer; 2: rarer, at random levels
                const bool keep = p.tail == 0 || next() < fade;
                if (keep) spawn(p.tail == 2 ? b.vel * (0.3 + 0.7 * next()) : b.vel * fade);
                --b.left;
                b.nextAt += -std::log(std::max(1e-6, next())) / rate;
            }
        }
        if (p.inf) // an endless cloud, DECAY sets how much of it
        {
            if (infNext < now - 1) infNext = now;
            while (infNext <= now)
            {
                spawn(0.3 + 0.5 * std::clamp(p.decay, 0.0, 1.0));
                infNext += -std::log(std::max(1e-6, next())) / rate;
            }
        }
        double sl = 0, sr2 = 0;
        while (nThumps > 0 && now >= liveThumps[0].time)
        {
            thumpT = 0, thumpVel = liveThumps[0].vel, thumpPh = 0;
            std::move(liveThumps + 1, liveThumps + nThumps, liveThumps);
            --nThumps;
        }
        if (pendingThump >= 0 && now >= pendingThump)
        {
            thumpT = 0, thumpVel = pendingThumpVel, thumpPh = 0;
            pendingThump = -1;
        }
        if (p.punch == 2 && thumpT < 0.08) // the parallel low band: a short thump at FREQ / 8
        {
            thumpPh += std::max(40.0, p.freq / 8) / sr;
            const double y = std::sin(kTwoPi * thumpPh) * std::exp(-thumpT / 0.018) * thumpVel * 0.8;
            sl += y * 0.7071, sr2 += y * 0.7071;
        }
        thumpT += 1 / sr;
        for (Particle& q : parts)
        {
            if (!q.active) continue;
            q.t += 1 / sr;
            if (q.t > q.len * 1.5)
            {
                q.active = false;
                continue;
            }
            const double env = std::exp(-6.9 * q.t / q.len) * std::min(1.0, q.t / 0.0002);
            q.ph += q.f / sr;
            q.ph -= std::floor(q.ph);
            double s;
            switch (surface)
            {
                case 0: // clicks (PUNCH 1: through a resonance at FREQ, like the sticks)
                    if (p.punch != 1)
                    {
                        s = bipolar(q.nz);
                        break;
                    }
                    [[fallthrough]];
                case 1:
                case 3:
                case 4: // sticks, claps, snaps: noise through a resonance at the particle pitch
                {
                    const double rad = surface == 3 ? 0.97 : 0.93, c = 2 * rad * std::cos(kTwoPi * q.f / sr);
                    const double v = c * q.bp1 - rad * rad * q.bp2 + (1 - rad) * bipolar(q.nz) * 4;
                    q.bp2 = q.bp1;
                    q.bp1 = v;
                    s = v;
                    break;
                }
                case 5: s = (std::sin(kTwoPi * q.ph) + std::sin(kTwoPi * q.ph * 2.76) + std::sin(kTwoPi * q.ph * 5.4)) / 3; break; // metal
                case 6: s = std::sin(kTwoPi * q.ph * 0.5); break;                                                                   // wood
                case 7: s = std::sin(kTwoPi * q.ph * 2); break;                                                                     // glass
                default: s = std::sin(kTwoPi * q.ph); break;                                                                        // ping pong
            }
            const double y = s * env * q.amp;
            sl += y * q.gl;
            sr2 += y * q.gr;
        }
        if (p.reverb > 0) // the built-in reverb: room (small, short) .. hall (big, long)
        {
            const double rv = std::clamp(p.reverb, 0.0, 1.0), size = 0.5 + rv * 1.1, fb = 0.72 + rv * 0.24, wet = 0.25 + rv * 0.2;
            const float in = (float) ((sl + sr2) * 0.5);
            sl += verb(0, in, size, fb, sr) * wet;
            sr2 += verb(1, in, size, fb, sr) * wet;
        }
        l[i] = (float) std::tanh(sl * p.level);
        r[i] = (float) std::tanh(sr2 * p.level);
    }
}

float FractureState::verb(int side, float x, double size, double fb, double sr) noexcept
{
    static constexpr int kComb[4] = { 1116, 1188, 1277, 1356 }, kAp[2] = { 556, 441 };
    const double scale = sr / 44100.0;
    const int spread = side ? 23 : 0;
    float y = 0;
    for (int k = 0; k < 4; ++k)
    {
        Comb& c = combs[side][k];
        const int len = std::clamp((int) ((kComb[k] + spread) * size * scale), 16, kCombMax);
        if (c.idx >= len) c.idx = 0;
        const float out = c.buf[c.idx];
        c.lp = out * 0.7f + c.lp * 0.3f; // damping
        c.buf[c.idx] = x * 0.015f + c.lp * (float) fb;
        if (++c.idx >= len) c.idx = 0;
        y += out;
    }
    for (int k = 0; k < 2; ++k)
    {
        Allpass& a = aps[side][k];
        const int len = std::clamp((int) ((kAp[k] + spread) * scale), 8, kApMax);
        if (a.idx >= len) a.idx = 0;
        const float b = a.buf[a.idx];
        a.buf[a.idx] = y + b * 0.5f;
        y = b - y;
        if (++a.idx >= len) a.idx = 0;
    }
    return std::isfinite(y) ? y : 0.0f;
}

void FractureState::stop() noexcept
{
    for (Burst& b : bursts) b.active = false;
    pendingThump = -1;
    nThumps = 0;
}
} // namespace phase
