#include "ModularCore.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace phase
{
namespace
{
/** polyBLEP residual at phase t (0..1) for a step of size dt: removes the aliasing of a hard edge. */
inline double blep(double t, double dt) noexcept
{
    if (t < dt)
    {
        t /= dt;
        return t + t - t * t - 1;
    }
    if (t > 1 - dt)
    {
        t = (t - 1) / dt;
        return t * t + t + t + 1;
    }
    return 0;
}
} // namespace

void VcoState::onNote(const NoteEvent& ev) noexcept
{
    if (nq == kQueue) // full: keep the newest
    {
        std::move(queue + 1, queue + kQueue, queue);
        --nq;
    }
    queueInsert(queue, nq, { ev.time, ev.midi }, &Pending::time);
}

void VcoState::render(const VcoParams& p, float* out, int count, const TimeGrid& grid, int64_t f0, const float* pitchCents, const float* pwm,
                      const float* sync) noexcept
{
    const double sr = grid.sr;
    // AGE: a fixed detune (up to +-12 cents) and two slow drifts, from this VCO's handle (the same on every render)
    const double age = std::clamp(p.age, 0.0, 1.0);
    uint32_t hs = handle * 2654435761u ^ 0x9e3779b9u;
    hs ^= hs >> 15;
    const double ageDetune = ((double) (hs & 0xffff) / 65535.0 * 2 - 1) * 12 * age;
    const double ph1 = (double) ((hs >> 16) & 0xff) / 255.0, ph2 = (double) (hs >> 24) / 255.0;
    const double glideK = p.glide > 0 ? 1 - std::exp(-1 / (p.glide * sr)) : 1;
    for (int i = 0; i < count; ++i)
    {
        const double t = grid.at(f0 + i);
        const float s = sync ? sync[i] : 0.0f; // (read before out[i] is written: they may share a buffer)
        if (sync && prevSync <= 0 && s > 0) phase = 0;
        prevSync = s;
        while (nq > 0 && queue[0].time <= t)
        {
            target = queue[0].midi;
            if (!started) cur = target;
            started = true;
            std::move(queue + 1, queue + nq, queue);
            --nq;
        }
        if (p.noteConnected && !started)
        {
            out[i] = waves[0][i] = waves[1][i] = waves[2][i] = waves[3][i] = waves[4][i] = 0;
            continue;
        }
        cur += (target - cur) * glideK;
        double cents = 0;
        if (age > 0) cents = ageDetune + age * (6 * std::sin(2 * std::numbers::pi * (0.11 * t + ph1)) + 3 * std::sin(2 * std::numbers::pi * (0.29 * t + ph2)));
        double f = 440 * std::pow(2.0, (cur + p.coarse + p.fine - 69) / 12 + cents / 1200);
        if (pitchCents && p.linFm) f *= 1 + pitchCents[i] / 1200 * p.fm * 2; // through zero: a negative f runs the wave backwards
        else if (pitchCents) f *= std::pow(2.0, pitchCents[i] / 1200 * p.fm);
        const double dt = std::clamp(f / sr, -0.45, 0.45), adt = std::max(1e-9, std::fabs(dt));
        // every wave each sample: OUT plays the WAVE choice, the SIN / TRI / SAW / SQR outputs (taps) read the rest
        const double pw = std::clamp(p.pw + (pwm ? pwm[i] * 0.45 : 0.0), 0.05, 0.95);
        double t2 = phase + 1 - pw;
        t2 -= std::floor(t2);
        const double w[4] = { std::sin(2 * std::numbers::pi * phase), 2 * std::fabs(2 * phase - 1) - 1, 2 * phase - 1 - blep(phase, adt),
                              (phase < pw ? 1.0 : -1.0) + blep(phase, adt) - blep(t2, adt) };
        for (int k = 0; k < 4; ++k) waves[k][i] = (float) (w[k] * p.level);
        const double sub = 0.5 * (phase + odd), sub2 = sub < 0.5 ? sub + 0.5 : sub - 0.5;
        waves[4][i] = (float) (((odd ? -1.0 : 1.0) + blep(sub, adt / 2) - blep(sub2, adt / 2)) * p.level);
        phase += dt;
        if (const double turns = std::floor(phase); turns != 0) phase -= turns, odd = !odd;
        out[i] = waves[(int) p.wave][i];
    }
}

void AdsrState::onGate(const NoteEvent& ev) noexcept
{
    if (nq == kQueue)
    {
        std::move(queue + 1, queue + kQueue, queue);
        --nq;
    }
    queueInsert(queue, nq, { ev.time, ev.time + std::max(0.005, ev.dur) }, &Gate::on);
}

void AdsrState::render(const AdsrParams& p, float* out, int count, const TimeGrid& grid, int64_t f0, const float* aCv, const float* dCv) noexcept
{
    const double dt = grid.invSr;
    const double x = p.longTimes ? 20 : 1;
    const double am = aCv ? std::exp2(std::clamp(aCv[0] * 2.0, -6.0, 6.0)) : 1.0, dm = dCv ? std::exp2(std::clamp(dCv[0] * 2.0, -6.0, 6.0)) : 1.0;
    const double attack = std::max(0.001, p.attack * x * am), sustain = std::clamp(p.sustain, 0.0, 1.0);
    const double decayK = std::exp(-dt * 4.6 / std::max(0.001, p.decay * x * dm));
    const double releaseK = std::exp(-dt * 4.6 / std::max(0.001, p.release * x));
    for (int i = 0; i < count; ++i)
    {
        const double t = grid.at(f0 + i);
        while (nq > 0 && queue[0].on <= t) // a gate opens: attack from wherever the level is (no click)
        {
            open = true;
            offAt = queue[0].off;
            stage = Stage::attack;
            std::move(queue + 1, queue + nq, queue);
            --nq;
        }
        if (open && t >= offAt)
        {
            open = false;
            stage = Stage::release;
        }
        switch (stage)
        {
            case Stage::idle: level = 0; break;
            case Stage::attack:
                level += dt / attack;
                if (level >= 1)
                {
                    level = 1;
                    stage = Stage::decay;
                }
                break;
            case Stage::decay:
                level = sustain + (level - sustain) * decayK;
                if (std::fabs(level - sustain) < 1e-4) stage = Stage::sustain;
                break;
            case Stage::sustain: level = sustain; break;
            case Stage::release:
                level *= releaseK;
                if (level < 1e-5)
                {
                    level = 0;
                    stage = Stage::idle;
                }
                break;
        }
        out[i] = (float) (level * p.depth);
    }
}

void AdsrState::stop(double now) noexcept
{
    nq = 0;
    open = false;
    if (now < 0)
    {
        level = 0;
        stage = Stage::idle;
    }
    else if (stage != Stage::idle) stage = Stage::release;
}

void vcaProcess(const VcaParams& p, float* buf, int count, const float* cv, const float* cv2) noexcept
{
    for (int i = 0; i < count; ++i)
    {
        double g = cv ? std::max(0.0f, cv[i]) : 1.0;
        if (cv && p.exp) g *= g;
        if (cv2) g *= std::max(0.0f, cv2[i]);
        buf[i] *= (float) (p.level * g);
    }
}
} // namespace phase
