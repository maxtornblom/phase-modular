// Plug modules (Plug.h): modulators: Funnel, Gate Rule, Four Hills, Stage Path (rendered with the LFOs).
#include "Plug.h"
#include "PlugDsp.h"

namespace phase
{
using namespace plugdsp;

namespace
{
// ---------------- FUNNEL: three note lines into one ----------------
// v: pick (last|first|low|high|add), gap (ms), glide (s)
// events: 0 note, 1 note2, 2 note3
// cv: none
// outputs: out (io.l); gates: 0 nout, 1 hit; taps: none
class Funnel final : public PlugState
{
    struct Line { double midi = 60, vel = 0, at = 0, end = -1e300; uint64_t serial = 0; } line[3];
    uint64_t count = 0, serial = 0; // serial: the note heard now (0: silence)
    double midi = 60, from = 0, x = 1, y = 0;
    int64_t next = INT64_MIN / 2; // no hit before this frame
    bool pending = false, sounded = false;
    std::array<float, kPlugBlock> melody {}; // the note heard, 0 = none

    void clear() noexcept
    {
        for (Line& q : line) q.end = -1e300;
        serial = 0, pending = false, next = INT64_MIN / 2;
    }

public:
    using PlugState::PlugState;
    void onStart(double) noexcept override { clear(); }
    void onStop() noexcept override { clear(); }
    const float* shown() const noexcept override { return melody.data(); }
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        const int pick = (int) p.v[0];
        const double sr = io.grid->sr, gap = std::clamp((double) p.v[1], 0.0, 20.0) / 1000, glide = std::max(0.0, (double) p.v[2]);
        for (int i = 0; i < io.n; ++i)
        {
            const int64_t f = io.f0 + i;
            const double t = io.grid->at(f);
            Event e;
            while (due(t, e)) line[e.port] = { e.midi, e.vel, e.time, e.time + std::max(0.001, e.dur), ++count };

            auto on = [&](int k) { return t < line[k].end - 1e-9; };
            int c = -1;
            double m = 0;
            if (pick == 4) // add: the first line, moved by what the other two hold
            {
                if (on(0))
                {
                    c = 0, m = line[0].midi;
                    for (int k = 1; k < 3; ++k)
                        if (on(k)) m += line[k].midi - 60;
                }
            }
            else
                for (int k = 0; k < 3; ++k)
                {
                    if (!on(k)) continue;
                    const Line& q = line[k];
                    if (c < 0 || (pick == 0 ? q.serial > line[c].serial : pick == 1 ? q.serial < line[c].serial : pick == 2 ? q.midi < m : q.midi > m)) c = k, m = q.midi;
                }

            if (c < 0) serial = 0, pending = false;
            else if (line[c].serial != serial || m != midi)
            {
                serial = line[c].serial, pending = true;
                if (m != midi || !sounded) from = sounded ? y : (m - 60) / 12, x = 0;
                midi = m, sounded = true;
            }
            const bool begins = pending && glide <= 0; // (a sample of nothing before it: the display shows two notes, not one)
            if (pending && f >= next)
            {
                const double left = line[c].end - t;
                pending = false;
                if (left >= 0.002 || t - line[c].at < 0.002) // (too little left of a held note: no hit)
                {
                    const double note = std::clamp(midi, 0.0, 127.0), dur = std::max(0.001, left - gap);
                    gateOut(0, f, note, line[c].vel, dur);
                    gateOut(1, f, note, line[c].vel, dur);
                    next = f + std::max<int64_t>(32, std::llround(gap * sr));
                }
            }
            if (sounded)
            {
                x = glide > 0 ? std::min(1.0, x + 1 / (glide * sr)) : 1;
                y = from + ((midi - 60) / 12 - from) * x;
            }
            io.l[i] = (float) y;
            melody[(size_t) i] = c >= 0 && !begins ? (float) std::clamp(60 + 12 * y, 1.0, 127.0) : 0.0f;
        }
    }
};

// ---------------- GATE RULE: logic on two gates ----------------
// v: rule (both|any|one|notboth|none|same), hold (s), depth
// events: 0 ga, 1 gb
// cv: none
// outputs: out (io.l); gates: 0 yes, 1 no; taps: none
class GateRule final : public PlugState
{
    double until[2] { -1e300, -1e300 };
    bool seen = false, was = false;

