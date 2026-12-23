// Plug modules (Plug.h): Pitch Dust, Stumble, Send Steps (mono), Warm Wash, Round Tape (stereo).
#include "Plug.h"
#include "PlugDsp.h"

#include <vector>

namespace phase
{
using namespace plugdsp;

namespace
{
inline double ease(double x) noexcept { x = clamp01(x); return x * x * (3 - 2 * x); }

/** Untouched below 0.8, then rounds off and never passes 1: what goes back into a memory stays bounded. */
inline double rail(double x) noexcept
{
    const double a = std::abs(x);
    return a <= 0.8 ? x : std::copysign(0.8 + 0.2 * std::tanh((a - 0.8) * 5), x);
}

/** A knob that does not jump: it starts where the knob is and then follows it. */
struct Glide
{
    double y = 0;
    bool set = false;
    double operator()(double goal, double k) noexcept
    {
        if (!set) y = goal, set = true;
        y += (goal - y) * k;
        if (std::abs(goal - y) < 1e-9) y = goal;
        return y;
    }
};
/** The share of the way that a glide with a time constant of `sec` goes in one sample. */
inline double rate(double sec, double sr) noexcept { return 1 - std::exp(-1 / (sec * sr)); }

// ---------------- PITCH DUST: a pitch shifter made of grains ----------------
// v: gpitch (semitones), size (s), chaos, fbk, mix
// events: 0 voct
// cv: 0 chaoscv, 1 sizecv
// outputs: out (io.l); gates: none; taps: none
class PitchDust final : public PlugState
{
    static constexpr int kLen = 1 << 19;
    struct Grain { double delay = 512, bend = 0; };
    std::vector<float> tape = std::vector<float>((size_t) kLen);
    std::array<Grain, 2> grain {};
    double phase = 0, midi = 60, semi = 1e9, ratio[2] { 1, 1 }, low = 0, dc = 0;
    int w = 0;
    Glide fbk, mix;

