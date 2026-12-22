// Plug modules (Plug.h): Gargle, Fold Pair, Voice Print (all mono).
#include "Plug.h"
#include "PlugDsp.h"

namespace phase
{
using namespace plugdsp;

namespace
{
// ---------------- GARGLE: a wobbling vowel bass ----------------
// v: coarse, fmamt, ratio (0.5|1|2|3), rough, vowel, wob, wobrate (beats: 0.5|1|2|4|8|16|32|64), wobshape (sine|tri|sawup|sawdown|square|sh), sub, dark, drive
// events: 0 note, 1 gate
// cv: 0 wobcv, 1 vowelcv
// outputs: out (io.l); gates: none; taps: none
class Gargle final : public PlugState
{
    Svf band[3], tone;
    Pitch note { 36, false }; // a bass: C2 until a note says otherwise
    double car = 0, mod = 0, sub = 0, last[2] {}, own[2] {};
    double wph = 0, held = 0.5, smooth = 0, env = 0, until = -1e300, from = 1e300;
    double inc = 0, open = 1; // control values, renewed every 32 frames
    bool fresh = true;

    void onStart(double at) noexcept override { from = at; }
    void onStop() noexcept override { until = -1e300; }

    double wave(int shape) const noexcept // 0..1, closed to open
    {
        switch (shape)
        {
            case 0: return 0.5 - 0.5 * std::cos(kTau * wph);
            case 1: return 1 - std::fabs(2 * wph - 1);
            case 2: return wph;
            case 3: return 1 - wph;
            case 4: return wph < 0.5 ? 1 : 0;
            default: return held;
        }
    }

public:
    using PlugState::PlugState;
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        static constexpr double kRatio[4] = { 0.5, 1, 2, 3 };
        static constexpr double kBeats[8] = { 0.5, 1, 2, 4, 8, 16, 32, 64 };
        static constexpr double kForm[5][3] = { { 300, 870, 2240 }, { 450, 800, 2620 }, { 750, 1150, 2440 }, { 530, 1850, 2480 }, { 280, 2250, 2900 } }; // oo oh ah eh ee
        const auto& v = p.v;
        const double sr = io.grid->sr;
        const double ratio = kRatio[std::clamp((int) v[2], 0, 3)], beats = kBeats[std::clamp((int) v[6], 0, 7)];
        const int shape = std::clamp((int) v[7], 0, 5);
        const double winc = std::max(20.0, io.bpm) / 60 / beats / sr;
        const double index = 5 * v[1], fb = 1.5 * v[3], push = 1 + 9 * v[10] * v[10], norm = 1 / std::tanh(std::min(push, 2.5));
        const double slew = 1 - std::exp(-1 / (0.004 * sr)), rise = 1 - std::exp(-1 / (0.002 * sr)), fall = 1 - std::exp(-1 / (0.03 * sr));
        for (int i = 0; i < io.n; ++i)
        {
            const int64_t f = io.f0 + i;
            const double t = io.grid->at(f);
            bool renew = fresh || f % 32 == 0;
            Event e;
            while (due(t, e))
            {
                if (e.port == 0) note = { e.midi, true }, renew = true;
                else until = std::max(until, e.time + std::max(0.005, e.dur));
            }
            if (t >= from) from = 1e300, wph = 0; // the transport starts: the wobble starts with it
            const double wob = clamp01(v[5] + cvAt(io, 0, i));
            const double w = wave(shape);
            smooth = fresh ? w : smooth + (w - smooth) * slew;
            if (renew)
            {
                fresh = false;
                inc = std::min(0.2, hz(note.midi + v[0]) / sr);
                const double pos = clamp01(v[4] + cvAt(io, 1, i) + wob * (smooth - 0.5)) * 4;
                const int a = std::min(3, (int) pos);
                for (int k = 0; k < 3; ++k) band[k].set(kForm[a][k] + (kForm[a + 1][k] - kForm[a][k]) * (pos - a), 4.0 + 2 * k, sr);
                open = 1 - wob * (1 - smooth); // the wobble also closes the low-pass and eases the modulation
                tone.set(12000 * std::exp2(-5.5 * v[9] - 3.5 * (1 - open)), 0.8, sr);
            }
            const bool silent = (p.patched & 1) && !note.started;
            const double want = silent || ((p.patched & 2) && t >= until) ? 0 : 1;
            env += (want - env) * (want > env ? rise : fall);
            if (env < 1e-6 && want == 0) env = 0;

            const double m = std::sin(kTau * mod + fb * (last[0] + last[1]) * 0.5);
            last[1] = last[0], last[0] = m;
            // (the carrier feeds itself too, towards a saw: the vowels need overtones to pick from)
            const double x = std::sin(kTau * car + index * (0.4 + 0.6 * open) * m + 1.2 * (own[0] + own[1]) * 0.5);
            own[1] = own[0], own[0] = x;
            double y = 0.15 * x;
            static constexpr double kGain[3] = { 1, 1.3, 1.1 };
            for (int k = 0; k < 3; ++k)
            {
                band[k].low(x);
                y += kGain[k] * band[k].k * band[k].band;
            }
            y = std::tanh(push * y) * norm;
            y = tone.low(y);
            const double low = std::sin(kTau * sub) * v[8];
            io.l[i] = (float) ((y * 0.55 + low * 0.4) * env);

            car = wrap(car + inc), mod = wrap(mod + inc * ratio), sub = wrap(sub + inc * 0.5);
            wph += winc;
            if (wph >= 1) wph -= 1, held = unit();
        }
    }
};

// ---------------- FOLD PAIR: two oscillators and a folder ----------------
// v: coarse, ratiob (semitones), fmamt, foldamt, shapeb, sync (off|on), age
// events: 0 note, 1 note2 (B alone)
// cv: 0 fmcv, 1 foldcv
// outputs: out (io.l, the mix); gates: none; taps: 0 aout, 1 bout
class FoldPair final : public PlugState
{
    struct Half // half-band low-pass, then every second sample
    {
        double z[11] {};
        double run(double a, double b) noexcept
        {
            std::copy(z + 2, z + 11, z);
            z[9] = a, z[10] = b;
            return (3 * (z[0] + z[10]) - 25 * (z[2] + z[8]) + 150 * (z[4] + z[6]) + 256 * z[5]) / 512;
        }
    } downA, downB;
    Pitch a, b;
    double pa = 0, pb = 0, after = 0, dcIn = 0, dcOut = 0, env = 0;
    double ia = 0, ib = 0; // phase steps at twice the rate, renewed every 32 frames
    bool fresh = true;

public:
    using PlugState::PlugState;
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        const auto& v = p.v;
        const double sr = io.grid->sr, hold = std::exp(-kTau * 5 / sr), rise = 1 - std::exp(-1 / (0.002 * sr));
        const bool sync = v[5] > 0.5f;
        const double shape = v[4];
        for (int i = 0; i < io.n; ++i)
        {
            const int64_t f = io.f0 + i;
            const double t = io.grid->at(f);
            bool renew = fresh || f % 32 == 0;
            Event e;
            while (due(t, e))
            {
                (e.port == 0 ? a : b) = { e.midi, true };
                renew = true;
            }
            if (renew)
            {
                fresh = false;
                const double mb = (p.patched & 2) && b.started ? b.midi : a.midi;
                ia = std::min(0.22, hz(a.midi + v[0] + ageCents(handle, t, v[6]) / 100) / (2 * sr));
                ib = std::min(0.22, hz(mb + v[0] + v[1] + ageCents(handle + 77u, t, v[6]) / 100) / (2 * sr));
            }
            const double fm = 0.8 * clamp01(v[2] + cvAt(io, 0, i)), fold = clamp01(v[3] + cvAt(io, 1, i));
            const double gain = 1 + 7 * fold, wet = std::min(1.0, 4 * fold);
            double outA[2], outB[2];
            for (int k = 0; k < 2; ++k)
            {
                const double q = wrap(pb + 0.5);
                double y = std::sin(kTau * pb);
                y += (2 * q - 1 - blep(q, ib) - y) * shape + after;
                after = 0;
                const double now = pa;
                pa += ia, pb = wrap(pb + ib);
                if (pa >= 1)
                {
                    pa -= 1;
                    if (sync) // B starts again with A, the edge rounded over the steps on both sides
                    {
                        const double d = pa / ia; // how far past the edge the next step is
                        const double at = wrap(pb - d * ib), qa = wrap(at + 0.5);
                        double was = std::sin(kTau * at);
                        was += (2 * qa - 1 - was) * shape;
                        y -= was * d * d / 2;
                        after = was * (1 - d) * (1 - d) / 2;
                        pb = d * ib;
                    }
                }
                outB[k] = y;
                const double x = std::sin(kTau * (now + fm * y));
                outA[k] = wet > 0 ? x + (std::sin(kTau * 0.25 * gain * x) - x) * wet : x;
            }
            const double ya = downA.run(outA[0], outA[1]), yb = downB.run(outB[0], outB[1]);
            dcOut = ya - dcIn + hold * dcOut, dcIn = ya;
            const bool silent = (p.patched & 1) && !a.started;
            env += ((silent ? 0.0 : 1.0) - env) * rise;
            const double A = dcOut * 0.3 * env, B = yb * 0.3 * env;
            taps[0][(size_t) i] = (float) A, taps[1][(size_t) i] = (float) B;
            io.l[i] = (float) (A * 0.8 + B * 0.4);
        }
    }
};

