#include "Plug.h"
#include "PlugDsp.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>
#include <vector>

namespace phase
{
using namespace plugdsp;

namespace
{
// ---------------- SWARM: seven detuned oscillators around one ----------------
class Swarm final : public PlugState
{
    static constexpr int N = 7;
    double ph[N] {}, sub = 0;
    Pitch note;

public:
    explicit Swarm(uint32_t h) : PlugState(h) { for (double& x : ph) x = unit(); }
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        static constexpr double kPlace[N] = { -1, -0.62, -0.21, 0, 0.19, 0.58, 0.97 };
        const auto& v = p.v;
        const double sr = io.grid->sr, t0 = io.grid->at(io.f0);
        const double detune = clamp01(v[3] + cvAt(io, 0, 0)), side = v[4] * v[4];
        const double cents = 50 * detune * detune + 4 * detune, gain = 0.42 / std::sqrt(1 + 6 * side);
        double inc[N], l[N], r[N];
        const double base = note.midi + v[0] + v[1];
        for (int k = 0; k < N; ++k)
        {
            inc[k] = std::min(0.45, hz(base + (kPlace[k] * cents + ageCents(handle + (uint32_t) k * 77u, t0, v[7])) / 100) / sr);
            const double g = k == 3 ? 1 : side, a = (kPlace[k] * v[5] * (k % 2 ? -1 : 1) + 1) * std::numbers::pi / 4;
            l[k] = g * std::cos(a) * std::numbers::sqrt2, r[k] = g * std::sin(a) * std::numbers::sqrt2;
        }
        for (int i = 0; i < io.n; ++i)
        {
            Event e;
            while (due(io.grid->at(io.f0 + i), e))
            {
                note = { e.midi, true };
                for (int k = 0; k < N; ++k) inc[k] = std::min(0.45, hz(e.midi + v[0] + v[1] + (kPlace[k] * cents + ageCents(handle + (uint32_t) k * 77u, t0, v[7])) / 100) / sr);
            }
            if (p.patched && !note.started) { io.l[i] = io.r[i] = 0; continue; }
            double L = 0, R = 0;
            for (int k = 0; k < N; ++k)
            {
                const double x = ph[k], dt = inc[k];
                const double saw = 2 * x - 1 - blep(x, dt), pulse = (x < 0.5 ? 1 : -1) + blep(x, dt) - blep(wrap(x + 0.5), dt);
                const double y = saw + (pulse * 0.8 - saw) * v[2];
                L += y * l[k], R += y * r[k];
                ph[k] = wrap(x + dt);
            }
            const double s = std::sin(kTau * sub) * v[6] * 0.6;
            sub = wrap(sub + inc[3] * 0.5);
            io.l[i] = (float) ((L * gain + s) * v[8]);
            io.r[i] = (float) ((R * gain + s) * v[8]);
        }
    }
};

// ---------------- WAVE SHELF: 16 shelves of 8 waves, crossfaded ----------------
struct Waves
{
    static constexpr int kSize = 512, kBanks = 16, kPer = 8, kLevels = 7;
    std::vector<float> data;
    const float* at(int bank, int wave, int level) const noexcept { return data.data() + (((size_t) bank * kPer + (size_t) wave) * kLevels + (size_t) level) * (kSize + 1); }
    static double shape(int bank, double w, double x) noexcept
    {
        const double p = kTau * x, s = std::sin(p);
        auto formant = [&](double f) { return std::sin(kTau * x * f) * (1 - x) * (1 - x); };
        switch (bank)
        {
            case 0: { // sine, triangle, saw, square
                const double q[4] = { s, 1 - 4 * std::fabs(wrap(x + 0.25) - 0.5), 2 * wrap(x + 0.5) - 1, x < 0.5 ? 1.0 : -1.0 };
                const double k = w * 3;
                const int a = std::min(2, (int) k);
                return q[a] + (q[a + 1] - q[a]) * (k - a);
            }
            case 1: return x < 0.5 - 0.46 * w ? 1 : -1;
            case 2: return std::sin(p + w * 6 * std::sin(2 * p));
            case 3: return s + w * std::sin(2 * p) + w * w * std::sin(3 * p) + 0.7 * w * std::sin(4 * p) + 0.6 * w * w * std::sin(8 * p);
            case 4: return (2 * wrap(x * (1 + 5 * w)) - 1) * (1 - x * x);
            case 5: return formant(2 + 10 * w);
            case 6: return std::sin(std::numbers::pi / 2 * (1 + 6 * w) * s);
            case 7: { const double k = 0.5 - 0.46 * w; return -std::cos(kTau * (x < k ? 0.5 * x / k : 0.5 + 0.5 * (x - k) / (1 - k))); }
            case 8: { const double q = std::round(12 - 10 * w); return std::round(s * q) / q; }
            case 9: return s + (std::sin(3 * p) / 3 + std::sin(5 * p) / 2) * w + std::sin(7 * p) * w * w * 0.6;
            case 10: return s + 0.8 * std::sin((2 + std::round(14 * w)) * p);
            case 11: return formant(3 + 4 * w) + 0.7 * formant(9 + 9 * w) + 0.3 * s;
            case 12: return std::tanh(s * (1 + 12 * w) + 0.4 * w);
            case 13: return (2 * x - 1) + w * (2 * wrap(2 * x) - 1) + w * w * (2 * wrap(4 * x) - 1);
            case 14: { double y = s; uint32_t h = 90210; for (int k = 2; k < 40; ++k) { h = h * 1664525u + 1013904223u; y += w * std::sin(k * p + (h >> 16)) * 0.35; } return y; }
            default: return std::sin(p + w * 5 * std::sin(7 * p));
        }
    }
    Waves()
    {
        data.resize((size_t) kBanks * kPer * kLevels * (kSize + 1));
        std::vector<double> sine((size_t) kSize), one((size_t) kSize), a(65), b(65), y((size_t) kSize);
        for (int i = 0; i < kSize; ++i) sine[(size_t) i] = std::sin(kTau * i / kSize);
        for (int bank = 0; bank < kBanks; ++bank)
            for (int w = 0; w < kPer; ++w)
            {
                for (int i = 0; i < kSize; ++i) one[(size_t) i] = shape(bank, w / (double) (kPer - 1), (i + 0.5) / kSize);
                for (int h = 1; h <= 64; ++h)
                {
                    a[(size_t) h] = b[(size_t) h] = 0;
                    for (int i = 0; i < kSize; ++i)
                    {
                        a[(size_t) h] += one[(size_t) i] * sine[(size_t) (h * i % kSize)];
                        b[(size_t) h] += one[(size_t) i] * sine[(size_t) ((h * i + kSize / 4) % kSize)];
                    }
                }
                double peak = 0;
                for (int lv = 0; lv < kLevels; ++lv) // each level holds half the harmonics of the one before
                {
                    std::fill(y.begin(), y.end(), 0.0);
                    for (int h = 1; h <= 64 >> lv; ++h)
                        for (int i = 0; i < kSize; ++i) y[(size_t) i] += a[(size_t) h] * sine[(size_t) (h * i % kSize)] + b[(size_t) h] * sine[(size_t) ((h * i + kSize / 4) % kSize)];
                    if (lv == 0)
                        for (double q : y) peak = std::max(peak, std::fabs(q));
                    float* d = data.data() + (((size_t) bank * kPer + (size_t) w) * kLevels + (size_t) lv) * (kSize + 1);
                    for (int i = 0; i < kSize; ++i) d[i] = (float) (y[(size_t) i] / std::max(1e-9, peak));
                    d[kSize] = d[0];
                }
            }
    }
};
const Waves& waves() { static const Waves w; return w; }

class WaveShelf final : public PlugState
{
    const Waves& W;
    double ph = 0, sub = 0, hold = 0, count = 0, pos = -1;
    Pitch note;

public:
    explicit WaveShelf(uint32_t h) : PlugState(h), W(waves()) {}
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        const auto& v = p.v;
        const double sr = io.grid->sr, cents = ageCents(handle, io.grid->at(io.f0), v[9]);
        const int bank = std::clamp((int) std::lround(v[0] + cvAt(io, 2, 0) * v[7] * 15), 0, 15);
        for (int i = 0; i < io.n; ++i)
        {
            Event e;
            while (due(io.grid->at(io.f0 + i), e)) note = { e.midi, true };
            if (p.patched && !note.started) { io.l[i] = taps[0][(size_t) i] = 0; continue; }
            const double f = hz(note.midi + v[2] + v[3] + cents / 100 + cvAt(io, 0, i) * v[8] * 12), dt = std::min(0.45, f / sr);
            const double want = clamp01(v[1] + cvAt(io, 1, i) * v[6]) * (Waves::kPer - 1);
            pos = pos < 0 ? want : pos + (want - pos) * 0.004;
            const int w0 = std::min(Waves::kPer - 2, (int) pos);
            int lv = 0;
            for (double top = 64 * f; top > sr * 0.48 && lv < Waves::kLevels - 1; top *= 0.5) ++lv;
            const double x = ph * Waves::kSize;
            const int k = (int) x;
            const double fr = x - k;
            const float *A = W.at(bank, w0, lv), *B = W.at(bank, w0 + 1, lv);
            const double a = A[k] + (A[k + 1] - A[k]) * fr, b = B[k] + (B[k + 1] - B[k]) * fr;
            double y = a + (b - a) * (pos - w0);
            if (v[4] > 0) // CRUSH: fewer samples and fewer bits together
            {
                count += 1;
                if (count >= 1 + v[4] * v[4] * 40) { count = 0; const double q = std::exp2(12 - 9 * v[4]); hold = std::round(y * q) / q; }
                y = hold;
            }
            const double s = ((sub < 0.5 ? 1 : -1) + blep(sub, dt / 2) - blep(wrap(sub + 0.5), dt / 2)) * 0.5;
            taps[0][(size_t) i] = (float) (s * v[10]);
            io.l[i] = (float) ((y * 0.7 + s * v[5]) * v[10]);
            ph = wrap(ph + dt), sub = wrap(sub + dt / 2);
        }
    }
};

