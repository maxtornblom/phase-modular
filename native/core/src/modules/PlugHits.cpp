// Plug modules (Plug.h): Howl, Chime Box (mono) and Three Moons (modulation).
#include "Plug.h"
#include "PlugDsp.h"

namespace phase
{
using namespace plugdsp;

namespace
{
inline double softClip(double x) noexcept // untouched up to 0.6, never past 1
{
    const double m = std::fabs(x);
    return m <= 0.6 ? x : std::copysign(0.6 + 0.4 * std::tanh((m - 0.6) / 0.4), x);
}
inline double fastTanh(double x) noexcept
{
    x = std::clamp(x, -3.0, 3.0);
    return x * (27 + x * x) / (27 + 9 * x * x);
}
inline double saw(double ph, double inc) noexcept { return 2 * ph - 1 - blep(ph, std::max(1e-9, std::fabs(inc))); }

// ---------------- HOWL: five saws through a filter that screams ----------------
// v: tune, detune, fmamt, ring, ratio, cutoff (Hz), res, drive, fenv, decay (s), dive, thru (0/1)
// events: 0 note, 1 gate, 2 acc
// cv: 0 cutcv
// outputs: out (io.l); gates: none; taps: none
class Howl final : public PlugState
{
    static constexpr int kSaws = 5;
    Pitch note { 48, false };
    std::array<double, kSaws> ph {};
    double mph = 0, pole[4] {}, last = 0, G = 0;
    double amp = 0, env = 0, shown = 0, dive = 0, strength = 1; // strength: 1, more on an accented hit
    double until = -1e300, accUntil = -1e300;
    bool fresh = true;

    void onStop() noexcept override { until = accUntil = -1e300; }

public:
    explicit Howl(uint32_t h) : PlugState(h)
    {
        for (auto& x : ph) x = unit();
    }
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        static constexpr double kSpread[kSaws] = { -1, -0.58, 0, 0.55, 0.97 }, kLevel[kSaws] = { 0.75, 0.88, 1, 0.88, 0.75 };
        const auto& v = p.v;
        const double sr = io.grid->sr;
        const bool noteCable = p.patched & 1, gateCable = p.patched & 2;
        std::array<double, kSaws> fan {};
        for (int k = 0; k < kSaws; ++k) fan[(size_t) k] = std::exp2(kSpread[k] * 45 * std::pow(clamp01(v[1]), 1.6) / 1200);
        const double fm = clamp01(v[2]), ring = clamp01(v[3]), ratio = std::clamp((double) v[4], 0.25, 8.0);
        const double res = clamp01(v[6]), drive = clamp01(v[7]), fenv = clamp01(v[8]), decay = std::clamp((double) v[9], 0.03, 6.0);
        const bool thru = v[11] > 0.5;
        const double bend = 2 * fm * 0.693, level = 1 / (1 + bend * bend / 4 + std::pow(bend, 4) / 64); // keeps exponential FM in tune
        const double up = 1 - std::exp(-1 / (0.0015 * sr)), down = 1 - std::exp(-1 / (0.012 * sr)), soften = 1 - std::exp(-1 / (0.001 * sr));
        const double envK = std::exp(-3 / (decay * sr)), diveK = std::exp(-1 / ((0.04 + 0.08 * std::min(1.0, decay)) * sr));
        const double gain = 1 + 10 * drive * drive;
        for (int i = 0; i < io.n; ++i)
        {
            const int64_t f = io.f0 + i;
            const double t = io.grid->at(f);
            bool renew = fresh || f % 8 == 0, hit = false;
            Event e;
            while (due(t, e))
            {
                if (e.port == 0) note = { e.midi, true }, hit |= ! gateCable;
                else if (e.port == 1) until = std::max(until, e.time + std::max(0.005, e.dur)), hit = true;
                else accUntil = std::max(accUntil, e.time + std::max(0.005, e.dur));
            }
            if (hit) env = 1, dive = 1, strength = t < accUntil ? 1.6 : 1, renew = true;
            const bool on = gateCable ? t < until : (! noteCable || note.started);
            amp += ((on ? 1.0 : 0.0) - amp) * (on ? up : down);
            if (! on && amp < 1e-5) amp = 0;
            env *= envK, dive *= diveK;
            shown += (env - shown) * soften;
            const double accent = strength - 1;
            const double k = 4.5 * res + 0.3 * accent * res;
            if (renew)
            {
                fresh = false;
                const double oct = 5 * fenv * strength * shown + 4 * cvAt(io, 0, i);
                const double fc = std::clamp(v[5] * std::exp2(oct), 30.0, std::min(16000.0, sr * 0.4));
                const double g = std::tan(std::numbers::pi * fc / (2 * sr)); // the filter runs twice per sample
                G = g / (1 + g);
            }
            const double inc = std::min(0.2, hz(note.midi + v[0] + 12 * v[10] * dive) / sr);
            const double m = std::sin(kTau * mph);
            mph = wrap(mph + std::min(0.45, inc * ratio));
            const double push = fm <= 0 ? 1.0 : thru ? 1 + 4 * fm * m : std::exp2(2 * fm * m) * level;
            double sum = 0;
            for (int s = 0; s < kSaws; ++s)
            {
                const double d = std::clamp(inc * fan[(size_t) s] * push, -0.45, 0.45);
                sum += kLevel[s] * saw(ph[(size_t) s], d);
                ph[(size_t) s] = wrap(ph[(size_t) s] + d);
            }
            sum /= 2.6;
            sum += (sum * m * 1.7 - sum) * ring;
            // a four pole ladder: the saturated input bounds every stage, however hard the feedback
            const double x = sum * gain * (1 + 0.45 * k), G4 = G * G * G * G;
            double y = 0;
            for (double in : { 0.5 * (last + x), x })
            {
                const double S = (1 - G) * (G * G * G * pole[0] + G * G * pole[1] + G * pole[2] + pole[3]);
                double u = fastTanh((in - k * S) / (1 + k * G4));
                for (double& z : pole)
                {
                    const double d = (u - z) * G;
                    u = d + z;
                    z = u + d;
                }
                y += 0.5 * u;
            }
            last = x;
            io.l[i] = (float) softClip(0.34 * y * amp * (1 + 0.75 * accent));
        }
    }
};

// ---------------- CHIME BOX: struck and bowed bodies ----------------
// v: model (bars|sympathy|string|fm|chord|strung|ensemble), poly (index into 1|2|4), coarse, struct, bright, damp, pos, fmamt, fx
// events: 0 strum, 1 note
// cv: 0 fmcv, 1 structcv, 2 brightcv, 3 dampcv, 4 poscv
// outputs: out (io.l); gates: none; taps: 0 aux
enum Model { kBars, kSympathy, kString, kFm, kChord, kStrung, kEnsemble };
constexpr int kVoices = 4, kStrings = 4, kModes = 10, kLine = 8192, kVerb = 8192;

/** A plucked string: a delay loop with a low-pass (damping) and an all-pass (stiffness) whose delays are taken off the
 *  loop length, so the note stays in tune. */
struct Wire
{
    std::array<float, kLine> buf {};
    int w = 0;
    double len = 100, a = 0, c = 0, g = 0, lp = 0, x1 = 0, y1 = 0;

