// Plug modules (Plug.h): Stairwell, Frost, Big Air.
#include "Plug.h"
#include "PlugDsp.h"
#include "phase/dsp/Convolver.h"

#include <complex>
#include <vector>

namespace phase
{
using namespace plugdsp;

namespace
{
constexpr int kTick = 32; // control values move on absolute frames that are a multiple of this

// ---------------- STAIRWELL: echoes that climb ----------------
// v: time (s), sync (off|on), fbk, stepa, stepb, fine (ct), window (s), tone (Hz), spread, cross (off|on), mix
// events: none
// cv: 0 timecv, 1 stepcv, 2 fbcv
// audio: in = io.l / io.r in place
// outputs: out, l, r (io.l / io.r); gates: none; taps: none
//
// Two delay lines (A from the left, B from the right). The playing head of a line runs at the step's speed, so it drifts
// through a window behind the wanted time and is swapped for a second one before it leaves. The new head is put where the
// tape looks most like what the old one plays, which keeps the splices of a steady note in phase.
class Stairwell final : public PlugState
{
    static constexpr int kLen = 1 << 19, kCoarse = 4, kSpan = 256, kLags = 256;
    struct Line
    {
        std::vector<float> tape = std::vector<float>((size_t) kLen);
        double at = 0, old = 0, fade = 1; // how far the heads are behind the wanted time; fade 0..1 old -> at
        double semis = 0, goal = 0, hold = 0, holdIn = 0;
        bool still = false; // no shift: one head, exactly at the wanted time
        Svf lp;
        double lpHz = 0;
    };
    std::array<Line, 2> lines;
    int w = 0;
    double space = 0, speed = 0, want = 0, fb = 0, spread = 0, cross = 0, mix = 0;
    bool fresh = true;