// ---------------- SLOW CHOIR: up to four notes of three wandering oscillators ----------------
class Choir final : public PlugState
{
    double ph[4][3] {}, sub = 0, lfo = 0, midi[4] { 60, 60, 60, 60 }, fade[4] {};
    bool on[4] {};
    Svf fl, fr;

public:
    explicit Choir(uint32_t h) : PlugState(h) { for (auto& n : ph) for (double& x : n) x = unit(); }
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        static constexpr int kChord[8][4] = { { 0, 3, 7, 12 }, { 0, 3, 7, 10 }, { 0, 3, 10, 14 }, { 0, 2, 7, 12 }, { 0, 5, 7, 12 }, { 0, 7, 12, 19 }, { 0, 1, 3, 7 }, { 0, 4, 7, 11 } };
        const auto& v = p.v;
        const double sr = io.grid->sr, t0 = io.grid->at(io.f0);
        const int chord = (int) v[6];
        const double cut = 180 * std::exp2(clamp01(v[7] + cvAt(io, 0, 0)) * 6.4);
        fl.set(cut, 0.75, sr), fr.set(cut, 0.75, sr);
        double inc[4][3], pan[4][3];
        const auto tune = [&] {
            for (int n = 0; n < 4; ++n)
                for (int k = 0; k < 3; ++k)
                {
                    const uint32_t id = handle + (uint32_t) (n * 31 + k * 7);
                    const double m = (chord > 0 ? midi[0] + kChord[chord - 1][n] : midi[n]) + (double) v[8] + 12.0 * v[9];
                    inc[n][k] = std::min(0.45, hz(m + ((double) (k - 1) * v[1] * 14 + ageCents(id, t0, v[2] * 0.9 + v[10])) / 100) / sr);
                    pan[n][k] = ((k - 1) * 0.8 + (n % 2 ? 0.2 : -0.2)) * v[4];
                }
        };
        tune();
        for (int i = 0; i < io.n; ++i)
        {
            Event e;
            while (due(io.grid->at(io.f0 + i), e)) midi[e.port & 3] = e.midi, on[e.port & 3] = true, tune();
            double L = 0, R = 0, low = 200;
            lfo = wrap(lfo + 0.27 / sr);
            const double width = 0.5 + 0.4 * v[3] * std::sin(kTau * lfo);
            for (int n = 0; n < 4; ++n)
            {
                const bool play = chord > 0 ? (on[0] || !p.patched) : (on[n] || (!p.patched && n == 0));
                fade[n] += ((play ? 1 : 0) - fade[n]) * 0.001;
                if (fade[n] < 1e-4) continue;
                low = std::min(low, chord > 0 ? midi[0] : midi[n]);
                for (int k = 0; k < 3; ++k)
                {
                    const double x = ph[n][k], dt = inc[n][k];
                    const double tri = 1 - 4 * std::fabs(x - 0.5), saw = 2 * x - 1 - blep(x, dt);
                    const double pul = (x < width ? 1 : -1) + blep(x, dt) - blep(wrap(x + 1 - width), dt);
                    const double y = (v[0] < 0.5 ? tri + (saw - tri) * v[0] * 2 : saw + (pul * 0.8 - saw) * (v[0] * 2 - 1)) * fade[n];
                    L += y * (1 - pan[n][k]), R += y * (1 + pan[n][k]);
                    ph[n][k] = wrap(x + dt);
                }
            }
            double s = 0;
            if (low < 200)
            {
                s = std::sin(kTau * sub) * v[5] * 0.5;
                sub = wrap(sub + hz(low + v[8] + 12 * v[9] - 12) / sr);
            }
            io.l[i] = (float) ((fl.low(L) * 0.13 + s) * v[11]);
            io.r[i] = (float) ((fr.low(R) * 0.13 + s) * v[11]);
        }
    }
};

