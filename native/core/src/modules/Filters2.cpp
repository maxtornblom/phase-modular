#include "Filters2.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace phase
{
namespace
{
constexpr double kPi = std::numbers::pi, kTwoPi = 2 * std::numbers::pi;
inline double lerpLog(double a, double b, double t) noexcept { return a * std::pow(b / a, std::clamp(t, 0.0, 1.0)); }
inline uint32_t xorshift(uint32_t& x) noexcept
{
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return x;
}
/** One 2- or 4-pole SVF section of `shape` (0 LP, 1 BP, 2 HP, 3 notch). */
double section(svf::State* st, double x, double fc, double res, int shape, bool fourPole, bool analog, double sr) noexcept
{
    const double g = svf::gOf(fc, sr), k = 2 - 1.96 * std::clamp(res, 0.0, 1.0);
    double y = x;
    for (int s = 0; s < (fourPole ? 2 : 1); ++s)
    {
        double lo, bp, hi;
        svf::step(y, g, k, st[s].ic1, st[s].ic2, lo, bp, hi);
        if (analog) st[s].ic1 = std::tanh(st[s].ic1), st[s].ic2 = std::tanh(st[s].ic2);
        st[s].guard();
        y = shape == 1 ? bp * k : shape == 2 ? hi : shape == 3 ? lo + hi : lo;
    }
    return y;
}
} // namespace

// ---------------------------------------------------------------- DUALFILTER

void DualFilterState::process(const DualFilterParams& p, float* buf, int count, const TimeGrid& grid, int64_t f0, double bpm, const float* cutCents,
                              const float* modCv) noexcept
{
    const double sr = grid.sr, dt = 1 / sr;
    double rate = std::clamp(p.rate, 0.02, 20.0);
    if (p.sync) // RATE as a note value: 4 bars .. 1/32 (cycle length in beats)
    {
        static constexpr double kBeats[8] = { 16, 8, 4, 2, 1, 0.5, 0.25, 0.125 };
        const int idx = std::clamp((int) std::lround(std::log(rate / 0.02) / std::log(1000.0) * 7), 0, 7);
        rate = std::max(1.0, bpm) / 60 / kBeats[idx];
    }
    const double kEnv = std::exp(-dt / 0.02), drive = 1 + std::clamp(p.drive, 0.0, 1.0) * 5, mix = std::clamp(p.mix, 0.0, 1.0);
    const double off2 = std::log2(std::clamp(p.freq2, 20.0, 20000.0) / 1000); // LINK: FREQ 2 as an offset from FREQ 1 (1 kHz = none)
    for (int i = 0; i < count; ++i)
    {
        const double x0 = buf[i];
        lastPh = ph;
        ph += rate * dt;
        if (ph >= 1) ph -= std::floor(ph), sh = (double) xorshift(rng) / 2147483648.0 - 1.0;
        const double a = std::fabs(x0);
        envF = a > envF ? a : kEnv * envF + (1 - kEnv) * a;
        double l;
        switch (p.wave)
        {
            case 1: l = ph < 0.25 ? 4 * ph : ph < 0.75 ? 2 - 4 * ph : 4 * ph - 4; break;
            case 2: l = 2 * ph - 1; break;
            case 3: l = 1 - 2 * ph; break;
            case 4: l = ph < 0.5 ? 1 : -1; break;
            case 5: l = sh; break;
            case 6: l = std::min(1.0, envF * 4); break; // envelope follower
            default: l = std::sin(kTwoPi * ph); break;
        }
        lfoBuf[i] = (float) l;
        const double depth = std::clamp(p.mod + (modCv ? modCv[i] : 0.0), -1.0, 1.0) * 4; // +-4 octaves
        const double oct = depth * l + (cutCents ? cutCents[i] / 1200.0 : 0.0);
        const double fa = std::clamp(p.freq1, 20.0, 20000.0) * std::exp2(oct);
        const double fb = p.link ? fa * std::exp2(off2) : std::clamp(p.freq2, 20.0, 20000.0) * std::exp2(oct);
        const double x = std::tanh(x0 * drive) / std::sqrt(drive);
        double y;
        if (p.par) y = 0.5 * (section(f1, x, fa, p.res1, p.shape1, p.pole1, p.analog, sr) + section(f2, x, fb, p.res2, p.shape2, p.pole2, p.analog, sr));
        else y = section(f2, section(f1, x, fa, p.res1, p.shape1, p.pole1, p.analog, sr), fb, p.res2, p.shape2, p.pole2, p.analog, sr);
        buf[i] = (float) (x0 * (1 - mix) + y * mix);
    }
}

// ---------------------------------------------------------------- MORPHFILTER

void MorphFilterState::process(const MorphFilterParams& p, float* buf, int count, const TimeGrid& grid, const float* morphCv, const float* freqCv) noexcept
{
    // FRAME: two shapes of four peaks (Hz); MORPH moves between them (in log frequency)
    static constexpr double kFrames[8][2][4] = {
        { { 800, 1150, 2900, 3900 }, { 350, 600, 2700, 3800 } },   // vowel A > U
        { { 270, 2140, 2950, 3900 }, { 450, 800, 2830, 3800 } },   // vowel I > O
        { { 200, 500, 1300, 3200 }, { 400, 1000, 2600, 6400 } },   // phaser
        { { 300, 600, 900, 1200 }, { 500, 1000, 1500, 2000 } },    // comb
        { { 150, 300, 600, 1200 }, { 1200, 2400, 4800, 9600 } },   // sweep
        { { 600, 1040, 2250, 2450 }, { 400, 1620, 2400, 3400 } },  // talkbox
        { { 510, 1280, 2930, 5340 }, { 740, 1930, 3650, 7020 } },  // metal
        { { 80, 160, 400, 900 }, { 200, 500, 1100, 2400 } },       // dub
    };
    const auto& fr = kFrames[std::clamp(p.frame, 0, 7)];
    const double sr = grid.sr, k = 1 / (2 + std::clamp(p.emph, 0.0, 1.0) * 28), drive = 1 + std::clamp(p.drive, 0.0, 1.0) * 6;
    const double mix = std::clamp(p.mix, 0.0, 1.0);
    for (int i = 0; i < count; ++i)
    {
        const double m = std::clamp(p.morph + (morphCv ? morphCv[i] : 0.0), 0.0, 1.0);
        const double shift = std::exp2(std::clamp(p.freq + (freqCv ? freqCv[i] : 0.0), -4.0, 4.0));
        const double x0 = buf[i], x = std::tanh(x0 * drive) / std::sqrt(drive);
        double y = 0;
        for (int b = 0; b < 4; ++b)
        {
            double lo, bp, hi;
            svf::step(x, svf::gOf(lerpLog(fr[0][b], fr[1][b], m) * shift, sr), k, st[b].ic1, st[b].ic2, lo, bp, hi);
            st[b].guard();
            y += bp * k * (b == 0 ? 1.0 : 0.8); // (k x band: unity at each peak)
        }
        buf[i] = (float) (x0 * (1 - mix) + y * 0.6 * mix);
    }
}

// ---------------------------------------------------------------- MORPHXY

namespace
{
/** Stage frequency `s` (0..6) of corner `c` (0 A, 1 B, 2 C, 3 D) of SET `set`. */
double xyFreq(int set, int c, int s) noexcept
{
    static constexpr double kVowel[5][7] = { { 800, 1150, 2900, 3900, 4950, 6000, 7200 },   // a
                                             { 400, 1600, 2700, 3300, 4950, 6000, 7200 },   // e
                                             { 270, 2140, 2950, 3900, 4950, 6000, 7200 },   // i
                                             { 450, 800, 2830, 3800, 4950, 6000, 7200 },    // o
                                             { 325, 700, 2530, 3500, 4950, 6000, 7200 } };  // u
    static constexpr double kBody[4][7] = { { 1, 2.6, 4.1, 5.9, 7.7, 9.6, 11.2 }, { 1, 1.6, 2.3, 3.1, 4.2, 5.4, 6.8 },
                                            { 0.5, 1, 1.2, 1.5, 2, 2.5, 3 }, { 1, 2.76, 5.4, 8.9, 13.3, 18.6, 24.8 } };
    switch (set)
    {
        case 0: { static constexpr int v[4] = { 0, 1, 2, 3 }; return kVowel[v[c]][s]; }            // vowels a e i o
        case 1: { static constexpr int v[4] = { 4, 3, 0, 2 }; return kVowel[v[c]][s] * 1.15; }     // choir u o a i
        case 2: { static constexpr double b[4] = { 100, 160, 250, 400 }; return b[c] * std::exp2(s * 0.9); } // phaser
        case 3: { static constexpr double b[4] = { 110, 165, 220, 330 }; return b[c] * (s + 1); } // comb
        case 4: { static constexpr double b[4] = { 180, 300, 400, 120 }; return b[c] * kBody[c][s]; } // wood, metal, bell, bar
        case 5: { static constexpr int v[4] = { 4, 0, 2, 1 }; return kVowel[v[c]][s] * 0.8; }      // talk / wah
        case 6: { static constexpr double b[4] = { 1500, 2200, 3000, 4200 }; return b[c] * std::exp2(s * 0.25); } // harsh
        default: { static constexpr double b[4] = { 55, 82, 110, 165 }; return b[c] * (2 * s + 1); } // space
    }
}
} // namespace

void MorphXYState::process(const MorphXYParams& p, float* l, float* r, const float* inR, int count, const TimeGrid& grid, const float* xCv,
                           const float* yCv, const float* freqCv) noexcept
{
    const int set = std::clamp(p.set, 0, 7);
    const double sr = grid.sr, k = 1 / (2 + std::clamp(p.emph, 0.0, 1.0) * 38), drive = 1 + std::clamp(p.drive, 0.0, 1.0) * 6;
    const double mix = std::clamp(p.mix, 0.0, 1.0), spread = std::clamp(p.spread, 0.0, 1.0);
    for (int i = 0; i < count; ++i)
    {
        const double xIn = l[i], xInR = inR ? inR[i] : xIn;
        const double x0 = std::clamp(p.x + (xCv ? xCv[i] * p.xAmt : 0.0), 0.0, 1.0), y0 = std::clamp(p.y + (yCv ? yCv[i] * p.yAmt : 0.0), 0.0, 1.0);
        const double shift = std::exp2(std::clamp(p.freq + (freqCv ? freqCv[i] : 0.0), -3.0, 3.0));
        for (int ch = 0; ch < 2; ++ch)
        {
            const double xm = std::clamp(x0 + (ch ? spread * 0.15 : 0.0), 0.0, 1.0), sh = shift * (ch ? std::exp2(spread * 0.07) : 1.0);
            const double in = std::tanh((ch ? xInR : xIn) * drive) / std::sqrt(drive);
            double out = 0;
            for (int s = 0; s < kStages; ++s)
            {
                // bilinear in log frequency: X along A-B (bottom) and C-D (top), Y between the pairs
                const double bottom = lerpLog(xyFreq(set, 0, s), xyFreq(set, 1, s), xm), top = lerpLog(xyFreq(set, 2, s), xyFreq(set, 3, s), xm);
                double lo, bp, hi;
                svf::State& f = st[ch][s];
                svf::step(in, svf::gOf(lerpLog(bottom, top, y0) * sh, sr), k, f.ic1, f.ic2, lo, bp, hi);
                f.guard();
                out += bp * k * (1 - s * 0.08);
            }
            const double y = (ch ? xInR : xIn) * (1 - mix) + out * 0.45 * mix;
            (ch ? r : l)[i] = (float) y;
        }
    }
}

// ---------------------------------------------------------------- SIEVE

void SieveState::process(const SieveParams& p, float* l, float* r, const float* inR, int count, const TimeGrid& grid, int64_t f0, const float* freqCv,
                         const float* spaceCv, const float* morphCv) noexcept
{
    const double sr = grid.sr;
    const int n = std::clamp(p.count, 2, kMax), mode = std::clamp(p.mode, 0, 2);
    const double k = 0.05 + std::clamp(p.width, 0.0, 1.0) * 2, depth = std::clamp(p.depth, 0.0, 1.0), mix = std::clamp(p.mix, 0.0, 1.0);
    const double fbAmt = std::clamp(p.fdbk, -1.0, 1.0) * 0.85, spread = std::clamp(p.spread, 0.0, 1.0);
    const double rate = std::clamp(p.rate, 0.02, 10.0), sweepAmt = std::clamp(p.sweep, 0.0, 1.0), freq = std::clamp(p.freq, 20.0, 12000.0);
    if (sr != gSr)
    {
        gSr = sr;
        for (auto& ch : gHz) std::fill(std::begin(ch), std::end(ch), 0.0); // (no filter sits at 0 Hz)
    }
    for (int i = 0; i < count; ++i)
    {
        const double t = grid.at(f0 + i);
        const double xL = l[i], xR = inR ? inR[i] : xL;
        const double spacing = std::clamp(p.spacing + (spaceCv ? spaceCv[i] : 0.0), 0.0, 1.0);
        const double morph = std::clamp(p.morph + (morphCv ? morphCv[i] * 2 : 0.0), -1.0, 1.0);
        if (spacing != ratioSpacing || morph != ratioMorph)
        {
            // SPACING: 0 all on FREQ (one deep cut), 0.5 harmonic (f, 2f, 3f ...), 1 stretched; MORPH moves every second one
            ratioSpacing = spacing, ratioMorph = morph;
            for (int s = 0; s < kMax; ++s)
            {
                ratio[s] = std::pow(s + 1.0, spacing * 2);
                bend[s] = std::exp2((s % 2 ? 0.5 : -0.5) * morph * (s > 0 ? 1 : 0));
            }
        }
        for (int ch = 0; ch < 2; ++ch)
        {
            const double sweep = sweepAmt > 0 ? std::sin(kTwoPi * (rate * t + (ch ? spread * 0.25 : 0.0))) * sweepAmt * 3 : 0.0;
            const double oct = sweep + (freqCv ? freqCv[i] : 0.0) + (ch ? spread * 0.3 : 0.0);
            if (oct != octave[ch]) octave[ch] = oct, octaveMul[ch] = std::exp2(oct);
            const double base = freq * octaveMul[ch];
            const double x = (ch ? xR : xL) + (fbAmt != 0 ? fbAmt * std::tanh(fb[ch]) : 0.0); // FDBK (never runs away: the tanh and the 0.85 cap)
            double y = x, peaks = 0;
            for (int s = 0; s < n; ++s)
            {
                const double f = base * ratio[s] * bend[s];
                if (f > sr * 0.45) break;
                if (f != gHz[ch][s]) gHz[ch][s] = f, g[ch][s] = svf::gOf(f, sr);
                double lo, bp, hi;
                svf::State& st_ = st[ch][s];
                svf::step(mode == 1 ? x : y, g[ch][s], k, st_.ic1, st_.ic2, lo, bp, hi);
                st_.guard();
                if (mode == 0) y -= depth * k * bp;      // notch (cascade)
                else if (mode == 1) peaks += k * bp;     // peak: the bands alone
                else y = y - 2 * k * bp;                 // phaser: all-pass stages
            }
            double out = mode == 1 ? x * (1 - depth) + peaks * depth : mode == 2 ? 0.5 * (x + depth * y) : y;
            if (!std::isfinite(out)) out = 0, fb[ch] = 0;
            fb[ch] = out;
            (ch ? r : l)[i] = (float) ((ch ? xR : xL) * (1 - mix) + out * mix);
        }
    }
}

// ---------------------------------------------------------------- XMOD

void XModState::onNote(const NoteEvent& ev) noexcept
{
    if (nNotes == 8) std::move(notes + 1, notes + 8, notes), --nNotes;
    queueInsert(notes, nNotes, { ev.time, ev.midi }, &Pending::time);
}

void XModState::process(const XModParams& p, float* buf, const float* mod, int count, const TimeGrid& grid, int64_t f0, const float* algoCv,
                        const float* timbCv, const float* lvl1Cv, const float* lvl2Cv) noexcept
{
    const double sr = grid.sr, dt = 1 / sr;
    const int osc = std::clamp(p.osc, 0, 3);
    for (int i = 0; i < count; ++i)
    {
        const double now = grid.at(f0 + i);
        while (nNotes > 0 && notes[0].time <= now)
        {
            semis = notes[0].midi - 60;
            std::move(notes + 1, notes + nNotes, notes);
            --nNotes;
        }
        const double algo = std::clamp(p.algo + (algoCv ? algoCv[i] * 8 : 0.0), 0.0, 8.0);
        const double timbre = std::clamp(p.timbre + (timbCv ? timbCv[i] : 0.0), 0.0, 1.0);
        const double l1 = std::clamp(p.level1 + (lvl1Cv ? lvl1Cv[i] : 0.0), 0.0, 1.0), l2 = std::clamp(p.level2 + (lvl2Cv ? lvl2Cv[i] : 0.0), 0.0, 1.0);
        double cIn = buf[i];
        if (osc > 0) // the built-in oscillator replaces CARRIER
        {
            oscPh += std::clamp(p.freq, 20.0, 4000.0) * std::exp2(std::clamp(semis, -48.0, 48.0) / 12) * dt;
            oscPh -= std::floor(oscPh);
            cIn = osc == 1 ? std::sin(kTwoPi * oscPh) : osc == 2 ? 2 * oscPh - 1 : (oscPh < 0.5 ? 1.0 : -1.0);
            cIn *= 0.7;
            auxBuf[i] = (float) cIn;
        }
        const double mIn = mod ? mod[i] : 0.0;
        if (osc == 0) auxBuf[i] = (float) (0.5 * (cIn + mIn));
        // LEVEL: clean to driven
        const double d1 = 0.5 + l1 * 4, d2 = 0.5 + l2 * 4;
        const double c = std::tanh(cIn * d1) / std::tanh(d1 * 0.7 + 0.3), m = std::tanh(mIn * d2) / std::tanh(d2 * 0.7 + 0.3);
        // the vocoders (ALGO 6 short, 7 long, 8 frozen): 8 bands, the MOD envelopes on the CARRIER bands; TIMBRE shifts the carrier bands
        double voc = 0;
        if (algo > 5)
        {
            const double tau = algo < 7 ? 0.005 + (algo - 6) * 0.055 : 0.06, freeze = algo > 7 ? algo - 7 : 0.0;
            const double ke = 1 - std::exp(-dt / std::max(0.002, tau));
            for (int b = 0; b < kBands; ++b)
            {
                const double fc = 150 * std::pow(40.0, b / (kBands - 1.0)), shift = std::exp2((timbre - 0.5) * 2);
                double lo, bp, hi;
                svf::step(m, svf::gOf(fc, sr), 0.25, modBand[b].ic1, modBand[b].ic2, lo, bp, hi);
                modBand[b].guard();
                env[b] += (std::fabs(bp * 0.25) - env[b]) * ke * (1 - freeze * 0.97); // frozen: the spectrum barely moves (it settles, then holds)
                svf::step(c, svf::gOf(fc * shift, sr), 0.25, carBand[b].ic1, carBand[b].ic2, lo, bp, hi);
                carBand[b].guard();
                voc += bp * 0.25 * env[b] * 12;
            }
        }
        auto alg = [&](int a) -> double {
            switch (a)
            {
                case 0: return c * (1 - timbre) + m * timbre;                                     // crossfade
                case 1: return svf::triFold(c * (1 + timbre * 2) + m * timbre * 3) * 0.8;         // fold
                case 2: return std::tanh(2 * c * m + timbre * 0.4 * (c + m));                     // analog ring
                case 3: return std::clamp(c * m * (1 + timbre * 3), -1.0, 1.0);                   // digital ring
                case 4:                                                                           // XOR (TIMBRE: bit depth)
                {
                    const int bits = 2 + (int) std::lround(timbre * 6), q = (1 << bits) - 1;
                    const int a1 = (int) std::lround((c * 0.5 + 0.5) * q), a2 = (int) std::lround((m * 0.5 + 0.5) * q);
                    return ((double) ((a1 ^ a2) & q) / q) * 2 - 1;
                }
                case 5: return c > m * (1 - timbre) ? c : m;                                       // compare
                default: return voc;                                                               // vocoders
            }
        };
        const int ia = (int) std::floor(algo);
        const double fr = algo - ia;
        double y = ia >= 8 ? alg(8) : alg(ia) * (1 - fr) + alg(ia + 1) * fr;
        if (!std::isfinite(y)) y = 0;
        buf[i] = (float) (y * 0.7);
    }
}
} // namespace phase