    void clear() noexcept { buf.fill(0), lp = x1 = y1 = 0; }
    void tune(double f, double sr, double t60, double damping, double stiff) noexcept
    {
        const double period = std::clamp(sr / f, 8.0, kLine - 8.0), om = kTau / period;
        const auto allpassDelay = [om](double k) { return -(std::atan2(-std::sin(om), k + std::cos(om)) - std::atan2(-k * std::sin(om), 1 + k * std::cos(om))) / om; };
        a = damping, c = stiff;
        const double low = std::atan2(a * std::sin(om), 1 - a * std::cos(om)) / om;
        if (period - low - allpassDelay(c) < 3) c = 0;
        len = std::max(2.0, period - low - allpassDelay(c));
        const double mag = (1 - a) / std::sqrt(1 - 2 * a * std::cos(om) + a * a);
        g = std::min(0.99993, std::pow(0.001, period / (sr * t60)) / mag);
    }
    double read(double back) const noexcept // `back` samples ago (2 or more), cubic
    {
        const int n = (int) back;
        const double d = back - n;
        const auto at = [this](int k) { return (double) buf[(size_t) ((w - k) & (kLine - 1))]; };
        const double y0 = at(n - 1), y = at(n), y2 = at(n + 1), y3 = at(n + 2);
        return y + d * (0.5 * (y2 - y0) + d * (y0 - 2.5 * y + 2 * y2 - 0.5 * y3 + d * (0.5 * (y3 - y0) + 1.5 * (y - y2))));
    }
    double step(double in) noexcept
    {
        const double out = read(len);
        lp = out + a * (lp - out);
        const double y = c * (lp - y1) + x1;
        x1 = lp, y1 = y;
        buf[(size_t) w] = (float) (in + g * y);
        w = (w + 1) & (kLine - 1);
        return out;
    }
};

class ChimeBox final : public PlugState
{
    struct Voice
    {
        std::array<Wire, kStrings> wire;
        std::array<float, kLine> burst {};
        std::array<double, kModes> re {}, im {}, cs {}, sn {}, part {};
        double midi = 48, vel = 1, next = 48, nextVel = 1, nextDur = 0;
        double fade = 1, env = 0, rise = 0, decay = 0, idx = 0, idxK = 0, peak = 0;
        double ph[3] {}, inc[3] {}, lp[2] {}, cut = 1, attack = 1, release = 0, ratio = 1, index = 0, feed = 0, fb = 0, hold = -1e300;
        int burstLen = 0, burstAt = 0, pulse = 1, pulseLen = 1, age = 0; // no mallet until a strike
        int64_t stamp = 0;
        bool active = false, stealing = false;
    };
    std::array<Voice, kVoices> voice {};
    std::array<float, kLine> chorus {};
    std::array<std::array<float, kVerb>, 4> comb {};
    std::array<double, 4> combLp {};
    int cw = 0, verbW = 0, cur = 0, model = -1;
    int64_t strikes = 0;
    double note = 48, follow = 0, slow = 0, quiet = 0, master = 1, lfo = 0, sweepLp = 0, sweepBp = 0, inLp = 0;
    bool fresh = true;