    static double read(const Line& s, double pos) noexcept // cubic, `pos` >= 0
    {
        const int i = (int) pos;
        const double f = pos - i;
        const auto at = [&](int k) { return (double) s.tape[(size_t) ((i + k) & (kLen - 1))]; };
        const double a = at(-1), b = at(0), c = at(1), d = at(2);
        return b + 0.5 * f * (c - a + f * (2 * a - 5 * b + 4 * c - d + f * (3 * (b - c) + d - a)));
    }
    /** The best place for a new head: up to `reach` samples from `pos` in direction `dir`. */
    int match(const Line& s, int from, int pos, int dir, int reach, int span) const noexcept
    {
        std::array<float, kSpan> ref;
        std::array<float, kSpan + kLags> tape;
        const int n = std::min(kSpan, span / kCoarse), lags = std::min(kLags, reach / kCoarse);
        if (n < 8 || lags < 2) return 0;
        const int lo = dir > 0 ? pos : pos - (lags - 1) * kCoarse; // oldest candidate
        const auto get = [&](int k) { return s.tape[(size_t) (k & (kLen - 1))]; };
        for (int i = 0; i < n; ++i) ref[(size_t) i] = get(from - (n - 1 - i) * kCoarse);
        for (int i = 0; i < n + lags; ++i) tape[(size_t) i] = get(lo - (n - 1 - i) * kCoarse);
        float energy = 1e-9f, best = 0;
        for (int i = 0; i < n; ++i) energy += tape[(size_t) i] * tape[(size_t) i];
        int win = -1;
        for (int k = 0; k < lags; ++k)
        {
            float sum[4] {};
            for (int i = 0; i + 3 < n; i += 4)
                for (int j = 0; j < 4; ++j) sum[j] += ref[(size_t) (i + j)] * tape[(size_t) (k + i + j)];
            const float c = sum[0] + sum[1] + sum[2] + sum[3], score = c > 0 ? c * c / std::max(energy, 1e-9f) : 0;
            if (score > best) best = score, win = k;
            energy += tape[(size_t) (k + n)] * tape[(size_t) (k + n)] - tape[(size_t) k] * tape[(size_t) k];
        }
        if (win < 0) return 0;
        int fine = 0;
        double top = -1e30;
        for (int o = -kCoarse + 1; o < kCoarse; ++o) // to the sample
        {
            double c = 0;
            for (int i = 0; i < n; ++i) c += (double) ref[(size_t) i] * get(lo + win * kCoarse + o - (n - 1 - i) * kCoarse);
            if (c > top) top = c, fine = o;
        }
        return std::abs(lo + win * kCoarse + fine - pos);
    }
    double play(Line& s, double sr, double window) noexcept
    {
        s.semis += (s.goal - s.semis) * 0.004;
        if (std::fabs(s.goal - s.semis) < 1e-4) s.semis = s.goal;
        const double win = std::clamp(space * 1.5, 0.012 * sr, window), low = std::max(2 - space, -win * 0.5), high = low + win;
        const double ratio = s.semis == 0 ? 1 : std::exp2(s.semis / 12), drift = 1 - ratio, pace = std::fabs(drift);
        const double len = std::min(0.25 * win / std::max(pace, 1e-9), std::min(0.25 * win, 0.03 * sr)); // of a splice
        const auto tape = [&](double at) { return w + kLen - std::max(2.0, space + at); };
        if (s.fade >= 1)
        {
            if (s.semis == 0)
            {
                if (!s.still) s.old = s.at, s.at = 0, s.fade = 0, s.still = true;
            }
            else
            {
                s.still = false;
                const double lead = pace * len + 1;
                const bool up = ratio > 1;
                if (up ? s.at < low + lead : s.at > high - lead)
                {
                    const double from = tape(s.at);
                    const int here = (int) from, far = (int) tape(up ? high - 1 : low + 1); // the far end, then back towards the middle
                    const int back = match(s, here, far, up ? 1 : -1, (int) (0.35 * win), std::min(1024, (int) win));
                    s.old = s.at, s.fade = 0;
                    s.at += from - (far + (up ? back : -back) + (from - here)); // (keeps the place between two samples)
                }
            }
        }
        if (!s.still) s.at += drift;
        double y = read(s, tape(s.at));
        if (s.fade < 1)
        {
            s.old += drift;
            const double g = s.fade * s.fade * (3 - 2 * s.fade);
            y = y * g + read(s, tape(s.old)) * (1 - g);
            s.fade += 1 / std::max(8.0, len);
        }
        return y;
    }

public:
    using PlugState::PlugState;
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        static constexpr double kNotes[] = { 0.0625, 0.125, 0.1875, 0.25, 0.375, 0.5, 0.75, 1, 1.5, 2, 3, 4 }; // beats
        const auto& v = p.v;
        const double sr = io.grid->sr, window = v[6] * sr;
        double sec = v[0];
        if (v[1] > 0.5) // the nearest straight or dotted note
        {
            const double beat = 60 / std::max(20.0, io.bpm);
            double best = 1e9;
            for (double b : kNotes)
                if (const double d = std::fabs(std::log(b * beat / std::max(1e-4, (double) v[0]))); d < best && b * beat <= 2.5) best = d, sec = b * beat;
        }
        for (int i = 0; i < io.n; ++i)
        {
            if (fresh || (io.f0 + i) % kTick == 0)
            {
                want = std::clamp(sec * std::exp2(std::clamp((double) cvAt(io, 0, i), -4.0, 4.0)), 0.001, 2.5) * sr;
                const double step = 12.0 * cvAt(io, 1, i);
                for (int k = 0; k < 2; ++k)
                {
                    Line& s = lines[(size_t) k];
                    s.goal = std::clamp(v[(size_t) (3 + k)] + step, -36.0, 36.0) + (k ? -0.01 : 0.01) * v[5];
                    if (fresh) s.semis = s.goal;
                    const double f = std::min({ (double) v[7], 0.42 * sr / std::max(1.0, std::exp2(s.semis / 12)) }); // what a rising step would fold back goes
                    if (std::fabs(f - s.lpHz) > 0.5) s.lpHz = f, s.lp.set(f, 0.7071, sr);
                }
                if (fresh) space = want, spread = v[8], cross = v[9], mix = v[10], fresh = false;
            }
            // the tape changes speed like a machine with some weight, never faster than the ear can follow
            speed += (std::clamp((want - space) * 12 / sr, -1.0, 0.7) - speed) * 100 / sr;
            space = std::max(0.001 * sr, space + speed);
            fb += (clamp01(v[2] + cvAt(io, 2, i)) - fb) * 0.002;
            spread += (v[8] - spread) * 0.002, cross += (v[9] - cross) * 0.002, mix += (v[10] - mix) * 0.002;

            const double dryL = io.l[i], dryR = io.r[i], mid = (dryL + dryR) * 0.5, side = (dryL - dryR) * 0.5 * spread;
            const double a = play(lines[0], sr, window), b = play(lines[1], sr, window);
            const double in[2] = { mid + side + fb * (a + (b - a) * cross), mid - side + fb * (b + (a - b) * cross) };
            for (int k = 0; k < 2; ++k)
            {
                Line& s = lines[(size_t) k];
                double x = s.lp.low(2 * std::tanh(in[k] * 0.5));
                s.hold += (x - s.hold) * 160 / sr; // falling steps would pile up below the bass
                s.tape[(size_t) w] = (float) (x - s.hold);
            }
            w = (w + 1) & (kLen - 1);
            const double n = 1 / std::sqrt(2 * (1 + spread * spread)), near = (1 + spread) * n, far = (1 - spread) * n;
            io.l[i] = (float) (dryL + (a * near + b * far - dryL) * mix);
            io.r[i] = (float) (dryR + (b * near + a * far - dryR) * mix);
        }
    }
};

// ---------------- FROST: spectral effects ----------------
// v: way (smear|move|few|scatter|teeth), amount, mix
// events: 0 frz
// cv: 0 amtcv
// audio: in = io.l in place
// outputs: out (io.l); gates: none; taps: none
//
// Everything, the dry sound and FREEZE too, comes kSize samples late. A held frequency turns on by its own measured step
// from frame to frame, and neighbours that carry the same tone turn together, so a held sound is steady and not a flutter of frames.
class Frost final : public PlugState
{
    static constexpr int kSize = 1024, kHop = 256, kBins = kSize / 2 + 1;
    using C = std::complex<float>;
    using Bins = std::array<C, kBins>;
    dsp::FFT fft { kSize };
    std::array<float, kSize> hann {}, in {}, out {};
    std::array<C, kSize> work {};
    Bins now {}, last {}, turn {}, held {}, heldTurn {}, blur {}, blurTurn {}, src {};
    std::array<float, kBins> size {}, heldSize {}, gain {}, dice {};
    std::array<int, kBins> peak {}; // the peak that each bin belongs to
    int w = 0, hops = 0;
    double freezeEnd = -1e30, clock = 0, shift = 0, mix = 0;
    bool fresh = true;

