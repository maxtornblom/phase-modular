// Channel strip of the app's Mixer (an internal node, src/core/channels.ts puts it into the cables): low cut -> three-band EQ -> one-knob
// compressor -> gain -> pan, and a peak meter behind them. No look-ahead, so no channel gets later than the others.
//  - Mono in, mono out until it is panned; stereo keeps both sides through every section (the compressor listens to the louder one).
//  - Every value glides with the 15 ms one-pole of the level knobs; a new strip starts at its values. A section that is neutral and has
//    arrived there is skipped, so a neutral strip passes its input bit for bit.
//  - Audio thread only, except takePeaks(). Nothing allocates.
#pragma once

#include "Pan.h"
#include "Tick.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace phase
{
struct StripParams
{
    static constexpr double kNoCut = 20; // LOW CUT fully left: off
    static constexpr double kLowHz = 140, kHighHz = 6500, kMidQ = 0.9; // as the EQ module's
    double gain = 1, pan = 0, lowcut = kNoCut, low = 0, mid = 0, midfreq = 1000, high = 0, comp = 0;
    double sens = 1;     // how much louder than its input the compressor listens: 1 / fader (the fader comes before the strip)
    bool fade = false;   // a strip that joins while the engine runs comes in from silence (a send)
};

class StripState
{
public:
    explicit StripState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;

    /** `r` null: mono. In place, for frames [f0, f0 + n). */
    void process(const StripParams& p, float* l, float* r, bool stereoIn, int n, const TimeGrid& grid, int64_t f0) noexcept
    {
        double pl, pr;
        if (stereoIn) panBalance(p.pan, pl, pr);
        else panGains(p.pan, pl, pr);
        const bool cutOn = p.lowcut > StripParams::kNoCut;
        if (!init)
        {
            init = true;
            gain.at = p.fade && f0 > 0 ? 0 : p.gain;
            panL.at = pl, panR.at = pr;
            cutMix.at = cutOn ? 1 : 0;
            cutHz.at = p.lowcut;
            db[0].at = p.low, db[1].at = p.mid, db[2].at = p.high;
            midHz.at = p.midfreq;
            comp.at = p.comp;
            sens.at = p.sens;
            makeup = makeupDb();
            now = p, fresh = true;
        }
        if (grid.sr != sr) sr = grid.sr, dirty = true;
        if (r && !wasStereo) // the right side starts where the left one is
            for (Section& s : sec) s.z[1] = s.z[0];
        wasStereo = r != nullptr;

        const bool passing = p.gain == 1 && gain.at == 1 && !cutOn && cutMix.at == 0 && p.low == 0 && db[0].at == 0 && p.mid == 0 && db[1].at == 0 && p.high == 0
                             && db[2].at == 0 && p.comp == 0 && comp.at == 0 && gr == 0 && pl == 1 && panL.at == 1 && pr == 1 && panR.at == 1;
        if (passing) now = p, cutHz.at = p.lowcut, midHz.at = p.midfreq, sens.at = p.sens, makeup = 0, cutLive = compLive = false;
        const double c1 = passing ? 0 : std::exp(-grid.invSr / 0.015), cStep = passing ? 0 : std::pow(c1, kStep);
        for (int at = 0; at < n && !passing;)
        {
            // the steps lie on multiples of kStep of the engine's time, not of this call: the sound does not depend on how it is cut up
            const int pos = (int) ((f0 + at) & (kStep - 1)), k = std::min(kStep - pos, n - at);
            const bool end = pos + k == kStep;
            if (pos == 0 || fresh) turn(p, cStep);
            float* a = l + at;
            float* b = r ? r + at : nullptr;
            filters(a, b, pos, k, end);
            compress(a, b, pos, k, end, grid.invSr);
            if (!gain.still(p.gain))
            {
                for (int i = 0; i < k; ++i)
                {
                    const float g = (float) gain.step(p.gain, c1);
                    a[i] *= g;
                    if (b) b[i] *= g;
                }
                if (end) gain.settle(p.gain);
            }
            else if (p.gain != 1)
                for (int i = 0; i < k; ++i)
                {
                    a[i] *= (float) p.gain;
                    if (b) b[i] *= (float) p.gain;
                }
            if (!b)
                panL.at = pl, panR.at = pr; // (mono only while the pan has never been touched)
            else if (!panL.still(pl) || !panR.still(pr) || pl != 1 || pr != 1)
            {
                for (int i = 0; i < k; ++i)
                {
                    a[i] *= (float) panL.step(pl, c1);
                    b[i] *= (float) panR.step(pr, c1);
                }
                if (end) panL.settle(pl), panR.settle(pr);
            }
            at += k;
        }

        float pkL = 0, pkR = 0;
        for (int i = 0; i < n; ++i) pkL = std::max(pkL, std::fabs(l[i])); // (max keeps its first argument for a NaN)
        if (r)
            for (int i = 0; i < n; ++i) pkR = std::max(pkR, std::fabs(r[i]));
        else pkR = pkL;
        if (pkL > peakL.load(std::memory_order_relaxed)) peakL.store(pkL, std::memory_order_relaxed);
        if (pkR > peakR.load(std::memory_order_relaxed)) peakR.store(pkR, std::memory_order_relaxed);
    }

    // --- message thread ---
    /** The highest peaks since the last call. */
    void takePeaks(float& l, float& r) noexcept
    {
        l = peakL.exchange(0, std::memory_order_relaxed);
        r = peakR.exchange(0, std::memory_order_relaxed);
    }

private:
    static constexpr int kStep = 16; // the filters follow their knobs in steps this long
    static constexpr double kKnee = 6, kAttack = 0.01, kRelease = 0.12;

    struct Glide
    {
        double at = 0;
        bool still(double to) const noexcept { return at == to; }
        double step(double to, double c) noexcept { return at = to + (at - to) * c; }
        void settle(double to) noexcept
        {
            if (std::fabs(at - to) < 1e-6 * std::max(1.0, std::fabs(to))) at = to;
        }
    };
    /** Direct form I: with b == a (0 dB) it passes its input whatever its history, so it can be left out and come back without a step. */
    struct Section
    {
        struct Hist { double x1 = 0, x2 = 0, y1 = 0, y2 = 0; };
        Hist z[2];
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        double run(double x, Hist& h) const noexcept
        {
            const double y = b0 * x + b1 * h.x1 + b2 * h.x2 - a1 * h.y1 - a2 * h.y2;
            h.x2 = h.x1, h.x1 = x, h.y2 = h.y1, h.y1 = y;
            return y;
        }
        void set(double nb0, double nb1, double nb2, double a0, double na1, double na2) noexcept
        {
            b0 = nb0 / a0, b1 = nb1 / a0, b2 = nb2 / a0, a1 = na1 / a0, a2 = na2 / a0;
        }
        void rest() noexcept { z[0] = z[1] = Hist {}; }
        bool sane() const noexcept { return std::isfinite(z[0].y1) && std::isfinite(z[1].y1); }
    };

    void shelf(Section& s, double hz, double gainDb, bool high) const noexcept
    {
        const double A = std::pow(10.0, gainDb / 40), w = angle(hz), cw = std::cos(w), al = std::sin(w) * std::numbers::sqrt2 / 2, q = 2 * std::sqrt(A) * al;
        const double k = high ? -1 : 1;
        s.set(A * ((A + 1) - k * (A - 1) * cw + q), k * 2 * A * ((A - 1) - k * (A + 1) * cw), A * ((A + 1) - k * (A - 1) * cw - q),
              (A + 1) + k * (A - 1) * cw + q, -k * 2 * ((A - 1) + k * (A + 1) * cw), (A + 1) + k * (A - 1) * cw - q);
    }
    void bell(Section& s, double hz, double gainDb) const noexcept
    {
        const double A = std::pow(10.0, gainDb / 40), w = angle(hz), cw = std::cos(w), al = std::sin(w) / (2 * StripParams::kMidQ);
        s.set(1 + al * A, -2 * cw, 1 - al * A, 1 + al / A, -2 * cw, 1 - al / A);
    }
    void highpass(Section& s, double hz) const noexcept
    {
        const double w = angle(hz), cw = std::cos(w), al = std::sin(w) * std::numbers::sqrt2 / 2;
        s.set((1 + cw) / 2, -(1 + cw), (1 + cw) / 2, 1 + al, -2 * cw, 1 - al);
    }
    double angle(double hz) const noexcept { return 2 * std::numbers::pi * std::min(hz, 0.45 * sr) / sr; }

    /** A new step begins: the filters and the compressor move on towards their knobs. */
    void turn(const StripParams& p, double c) noexcept
    {
        fresh = false;
        now = p;
        const bool cutOn = p.lowcut > StripParams::kNoCut;
        const double cutTo = cutOn ? 1 : 0;
        cutLive = cutOn || cutMix.at != 0;
        if (cutLive)
        {
            if (!cutHz.still(p.lowcut) || dirty || cutMix.at == 0)
            {
                cutHz.step(p.lowcut, c), cutHz.settle(p.lowcut);
                highpass(sec[0], cutHz.at);
            }
            cutWas = cutMix.at;
            cutMix.step(cutTo, c), cutMix.settle(cutTo);
        }
        else cutHz.at = p.lowcut;

        const bool moved = !midHz.still(p.midfreq);
        midHz.step(p.midfreq, c), midHz.settle(p.midfreq);
        const double to[3] = { p.low, p.mid, p.high };
        for (int j = 0; j < 3; ++j)
        {
            Section& s = sec[j + 1];
            live[j] = to[j] != 0 || db[j].at != 0;
            if (!live[j] || (db[j].still(to[j]) && !dirty && on[j] && !(j == 1 && moved))) continue;
            db[j].step(to[j], c), db[j].settle(to[j]);
            if (j == 0) shelf(s, StripParams::kLowHz, db[0].at, false);
            else if (j == 1) bell(s, midHz.at, db[1].at);
            else shelf(s, StripParams::kHighHz, db[2].at, true);
        }
        dirty = false;

        sens.step(p.sens, c), sens.settle(p.sens);
        compLive = p.comp != 0 || comp.at != 0 || gr != 0;
        if (compLive) comp.step(p.comp, c), comp.settle(p.comp), makeupWas = makeup;
        else makeup = 0;
    }

    /** `pos`: where in the step these `k` frames begin; `end`: they finish it. */
    void filters(float* a, float* b, int pos, int k, bool end) noexcept
    {
        if (cutLive)
        {
            const double by = (cutMix.at - cutWas) / kStep; // faded in and out: a high-pass at 20 Hz is not quite the straight signal
            const auto one = [&](float* x, Section::Hist& h) {
                for (int i = 0; i < k; ++i)
                {
                    const double y = sec[0].run(x[i], h);
                    x[i] = (float) (x[i] + (y - x[i]) * (pos + i + 1 == kStep ? cutMix.at : cutWas + by * (pos + i + 1)));
                }
            };
            one(a, sec[0].z[0]);
            if (b) one(b, sec[0].z[1]);
            if (end && (cutMix.at == 0 || !sec[0].sane())) sec[0].rest();
        }
        for (int j = 0; j < 3; ++j)
        {
            if (!live[j]) continue;
            Section& s = sec[j + 1];
            for (int i = 0; i < k; ++i) a[i] = (float) s.run(a[i], s.z[0]);
            if (b)
                for (int i = 0; i < k; ++i) b[i] = (float) s.run(b[i], s.z[1]);
            if (!end) continue;
            on[j] = db[j].at != 0;
            if (!on[j] || !s.sane()) s.rest();
        }
    }

    // One knob: the threshold comes down to -36 dB, the ratio goes up to 6, and some of the lost level is given back.
    double threshold() const noexcept { return -6 - 30 * comp.at; }
    double slope() const noexcept { return 1 / (1 + 5 * comp.at) - 1; } // dB of gain per dB over the threshold
    double makeupDb() const noexcept { return 0.4 * threshold() * slope(); }
    void compress(float* a, float* b, int pos, int k, bool end, double invSr) noexcept
    {
        if (!compLive) return;
        const double thr = threshold(), slope = this->slope();
        const double up = makeupDb(), by = (up - makeupWas) / kStep;
        const double att = std::exp(-invSr / kAttack), rel = std::exp(-invSr / kRelease);
        for (int i = 0; i < k; ++i)
        {
            const double x = std::max(std::fabs((double) a[i]), b ? std::fabs((double) b[i]) : 0.0) * sens.at;
            const double over = (x > 1e-6 ? 20 * std::log10(x) : -120) - thr;
            const double want = over <= -kKnee / 2 ? 0 : over >= kKnee / 2 ? slope * over : slope * (over + kKnee / 2) * (over + kKnee / 2) / (2 * kKnee);
            gr = want + (gr - want) * (want < gr ? att : rel);
            const float g = (float) std::exp((gr + makeupWas + by * (pos + i + 1)) * (std::numbers::ln10 / 20));
            a[i] *= g;
            if (b) b[i] *= g;
        }
        if (!std::isfinite(gr)) gr = 0;
        if (!end) return;
        makeup = up;
        if (comp.at == 0 && gr > -1e-5) gr = 0;
    }

    bool init = false, wasStereo = false, dirty = true;
    bool on[3] = {}, live[3] = {};   // a band is in the signal; `live`: in this step
    bool fresh = true, cutLive = false, compLive = false;
    StripParams now;                 // the knobs this step goes by
    double sr = 0;
    Glide gain, panL, panR, cutMix, cutHz, midHz, comp, sens;
    Glide db[3];
    Section sec[4]; // low cut, low shelf, bell, high shelf
    double gr = 0, makeup = 0, makeupWas = 0; // dB
    double cutWas = 0;
    std::atomic<float> peakL { 0 }, peakR { 0 };
};
} // namespace phase