// ---------------- VOICE PRINT: a band vocoder ----------------
// v: formant (semitones), narrow, fallms, hiss, dry, level
// events: none
// cv: none
// audio: in = io.l in place (carrier; noise if unpatched), voice = io.side
// outputs: out (io.l); gates: none; taps: none
class VoicePrint final : public PlugState
{
    static constexpr int N = 16;
    Svf ear[N][2], mouth[N][2], top, air; // ear hears the voice, mouth shapes the carrier
    double env[N] {}, topEnv = 0;
    float setFormant = 0, setNarrow = 0;
    double setSr = 0;

public:
    using PlugState::PlugState;
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        const auto& v = p.v;
        const double sr = io.grid->sr;
        const double rise = 1 - std::exp(-1 / (0.003 * sr)), fall = 1 - std::exp(-1 / (std::max(1.0, (double) v[2]) * 0.001 * sr));
        for (int i = 0; i < io.n; ++i)
        {
            if (setSr == 0 || ((io.f0 + i) % 32 == 0 && (setFormant != v[0] || setNarrow != v[1] || setSr != sr)))
            {
                setFormant = v[0], setNarrow = v[1], setSr = sr;
                const double shift = std::exp2(v[0] / 12.0), q = 3 + 11 * v[1];
                for (int k = 0; k < N; ++k)
                {
                    const double f = 100 * std::pow(80.0, k / (N - 1.0)); // 100 Hz .. 8 kHz
                    for (int s = 0; s < 2; ++s) ear[k][s].set(f, q, sr), mouth[k][s].set(f * shift, q, sr);
                }
                top.set(5000, 0.7, sr), air.set(5000, 0.7, sr);
            }
            const double voice = io.side ? io.side[i] : 0.0;
            const double white = bi(), breath = bi();
            const double carrier = io.wired ? io.l[i] : white * 0.5;
            const double tiny = white * 1e-18; // keeps the filters out of the denormals
            double y = 0;
            for (int k = 0; k < N; ++k)
            {
                Svf &e0 = ear[k][0], &e1 = ear[k][1], &m0 = mouth[k][0], &m1 = mouth[k][1];
                e0.low(voice + tiny);
                e1.low(e0.k * e0.band);
                const double level = std::fabs(e1.k * e1.band);
                env[k] += (level - env[k]) * (level > env[k] ? rise : fall);
                m0.low(carrier + tiny);
                m1.low(m0.k * m0.band);
                y += env[k] * m1.k * m1.band;
            }
            // the sounds above 5 kHz come through as noise
            const double low = top.low(voice + tiny), high = std::fabs(voice + tiny - top.k * top.band - low);
            topEnv += (high - topEnv) * (high > topEnv ? rise : fall);
            const double al = air.low(breath), hp = breath - air.k * air.band - al;
            const double out = (y * (36 + 32 * v[1]) + hp * topEnv * v[3] * 1.5 + voice * v[4]) * v[5];
            io.l[i] = (float) (1.5 * std::tanh(out / 1.5));
        }
    }
};
} // namespace

std::shared_ptr<PlugState> makeGargle(uint32_t h) { return std::make_shared<Gargle>(h); }
std::shared_ptr<PlugState> makeFoldPair(uint32_t h) { return std::make_shared<FoldPair>(h); }
std::shared_ptr<PlugState> makeVoicePrint(uint32_t h) { return std::make_shared<VoicePrint>(h); }
} // namespace phase