// ---------------- WEATHER: small noises that make a room ----------------
class Weather final : public PlugState
{
    struct Drop { double ph = 0, inc = 0, bend = 1, amp = 0, dec = 0, pan = 0; bool noise = false; Svf f; };
    std::array<Drop, 20> drops {};
    size_t next = 0;
    double slow[3] {}, goal[3] {}, clockLeft = 0, burst = 0, gate = 0, hissL = 0, hissR = 0;
    Svf hl, hr;

public:
    using PlugState::PlugState;
    void fall(int mode, double tone, double body, double spread, double sr) noexcept
    {
        Drop& d = drops[next++ % drops.size()];
        const double f = 200 * std::exp2((tone + bi() * 0.18) * 5.5);
        d = Drop {};
        d.pan = bi() * spread, d.amp = 0.25 + 0.75 * unit() * unit();
        if (mode == 2) d.inc = f / sr, d.bend = std::exp2((0.6 + unit()) / (0.02 + body * 0.12) / sr * 0.5), d.dec = std::exp(-1 / ((0.012 + body * 0.12) * sr)); // a drop: a short rising ping
        else
        {
            d.noise = true;
            d.f.set(std::min(f, sr * 0.4), 0.8 + body * (mode == 1 ? 14 : 5), sr);
            d.dec = std::exp(-1 / ((mode == 1 ? 0.0004 + 0.006 * body : 0.0015 + 0.03 * body) * sr));
        }
    }
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        const auto& v = p.v;
        const double sr = io.grid->sr;
        const int mode = (int) v[0];
        if ((clockLeft -= io.n / sr) <= 0) { clockLeft = 0.4 + unit() * 1.6; for (double& g : goal) g = bi(); } // DRIFT: a new place to wander to
        for (int k = 0; k < 3; ++k) slow[k] += (goal[k] - slow[k]) * std::min(1.0, io.n / sr * 1.5);
        const double dens = clamp01(v[1] + cvAt(io, 0, 0) + slow[0] * v[4] * 0.3), tone = clamp01(v[2] + cvAt(io, 1, 0) + slow[1] * v[4] * 0.25);
        const double rate = 0.4 * std::exp2(dens * 8.5) / sr, amp = v[6] * (1 + slow[2] * v[4] * 0.4);
        const double cut = 400 * std::exp2(tone * 4.8);
        hl.set(cut, 0.7 + v[3] * 2, sr), hr.set(cut, 0.7 + v[3] * 2, sr);
        for (int i = 0; i < io.n; ++i)
        {
            Event e;
            while (due(io.grid->at(io.f0 + i), e)) burst = 0.12;
            burst = std::max(0.0, burst - 1 / sr);
            double L = 0, R = 0;
            if (mode == 3 || mode == 4) // tape hiss, or static that comes in bursts
            {
                if (mode == 4)
                {
                    if (unit() < rate * 0.4) gate = 0.03 + unit() * 0.3 * (0.3 + v[3]);
                    gate = std::max(burst, gate - 1 / sr);
                }
                const double g = mode == 3 ? 0.35 + 0.65 * dens : gate > 0 ? 1 : 0;
                hissL += (g - hissL) * 0.002;
                const double a = bi(), b = bi(), m = (a + b) * 0.5;
                L = hl.low(m + (a - m) * v[5]) * hissL * 0.6, R = hr.low(m + (b - m) * v[5]) * hissL * 0.6;
            }
            else
            {
                if (unit() < rate || (burst > 0 && unit() < 60 / sr)) fall(mode, tone, v[3], v[5], sr);
                for (Drop& d : drops)
                {
                    if (d.amp < 1e-4) continue;
                    double y;
                    if (d.noise) d.f.low(bi() * d.amp), y = d.f.band * 2.2;
                    else y = std::sin(kTau * d.ph) * d.amp * 0.5, d.ph = wrap(d.ph + d.inc), d.inc = std::min(0.4, d.inc * d.bend);
                    d.amp *= d.dec;
                    L += y * (1 - d.pan) * 0.7, R += y * (1 + d.pan) * 0.7;
                }
            }
            io.l[i] = (float) std::clamp(L * amp, -1.5, 1.5);
            io.r[i] = (float) std::clamp(R * amp, -1.5, 1.5);
        }
    }
};