    struct Ctl { double coarse, fm, structure, bright, damp, pos; };

    void silence(Voice& v) noexcept
    {
        for (auto& w : v.wire) w.clear();
        v.re.fill(0), v.im.fill(0);
        v.env = v.rise = v.idx = v.lp[0] = v.lp[1] = v.fb = v.peak = 0;
        v.burstLen = v.burstAt = 0, v.pulse = v.pulseLen;
    }

    /** Pitch and timbre of one voice from the knobs: called at a strike and every 32 frames. */
    void tune(Voice& v, const Ctl& c, double sr) noexcept
    {
        const double f = std::clamp(hz(v.midi + c.coarse + c.fm), 20.0, std::min(4200.0, sr / 12));
        const double t60 = 7 * std::pow(0.02, c.damp);
        switch (model)
        {
            case kBars:
            {
                static constexpr double kShape[3][kModes] = {
                    { 1, 3.99, 9.6, 16.3, 24.2, 33.5, 44, 56, 69, 84 },                  // tuned wooden bar
                    { 1, 2.756, 5.404, 8.933, 13.344, 18.64, 24.81, 31.87, 39.8, 48.6 }, // steel bar
                    { 1, 2.0, 2.99, 4.17, 5.43, 6.8, 8.21, 10.4, 12.6, 15.1 },           // bell
                };
                const double m = c.structure * 2;
                const int s = std::min(1, (int) m);
                for (int k = 0; k < kModes; ++k)
                {
                    const double r = kShape[s][k] + (kShape[s + 1][k] - kShape[s][k]) * (m - s);
                    const double om = kTau * f * r / sr;
                    const double life = std::max(0.02, t60 / (1 + (r - 1) * (0.7 - 0.66 * c.bright)));
                    const double keep = std::pow(0.001, 1 / (life * sr));
                    const double hit = k == 0 ? 1.0 : 1.3 * std::sin((k + 1) * std::numbers::pi * (0.07 + 0.41 * c.pos)) * std::pow(r, -(1.1 - c.bright));
                    v.part[(size_t) k] = om < 2.8 ? hit : 0.0;
                    v.cs[(size_t) k] = om < 2.8 ? keep * std::cos(om) : 0.0;
                    v.sn[(size_t) k] = om < 2.8 ? keep * std::sin(om) : 0.0;
                }
                break;
            }
            case kSympathy:
            case kString:
            case kChord:
            case kStrung:
            {
                const double damping = 0.02 + 0.75 * (1 - c.bright) * (1 - c.bright);
                if (model == kString) v.wire[0].tune(f, sr, t60, damping, -0.6 * c.structure);
                else if (model == kStrung)
                {
                    const double spread = std::exp2((1 + 8 * c.structure) / 1200); // a pair, a little apart
                    v.wire[0].tune(f / spread, sr, t60, damping, -0.15);
                    v.wire[1].tune(f * spread, sr, t60, damping * 0.7, -0.15);
                    v.wire[2].tune(2 * f, sr, 0.6 * t60, damping * 0.7, -0.1);
                }
                else if (model == kChord)
                {
                    static constexpr double kChords[7][2] = { { 7, 12 }, { 5, 7 }, { 3, 7 }, { 4, 7 }, { 4, 11 }, { 3, 10 }, { 7, 16 } };
                    const auto& ch = kChords[std::min(6, (int) (c.structure * 7))];
                    for (int k = 0; k < 3; ++k) v.wire[(size_t) k].tune(f * std::exp2((k == 0 ? 0.0 : ch[k - 1]) / 12), sr, t60, damping, 0);
                }
                else
                {
                    static constexpr double kRing[5][3] = { { 0, 12, -12 }, { 7, 12, 19 }, { 5, 7, 12 }, { 3, 7, 10 }, { 4, 7, 11 } };
                    const auto& set = kRing[std::min(4, (int) (c.structure * 5))];
                    v.wire[0].tune(f, sr, 0.5 * t60, damping, 0);
                    for (int k = 0; k < 3; ++k) v.wire[(size_t) k + 1].tune(f * std::exp2((set[k] + 0.04 * (k - 1)) / 12), sr, 2 * t60, damping * 0.5, 0);
                }
                break;
            }
            case kFm:
            {
                static constexpr double kRatios[8] = { 1, 1, 2, 3, 3.5, 5, 7, 11 };
                v.ratio = kRatios[std::min(7, (int) (c.structure * 8))];
                v.inc[0] = f / sr, v.inc[1] = f * v.ratio / sr;
                v.index = 0.2 + 4 * c.bright * c.bright;
                v.feed = 1.2 * c.pos;
                v.decay = std::pow(0.001, 1 / (t60 * sr)), v.idxK = std::pow(0.001, 1 / (0.35 * t60 * sr));
                break;
            }
            default:
            {
                const double spread = std::exp2((1 + 17 * c.structure) / 1200);
                v.inc[0] = f / spread / sr, v.inc[1] = f * spread / sr, v.inc[2] = 2 * f / sr;
                v.cut = 1 - std::exp(-kTau * std::min(0.4 * sr, f * std::exp2(0.5 + 5 * c.bright)) / sr);
                v.attack = 1 - std::exp(-1 / ((0.003 + 0.5 * c.pos * c.pos) * sr));
                v.release = std::pow(0.001, 1 / (t60 * sr));
                break;
            }
        }
    }