    float at(int i) const noexcept { return tape[(size_t) (i & (kLen - 1))]; }
    double read(double delay) const noexcept // cubic
    {
        const double r = w - delay + kLen;
        const int i = (int) r;
        const double f = r - i, a = at(i - 1), b = at(i), c = at(i + 1), d = at(i + 2);
        return b + 0.5 * f * (c - a + f * (2 * a - 5 * b + 4 * c - d + f * (3 * (b - c) + d - a)));
    }
    /** How far behind `from` the tape looks most like what the other grain is about to play: no phase jump. */
    int align(int from, int other, int reach, int span) const noexcept
    {
        const auto score = [&](int back, int stride) {
            double ab = 0, bb = 1e-9;
            for (int j = 0; j < span; j += stride)
            {
                const double b = at(from - back + j);
                ab += b * at(other + j), bb += b * b;
            }
            return ab / std::sqrt(bb);
        };
        int best = 0;
        double top = score(0, 4);
        for (int back = 4; back < reach; back += 4)
            if (const double q = score(back, 4); q > top) top = q, best = back;
        const int coarse = best;
        top = score(coarse, 1);
        for (int back = std::max(0, coarse - 3); back <= coarse + 3; ++back)
            if (const double q = score(back, 1); q > top) top = q, best = back;
        return best;
    }

public:
    explicit PitchDust(uint32_t h) : PlugState(h) {}
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        const auto& v = p.v;
        const double sr = io.grid->sr, k = rate(0.01, sr), lowK = rate(1 / (kTau * 7000), sr), dcK = rate(1 / (kTau * 30), sr);
        const int span = std::min(1024, (int) (0.005 * sr)), reach = std::min(2880, (int) (0.015 * sr)), margin = span + 8;
        for (int i = 0; i < io.n; ++i)
        {
            const double t = io.grid->at(io.f0 + i);
            Event e;
            while (due(t, e)) midi = e.midi;
            const double chaos = clamp01(v[2] + cvAt(io, 0, i));
            const double len = std::clamp(v[1] * (io.cv[1] ? std::exp2(3.0 * cvAt(io, 1, i)) : 1.0), 0.01, 0.3) * sr;
            const double want = std::clamp(v[0] + (p.patched & 1 ? midi - 60 : 0.0), -36.0, 36.0);
            if (want != semi)
            {
                semi = want;
                for (int g = 0; g < 2; ++g) ratio[g] = std::exp2((semi + grain[(size_t) g].bend) / 12);
            }
            const double in = io.l[i];
            tape[(size_t) w] = (float) rail(in + (low - dc) * fbk(0.92 * v[3], k));

            // two grains half a window apart: their windows always add up to one
            const double before = phase;
            phase += 1 / len;
            const int fresh = phase >= 1 ? 0 : before < 0.5 && phase >= 0.5 ? 1 : -1;
            phase -= std::floor(phase);
            if (fresh >= 0)
            {
                Grain& g = grain[(size_t) fresh];
                const double scatter = unit() * chaos * 0.25 * sr;
                g.bend = bi() * chaos * chaos * 1.5;
                double& r = ratio[fresh];
                r = std::exp2((semi + g.bend) / 12);
                // a fast grain starts far enough back not to catch up with the recording head
                const double start = std::min(margin + std::max(0.0, r - 1) * len + scatter, (double) (kLen - reach - span - 8));
                const int from = w - (int) start, other = w - (int) std::max((double) span, grain[(size_t) (1 - fresh)].delay);
                g.delay = (int) start + align(from, other, reach, span);
            }
            double wet = 0;
            for (int g = 0; g < 2; ++g)
            {
                const double s = std::sin(std::numbers::pi * (phase + 0.5 * g));
                Grain& gr = grain[(size_t) g];
                wet += read(gr.delay) * s * s;
                gr.delay = std::clamp(gr.delay + 1 - ratio[g], 2.0, (double) (kLen - 8));
            }
            low += (wet - low) * lowK;
            dc += (low - dc) * dcK;
            w = (w + 1) & (kLen - 1);
            io.l[i] = (float) (in + (wet - in) * mix(v[4], k));
        }
    }
};

// ---------------- WARM WASH: echo, flanger and ensemble in one ----------------
// v: mode (echo|flange|ensemble), rate, depth, fbk, tube, mix, neg (0/1)
// events: none
// cv: none
// outputs: out (io.l), and io.r; gates: none; taps: none
class WarmWash final : public PlugState
{
    static constexpr int kLen = 1 << 18; // 1.2 s of echo at up to 192 kHz
    std::array<std::vector<float>, 2> line { std::vector<float>((size_t) kLen), std::vector<float>((size_t) kLen) };
    std::array<double, 2> low {}, dc {}, back {};
    int w = 0, mode = -1;
    double slow = 0, fast = 0, fade = 1;
    double heat = -1, rest = 0, unity = 1; // the valve's numbers for the TUBE setting `heat`
    Glide time, depth, fbk, tube, mix;

