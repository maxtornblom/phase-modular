#include "Shapers.h"

#include "SvfUtil.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace phase
{
namespace
{
constexpr double kPi = std::numbers::pi;
using svf::gOf;
using svf::triFold;
} // namespace

void RawVcfState::process(const RawVcfParams& p, float* buf, int count, const TimeGrid& grid, const float* cutCents) noexcept
{
    const double sr = grid.sr, res = std::clamp(p.res, 0.0, 1.0), drive = 1 + std::clamp(p.drive, 0.0, 1.0) * 6;
    const double k = 2 - 2 * res; // k -> 0: self-oscillation (held in by the clipper in the loop)
    const double sat = p.analog ? 1.6 : 1.0;
    for (int i = 0; i < count; ++i)
    {
        const double f = p.freq * (cutCents ? std::exp2(cutCents[i] * p.cvAmt / 1200) : 1.0);
        const double g = gOf(f, sr);
        double lo, bp, hi;
        svf::step(std::tanh(buf[i] * drive) / std::sqrt(drive), g, std::max(0.02, k), ic1, ic2, lo, bp, hi);
        ic1 = std::tanh(ic1 * sat) / sat; // the clipping inside the filter: it whistles but never runs away
        ic2 = std::tanh(ic2 * sat) / sat;
        const double y = p.bp ? bp : lo;
        buf[i] = (float) (std::isfinite(y) ? y : (ic1 = ic2 = 0));
    }
}

void LpgState::trigger(double time, double vel) noexcept
{
    if (nq < kQueue) queueInsert(hits, nq, { time, std::clamp(vel, 0.0, 1.0) }, &Hit::time);
}

void LpgState::process(const LpgParams& p, float* buf, int count, const TimeGrid& grid, int64_t f0, const float* cv) noexcept
{
    const double sr = grid.sr, dt = 1 / sr;
    const double release = 0.05 + std::clamp(p.resp, 0.0, 1.0) * 1.5; // RESP: how slowly it closes
    const double kUp = 1 - std::exp(-dt / 0.004), offset = std::clamp(p.offset, 0.0, 1.0);
    for (int i = 0; i < count; ++i)
    {
        const double now = grid.at(f0 + i);
        while (nq > 0 && hits[0].time <= now)
        {
            ping = std::max(ping, 0.4 + 0.6 * hits[0].vel), pingLeft = 0.005; // a 5 ms pulse
            std::move(hits + 1, hits + nq, hits);
            --nq;
        }
        double c = std::max(offset, cv ? std::clamp((double) cv[i], 0.0, 1.0) : 0.0);
        if (pingLeft > 0) c = std::max(c, ping), pingLeft -= dt;
        else ping = 0;
        // vactrol: fast to open, slow (and slower the more closed it is) to close
        if (c > vac) vac += (c - vac) * kUp;
        else vac += (c - vac) * (1 - std::exp(-dt / (release * (1.5 - vac))));
        double y = buf[i];
        if (p.mode != 0) // LP: cutoff follows the vactrol (two one-poles, 40 Hz .. 16 kHz)
        {
            const double fc = 40 * std::exp2(vac * 8.6), a = 1 - std::exp(-2 * kPi * std::min(fc, sr * 0.45) / sr);
            lp1 += (y - lp1) * a;
            lp2 += (lp1 - lp2) * a;
            y = lp2;
        }
        if (p.mode != 1) y *= vac; // VCA
        if (p.analog) y = std::tanh(y * 1.4) / 1.4;
        buf[i] = (float) y;
    }
}

void MultiFoldState::process(const MultiFoldParams& p, float* buf, int count, const TimeGrid& grid, const float* in2, const float* cv) noexcept
{
    const double symm = std::clamp(p.symm, -1.0, 1.0) * 0.8;
    const double k = 1 - std::exp(-2 * kPi * 6000 / grid.sr);
    for (int i = 0; i < count; ++i)
    {
        const double c = cv ? cv[i] * p.cvAmt * 4 : 0.0;
        const double x1 = buf[i], x2 = in2 ? in2[i] : x1;
        const double fa = std::clamp(p.foldA + c, 0.5, 12.0), fb = std::clamp(p.foldB + c, 0.5, 12.0);
        double a = triFold(x1 * fa + symm) - triFold(symm);            // angular, bright
        double b = std::sin(kPi * 0.5 * (x2 * fb + symm)) - std::sin(kPi * 0.5 * symm); // soft
        if (p.analog)
        {
            a = std::tanh(a * 1.5) / std::tanh(1.5), b = std::tanh(b * 1.5) / std::tanh(1.5);
            lpA += (a - lpA) * k, lpB += (b - lpB) * k;
            a = lpA, b = lpB;
        }
        buf[i] = (float) (a * 0.8);
        outs[0][i] = (float) (b * 0.8);
        outs[1][i] = (float) (std::fabs(a) * b * 0.9); // OUT C: rectify and multiply
    }
}

void CarveState::trigger(double time, double dur) noexcept
{
    if (nq < kQueue) queueInsert(hits, nq, { time, dur }, &Hit::time);
}

void CarveState::process(const CarveParams& p, float* buf, int count, const TimeGrid& grid, int64_t f0, const float* cutCv, const float* decCv,
                         const float* driveCv) noexcept
{
    const double sr = grid.sr, dt = 1 / sr;
    const double attack = std::clamp(p.attack, 0.0003, 1.0), hold = std::clamp(p.hold, 0.0, 2.0);
    const double thr = p.thresh > 0 ? std::pow(10.0, (-60 + 60 * std::clamp(p.thresh, 0.0, 1.0)) / 20) : 0; // THRESH 0 = off
    const double kFollow = std::exp(-dt / 0.005), inGain = std::pow(10.0, std::clamp(p.levelDb, -12.0, 12.0) / 20);
    const double k = 1 / (0.5 + std::clamp(p.res, 0.0, 1.0) * 12);
    for (int i = 0; i < count; ++i)
    {
        const double now = grid.at(f0 + i);
        auto fire = [&](double until) {
            stage = Stage::attack;
            gateUntil = p.gate ? until : -1;
        };
        while (nq > 0 && hits[0].time <= now)
        {
            fire(hits[0].time + hits[0].dur);
            std::move(hits + 1, hits + nq, hits);
            --nq;
        }
        double x = buf[i] * inGain;
        if (thr > 0) // the input itself fires the envelope when it gets louder than THRESH
        {
            const double a = std::fabs(x);
            follow = a > follow ? a : kFollow * follow + (1 - kFollow) * a;
            if (!above && follow > thr) fire(now + 0.05);
            above = follow > thr * (above ? 0.6 : 1.0);
        }
        const double decay = std::clamp(p.decay + (decCv ? decCv[i] * 2.0 : 0.0), 0.003, 4.0);
        switch (stage)
        {
            case Stage::attack:
                level += dt / attack;
                if (level >= 1) level = 1, stage = Stage::hold, holdLeft = hold;
                break;
            case Stage::hold:
                holdLeft -= dt;
                if (holdLeft <= 0 && now >= gateUntil) stage = Stage::decay;
                break;
            case Stage::decay:
                level *= std::exp(-dt * 4.6 / decay); // to -40 dB over DECAY
                if (level < 1e-4) level = 0, stage = Stage::idle;
                break;
            case Stage::idle: break;
        }
        const double drive = std::clamp(p.drive + (driveCv ? driveCv[i] : 0.0), 0.0, 1.0);
        if (drive > 0) x = std::tanh(x * (1 + drive * 6)) / std::sqrt(1 + drive * 6);
        const double oct = std::clamp(p.envAmt, -6.0, 6.0) * level + (cutCv ? cutCv[i] : 0.0);
        const double g = gOf(p.cutoff * std::exp2(oct), sr);
        double lo, bp, hi;
        svf::step(x, g, k, ic1, ic2, lo, bp, hi);
        double y = p.filter == 1 ? bp : p.filter == 2 ? hi : lo;
        y *= 1 - std::clamp(p.vca, 0.0, 1.0) * (1 - level); // VCA: 1 = silent between hits
        envBuf[i] = (float) level;
        buf[i] = (float) (std::isfinite(y) ? y : (ic1 = ic2 = 0));
    }
}
} // namespace phase