    /** Starts the sound that voice `v` is waiting to play. */
    void pluck(Voice& v, const Ctl& c, double sr, bool own, double t) noexcept
    {
        v.midi = v.next, v.vel = v.nextVel, v.active = true, v.stealing = false, v.age = 0;
        tune(v, c, sr);
        v.hold = t + v.nextDur;
        v.env = model == kEnsemble ? v.env : 1, v.idx = 1;
        if (! own) return;
        if (model == kBars)
        {
            v.pulse = 0;
            v.pulseLen = std::max(4, (int) (sr * (0.00012 + 0.0018 * (1 - c.bright) * (1 - c.bright))));
        }
        else if (model == kSympathy || model == kString || model == kChord || model == kStrung)
        {
            // one period of filtered noise, less a copy of itself: the copy's delay is the place of the pluck
            const double period = v.wire[0].len;
            const int n = std::clamp((int) period, 8, kLine / 2), gap = std::max(1, (int) (n * (0.08 + 0.42 * c.pos)));
            const double open = 0.12 + 0.88 * c.bright;
            double z = 0, z2 = 0, mean = 0, power = 0;
            for (int k = 0; k < n; ++k)
            {
                z += (bi() - z) * open;
                z2 += (z - z2) * std::min(1.0, 2 * open);
                v.burst[(size_t) k] = (float) z2, mean += z2;
            }
            mean /= n;
            for (int k = 0; k < n; ++k)
            {
                v.burst[(size_t) k] -= (float) mean;
                power += v.burst[(size_t) k] * v.burst[(size_t) k];
            }
            const float scale = (float) (0.32 * v.vel / std::sqrt(power / n + 1e-12));
            v.burstLen = n + gap;
            for (int k = v.burstLen; --k >= 0;)
                v.burst[(size_t) k] = scale * ((k < n ? v.burst[(size_t) k] : 0.0f) - (k >= gap ? v.burst[(size_t) (k - gap)] : 0.0f));
            v.burstAt = 0;
        }
    }