    static C mul(C a, C b) noexcept { return { a.real() * b.real() - a.imag() * b.imag(), a.real() * b.imag() + a.imag() * b.real() }; }

    void findPeaks(const Bins& x) noexcept
    {
        for (int k = 0; k < kBins; ++k) size[(size_t) k] = std::sqrt(std::norm(x[(size_t) k]));
        int prev = -1;
        const auto at = [&](int k) { return k < 0 || k >= kBins ? 0.0f : size[(size_t) k]; };
        for (int k = 0; k < kBins; ++k)
        {
            if (!(at(k) > at(k - 1) && at(k) >= at(k + 1) && at(k) > at(k - 2) && at(k) >= at(k + 2))) continue;
            for (int j = std::max(prev, 0); j <= k; ++j) peak[(size_t) j] = prev >= 0 && j <= (prev + k) / 2 ? prev : k;
            prev = k;
        }
        if (prev < 0) for (int k = 0; k < kBins; ++k) peak[(size_t) k] = k;
        else for (int j = prev; j < kBins; ++j) peak[(size_t) j] = prev;
    }
    void frame(int way, float amt, double sr) noexcept
    {
        for (int i = 0; i < kSize; ++i) work[(size_t) i] = { in[(size_t) ((w + i) & (kSize - 1))] * hann[(size_t) i], 0 };
        fft.transform(work.data(), false);
        std::copy_n(work.begin(), kBins, now.begin());
        findPeaks(now);
        // how far each bin turned since the last frame; neighbours that agree carry the same tone and get one turn, by weight
        C sum {};
        int head = 0;
        const auto agree = [&](int to) {
            const float n = std::sqrt(std::norm(sum));
            const C one = n > 1e-20f ? sum / n : C { 1, 0 };
            for (int j = head; j < to; ++j) turn[(size_t) j] = one;
        };
        for (int k = 0; k < kBins; ++k)
        {
            const C d = mul(now[(size_t) k], std::conj(last[(size_t) k]));
            const float same = sum.real() * d.real() + sum.imag() * d.imag();
            if (k > 0 && !(same > 0 && same * same > 0.9f * std::norm(sum) * std::norm(d))) agree(k), sum = {}, head = k;
            sum += d;
        }
        agree(kBins);
        last = now;

        const double t = clock;
        Event e;
        bool grab = false;
        while (due(t, e)) grab = true, freezeEnd = std::max(freezeEnd, e.time + std::max(0.02, e.dur));
        if (grab)
            for (int k = 0; k < kBins; ++k)
            {
                held[(size_t) k] = now[(size_t) k], heldSize[(size_t) k] = size[(size_t) k];
                heldTurn[(size_t) k] = turn[(size_t) k];
            }
        else if (t < freezeEnd)
            for (int k = 0; k < kBins; ++k)
            {
                const C z = mul(held[(size_t) k], heldTurn[(size_t) k]);
                const float n = std::sqrt(std::norm(z));
                held[(size_t) k] = n > 1e-20f ? z * (heldSize[(size_t) k] / n) : C {};
            }
        const bool frozen = grab || t < freezeEnd;
        if (frozen && !grab) findPeaks(held);
        const Bins& x = frozen ? held : now;

        if (way == 0) // SMEAR: each frequency rises softly and rings on
        {
            const float ring = amt < 0.001f ? 0 : (float) std::exp(-6.9 * kHop / sr / (0.03 + 9 * std::pow(amt, 3))), rise = 1 - 0.75f * amt;
            for (int k = 0; k < kBins; ++k)
            {
                C& z = blur[(size_t) k];
                const float have = std::sqrt(std::norm(z)) * ring, come = size[(size_t) k];
                if (come >= have)
                {
                    z = come > 1e-20f ? x[(size_t) k] * ((have + (come - have) * rise) / come) : C {};
                    blurTurn[(size_t) k] = frozen ? heldTurn[(size_t) k] : turn[(size_t) k];
                }
                else z = mul(z, blurTurn[(size_t) k]) * ring;
                src[(size_t) k] = z;
            }
        }
        else blur.fill({});

        if (way == 2) // FEW: the strongest peaks and what belongs to them
        {
            std::array<float, kBins> rank;
            int n = 0;
            const auto weight = [&](int k) { return size[(size_t) k] * (gain[(size_t) k] > 0.5f ? 1.4f : 1.0f); }; // no flicker between equals
            for (int k = 0; k < kBins; ++k)
                if (peak[(size_t) k] == k) rank[(size_t) n++] = weight(k);
            const int keep = amt < 0.01f ? kBins : std::max(1, (int) std::lround(std::exp2(6.5 * (1 - amt))));
            float least = 0;
            if (n > keep) std::nth_element(rank.begin(), rank.begin() + keep - 1, rank.begin() + n, std::greater<>()), least = rank[(size_t) (keep - 1)];
            std::array<float, kBins> on;
            for (int k = 0; k < kBins; ++k) on[(size_t) k] = weight(peak[(size_t) k]) >= least ? 1.0f : 0.0f;
            for (int k = 0; k < kBins; ++k)
            {
                gain[(size_t) k] += (on[(size_t) k] - gain[(size_t) k]) * 0.5f;
                src[(size_t) k] = x[(size_t) k] * gain[(size_t) k];
            }
        }
        else gain.fill(1);

        if (way == 1) std::copy(x.begin(), x.end(), src.begin());
        if (way == 3) // SCATTER: each bin plays one from its neighbourhood, wider for high ones
            for (int k = 0; k < kBins; ++k)
            {
                if (hops == 0 || unit() < 0.02) dice[(size_t) k] = (float) bi();
                const int from = std::clamp(k + (int) std::lround(dice[(size_t) k] * amt * amt * (5 + 0.6 * k)), 0, kBins - 1);
                static constexpr C kQuarter[4] = { { 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 } }; // a bin further turns a quarter more per hop
                src[(size_t) k] = mul(x[(size_t) from], kQuarter[((k - from) * (hops & 3)) & 3]);
            }
        if (way == 4) // TEETH: the gaps get wider apart, wider and deeper
        {
            const float gap = 4 * std::exp2(3 * amt), half = gap * 0.5f * (1 - 0.8f * amt), deep = 1 - std::min(1.0f, 5 * amt);
            for (int k = 0; k < kBins; ++k)
            {
                const float d = std::fabs((float) k - gap * std::round((float) k / gap)); // to the middle of the next tooth
                src[(size_t) k] = x[(size_t) k] * std::max(deep, std::clamp(half + 1 - d, 0.0f, 1.0f));
            }
        }

        // Back to time. Only the positive half is filled: the real part is the sound, and turning the pair moves every frequency alike.
        const double move = way == 1 ? 1800 * std::pow((double) amt, 3) / sr : 0; // cycles per sample
        work.fill({});
        for (int k = 0; k < kBins; ++k)
            if (k + move * kSize < kSize / 2 + 0.5) work[(size_t) k] = src[(size_t) k] * (k == 0 || k == kSize / 2 ? 1.0f : 2.0f);
        fft.transform(work.data(), true);
        const float norm = 1 / (1.5f * kSize);
        std::complex<double> a = std::polar(1.0, kTau * shift);
        const std::complex<double> b = std::polar(1.0, kTau * move);
        for (int i = 0; i < kSize; ++i)
        {
            float y = work[(size_t) i].real();
            if (move > 0)
            {
                y = (float) (y * a.real() - work[(size_t) i].imag() * a.imag());
                a = { a.real() * b.real() - a.imag() * b.imag(), a.real() * b.imag() + a.imag() * b.real() };
            }
            out[(size_t) ((w + i) & (kSize - 1))] += y * hann[(size_t) i] * norm;
        }
        shift = wrap(shift + move * kHop);
        ++hops;
    }

public:
    explicit Frost(uint32_t h) : PlugState(h)
    {
        for (int i = 0; i < kSize; ++i) hann[(size_t) i] = (float) (0.5 - 0.5 * std::cos(kTau * i / kSize));
        turn.fill({ 1, 0 }), gain.fill(1);
    }
    void onStop() noexcept override { freezeEnd = -1e30; }
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        const auto& v = p.v;
        const double sr = io.grid->sr;
        if (fresh) mix = v[2], fresh = false;
        for (int i = 0; i < io.n; ++i)
        {
            const float dry = in[(size_t) w], wet = out[(size_t) w];
            out[(size_t) w] = 0;
            in[(size_t) w] = io.l[i];
            w = (w + 1) & (kSize - 1);
            if (w % kHop == 0)
            {
                clock = io.grid->at(io.f0 + i + 1 - kSize);
                frame(std::clamp((int) std::lround(v[0]), 0, 4), (float) clamp01(v[1] + cvAt(io, 0, i)), sr);
            }
            mix += (v[2] - mix) * 0.002;
            if (std::fabs(v[2] - mix) < 1e-5) mix = v[2];
            io.l[i] = (float) (dry + (wet - dry) * mix);
        }
    }
};