// ---------------- HERTZ SHIFT: moves every partial by the same number of hertz ----------------
class HertzShift final : public PlugState
{
    struct Chain // four second-order allpasses; two of these are 90 degrees apart
    {
        double x1[4] {}, x2[4] {}, y1[4] {}, y2[4] {};
        double run(const double (&c)[4], double x) noexcept
        {
            for (int k = 0; k < 4; ++k)
            {
                const double y = c[k] * c[k] * (x + y2[k]) - x2[k];
                x2[k] = x1[k], x1[k] = x, y2[k] = y1[k], y1[k] = y;
                x = y;
            }
            return x;
        }
    } a, b;
    double late = 0, ph = 0, back = 0;

public:
    using PlugState::PlugState;
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        static constexpr double A[4] = { 0.6923878, 0.9360654322959, 0.9882295226860, 0.9987488452737 };
        static constexpr double B[4] = { 0.4021921162426, 0.8561710882420, 0.9722909545651, 0.9952884791278 };
        const auto& v = p.v;
        const double sr = io.grid->sr;
        for (int i = 0; i < io.n; ++i)
        {
            const double k = v[0] + cvAt(io, 1, i);
            double f = v[1] > 0.5 ? k * 2000 : std::copysign(std::exp2(std::min(1.2, std::fabs(k)) * 12.0) - 1, k); // straight to 2 kHz, or fine near the middle and up to 4 kHz
            if (io.cv[0]) f *= std::exp2(io.cv[0][i] * 5);
            const double in = io.l[i], x = std::tanh(in * v[2] + back * v[3] * 0.95);
            const double q = b.run(B, x), i0 = late;
            late = a.run(A, x);
            const double c = std::cos(kTau * ph), s = std::sin(kTau * ph);
            const double up = i0 * c + q * s, down = i0 * c - q * s;
            back = up * v[6] + down * v[5];
            taps[0][(size_t) i] = (float) up, taps[1][(size_t) i] = (float) down, taps[2][(size_t) i] = (float) (s * 0.5), taps[3][(size_t) i] = (float) (c * 0.5);
            io.l[i] = (float) (in * v[4] + back);
            ph = wrap(ph + f / sr);
        }
    }
};

// ---------------- CEILING: a clipper from hard to round ----------------
class Ceiling final : public PlugState
{
    double last[2] {}, prev[2] {}, lp[2] {};
    static double shape(double x, double knee) noexcept
    {
        const double edge = 1 - knee; // straight up to here, then a curve that never passes 1
        const double a = std::fabs(x);
        if (a <= edge) return x;
        return std::copysign(knee < 1e-3 ? 1.0 : edge + knee * std::tanh((a - edge) / knee), x);
    }

public:
    using PlugState::PlugState;
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        const auto& v = p.v;
        const double gain = std::pow(10, v[0] / 20), top = std::pow(10, v[2] / 20), smooth = std::exp(-kTau * 9000 / io.grid->sr);
        for (int ch = 0; ch < 2; ++ch)
        {
            float* d = ch ? io.r : io.l;
            for (int i = 0; i < io.n; ++i)
            {
                const double in = d[i], x = in * gain / top + (v[4] > 0.5 ? 0.06 * prev[ch] : 0);
                double y = 0; // four points on the way from the last sample: takes the edge off the aliasing
                for (int k = 1; k <= 4; ++k) y += shape(last[ch] + (x - last[ch]) * k / 4, v[1]);
                last[ch] = x, y *= 0.25;
                if (v[4] > 0.5) lp[ch] = y + (lp[ch] - y) * smooth, y = lp[ch], prev[ch] = y;
                d[i] = (float) (in + (y * top - in) * v[3]);
            }
        }
    }
};

// ---------------- FOUR HEADS: an echo with one recording and four playing heads on a turning drum ----------------
class FourHeads final : public PlugState
{
    static constexpr int kLen = 1 << 18;
    std::vector<float> drum = std::vector<float>((size_t) kLen);
    int w = 0;
    double space = 0, dark = 0, thin = 0, wow = 0, flut = 0, throwEnd = -1, throwGain = 0;

public:
    using PlugState::PlugState;
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        static constexpr double kDiv[5] = { 0.125, 1.0 / 6, 0.25, 1.0 / 3, 0.5 }; // beats
        static constexpr double kPan[4] = { -0.7, 0.5, -0.3, 0.8 };
        const auto& v = p.v;
        const double sr = io.grid->sr, speed = clamp01(v[2] + cvAt(io, 0, 0));
        double sec = v[4] > 0.5 ? kDiv[std::min(4, (int) (speed * 4.999))] * 60 / std::max(20.0, io.bpm) : 0.22 * std::pow(0.045 / 0.22, speed);
        if (v[3] > 0.5) sec *= 2;
        sec = std::min(sec, (kLen - 4000) / sr / 4.2);
        const double goal = sec * sr, fb = std::max(0.0, (double) v[9] + cvAt(io, 1, 0));
        const double lowK = std::exp(-kTau * (900 * std::exp2(v[11] * 3.8)) / sr), hiK = std::exp(-kTau * (30 + 260 * v[11]) / sr);
        int active = 0;
        for (int k = 0; k < 4; ++k) active += v[(size_t) (5 + k)] > 0.5;
        for (int i = 0; i < io.n; ++i)
        {
            const double t = io.grid->at(io.f0 + i);
            Event e;
            while (due(t, e)) throwEnd = std::max(throwEnd, e.time + std::max(0.03, e.dur));
            const double open = !p.patched || t < throwEnd ? 1 : 0;
            throwGain += (open - throwGain) * 0.004;
            space = space <= 0 ? goal : space + (goal - space) * 0.00012; // the motor takes its time
            wow = wrap(wow + 0.7 / sr), flut = wrap(flut + 6.3 / sr);
            const double bend = 1 + v[12] * (0.004 * std::sin(kTau * wow) + 0.0007 * std::sin(kTau * flut));
            const double dryL = io.l[i], dryR = io.r[i];
            double L = 0, R = 0, all = 0, heard = 0;
            for (int k = 0; k < 4; ++k)
            {
                const double at = space * (k + 1) * bend, r = w - at + kLen;
                const int a = (int) r;
                const double f = r - a, y = drum[(size_t) (a & (kLen - 1))] * (1 - f) + drum[(size_t) ((a + 1) & (kLen - 1))] * f;
                all += y;
                if (v[(size_t) (5 + k)] <= 0.5) continue;
                heard += y;
                L += y * (1 - kPan[k]) * 0.7, R += y * (1 + kPan[k]) * 0.7;
            }
            double ret = v[10] > 0.5 ? all * 0.42 : active ? heard / std::sqrt((double) active) : 0;
            dark = ret + (dark - ret) * lowK;
            thin = dark + (thin - dark) * hiK;
            drum[(size_t) w] = (float) std::tanh((dryL + dryR) * 0.5 * v[1] * 1.6 * throwGain + (dark - thin) * fb);
            w = (w + 1) & (kLen - 1);
            taps[0][(size_t) i] = (float) ((L + R) * 0.5 * v[0]);
            io.l[i] = (float) (dryL + L * v[0]);
            io.r[i] = (float) (dryR + R * v[0]);
        }
    }
};