    void strike(int poly, double vel, double dur) noexcept
    {
        int pick = -1;
        for (int k = 0; k < poly && pick < 0; ++k) // the voice that has this note already
            if (voice[(size_t) k].active && voice[(size_t) k].next == note) pick = k;
        if (pick < 0)
        {
            pick = 0;
            for (int k = 1; k < poly; ++k)
                if (voice[(size_t) k].stamp < voice[(size_t) pick].stamp) pick = k;
        }
        Voice& v = voice[(size_t) pick];
        v.stealing = v.active && v.midi != note; // another note: let the old one out quickly first
        v.next = note, v.nextVel = std::clamp(vel, 0.0, 1.5), v.nextDur = dur, v.stamp = ++strikes;
        cur = pick;
    }

public:
    explicit ChimeBox(uint32_t h) : PlugState(h) {}
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        const auto& k = p.v;
        const double sr = io.grid->sr;
        const int want = std::clamp((int) k[0], 0, 6), poly = 1 << std::clamp((int) k[1], 0, 2);
        const double fx = clamp01(k[8]);
        const bool strumCable = p.patched & 1;
        const double fadeStep = 1 / (0.003 * sr), env1 = 1 - std::exp(-1 / (0.001 * sr)), envFall = 1 - std::exp(-1 / (0.03 * sr)), env2 = 1 - std::exp(-1 / (0.05 * sr));
        const int combLen[4] = { (int) (0.0297 * std::min(sr, 192000.0)), (int) (0.0371 * std::min(sr, 192000.0)), (int) (0.0333 * std::min(sr, 192000.0)), (int) (0.0419 * std::min(sr, 192000.0)) };
        if (model < 0) model = want;
        for (int i = 0; i < io.n; ++i)
        {
            const int64_t f = io.f0 + i;
            const double t = io.grid->at(f);
            const Ctl c { std::round(k[2]), 24 * clamp01(k[7]) * cvAt(io, 0, i), clamp01(k[3] + cvAt(io, 1, i)), clamp01(k[4] + cvAt(io, 2, i)),
                          clamp01(k[5] + cvAt(io, 3, i)), clamp01(k[6] + cvAt(io, 4, i)) };
            const double in = io.wired ? std::clamp((double) io.l[i], -4.0, 4.0) : 0.0;

            bool hit = false;
            double vel = 1, dur = 0.2;
            Event e;
            while (due(t, e))
            {
                if (e.port == 0) hit = true, vel = e.vel, dur = e.dur;
                else
                {
                    note = e.midi;
                    if (! strumCable) hit = true, vel = e.vel, dur = e.dur;
                }
            }
            if (io.wired && ! strumCable) // a new hit in the incoming sound
            {
                const double m = std::fabs(in);
                follow += (m - follow) * (m > follow ? env1 : envFall);
                slow += (follow - slow) * env2;
                if (quiet > 0) quiet -= 1;
                else if (follow > 0.03 && follow > 1.8 * slow) hit = true, quiet = 0.08 * sr;
            }

            // another model: fade the old one out, then start clean
            master = std::clamp(master + (want == model ? fadeStep : -fadeStep), 0.0, 1.0);
            if (master <= 0 && want != model)
            {
                model = want;
                for (auto& v : voice) silence(v), v.active = v.stealing = false;
                for (auto& x : comb) x.fill(0);
                combLp.fill(0), chorus.fill(0), sweepLp = sweepBp = 0;
            }
            if (hit) strike(poly, vel, std::max(0.01, dur));
            if (io.wired && ! voice[(size_t) cur].active) // the incoming sound always has a voice to ring
            {
                Voice& v = voice[(size_t) cur];
                v.midi = v.next = note, v.active = true, v.age = 0;
                tune(v, c, sr);
            }

            const bool renew = fresh || f % 32 == 0;
            fresh = false;
            double out = 0, aux = 0;
            for (int n = 0; n < kVoices; ++n)
            {
                Voice& v = voice[(size_t) n];
                const bool struck = hit && n == cur;
                if (! v.active)
                {
                    if (struck) pluck(v, c, sr, ! io.wired, t);
                    else continue;
                }
                else if (struck && ! v.stealing) pluck(v, c, sr, ! io.wired, t);
                if (v.stealing)
                {
                    v.fade -= fadeStep;
                    if (v.fade <= 0) silence(v), pluck(v, c, sr, ! io.wired, t), v.fade = 1;
                }
                else v.fade = std::min(1.0, v.fade + fadeStep);
                if (renew) tune(v, c, sr);

                const double ext = n == cur ? in : 0.0;
                double a = 0, b = 0;
                switch (model)
                {
                    case kBars:
                    {
                        double x = ext * 0.012;
                        if (v.pulse < v.pulseLen) x += v.vel * (1 - std::cos(kTau * (v.pulse++ + 0.5) / v.pulseLen)) / v.pulseLen;
                        for (int m = 0; m < kModes; ++m)
                        {
                            const size_t q = (size_t) m;
                            const double re = v.cs[q] * v.re[q] - v.sn[q] * v.im[q] + x * v.part[q];
                            v.im[q] = v.sn[q] * v.re[q] + v.cs[q] * v.im[q];
                            v.re[q] = re;
                            (m & 1 ? b : a) += v.im[q];
                        }
                        a *= 0.42, b *= 0.6;
                        break;
                    }
                    case kSympathy:
                    case kString:
                    case kChord:
                    case kStrung:
                    {
                        double x = v.burstAt < v.burstLen ? v.burst[(size_t) v.burstAt++] : 0.0;
                        x += ext * 0.6 * std::sqrt(1 - v.wire[0].g * v.wire[0].g);
                        if (model == kString)
                        {
                            const double s = v.wire[0].step(x);
                            const double tap = v.wire[0].read(std::max(2.0, v.wire[0].len * (0.12 + 0.36 * c.pos)));
                            a = 0.7 * s, b = 0.45 * (s - tap);
                        }
                        else if (model == kSympathy)
                        {
                            const double s = v.wire[0].step(x);
                            double ring = 0;
                            for (int m = 1; m < kStrings; ++m) ring += v.wire[(size_t) m].step(s * 0.035);
                            a = 0.6 * s + 0.2 * ring, b = 0.5 * ring;
                        }
                        else if (model == kChord)
                        {
                            const double s0 = v.wire[0].step(x), s1 = v.wire[1].step(x), s2 = v.wire[2].step(x);
                            a = 0.45 * s0 + 0.3 * s1, b = 0.45 * s2 + 0.3 * s1;
                        }
                        else
                        {
                            const double s0 = v.wire[0].step(x), s1 = v.wire[1].step(x), s2 = v.wire[2].step(x);
                            a = 0.3 * s0 + 0.26 * s1 + 0.24 * s2, b = 0.42 * s1 - 0.24 * s2;
                        }
                        break;
                    }
                    case kFm:
                    {
                        v.env *= v.decay, v.idx *= v.idxK;
                        v.rise = std::min(1.0, v.rise + fadeStep);
                        const double m = std::sin(kTau * v.ph[1] + v.feed * v.fb);
                        v.fb = m;
                        const double depth = v.index * (0.25 + 0.75 * v.idx) + 2 * ext;
                        const double level = std::max(v.env * v.rise * v.vel, std::min(1.0, io.wired && n == cur ? follow + std::fabs(ext) : 0.0));
                        a = 0.36 * level * std::sin(kTau * v.ph[0] + depth * m);
                        b = 0.3 * level * std::sin(2 * kTau * v.ph[0] - 0.6 * depth * m);
                        v.ph[0] = wrap(v.ph[0] + v.inc[0]), v.ph[1] = wrap(v.ph[1] + v.inc[1]);
                        break;
                    }
                    default:
                    {
                        const bool held = t < v.hold;
                        if (held) v.env += (v.vel - v.env) * v.attack;
                        else v.env *= v.release;
                        const double one = saw(v.ph[0], v.inc[0]), two = saw(v.ph[1], v.inc[1]), oct = saw(v.ph[2], v.inc[2]);
                        for (int m = 0; m < 3; ++m) v.ph[m] = wrap(v.ph[m] + v.inc[m]);
                        v.lp[0] += (one + two + 0.4 * oct - v.lp[0]) * v.cut;
                        v.lp[1] += (v.lp[0] - v.lp[1]) * v.cut;
                        a = 0.22 * v.env * v.lp[1] + 0.4 * ext;
                        break;
                    }
                }
                a *= v.fade, b *= v.fade;
                out += a, aux += b;
                v.peak = std::max(v.peak, std::fabs(a) + std::fabs(b) + (model == kEnsemble ? v.env : 0.0));
                ++v.age;
                if (renew)
                {
                    if (v.peak < 3e-5 && v.age > (int) (0.1 * sr) && ! (io.wired && n == cur) && ! v.stealing) silence(v), v.active = false;
                    v.peak = 0;
                }
            }

            if (model == kEnsemble) // three voices of chorus; past the middle a slowly sweeping filter joins
            {
                chorus[(size_t) cw] = (float) out;
                lfo = wrap(lfo + 0.63 / sr);
                const auto tap = [this, sr](double phase) {
                    const double back = sr * (0.009 + 0.0009 * std::sin(kTau * phase) + 0.00004 * std::sin(kTau * 9 * phase));
                    const double d = std::min(back, kLine - 4.0);
                    const int n = (int) d;
                    const double frac = d - n, y0 = chorus[(size_t) ((cw - n) & (kLine - 1))], y1 = chorus[(size_t) ((cw - n - 1) & (kLine - 1))];
                    return y0 + (y1 - y0) * frac;
                };
                const double one = tap(lfo), two = tap(lfo + 1.0 / 3), three = tap(lfo + 2.0 / 3), wet = std::min(1.0, 2 * fx);
                cw = (cw + 1) & (kLine - 1);
                const double dry = out;
                out = dry + (0.6 * (one + two) - dry) * wet;
                aux = dry + (0.6 * (three + two) - dry) * wet;
                const double sweep = std::max(0.0, 2 * fx - 1);
                const double g = 0.02 + 0.22 * (0.5 - 0.5 * std::cos(kTau * lfo)); // (a soft wah)
                sweepLp += g * sweepBp;
                sweepBp += g * (out - sweepLp - 0.5 * sweepBp);
                out += (1.4 * sweepBp - out) * sweep;
                aux += (1.4 * sweepLp - aux) * sweep * 0.7;
            }
            else if (model == kStrung) // a small room: four combs, two to a side
            {
                double wet[4];
                const double dry = 0.5 * (out + aux);
                for (int m = 0; m < 4; ++m)
                {
                    const size_t q = (size_t) m;
                    wet[m] = comb[q][(size_t) ((verbW - combLen[m]) & (kVerb - 1))];
                    combLp[q] += (wet[m] - combLp[q]) * 0.45;
                    comb[q][(size_t) verbW] = (float) (dry * 0.3 + 0.82 * combLp[q]);
                }
                verbW = (verbW + 1) & (kVerb - 1);
                out += 1.5 * fx * (wet[0] + wet[1]);
                aux += 1.5 * fx * (wet[2] + wet[3]);
            }
            io.l[i] = (float) softClip(out * master);
            taps[0][(size_t) i] = (float) softClip(aux * master);
        }
    }
};