// ---------------- BIG AIR: a large reverb ----------------
// v: space (room|hall|plate|glow|cloud|bloom), decay (s), size, pre (s), tone, sway, glow, mix
// events: 0 frz
// cv: none
// audio: in = io.l / io.r in place
// outputs: out, l, r (io.l / io.r); gates: none; taps: none
//
// in -> filters -> pre-delay (first reflections, BLOOM's rising row of taps) -> four all-passes a side -> eight lines, each
// with an all-pass of its own, mixed by a Hadamard matrix. The mix and the lines lose nothing, so DECAY alone sets the
// length and FREEZE (gain 1) keeps the tail as it is.
struct Space
{
    float scale;         // of kLines
    float loopMs, loopG; // the all-passes in the lines: shortest, and how much they blur
    float inMs[4], inG;  // the all-passes at the input
    float low, bright, hfTail; // Hz cut below; input brightness; how long the highs last against DECAY
    float direct, early; // the blurred input and the first reflections in the output
    float sway, shimmer, level;
    bool rise;
};
constexpr Space kSpaces[6] = {
    //  scale  loop          input all-passes                    low  bright tail   direct early sway shimmer level rise
    { 0.42f, 5.3f, 0.5f, { 1.3f, 2.1f, 3.7f, 5.3f }, 0.55f, 90, 0.9f, 0.8f, 0.12f, 0.75f, 1, 0.35f, 0.8f, false }, // room
    { 1.0f, 8.3f, 0.55f, { 4.1f, 6.7f, 10.9f, 15.7f }, 0.62f, 50, 0.8f, 0.75f, 0.05f, 0.35f, 1, 0.4f, 1.4f, false }, // hall
    { 0.55f, 5.9f, 0.6f, { 1.9f, 3.3f, 5.9f, 8.3f }, 0.7f, 160, 1.6f, 1.25f, 0.55f, 0, 1, 0.35f, 0.9f, false }, // plate
    { 1.1f, 9.7f, 0.58f, { 7.3f, 11.9f, 17.3f, 25.1f }, 0.66f, 110, 1.1f, 1, 0, 0, 1.4f, 1, 1.7f, false }, // glow
    { 1.3f, 17.9f, 0.62f, { 9.7f, 23.9f, 47.3f, 71.9f }, 0.68f, 70, 0.4f, 0.5f, 0, 0, 3, 0.4f, 3, false }, // cloud
    { 1.15f, 13.1f, 0.6f, { 3.7f, 9.1f, 21.7f, 43.1f }, 0.7f, 80, 0.75f, 0.85f, 0, 0, 1.5f, 0.45f, 1.8f, true }, // bloom
};
constexpr float kLines[8] = { 47.3f, 53.9f, 61.1f, 67.7f, 73.3f, 81.7f, 89.9f, 98.3f }; // ms