    double read(int c, double delay) const noexcept
    {
        const double r = w - std::clamp(delay, 1.0, kLen - 4.0) + kLen;
        const int i = (int) r;
        const double f = r - i;
        return line[(size_t) c][(size_t) (i & (kLen - 1))] * (1 - f) + line[(size_t) c][(size_t) ((i + 1) & (kLen - 1))] * f;
    }

public:
    explicit WarmWash(uint32_t h) : PlugState(h) {}
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        const auto& v = p.v;
        const double sr = io.grid->sr, k = rate(0.01, sr), timeK = rate(0.08, sr), dcK = rate(1 / (kTau * 15), sr);
        const int want = std::clamp((int) std::lround(v[0]), 0, 2);
        if (mode < 0) mode = want;
        // echo: RATE is the time, from 1.2 s down to 40 ms. The others: RATE is the speed of the sweep
        const double echo = 1.2 * std::pow(0.04 / 1.2, (double) v[1]) * sr;
        const double sweep = 0.03 * std::pow(5 / 0.03, (double) v[1]), wobble = 0.1 * std::pow(20.0, (double) v[1]);
        const double top[3] { 0.95, 0.92, 0.65 }, cut[3] { 3800, 11000, 8000 };
        double lowK = rate(1 / (kTau * cut[mode]), sr);
        // the six voices of the ensemble sit a sixth of a turn apart
        constexpr double kH = std::numbers::sqrt3 / 2;
        constexpr double kCos[6] = { 1, 0.5, -0.5, -1, -0.5, 0.5 }, kSin[6] = { 0, kH, kH, 0, -kH, -kH };
        for (int i = 0; i < io.n; ++i)
        {
            if (want != mode) // another mode: the wet sound goes out, changes, and comes back
            {
                fade = std::max(0.0, fade - 1 / (0.008 * sr));
                if (fade <= 0) mode = want, time.set = fbk.set = false, lowK = rate(1 / (kTau * cut[mode]), sr);
            }
            else fade = std::min(1.0, fade + 1 / (0.008 * sr));
            slow = wrap(slow + (mode == 1 ? sweep : mode == 2 ? wobble : 0.6) / sr);
            fast = wrap(fast + (mode == 2 ? 5.3 + 1.5 * v[1] : 5.7) / sr);
            const double d = depth(v[2], k), tm = time(echo, timeK), feed = fbk((v[6] > 0.5 ? -1 : 1) * v[3] * top[mode], k);
            const double hot = tube(v[4], k), drive = 1 + 3 * hot, bias = 0.3 * hot, m = mix(v[5], k);
            if (hot != heat) heat = hot, rest = std::tanh(bias), unity = 1 / (drive * (1 - rest * rest));
            double ss = 0, sc = 0, fs = 0, fc = 0;
            if (mode == 2) ss = std::sin(kTau * slow), sc = std::cos(kTau * slow), fs = std::sin(kTau * fast), fc = std::cos(kTau * fast);
            for (int c = 0; c < 2; ++c)
            {
                float* io_c = c ? io.r : io.l;
                const double dry = io_c[i];
                double wet = 0;
                if (mode == 0)
                {
                    const double wow = d * (0.0025 * std::sin(kTau * (slow + 0.25 * c)) + 0.0002 * std::sin(kTau * fast)) * sr;
                    wet = read(c, tm * (c ? 1.015 : 1.0) + wow);
                }
                else if (mode == 1)
                {
                    const double s = 0.5 + 0.5 * std::sin(kTau * (slow + 0.25 * c));
                    wet = read(c, (0.0004 + d * 0.007 * s * s + 0.0001 * c) * sr);
                }
                else
                {
                    for (int n = 0; n < 3; ++n)
                    {
                        const int turn = 2 * n + c;
                        const double s = ss * kCos[turn] + sc * kSin[turn], f = fs * kCos[turn] + fc * kSin[turn];
                        wet += read(c, (0.009 + 0.0015 * n + 0.0007 * c + d * (0.0045 * s + 0.00035 * f)) * sr);
                    }
                    wet *= 0.45;
                }
                low[(size_t) c] += (wet - low[(size_t) c]) * lowK;
                // the valve: unity for small sounds, lopsided and rounded for loud ones
                const double x = dry + low[(size_t) c] * feed;
                const double y = (std::tanh(drive * x + bias) - rest) * unity;
                dc[(size_t) c] += (y - dc[(size_t) c]) * dcK;
                line[(size_t) c][(size_t) w] = (float) (y - dc[(size_t) c]);
                io_c[i] = (float) (dry + (low[(size_t) c] * fade - dry) * m);
            }
            w = (w + 1) & (kLen - 1);
        }
    }
};

// ---------------- ROUND TAPE: a loop that is played while it is recorded ----------------
// v: size (s), speed (-2..2), keep, drift, spread, mix, rec (0/1)
// events: 0 recg
// cv: 0 sizecv, 1 speedcv, 2 poscv
// outputs: out (io.l), and io.r; gates: none; taps: none
class RoundTape final : public PlugState
{
    static constexpr int kLen = 30 * 96000; // 30 s up to 96 kHz (above that the longest loop is shorter)
    struct Deck { int n = 0, w = 0; double a = 0, b = 0; }; // loop length, recording head, the two playing heads
    // a splice in the loop, ducked over: `depth` eases it in, and out again once `gone` (recorded over)
    struct Mark { int pos = -1; bool gone = false; double depth = 0; };
    std::array<std::vector<float>, 2> loop { std::vector<float>((size_t) kLen), std::vector<float>((size_t) kLen) };
    std::array<Mark, 32> marks {};
    Deck now, old;
    size_t nextMark = 0;
    int since = 0;
    double fade = 1, rec = 0, recEnd = -1, shift = 0;
    Glide speed, keep, drift, spread, mix;