// ---------------- THREE MOONS: three bodies pulling at each other ----------------
// v: speed, chaos, depth, seat (1..16)
// events: 0 rst
// cv: 0 speedcv
// outputs: out (io.l); gates: 0 hit, 1 cross; taps: 0 y1, 1 x2, 2 y2, 3 near
class ThreeMoons final : public PlugState
{
    static constexpr int kTick = 16;
    static constexpr double kStep = 0.004; // of model time
    struct Body { double x = 0, y = 0, vx = 0, vy = 0; };
    std::array<Body, 3> body {}, before {};
    std::array<double, 5> from {}, to {}; // x1 y1 x2 y2 near, ramped over one tick
    std::array<bool, 3> close {};
    double owed = 0, near = 0;
    int seat = -1, phase = 0;

    void onStart(double) noexcept override { seat = -1; } // Play begins at the seat: a take and its export match

    void reset(int s) noexcept
    {
        seat = s, owed = 0, phase = 0;
        const double a = kTau * 0.618034 * s, spread = 1.7 + 0.29 * (s % 5);
        const double r[3] = { 0.5 + 0.035 * (s % 4), 0.08 + 0.02 * (s % 3), 0.82 - 0.045 * (s % 6) };
        const double angle[3] = { a, a + 2.6 + 0.13 * s, a + spread + 3.1 };
        const double way = s % 2 ? 1 : -1;
        const double speed[3] = { 1.35 - 0.03 * (s % 7), 0.12, 0.75 + 0.04 * (s % 5) };
        for (int k = 0; k < 3; ++k)
            body[(size_t) k] = { r[k] * std::cos(angle[k]), r[k] * std::sin(angle[k]), -way * speed[k] * std::sin(angle[k]), way * speed[k] * std::cos(angle[k]) };
        before = body;
        close = {};
        near = 0;
        to = { body[0].x, body[0].y, body[1].x, body[1].y, 0 };
        from = to;
    }