// ---------------- GRAIN CLOUD: plays the last seconds back in small pieces ----------------
class GrainCloud final : public PlugState
{
    static constexpr int kLen = 1 << 18; // about five seconds
    struct Grain { double pos = 0, step = 1, age = 1, len = 0, l = 1, r = 1; };
    std::vector<float> tape = std::vector<float>((size_t) kLen);
    std::array<Grain, 32> grains {};
    size_t next = 0;
    int w = 0;
    double wait = 0, midi = 60, freezeEnd = -1, level = 0;
    bool full = false;

public:
    using PlugState::PlugState;
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        const auto& v = p.v;
        const double sr = io.grid->sr, size = v[1] * sr;
        const double pitch = v[3] + (p.patched & 4 ? midi - 60 : 0);
        const double overlap = std::max(1.0, (double) v[2] * v[1]), norm = 1.1 / std::sqrt(overlap);
        for (int i = 0; i < io.n; ++i)
        {
            const double t = io.grid->at(io.f0 + i);
            Event e;
            bool fire = false;
            while (due(t, e))
            {
                if (e.port == 0) fire = true;
                else if (e.port == 1) freezeEnd = std::max(freezeEnd, e.time + std::max(0.02, e.dur));
                else midi = e.midi;
            }
            const double in = (io.l[i] + io.r[i]) * 0.5;
            if (v[7] <= 0.5 && t >= freezeEnd)
            {
                tape[(size_t) w] = (float) in;
                w = (w + 1) & (kLen - 1);
                if (w == 0) full = true;
            }
            if ((wait -= 1) <= 0) fire = true, wait = sr / std::max(0.5, (double) v[2]) * (0.6 + 0.8 * unit());
            if (fire)
            {
                Grain& g = grains[next++ % grains.size()];
                const double step = std::exp2(pitch / 12), have = full ? kLen - 64 : w;
                const double reach = size * std::max(1.0, step) + 32; // a fast grain must not catch up with the recording head
                const double back = reach + clamp01(v[0] + cvAt(io, 0, i) + bi() * v[4] * 0.12) * std::max(0.0, have - reach - 32);
                g.pos = w - back + 2.0 * kLen, g.step = step, g.age = 0, g.len = size;
                const double pan = bi() * v[4];
                g.l = (1 - pan) * 0.8, g.r = (1 + pan) * 0.8;
            }
            double L = 0, R = 0;
            for (Grain& g : grains)
            {
                if (g.age >= g.len) continue;
                const double x = g.age / g.len, ramp = 0.5 - 0.47 * v[5]; // TEXTURE: from a round window to a hard one
                const double edge = std::min({ 1.0, x / ramp, (1 - x) / ramp }), win = edge * edge * (3 - 2 * edge);
                const int a = (int) g.pos;
                const double f = g.pos - a, y = (tape[(size_t) (a & (kLen - 1))] * (1 - f) + tape[(size_t) ((a + 1) & (kLen - 1))] * f) * win;
                L += y * g.l, R += y * g.r;
                g.pos += g.step, g.age += 1;
            }
            level += (norm - level) * 0.001;
            io.l[i] = (float) (io.l[i] + (L * level - io.l[i]) * v[6]);
            io.r[i] = (float) (io.r[i] + (R * level - io.r[i]) * v[6]);
        }
    }
};

// ---------------- RISE FALL: one slope up, one down: an envelope, an LFO or a glide ----------------
class RiseFall final : public PlugState
{
    double y = 0, x = 0, from = -1e300; // from: CYCLE waits for the first step
    int stage = 0; // 0 at rest, 1 rising, 2 falling
    static double bend(double x, int shape) noexcept { return shape == 0 ? 1 - (1 - x) * (1 - x) * (1 - x) : shape == 2 ? x * x * x : x; }

public:
    using PlugState::PlugState;
    void onStart(double at) noexcept override { x = y = 0, stage = 0, from = at - 1e-9; }
    void onStop() noexcept override { stage = 0; }
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        const auto& v = p.v;
        const double sr = io.grid->sr, up = 1 / (std::max(0.001, (double) v[0]) * sr), down = 1 / (std::max(0.001, (double) v[1]) * sr);
        for (int i = 0; i < io.n; ++i)
        {
            Event e;
            const double t = io.grid->at(io.f0 + i);
            while (due(t, e)) stage = 1;
            if (stage == 0 && v[3] > 0.5)
            {
                if (t < from) { io.l[i] = 0; continue; }
                stage = 1;
            }
            if (stage == 0 && io.cv[0]) // nothing to run: follow IN, no faster than the two slopes allow
            {
                const double d = io.cv[0][i] - y;
                y += std::clamp(d, -down, up);
                x = clamp01(y);
                io.l[i] = (float) (y * v[4]);
                continue;
            }
            // (what a slope runs past its end goes to the next one: CYCLE keeps time)
            if (stage == 1 && (x += up) >= 1) x = std::max(0.0, 1 - (x - 1) / up * down), stage = 2;
            else if (stage == 2 && (x -= down) <= 0)
            {
                x = v[3] > 0.5 ? std::min(1.0, -x / down * up) : 0, stage = 0;
                gateOut(0, io.f0 + i, 60, 1, 0.01); // EOC
            }
            y = bend(x, (int) v[2]);
            io.l[i] = (float) (y * v[4]);
        }
    }
};