    static double turned(double x, int n) noexcept
    {
        x = std::fmod(x, (double) n);
        if (x < 0) x += n;
        return x < n ? x : 0;
    }
    static double apart(double a, double b, int n) noexcept
    {
        const double d = std::abs(a - b);
        return std::min(d, n - d);
    }
    void splice(int pos) noexcept {
        for (Mark& m : marks)
            if (m.pos == pos) { m.gone = false; return; }
        for (Mark& m : marks)
            if (m.pos < 0) { m = { pos, false, 0 }; return; }
        marks[nextMark++ % marks.size()] = { pos, false, 0 };
    }
    bool clearOfEnd(double edge) const noexcept
    {
        return apart(turned(now.a + shift, now.n), 0, now.n) >= 2 * edge && apart(turned(now.b + shift, now.n), 0, now.n) >= 2 * edge;
    }
    double ducked(double x, int n, double edge) const noexcept
    {
        double g = 1;
        for (const Mark& m : marks)
            if (m.pos >= 0 && m.pos < n) g *= 1 - m.depth * (1 - ease(apart(x, m.pos, n) / edge));
        return g;
    }
    /** A playing head at `x`, `step` samples per sample: ducked where the tape has a jump it is about to cross. */
    std::array<double, 2> play(const Deck& d, double x, double step, double edge) const noexcept
    {
        const double seam = (1 - rec) * (1 - ease(apart(x, 0, d.n) / edge));
        const double head = rec * std::min(1.0, std::abs(step - 1) * 500) * (1 - ease(apart(x, d.w, d.n) / (edge * 0.5)));
        double g = (1 - seam) * (1 - head) * std::min(1.0, std::abs(step) * 20); // a stopped tape is silent
        g *= ducked(x, d.n, edge);
        const int i = (int) x, j = i + 1 < d.n ? i + 1 : 0;
        const double f = x - i;
        return { g * (loop[0][(size_t) i] * (1 - f) + loop[0][(size_t) j] * f),
                 g * (loop[1][(size_t) i] * (1 - f) + loop[1][(size_t) j] * f) };
    }
    void record(int w, double amount, double kept, double l, double r) noexcept
    {
        float &a = loop[0][(size_t) w], &b = loop[1][(size_t) w];
        a = (float) (a + (rail(a * kept + l) - a) * amount);
        b = (float) (b + (rail(b * kept + r) - b) * amount);
    }

public:
    explicit RoundTape(uint32_t h) : PlugState(h) {}
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        const auto& v = p.v;
        const double sr = io.grid->sr, k = rate(0.01, sr), speedK = rate(0.03, sr), edge = 0.004 * sr;
        const double punch = 1 / (0.005 * sr), swap = 1 / (0.02 * sr);
        for (int i = 0; i < io.n; ++i)
        {
            const double t = io.grid->at(io.f0 + i);
            Event e;
            while (due(t, e)) recEnd = std::max(recEnd, e.time + std::max(0.01, e.dur));
            const bool on = p.patched & 1 ? t < recEnd : v[6] > 0.5;
            rec = clamp01(rec + (on ? punch : -punch));

            const bool rest = std::abs(speed.y) < 0.05;
            const double sec = std::clamp(v[0] * (io.cv[0] ? std::exp2(3.0 * cvAt(io, 0, i)) : 1.0), 1.0, 30.0);
            const int length = std::min(kLen, (int) std::lround(sec * sr));
            if (now.n == 0) now.n = length;
            // a new length is taken up ten times a second at most, and not while a head is about to cross the seam
            else if (++since >= (int) (0.1 * sr) && fade >= 1 && length != now.n && (rest || clearOfEnd(edge)))
            {
                since = 0;
                old = now;
                splice(old.n); // past the old end lies older tape
                splice(0);
                now.n = length, now.w = old.w % length, now.a = turned(old.a, length), now.b = turned(old.b, length);
                if (now.w != old.w || now.a != old.a || now.b != old.b) fade = 0; // the heads had to move
            }

            const double sp = speed(std::clamp(v[1] + 2.0 * cvAt(io, 1, i), -2.0, 2.0), speedK);
            const double spB = sp * (1 + 0.02 * drift(v[3], k));
            // POS slides the playing heads: it scrubs there, at most four samples per sample
            const double goal = std::clamp((double) cvAt(io, 2, i), -1.0, 1.0) * now.n;
            const double moved = std::clamp((goal - shift) * speedK, -4.0, 4.0);
            shift += moved;

            const double inL = io.l[i], inR = io.r[i], wide = spread(v[4], k), m = mix(v[5], k), kept = keep(v[2], k);
            double outL = 0, outR = 0;
            const bool two = fade < 1;
            const double weight = ease(fade);
            for (int q = two ? 0 : 1; q < 2; ++q)
            {
                Deck& d = q ? now : old;
                const double gain = q ? weight : 1 - weight;
                const auto a = play(d, turned(d.a + shift, d.n), sp + moved, edge);
                const auto b = play(d, turned(d.b + shift, d.n), spB + moved, edge);
                const double mid = (a[0] + a[1] + b[0] + b[1]) * 0.25;
                outL += gain * (mid + (a[0] - mid) * wide);
                outR += gain * (mid + (b[1] - mid) * wide);
            }
            if (rec > 0)
            {
                // what is kept is ducked at the splices, so that recording over them takes them out of the tape
                const auto put = [&](const Deck& d, double amount) { record(d.w, amount, kept * ducked(d.w, d.n, edge), inL, inR); };
                if (two && old.w != now.w) put(old, rec * (1 - weight)), put(now, rec * weight);
                else put(now, rec);
            }
            for (int q = two ? 0 : 1; q < 2; ++q)
            {
                Deck& d = q ? now : old;
                d.a = turned(d.a + sp, d.n), d.b = turned(d.b + spB, d.n);
                d.w = d.w + 1 < d.n ? d.w + 1 : 0;
            }
            // a loop that gets longer again meets older tape where the head last turned round
            if (rec > 0 && now.w == 0) splice(now.n);
            for (Mark& mk : marks)
            {
                if (mk.pos < 0) continue;
                if (rec >= 1 && mk.pos < now.n && now.w == (mk.pos + (int) edge) % now.n) mk.gone = true;
                mk.depth = clamp01(mk.depth + (mk.gone ? -1 : 1) / edge);
                if (mk.gone && mk.depth <= 0) mk.pos = -1;
            }
            fade = std::min(1.0, fade + swap);
            io.l[i] = (float) (inL + (outL - inL) * m);
            io.r[i] = (float) (inR + (outR - inR) * m);
        }
    }
};