    static bool rule(int r, bool a, bool b) noexcept
    {
        switch (r)
        {
            case 0: return a && b;
            case 1: return a || b;
            case 2: return a != b;
            case 3: return !(a && b);
            case 4: return !a && !b;
            default: return a == b;
        }
    }
    bool at(int r, double t) const noexcept { return rule(r, t < until[0] - 1e-9, t < until[1] - 1e-9); }
    void clear() noexcept { until[0] = until[1] = -1e300, seen = was = false; }

public:
    using PlugState::PlugState;
    void onStart(double) noexcept override { clear(); }
    void onStop() noexcept override { clear(); }
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        const int r = (int) p.v[0];
        const double hold = std::max(0.0, (double) p.v[1]);
        for (int i = 0; i < io.n; ++i)
        {
            const double t = io.grid->at(io.f0 + i);
            Event e;
            while (due(t, e)) until[e.port] = std::max(until[e.port], e.time + std::max(0.001, e.dur)), seen = true;
            const bool now = seen && at(r, t);
            io.l[i] = now ? p.v[2] : 0.0f;
            if (now == was) continue;
            was = now;
            // how long it stays so, as far as the gates are known: the next end that changes the answer
            double len = hold;
            if (len <= 0)
            {
                len = 1e300;
                for (const double end : until)
                    if (end > t + 1e-9 && at(r, end) != now) len = std::min(len, end - t);
                if (len >= 1e300) len = 0.05; // nothing will change it by itself
            }
            gateOut(now ? 0 : 1, io.f0 + i, 60, 1, std::max(0.001, len));
        }
    }
};

// ---------------- FOUR HILLS: four related slopes ----------------
// v: run (once|cycle|held), family (level|phase|ratio|gates), hrate, lean, bend, soft, apart, depth
// events: 0 trig, 1 voct
// cv: 0 leancv, 1 bendcv, 2 softcv, 3 apartcv
// outputs: out (io.l); gates: none; taps: 0 b, 1 c, 2 d
class FourHills final : public PlugState
{
    static constexpr double kIdle = 1e9;
    double q[4] { kIdle, kIdle, kIdle, kIdle }, z[4] {}; // phase and low-pass state of each hill
    double midi = 60, until = -1e300, from = -1e300;     // from: CYCLE waits for the first step
    bool begun = false;

public:
    using PlugState::PlugState;
    void onStart(double at) noexcept override
    {
        for (int k = 0; k < 4; ++k) q[k] = kIdle, z[k] = 0;
        until = -1e300, from = at - 1e-9, begun = false;
    }
    void onStop() noexcept override { until = -1e300; }
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        const auto& v = p.v;
        const int run = (int) v[0], family = (int) v[1];
        const double sr = io.grid->sr, hrate = std::clamp((double) v[2], 0.02, 2000.0);
        float* out[4] = { io.l, taps[0].data(), taps[1].data(), taps[2].data() };
        for (int i = 0; i < io.n; ++i)
        {
            const double t = io.grid->at(io.f0 + i);
            Event e;
            while (due(t, e))
            {
                if (e.port == 1) midi = e.midi;
                else
                {
                    std::fill_n(q, 4, 0.0);
                    until = e.time + e.dur, begun = true;
                }
            }
            if (run == 1 && t < from)
            {
                for (float* o : out) o[i] = 0;
                continue;
            }
            if (run == 1 && !begun) std::fill_n(q, 4, 0.0), begun = true;

            const double lean = clamp01(v[3] + cvAt(io, 0, i)), bend = clamp01(v[4] + cvAt(io, 1, i));
            const double soft = clamp01(v[5] + cvAt(io, 2, i)), apart = clamp01(v[6] + cvAt(io, 3, i));
            const double peak = 0.01 + 0.98 * lean, curve = std::exp2((0.5 - bend) * 4);
            const double inc = std::min(0.45, hrate * std::exp2((midi - 60) / 12) / sr);
            for (int k = 0; k < 4; ++k)
            {
                const double off = family == 1 ? k * apart / 4 : 0, step = std::min(0.45, family == 2 ? inc * (1 + k * apart) : inc);
                double ph = q[k] - off;
                if (run == 1) ph = wrap(ph);
                double h = 0;
                if (ph >= 0 && ph < 1) h = std::pow(std::max(0.0, ph < peak ? ph / peak : (1 - ph) / (1 - peak)), curve);
                if (soft < 0.5) z[k] += step / (step + 0.4 * (0.5 - soft)) * (h - z[k]); // SOFT left: low-pass, as long as the cycle
                else
                {
                    const double fold = (soft - 0.5) * 2; // SOFT right: folded back through a sine
                    h += std::min(1.0, 2 * fold) * (0.5 - 0.5 * std::cos(std::numbers::pi * (1 + 4 * fold) * h) - h);
                    z[k] = h;
                }
                double y = z[k];
                if (family == 0) y *= 1 - apart * k / 4;
                else if (family == 3) y = y > 0.5 + (k - 1.5) * 0.3 * apart ? 1 : 0;
                out[k][i] = (float) (y * v[7]);

                if (run == 1) q[k] = wrap(q[k] + step);
                else if (run == 2 && t < until && ph <= peak + 1e-12 && ph + step >= peak) q[k] = off + peak; // HELD: wait at the top
                else if (ph < 1) q[k] += step;
            }
        }
    }
};