// ---------------- ROAMER: random movement that never comes back the same ----------------
class Roamer final : public PlugState
{
    struct Path { double from = 0, to = 0, x = 1; } path[3];
    double a = 0.1, b = 0, c = 0, wow = 0, flut = 0; // the chaotic curve (a Lorenz system) and the tape wobble

public:
    using PlugState::PlugState;
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        static constexpr double kSpeed[3] = { 1, 1 / 1.6, 1 / 2.7 };
        const auto& v = p.v;
        const double sr = io.grid->sr;
        const double rate = 0.01 * std::exp2(clamp01(v[0] + cvAt(io, 0, 0)) * 9.65) / (v[3] > 0.5 ? 20 : 1);
        for (int i = 0; i < io.n; ++i)
        {
            float* out[3] = { io.l, taps[0].data(), taps[1].data() };
            for (int k = 0; k < 3; ++k)
            {
                Path& q = path[k];
                if ((q.x += rate * kSpeed[k] / sr) >= 1) q.x = wrap(q.x), q.from = q.to, q.to = bi();
                // SHAPE: a smooth curve on the left, shorter and shorter moves with rests between them on the right
                const double part = 1 - 0.98 * v[2], x = std::min(1.0, q.x / part), s = x * x * (3 - 2 * x);
                out[k][i] = (float) ((q.from + (q.to - q.from) * s) * v[1]);
            }
            const double h = std::min(0.01, rate * 3 / sr);
            const double da = 10 * (b - a), db = a * (28 - c) - b, dc = a * b - 8.0 / 3 * c;
            a += da * h, b += db * h, c += dc * h;
            taps[2][(size_t) i] = (float) (std::clamp(a / 20, -1.0, 1.0) * v[1]);
            wow = wrap(wow + rate * 0.7 / sr), flut = wrap(flut + (4 + rate) / sr);
            taps[3][(size_t) i] = (float) ((0.8 * std::sin(kTau * wow) + 0.2 * std::sin(kTau * flut)) * v[1]);
        }
    }
};

/** One knob that moves four things at once, each by its own amount and in its own direction. */
class OneKnob final : public PlugState
{
    double at = 0;
    bool init = false;

public:
    using PlugState::PlugState;
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        const auto& v = p.v;
        float* out[4] = { io.l, taps[0].data(), taps[1].data(), taps[2].data() };
        const double c = std::exp(-io.grid->invSr / (0.01 + 2.0 * v[5] * v[5])); // LAG: 10 ms to 2 s
        for (int i = 0; i < io.n; ++i)
        {
            const double to = clamp01(v[0] + cvAt(io, 0, i));
            if (!init) init = true, at = to;
            at = to + (at - to) * c;
            for (int k = 0; k < 4; ++k) out[k][i] = (float) (at * v[(size_t) (1 + k)]);
        }
    }
};

// ---------------- the table: knobs in the order the code above reads them ----------------
constexpr PlugParamDef kSwarm[] = { { "coarse", 0 }, { "fine", 0 }, { "blendw", 0 }, { "detune", 0.4 }, { "crowd", 0.8 }, { "spread", 0.7 }, { "sub", 0 }, { "age", 0 }, { "level", 0.6 } };
constexpr PlugParamDef kShelf[] = { { "shelf", 0 }, { "wavepos", 0.3 }, { "coarse", 0 }, { "fine", 0 }, { "crush", 0 }, { "sub", 0 }, { "waveamt", 1 }, { "shelfamt", 1 }, { "fm", 0 }, { "age", 0 }, { "level", 0.6 } };
constexpr PlugParamDef kChoir[] = { { "blendw", 0.5 }, { "detune", 0.35 }, { "drift", 0.3 }, { "pwmove", 0.4 }, { "spread", 0.7 }, { "sub", 0 }, { "chord", 0, "off|minor|min7|min9|sus2|sus4|fifths|cluster|maj7" }, { "bright", 0.6 }, { "tune", 0 }, { "octshift", 0 }, { "age", 0 }, { "level", 0.7 } };
constexpr PlugParamDef kWeather[] = { { "weather", 0, "crackle|dust|drops|hiss|static" }, { "density", 0.5 }, { "tone", 0.6 }, { "body", 0.3 }, { "drift", 0.2 }, { "spread", 0.8 }, { "level", 0.5 } };
constexpr PlugParamDef kHertz[] = { { "shift", 0.35 }, { "lin", 0 }, { "ingain", 1 }, { "feedback", 0 }, { "dry", 0 }, { "down", 0 }, { "up", 1 } };
constexpr PlugParamDef kCeiling[] = { { "drivedb", 6 }, { "knee", 0.4 }, { "ceil", -1 }, { "mix", 1 }, { "analog", 0 } };
constexpr PlugParamDef kHeads[] = { { "echo", 0.6 }, { "rec", 0.6 }, { "speed", 0.75 }, { "long", 0 }, { "sync", 1 }, { "head1", 1 }, { "head2", 0 }, { "head3", 1 }, { "head4", 0 }, { "feedback", 0.4 }, { "swell", 0 }, { "tone", 0.5 }, { "wow", 0.3 } };
constexpr PlugParamDef kCloud[] = { { "position", 0.1 }, { "size", 0.12 }, { "grate", 18 }, { "gpitch", 0 }, { "spread", 0.6 }, { "texture", 0.2 }, { "mix", 0.6 }, { "freeze", 0 } };
constexpr PlugParamDef kRise[] = { { "rise", 0.05 }, { "fall", 0.4 }, { "slope", 1, "log|lin|exp" }, { "cycle", 0 }, { "depth", 1 } };
constexpr const char* kWordList = "one|two|three|four|five|six|seven|eight|yes|no|go|stop|hello|we|you|are|the|and|"
                                    "robot|machine|human|computer|music|dance|move|rhythm|sound|body|electric|energy|system|future|night|light|time|space"; // (as in PlugSpeech.cpp)
constexpr PlugParamDef kRobotTalk[] = { { "word1", 22, kWordList }, { "word2", 19, kWordList }, { "word3", 23, kWordList }, { "word4", 29, kWordList }, { "worder", 0, "next|random|first" }, { "tspeed", 1 }, { "head", 0.5 }, { "lilt", 0.3 },
                                        { "hoarse", 0 }, { "mellow", 0 }, { "vtune", 0 }, { "sing", 0 }, { "level", 0.8 } };