// ---------------- STUMBLE: slices that trip over themselves ----------------
// v: repeat, slice (index into 0.5|1|2|4 pulses), reverse, speed, mix
// events: 0 clk (clock: dur = time to the next pulse)
// cv: none
// outputs: out (io.l); gates: none; taps: none
class Stumble final : public PlugState
{
    static constexpr int kLen = 1 << 20;
    /** What is heard: the input itself, or a stretch of tape that ends at `end`. */
    struct Voice { bool live = true, rev = false; int end = 0, len = 0; double pos = 0; };
    std::vector<float> tape = std::vector<float>((size_t) kLen);
    Voice now, old;
    int w = 0, have = 0, count = 0, taken = 0, left = 0;
    double half = -1, halfLen = 0, fade = 1;
    Glide speed, mix;

    double hear(Voice& v, double in, double step, double edge) const noexcept
    {
        if (v.live) return in;
        const double q = std::fmod(v.pos, (double) v.len), at = v.rev ? v.len - 1 - q : q; // faster than 1: round again
        v.pos += step;
        const double r = v.end - v.len + std::max(0.0, at) + kLen;
        const int i = (int) r;
        const double f = r - i, y = tape[(size_t) (i & (kLen - 1))] * (1 - f) + tape[(size_t) ((i + 1) & (kLen - 1))] * f;
        return y * ease(std::min(q, v.len - q) / edge);
    }
    void change(const Voice& next) noexcept
    {
        if (now.live && next.live) return;
        old = now, now = next, fade = 0;
    }
    /** A slice of `sec` begins: go on live, or play the last live slice again. */
    void slice(const PlugParams& p, double sec, double sr) noexcept
    {
        const double a = unit(), b = unit(); // always two draws: the knobs do not shift the pattern
        const bool again = a < p.v[0], back = b < p.v[2];
        const int len = std::clamp((int) std::lround(sec * sr), 64, kLen - 4096);
        left = len + len / 2; // no next slice by then: the clock has gone
        if (now.live) taken = std::min(len, have); // the slice that has just been recorded
        if ((again || back) && taken >= std::min(len, 64) && taken > 0) change({ false, back, w, taken, 0 });
        else change({});
    }

protected:
    void onStart(double) noexcept override { count = 0, half = -1; }
    void onStop() noexcept override { half = -1, left = 1; }

public:
    explicit Stumble(uint32_t h) : PlugState(h) {}
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        static constexpr double kPulses[4] = { 0.5, 1, 2, 4 };
        const auto& v = p.v;
        const double sr = io.grid->sr, edge = 0.003 * sr, k = rate(0.01, sr);
        const double pulses = kPulses[std::clamp((int) std::lround(v[1]), 0, 3)];
        for (int i = 0; i < io.n; ++i)
        {
            const double t = io.grid->at(io.f0 + i);
            Event e;
            while (due(t, e))
            {
                half = -1;
                if (pulses < 1) halfLen = e.dur * 0.5, half = e.time + halfLen, slice(p, halfLen, sr);
                else if (count % (int) pulses == 0) slice(p, e.dur * pulses, sr);
                count = (count + 1) % 4;
            }
            if (half >= 0 && t >= half) half = -1, slice(p, halfLen, sr);
            if (left > 0 && --left == 0) change({});

            const double in = io.l[i], step = speed(std::clamp((double) v[3], 0.25, 2.0), k);
            if (now.live) // the tape holds still while a slice is being repeated
            {
                tape[(size_t) w] = (float) in;
                w = (w + 1) & (kLen - 1);
                have = std::min(have + 1, kLen - 4096);
            }
            double y = hear(now, in, step, edge);
            if (fade < 1)
            {
                fade = std::min(1.0, fade + 1 / edge);
                const double before = hear(old, in, step, edge);
                y = before + (y - before) * ease(fade);
            }
            io.l[i] = (float) (in + (y - in) * mix(v[4], k));
        }
    }
};