// ---------------- STAGE PATH: an envelope of up to four stages ----------------
// v: count, loopat, then kind (ramp|step|hold), amt, curve for stage 1 (v[2..4]), 2 (v[5..7]), 3 (v[8..10]), 4 (v[11..13]); depth is v[14]
// events: 0 trig
// cv: 0 amt1cv, 1 amt2cv, 2 amt3cv, 3 amt4cv
// outputs: out (io.l); gates: 0 eoc; taps: 0 place, 1 stageout
class StagePath final : public PlugState
{
    int stage = -1;                            // -1: not running
    double el = 0, start = 0, level = 0;       // seconds in the stage, the level it began at, the level now
    double gateEnd = -1e300, from = -1e300;    // from: running by itself waits for the first step
    double part = 0, which = 0; // PLACE: how far this stage has come; STAGE: which one, a quarter each

    void clear() noexcept { stage = -1, el = start = level = part = which = 0, gateEnd = -1e300; }

public:
    using PlugState::PlugState;
    void onStart(double at) noexcept override { clear(), from = at - 1e-9; }
    void onStop() noexcept override { stage = -1, gateEnd = -1e300; }
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        const auto& v = p.v;
        const double sr = io.grid->sr;
        const int count = std::clamp((int) std::lround(v[0]), 1, 4), loop = std::clamp((int) std::lround(v[1]), 0, count);
        const bool self = loop > 0 && !(p.patched & 1u);
        for (int i = 0; i < io.n; ++i)
        {
            const double t = io.grid->at(io.f0 + i);
            Event e;
            while (due(t, e)) stage = 0, el = 0, start = level, gateEnd = e.time + e.dur;
            if (stage < 0 && self && t >= from) stage = 0, el = 0, start = level;
            if (stage >= 0)
            {
                stage = std::min(stage, count - 1);
                const int s = stage, kind = (int) v[(size_t) (2 + 3 * s)];
                auto amt = [&](int k) { return clamp01(v[(size_t) (3 + 3 * k)] + cvAt(io, k, i)); };
                const double a = amt(s), curve = clamp01(v[(size_t) (4 + 3 * s)]);
                el += 1 / sr;
                double len = 0;
                bool done = false;
                if (kind == 0) // ramp: AMT is its time, it ends where the next stage sits
                {
                    len = 0.001 * std::pow(10.0, 4 * a);
                    const double to = s + 1 < count && (int) v[(size_t) (5 + 3 * s)] != 0 ? amt(s + 1) : s + 1 == count ? 0.0 : 1.0;
                    part = std::min(1.0, el / len);
                    level = start + (to - start) * std::pow(part, std::exp2((curve - 0.5) * 4));
                    done = el >= len;
                }
                else if (kind == 1) // step: glide to AMT, then stay for as long as the gate does
                {
                    const double glide = 2 * curve * curve * curve;
                    len = std::max(glide, self ? 0.01 : 0.001);
                    part = std::min(1.0, el / len);
                    level = start + (a - start) * (glide > 0 ? std::min(1.0, el / glide) : 1.0);
                    done = el >= len && !(t < gateEnd);
                    if (done) el = len; // (the wait is not carried on)
                }
                else // hold: AMT is the level, CURVE the length
                {
                    len = 0.001 * std::pow(10.0, 4 * curve);
                    part = std::min(1.0, el / len);
                    level = a;
                    done = el >= len;
                }
                which = (s + 1) * 0.25;
                if (done)
                {
                    el = std::max(0.0, el - len), start = level;
                    if (s + 1 < count) ++stage;
                    else
                    {
                        gateOut(0, io.f0 + i, 60, 1, 0.01); // EOC
                        stage = loop > 0 ? loop - 1 : -1;
                    }
                }
            }
            io.l[i] = (float) (level * v[14]);
            taps[0][(size_t) i] = (float) part;
            taps[1][(size_t) i] = (float) which;
        }
    }
};
} // namespace

std::shared_ptr<PlugState> makeFunnel(uint32_t h) { return std::make_shared<Funnel>(h); }
std::shared_ptr<PlugState> makeGateRule(uint32_t h) { return std::make_shared<GateRule>(h); }
std::shared_ptr<PlugState> makeFourHills(uint32_t h) { return std::make_shared<FourHills>(h); }
std::shared_ptr<PlugState> makeStagePath(uint32_t h) { return std::make_shared<StagePath>(h); }
} // namespace phase