constexpr PlugParamDef kOneKnob[] = { { "turn", 0 }, { "amta", 1 }, { "amtb", 0.5 }, { "amtc", -0.5 }, { "amtd", -1 }, { "lag", 0.1 } };
constexpr PlugParamDef kRoam[] = { { "roam", 0.45 }, { "depth", 0.5 }, { "steps", 0 }, { "slow", 0 } };
constexpr PlugParamDef kFunnel[] = { { "pick", 0, "last|first|low|high|add" }, { "gap", 2 }, { "glide", 0 } };
constexpr PlugParamDef kGateRule[] = { { "rule", 0, "both|any|one|notboth|none|same" }, { "hold", 0 }, { "depth", 1 } };
constexpr PlugParamDef kHills[] = { { "run", 1, "once|cycle|held" }, { "family", 1, "level|phase|ratio|gates" }, { "hrate", 2 }, { "lean", 0.3 }, { "bend", 0.5 }, { "soft", 0.4 },
                                    { "apart", 0.5 }, { "depth", 1 } };
constexpr PlugParamDef kStagePath[] = { { "count", 3 }, { "loopat", 0 },
                                        { "kind1", 0, "ramp|step|hold" }, { "amt1", 0.5 }, { "curve1", 0.5 }, { "kind2", 0, "ramp|step|hold" }, { "amt2", 0.5 }, { "curve2", 0.5 },
                                        { "kind3", 0, "ramp|step|hold" }, { "amt3", 0.5 }, { "curve3", 0.5 }, { "kind4", 0, "ramp|step|hold" }, { "amt4", 0.5 }, { "curve4", 0.5 },
                                        { "depth", 1 } };
constexpr PlugParamDef kGargle[] = { { "coarse", 0 }, { "fmamt", 0.4 }, { "ratio", 1, "0.5|1|2|3" }, { "rough", 0.2 }, { "vowel", 0.4 }, { "wob", 0.5 },
                                     { "wobrate", 1, "0.5|1|2|4|8|16|32|64" }, { "wobshape", 0, "sine|tri|sawup|sawdown|square|sh" }, { "sub", 0.3 }, { "dark", 0.2 }, { "drive", 0.3 } };
constexpr PlugParamDef kFoldPair[] = { { "coarse", 0 }, { "ratiob", 7 }, { "fmamt", 0.3 }, { "foldamt", 0.3 }, { "shapeb", 0 }, { "sync", 0 }, { "age", 0 } };
constexpr PlugParamDef kVoicePrint[] = { { "formant", 0 }, { "narrow", 0.5 }, { "fallms", 40 }, { "hiss", 0.3 }, { "dry", 0 }, { "level", 1 } };
constexpr PlugParamDef kStairwell[] = { { "time", 0.3 }, { "sync", 1 }, { "fbk", 0.45 }, { "stepa", 7 }, { "stepb", -12 }, { "fine", 6 }, { "window", 0.08 },
                                        { "tone", 7000 }, { "spread", 0.8 }, { "cross", 0 }, { "mix", 0.4 } };
constexpr PlugParamDef kFrost[] = { { "way", 0, "smear|move|few|scatter|teeth" }, { "amount", 0.6 }, { "mix", 1 } };
constexpr PlugParamDef kBigAir[] = { { "space", 1, "room|hall|plate|glow|cloud|bloom" }, { "decay", 3 }, { "size", 0.6 }, { "pre", 0.02 }, { "tone", 0.6 }, { "sway", 0.3 },
                                     { "glow", 0.3 }, { "mix", 0.35 } };
constexpr PlugParamDef kHowl[] = { { "tune", 0 }, { "detune", 0.35 }, { "fmamt", 0 }, { "ring", 0 }, { "ratio", 1.5 }, { "cutoff", 1800 }, { "res", 0.5 }, { "drive", 0.3 },
                                   { "fenv", 0.5 }, { "decay", 0.5 }, { "dive", 0 }, { "thru", 0 } };
constexpr PlugParamDef kChimeBox[] = { { "model", 0, "bars|sympathy|string|fm|chord|strung|ensemble" }, { "poly", 1, "1|2|4" }, { "coarse", 0 }, { "struct", 0.4 }, { "bright", 0.5 },
                                       { "damp", 0.5 }, { "pos", 0.3 }, { "fmamt", 0 }, { "fx", 0.3 } };
constexpr PlugParamDef kPitchDust[] = { { "gpitch", 7 }, { "size", 0.08 }, { "chaos", 0.1 }, { "fbk", 0.2 }, { "mix", 0.5 } };
constexpr PlugParamDef kWarmWash[] = { { "mode", 2, "echo|flange|ensemble" }, { "rate", 0.35 }, { "depth", 0.5 }, { "fbk", 0.3 }, { "tube", 0.25 }, { "mix", 0.5 }, { "neg", 0 } };
constexpr PlugParamDef kRoundTape[] = { { "size", 4 }, { "speed", 1 }, { "keep", 0.7 }, { "drift", 0 }, { "spread", 0.5 }, { "mix", 0.5 }, { "rec", 1 } };
constexpr PlugParamDef kThreeMoons[] = { { "speed", 0.4 }, { "chaos", 0.4 }, { "depth", 1 }, { "seat", 1 } };
constexpr PlugParamDef kBinder[] = { { "amount", 0.4 }, { "limit", 1 } };
constexpr PlugParamDef kCloudLab[] = { { "mode", 0, "grains|stretch|loop|spectral" }, { "position", 0.2 }, { "size", 0.5 }, { "gpitch", 0 }, { "density", 0.7 }, { "texture", 0.5 },
                                       { "lofi", 0 }, { "mix", 0.5 }, { "spread", 0.5 }, { "fbk", 0 }, { "verb", 0.2 }, { "freeze", 0 } };
constexpr PlugParamDef kStumble[] = { { "repeat", 0.3 }, { "slice", 1, "0.5|1|2|4" }, { "reverse", 0.15 }, { "speed", 1 }, { "mix", 1 } };
constexpr const char* kSends = "off|1|2|3|4";
constexpr PlugParamDef kSendSteps[] = { { "s1", 1, kSends }, { "s2", 0, kSends }, { "s3", 0, kSends }, { "s4", 0, kSends }, { "s5", 2, kSends }, { "s6", 0, kSends },
                                        { "s7", 0, kSends }, { "s8", 0, kSends }, { "s9", 3, kSends }, { "s10", 0, kSends }, { "s11", 0, kSends }, { "s12", 0, kSends },
                                        { "s13", 4, kSends }, { "s14", 0, kSends }, { "s15", 0, kSends }, { "s16", 0, kSends },
                                        { "length", 16 }, { "hold", 0.8 }, { "smooth", 5 }, { "dry", 1 } };