    /** One step of gravity. A weak pull to the middle, walls and a thermostat keep it moving inside the box. */
    void advance(double chaos) noexcept
    {
        const double mass[3] = { 0.2 + 0.5 * chaos, 1.4 - 0.7 * chaos, 0.08 + 0.62 * chaos };
        std::array<double, 3> ax {}, ay {};
        for (int i = 0; i < 3; ++i)
            for (int j = i + 1; j < 3; ++j)
            {
                const double dx = body[(size_t) j].x - body[(size_t) i].x, dy = body[(size_t) j].y - body[(size_t) i].y;
                const double d2 = dx * dx + dy * dy + 0.12, q = 0.4 / (d2 * std::sqrt(d2));
                ax[(size_t) i] += mass[j] * dx * q, ay[(size_t) i] += mass[j] * dy * q;
                ax[(size_t) j] -= mass[i] * dx * q, ay[(size_t) j] -= mass[i] * dy * q;
            }
        double energy = 0; // of the motion, every body counting alike: a heavy one must not soak it all up
        for (const Body& b : body) energy += b.vx * b.vx + b.vy * b.vy;
        const double aim = 3.6, heat = 1 + kStep * 0.5 * (aim - energy) / (aim + energy);
        for (int i = 0; i < 3; ++i)
        {
            Body& b = body[(size_t) i];
            b.vx = std::clamp((b.vx + kStep * (ax[(size_t) i] - 1.2 * b.x)) * heat, -4.0, 4.0);
            b.vy = std::clamp((b.vy + kStep * (ay[(size_t) i] - 1.2 * b.y)) * heat, -4.0, 4.0);
            b.x += kStep * b.vx, b.y += kStep * b.vy;
            if (std::fabs(b.x) > 0.95) b.x = std::copysign(0.95, b.x), b.vx = -0.9 * b.vx;
            if (std::fabs(b.y) > 0.95) b.y = std::copysign(0.95, b.y), b.vy = -0.9 * b.vy;
        }
    }

public:
    explicit ThreeMoons(uint32_t h) : PlugState(h) {}
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        const double sr = io.grid->sr, chaos = clamp01(p.v[1]), depth = clamp01(p.v[2]);
        const int want = std::clamp((int) std::lround(p.v[3]), 1, 16);
        if (want != seat) reset(want);
        for (int i = 0; i < io.n; ++i)
        {
            const int64_t f = io.f0 + i;
            Event e;
            while (due(io.grid->at(f), e)) reset(want);
            if (phase == 0)
            {
                const double rate = 0.05 * std::exp2(8 * clamp01(p.v[0] + cvAt(io, 0, i))); // model time per second
                owed += rate * kTick / sr;
                while (owed >= kStep)
                {
                    owed -= kStep;
                    before = body;
                    advance(chaos);
                    bool crossed = false;
                    for (size_t k = 0; k < 3; ++k) crossed |= (before[k].y < 0) != (body[k].y < 0);
                    if (crossed) gateOut(1, f, 60, 1, 0.01);
                    for (size_t k = 0; k < 3; ++k)
                    {
                        const Body &a = body[k], &b = body[(k + 1) % 3];
                        const double d = std::hypot(a.x - b.x, a.y - b.y);
                        if (! close[k] && d < 0.36) close[k] = true, gateOut(0, f, 60, 1, 0.01);
                        else if (close[k] && d > 0.46) close[k] = false;
                    }
                }
                const double at = owed / kStep;
                const auto mix = [at](double a, double b) { return a + (b - a) * at; };
                double nearest = 10;
                for (size_t k = 0; k < 3; ++k) nearest = std::min(nearest, std::hypot(body[k].x - body[(k + 1) % 3].x, body[k].y - body[(k + 1) % 3].y));
                near += (clamp01((0.85 - nearest) / 0.7) - near) * (1 - std::exp(-kTick / (0.03 * sr)));
                from = to;
                to = { mix(before[0].x, body[0].x), mix(before[0].y, body[0].y), mix(before[1].x, body[1].x), mix(before[1].y, body[1].y), near };
            }
            const double s = (phase + 1.0) / kTick;
            const auto out = [&](size_t k, double gain) { return (float) (depth * std::clamp(gain * (from[k] + (to[k] - from[k]) * s), -1.0, 1.0)); };
            io.l[i] = out(0, 1.05);
            for (size_t k = 1; k < 4; ++k) taps[k - 1][(size_t) i] = out(k, 1.05);
            taps[3][(size_t) i] = out(4, 1.0);
            phase = (phase + 1) % kTick;
        }
    }
};
} // namespace

std::shared_ptr<PlugState> makeHowl(uint32_t h) { return std::make_shared<Howl>(h); }
std::shared_ptr<PlugState> makeChimeBox(uint32_t h) { return std::make_shared<ChimeBox>(h); }
std::shared_ptr<PlugState> makeThreeMoons(uint32_t h) { return std::make_shared<ThreeMoons>(h); }
} // namespace phase