class BigAir final : public PlugState
{
    static constexpr int kLine = 1 << 16, kLoop = 1 << 14, kPre = 1 << 18, kBlur = 1 << 14, kShift = 1 << 12, kTaps = 14, kEarly = 6;
    using Eight = std::array<float, 8>;
    struct Row { int n = 1; std::array<int, kTaps> at {}; std::array<float, kTaps> g {}; std::array<std::array<int, kEarly>, 2> early {}; };
    std::vector<float> line = std::vector<float>((size_t) kLine * 8), loop = std::vector<float>((size_t) kLoop * 8), pre = std::vector<float>((size_t) kPre * 2),
                       blur = std::vector<float>((size_t) kBlur * 8), up = std::vector<float>((size_t) kShift * 4);
    std::array<float, kShift> bell {};
    std::array<int, 8> loopAt {}, blurAt {};
    std::array<double, 8> base {}, goal {}, phase {};
    Eight at {}, atEnd {}, atStep {}, gLow {}, lowEnd {}, lowStep {}, gLoop {}, loopEnd {}, loopStep {}, gHigh {}, highEnd {}, highStep {}, damp {};
    std::array<float, 2> bass {}, soft {}, wash {}, thin {};
    Row row, next;
    float rowFade = 1, open = 0, fade = 1, dampK = 0.3f, softK = 0.5f, bassK = 0.01f, push = 0, depth = 0, shim = 0, dryG = 1, wetG = 0;
    int w = 0, hop = 0, space = -1;
    double freezeEnd = -1e30, sr = 0;