template <size_t N>
constexpr PlugDef row(ModuleType t, bool mod, bool stereo, const PlugParamDef (&p)[N]) { static_assert(N <= (size_t) kPlugParams); return { t, mod, stereo, p, (int) N }; }
constexpr PlugDef kDefs[] = {
    row(ModuleType::swarm, false, true, kSwarm),       row(ModuleType::waveshelf, false, false, kShelf), row(ModuleType::choir, false, true, kChoir),
    row(ModuleType::weather, false, true, kWeather),   row(ModuleType::hertz, false, false, kHertz),     row(ModuleType::ceiling, false, true, kCeiling),
    row(ModuleType::fourheads, false, true, kHeads),   row(ModuleType::graincloud, false, true, kCloud), row(ModuleType::risefall, true, false, kRise),
    row(ModuleType::roamer, true, false, kRoam), row(ModuleType::oneknob, true, false, kOneKnob), row(ModuleType::robottalk, false, false, kRobotTalk),
    row(ModuleType::funnel, true, false, kFunnel),        row(ModuleType::gaterule, true, false, kGateRule),  row(ModuleType::fourhills, true, false, kHills),
    row(ModuleType::stagepath, true, false, kStagePath),  row(ModuleType::gargle, false, false, kGargle),     row(ModuleType::foldpair, false, false, kFoldPair),
    row(ModuleType::voiceprint, false, false, kVoicePrint), row(ModuleType::stairwell, false, true, kStairwell), row(ModuleType::frost, false, false, kFrost),
    row(ModuleType::bigair, false, true, kBigAir),
    row(ModuleType::howl, false, false, kHowl),
    row(ModuleType::chimebox, false, false, kChimeBox),
    row(ModuleType::pitchdust, false, false, kPitchDust),
    row(ModuleType::warmwash, false, true, kWarmWash),
    row(ModuleType::roundtape, false, true, kRoundTape),
    row(ModuleType::threemoons, true, false, kThreeMoons),
    row(ModuleType::binder, false, true, kBinder),
    row(ModuleType::cloudlab, false, true, kCloudLab),
    row(ModuleType::stumble, false, false, kStumble),
    row(ModuleType::sendsteps, false, false, kSendSteps),
};
} // namespace

const PlugDef* plugDef(ModuleType t) noexcept
{
    for (const PlugDef& d : kDefs)
        if (d.type == t) return &d;
    return nullptr;
}

void (*plugEventProbe)(int, const NoteEvent&) = nullptr;

void PlugState::onEvent(int port, const NoteEvent& ev) noexcept
{
    if (plugEventProbe) plugEventProbe(port, ev);
    if (nq == (int) queue.size()) // full: keep the newest
    {
        std::move(queue.begin() + 1, queue.end(), queue.begin());
        --nq;
    }
    queueInsert(queue.data(), nq, { ev.time, ev.midi, ev.vel, ev.dur, port }, [](const Event& e) { return std::pair(e.time, e.port); });
}

bool PlugState::due(double t, Event& e) noexcept
{
    if (nq == 0 || queue[0].time > t) return false;
    e = queue[0];
    std::move(queue.begin() + 1, queue.begin() + nq, queue.begin());
    --nq;
    return true;
}

void PlugState::gateOut(int port, int64_t frame, double midi, double vel, double dur) noexcept
{
    if (port < 0 || port >= kPlugGates || nMade == (int) made.size()) return;
    int64_t& last = lastGate[(size_t) port];
    if (frame - last < kGateGap) return;
    last = frame;
    made[(size_t) nMade++] = { frame, midi, vel, dur, port };
}

std::shared_ptr<PlugState> makePlug(ModuleType t, uint32_t h)
{
    switch (t)
    {
        case ModuleType::swarm: return std::make_shared<Swarm>(h);
        case ModuleType::waveshelf: return std::make_shared<WaveShelf>(h);
        case ModuleType::choir: return std::make_shared<Choir>(h);
        case ModuleType::weather: return std::make_shared<Weather>(h);
        case ModuleType::hertz: return std::make_shared<HertzShift>(h);
        case ModuleType::ceiling: return std::make_shared<Ceiling>(h);
        case ModuleType::fourheads: return std::make_shared<FourHeads>(h);
        case ModuleType::graincloud: return std::make_shared<GrainCloud>(h);
        case ModuleType::risefall: return std::make_shared<RiseFall>(h);
        case ModuleType::roamer: return std::make_shared<Roamer>(h);
        case ModuleType::oneknob: return std::make_shared<OneKnob>(h);
        case ModuleType::robottalk: return makeRobotTalk(h);
        case ModuleType::funnel: return makeFunnel(h);
        case ModuleType::gaterule: return makeGateRule(h);
        case ModuleType::fourhills: return makeFourHills(h);
        case ModuleType::stagepath: return makeStagePath(h);
        case ModuleType::gargle: return makeGargle(h);
        case ModuleType::foldpair: return makeFoldPair(h);
        case ModuleType::voiceprint: return makeVoicePrint(h);
        case ModuleType::stairwell: return makeStairwell(h);
        case ModuleType::frost: return makeFrost(h);
        case ModuleType::bigair: return makeBigAir(h);
        case ModuleType::howl: return makeHowl(h);
        case ModuleType::chimebox: return makeChimeBox(h);
        case ModuleType::pitchdust: return makePitchDust(h);
        case ModuleType::warmwash: return makeWarmWash(h);
        case ModuleType::roundtape: return makeRoundTape(h);
        case ModuleType::threemoons: return makeThreeMoons(h);
        case ModuleType::binder: return makeBinder(h);
        case ModuleType::cloudlab: return makeCloudLab(h);
        case ModuleType::stumble: return makeStumble(h);
        case ModuleType::sendsteps: return makeSendSteps(h);
        default: return nullptr;
    }
}
} // namespace phase