// ---------------- SEND STEPS: a sequencer that opens sends ----------------
// v: s1..s16 (0 off, 1..4 = fx1..fx4) in v[0..15], length v[16], hold v[17], smooth v[18] (ms), dry v[19]
// events: 0 clk (clock: dur = time to the next pulse), 1 rst
// cv: none
// outputs: out (io.l); gates: none; taps: 0 fx1, 1 fx2, 2 fx3, 3 fx4
class SendSteps final : public PlugState
{
    int step = -1, send = 0;
    double until = -1, last = 0, resetAt = -1e9;
    std::array<double, 4> open {};
    Glide dry;

    void strike(const PlugParams& p, double t) noexcept
    {
        send = std::clamp((int) std::lround(p.v[(size_t) step]), 0, 4);
        until = t + std::clamp((double) p.v[17], 0.1, 1.0) * last;
    }

protected:
    void onStart(double) noexcept override { step = -1, send = 0, until = -1, resetAt = -1e9; }
    void onStop() noexcept override { until = -1; }

public:
    explicit SendSteps(uint32_t h) : PlugState(h) {}
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        const auto& v = p.v;
        const double sr = io.grid->sr, k = rate(0.01, sr);
        const double move = 1 / (std::clamp((double) v[18], 2.0, 50.0) * 0.001 * sr);
        const int length = std::clamp((int) std::lround(v[16]), 1, 16);
        for (int i = 0; i < io.n; ++i)
        {
            const double t = io.grid->at(io.f0 + i);
            Event e;
            bool clk = false, rst = false;
            while (due(t, e))
            {
                if (e.port == 0) clk = true, last = e.dur;
                else rst = true;
            }
            // CLK and RST at one instant: step 1, once. A CLK just behind a RST is the same instant.
            if (rst) step = 0, resetAt = t;
            else if (clk && (step < 0 || t - resetAt > 0.003)) step = step < 0 ? 0 : (step + 1) % length;
            if (clk || rst)
            {
                if (last > 0) strike(p, t);
                else step = -1; // RST before the first clock: the first clock plays step 1
            }

            const double in = io.l[i];
            for (int f = 0; f < 4; ++f)
            {
                double& g = open[(size_t) f];
                g = clamp01(g + (send == f + 1 && t < until ? move : -move));
                taps[(size_t) f][(size_t) i] = (float) (in * ease(g));
            }
            io.l[i] = (float) (in * dry(clamp01(v[19]), k));
        }
    }
};
} // namespace

std::shared_ptr<PlugState> makePitchDust(uint32_t h) { return std::make_shared<PitchDust>(h); }
std::shared_ptr<PlugState> makeWarmWash(uint32_t h) { return std::make_shared<WarmWash>(h); }
std::shared_ptr<PlugState> makeRoundTape(uint32_t h) { return std::make_shared<RoundTape>(h); }
std::shared_ptr<PlugState> makeStumble(uint32_t h) { return std::make_shared<Stumble>(h); }
std::shared_ptr<PlugState> makeSendSteps(uint32_t h) { return std::make_shared<SendSteps>(h); }
} // namespace phase