    void enter(int s) noexcept // a new kind of space: only while `fade` is 0 or nothing has sounded
    {
        static constexpr float kStretch[8] = { 1, 1.21f, 1.43f, 1.64f, 1.88f, 2.09f, 2.33f, 2.57f };
        space = s;
        const Space& m = kSpaces[s];
        const double ms = std::min(sr, 192000.0) / 1000;
        for (int k = 0; k < 8; ++k)
        {
            loopAt[(size_t) k] = (int) (m.loopMs * kStretch[k == 7 ? 0 : (k * 3) % 7 + 1] * ms) | 1;
            blurAt[(size_t) k] = (int) (m.inMs[k & 3] * (k < 4 ? 1.0 : 1.087) * ms) | 1;
        }
    }
    Row tapsFor(const PlugParams& p) const noexcept
    {
        static constexpr float kEarlyMs[2][kEarly] = { { 7.1f, 13.7f, 19.9f, 29.3f, 37.7f, 51.1f }, { 8.9f, 11.3f, 22.7f, 26.9f, 41.3f, 47.9f } };
        const Space& m = kSpaces[space];
        const double rate = std::min(sr, 192000.0), start = std::clamp((double) p.v[3], 0.0, 0.25) * rate, size = std::exp2((p.v[2] - 0.6) * 1.8);
        Row r;
        for (int c = 0; c < 2; ++c)
            for (int k = 0; k < kEarly; ++k) r.early[(size_t) c][(size_t) k] = (int) (start + kEarlyMs[c][k] * (space == 0 ? 0.8 : 1.5) * size * rate / 1000);
        if (!m.rise) { r.at[0] = (int) start, r.g[0] = 1; return r; }
        r.n = kTaps;
        const double len = (0.25 + 0.55 * p.v[2]) * rate;
        for (int k = 0; k < kTaps; ++k)
        {
            const double x = (k + 1 + 0.3 * std::sin(k * 2.4)) / kTaps;
            r.at[(size_t) k] = (int) (start + x * len), r.g[(size_t) k] = (float) (0.62 * std::pow(x, 1.6) * (k & 1 ? -1 : 1));
        }
        return r;
    }
    void tick(const PlugParams& p, bool frozen, bool first) noexcept
    {
        const auto& v = p.v;
        const Space& m = kSpaces[space];
        const double size = std::exp2((v[2] - 0.6) * 1.8), tone = v[4], decay = std::max(0.1, v[1] * 1.07); // (the damped highs shorten the whole a little)
        const float ease = first ? 1.0f : 0.2f;
        const auto to = [&](float& x, double goalNow) { x += ((float) goalNow - x) * ease; };
        depth += ((float) (v[5] * m.sway * 0.0009 * sr) - depth) * (first ? 1 : 0.02f);
        if (depth < 0.01f) depth = 0;
        const double hf = std::clamp((0.15 + 0.7 * tone) * m.hfTail, 0.08, 1.0);
        double loss = 0;
        for (int k = 0; k < 8; ++k)
        {
            const size_t i = (size_t) k;
            static constexpr double kRate[8] = { 0.31, 0.43, 0.57, 0.71, 0.37, 0.53, 0.63, 0.83 };
            goal[i] = std::floor(std::min(kLines[k] * m.scale * size * sr / 1000, kLine - 3000.0));
            const double gap = goal[i] - base[i];
            base[i] = first || std::fabs(gap) < 0.05 ? goal[i] : base[i] + std::clamp(gap * 0.02, -0.04 * kTick, 0.04 * kTick); // SIZE bends the tail, gently
            phase[i] = wrap(phase[i] + kRate[k] * kTick / sr);
            const double sway = depth > 0 ? depth * (std::sin(kTau * phase[i]) + 0.4 * std::sin(kTau * (3 * phase[i] + k * 0.13))) : 0;
            const float then = (float) (base[i] + sway);
            if (first) at[i] = then;
            else at[i] = atEnd[i];
            atEnd[i] = then, atStep[i] = (then - at[i]) / kTick;
            // the all-pass takes its own share of the loss, or its resonances would outlast the rest and ring
            const double len = base[i] + loopAt[i], low = std::pow(10.0, -3 * base[i] / (decay * sr)), own = std::pow(10.0, -3 * loopAt[i] / (decay * sr));
            const double high = std::pow(10.0, -3 * len / (decay * hf * sr)) / own;
            loss += (1 - low * low * own * own) / 8;
            const auto glide = [&](float& now, float& end, float& step, double g) {
                now = first ? (float) g : end;
                end = std::fabs((float) g - now) < 1e-5f ? (float) g : now + ((float) g - now) * 0.25f;
                step = (end - now) / kTick;
            };
            glide(gLow[i], lowEnd[i], lowStep[i], frozen ? 1 : low);
            glide(gLoop[i], loopEnd[i], loopStep[i], frozen ? 1 : own);
            glide(gHigh[i], highEnd[i], highStep[i], frozen ? 1 : high);
        }
        to(dampK, 1 - std::exp(-kTau * std::min(1400 * std::exp2(2.6 * tone), 0.4 * sr) / sr));
        to(softK, 1 - std::exp(-kTau * std::min(2500 * std::exp2(2.8 * tone) * m.bright, 0.45 * sr) / sr));
        to(bassK, 1 - std::exp(-kTau * m.low / sr));
        to(push, 1.25 * std::pow(loss, 0.3)); // a long tail piles up: take some of that back
        to(shim, frozen ? 0 : std::min(1.0, (double) v[6] * m.shimmer));
        if (shim < 1e-4f) shim = 0;
        if (first) row = tapsFor(p);
        else if (rowFade >= 1)
        {
            next = tapsFor(p);
            if (next.at != row.at || next.early != row.early) rowFade = 0;
        }
    }

    static float six(const float* b, int i, float f, int mask) noexcept // Lagrange, six points: hardly dulls the highs that go round
    {
        const float a0 = b[(i - 2) & mask], a1 = b[(i - 1) & mask], a2 = b[i & mask], a3 = b[(i + 1) & mask], a4 = b[(i + 2) & mask], a5 = b[(i + 3) & mask];
        const float p2 = f + 2, p1 = f + 1, m1 = f - 1, m2 = f - 2, m3 = f - 3, l = p2 * p1, r = m2 * m3, c = f * m1;
        return -a0 * p1 * c * r / 120 + a1 * p2 * c * r / 24 - a2 * l * m1 * r / 12 + a3 * l * f * r / 12 - a4 * l * c * m3 / 24 + a5 * l * c * m2 / 120;
    }

public:
    explicit BigAir(uint32_t h) : PlugState(h)
    {
        for (int i = 0; i < kShift; ++i) bell[(size_t) i] = (float) std::sin(std::numbers::pi * i / kShift);
        for (int k = 0; k < 8; ++k) phase[(size_t) k] = wrap(k * 0.618);
    }
    void onStop() noexcept override { freezeEnd = -1e30; }
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        const auto& v = p.v;
        const int wanted = std::clamp((int) std::lround(v[0]), 0, 5);
        bool first = false;
        if (space < 0 || sr != io.grid->sr) sr = io.grid->sr, enter(wanted), first = true;
        const float fadeStep = (float) (1 / (0.012 * sr)), rowStep = (float) (1 / (0.03 * sr)), quick = (float) (1 - std::exp(-1 / (0.003 * sr)));
        const float dryTo = (float) std::cos(v[7] * kTau / 4), wetTo = v[7] <= 0 ? 0 : (float) std::sin(v[7] * kTau / 4);
        if (first) dryG = dryTo, wetG = wetTo, open = 1;
        for (int i = 0; i < io.n; ++i)
        {
            const double t = io.grid->at(io.f0 + i);
            Event e;
            while (due(t, e)) freezeEnd = std::max(freezeEnd, e.time + std::max(0.02, e.dur));
            const bool frozen = t < freezeEnd;
            if (first || (io.f0 + i) % kTick == 0)
            {
                bool jump = first;
                if (fade <= 0) enter(wanted), jump = true;
                tick(p, frozen, jump);
                if (jump) rowFade = 1;
                first = false;
            }
            fade = std::clamp(fade + (wanted == space ? fadeStep : -fadeStep), 0.0f, 1.0f);
            const Space& m = kSpaces[space];
            open += ((frozen ? 0.0f : 1.0f) - open) * quick;

            // the input, and the two diffused sides
            const float dry[2] = { io.l[i], io.r[i] };
            float in[2], early[2] = { 0, 0 };
            const bool turning = rowFade < 1;
            if (turning) rowFade = std::min(1.0f, rowFade + rowStep);
            for (int c = 0; c < 2; ++c)
            {
                const size_t s = (size_t) c;
                float* tape = pre.data() + (size_t) c * kPre;
                bass[s] += (dry[c] - bass[s]) * bassK;
                soft[s] += (dry[c] - bass[s] - soft[s]) * softK;
                tape[w & (kPre - 1)] = soft[s] * open;
                const auto tap = [&](const Row& r) {
                    float y = 0;
                    for (int k = 0; k < r.n; ++k) y += tape[(w - r.at[(size_t) k]) & (kPre - 1)] * r.g[(size_t) k];
                    return y;
                };
                const auto first6 = [&](const Row& r) {
                    static constexpr float kG[kEarly] = { 0.8f, -0.62f, 0.55f, 0.44f, -0.36f, 0.28f };
                    float y = 0;
                    for (int k = 0; k < kEarly; ++k) y += tape[(w - r.early[s][(size_t) k]) & (kPre - 1)] * kG[k];
                    return y;
                };
                float x = tap(row);
                if (m.early > 0) early[c] = first6(row);
                if (turning)
                {
                    x += (tap(next) - x) * rowFade;
                    if (m.early > 0) early[c] += (first6(next) - early[c]) * rowFade;
                }
                x *= fade;
                for (int k = 0; k < 4; ++k)
                {
                    float* b = blur.data() + (size_t) (c * 4 + k) * kBlur;
                    const float old = b[(w - blurAt[(size_t) (c * 4 + k)]) & (kBlur - 1)] * fade, keep = x + old * m.inG;
                    b[w & (kBlur - 1)] = keep;
                    x = old - keep * m.inG;
                }
                in[c] = x;
            }
            if (turning && rowFade >= 1) row = next;

            // the eight lines
            Eight y;
            for (size_t k = 0; k < 8; ++k)
            {
                const float* b = line.data() + k * kLine;
                const float d = at[k];
                const int whole = (int) std::ceil(d);
                const float f = (float) whole - d;
                y[k] = f == 0 ? b[(w - whole) & (kLine - 1)] : six(b, w - whole, f, kLine - 1);
            }
            for (size_t k = 0; k < 8; ++k)
            {
                y[k] *= fade;
                damp[k] += (y[k] - damp[k]) * dampK;
                y[k] = y[k] * gHigh[k] + damp[k] * (gLow[k] - gHigh[k]);
                at[k] += atStep[k], gLow[k] += lowStep[k], gHigh[k] += highStep[k], gLoop[k] += loopStep[k];
            }
            const float outL = y[0] - y[2] + y[4] - y[6] + 0.35f * (y[1] - y[5]), outR = y[1] - y[3] + y[5] - y[7] + 0.35f * (y[4] - y[2]);
            for (size_t s : { (size_t) 1, (size_t) 2, (size_t) 4 })
                for (size_t k = 0; k < 8; ++k)
                    if (!(k & s))
                    {
                        const float a = y[k], b = y[k + s];
                        y[k] = a + b, y[k + s] = a - b;
                    }
            for (float& x : y) x *= 0.35355339f;

            if (shim > 0) // a part of each half goes round an octave higher
            {
                const int c1 = hop, c2 = (hop + kShift / 2) & (kShift - 1);
                const float s = shim * 0.97f, c = std::sqrt(1 - shim * shim);
                for (size_t h = 0; h < 2; ++h)
                {
                    float* b = up.data() + h * kShift * 2;
                    const float sum = (y[h] + y[h + 2] + y[h + 4] + y[h + 6]) * 0.5f;
                    thin[h] += (sum - thin[h]) * 0.03f, wash[h] += (sum - thin[h] - wash[h]) * 0.5f;
                    constexpr int mask = kShift * 2 - 1;
                    b[w & mask] = wash[h];
                    const float high = b[(w - kShift + c1) & mask] * bell[(size_t) c1] + b[(w - kShift + c2) & mask] * bell[(size_t) c2];
                    const float add = ((c - 1) * sum + s * high) * 0.5f;
                    y[h] += add, y[h + 2] += add, y[h + 4] += add, y[h + 6] += add;
                }
                hop = (hop + 1) & (kShift - 1);
            }
            for (size_t k = 0; k < 8; ++k)
            {
                float* b = loop.data() + k * kLoop;
                const float x = y[k] + in[k & 1] * (k & 2 ? -push : push) * 0.5f, old = b[(w - loopAt[k]) & (kLoop - 1)] * gLoop[k] * fade, keep = x + old * m.loopG;
                b[w & (kLoop - 1)] = keep;
                line[k * kLine + (size_t) (w & (kLine - 1))] = old - keep * m.loopG;
            }
            w = (w + 1) & (kPre - 1);

            dryG += (dryTo - dryG) * quick, wetG += (wetTo - wetG) * quick;
            const float wet = wetG * m.level;
            io.l[i] = dry[0] * dryG + (outL * 0.5f + in[0] * m.direct + early[0] * m.early * fade) * wet;
            io.r[i] = dry[1] * dryG + (outR * 0.5f + in[1] * m.direct + early[1] * m.early * fade) * wet;
        }
    }
};
} // namespace

std::shared_ptr<PlugState> makeStairwell(uint32_t h) { return std::make_shared<Stairwell>(h); }
std::shared_ptr<PlugState> makeFrost(uint32_t h) { return std::make_shared<Frost>(h); }
std::shared_ptr<PlugState> makeBigAir(uint32_t h) { return std::make_shared<BigAir>(h); }
} // namespace phase
