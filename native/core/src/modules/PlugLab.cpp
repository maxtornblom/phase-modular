// Plug modules (Plug.h): Cloud Lab, Binder (both stereo).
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
/** Follows a goal without steps and arrives at exactly the goal. */
struct Glide
{
    float now = 0;
    void to(float goal, float k) noexcept
    {
        now += (goal - now) * k;
        if (std::fabs(goal - now) < 1e-5f) now = goal;
    }
};

// ---------------- CLOUD LAB: a buffer played four ways ----------------
// v: mode (grains|stretch|loop|spectral), position, size, gpitch, density, texture, lofi (0/1), mix, spread, fbk, verb, freeze (0/1)
// events: 0 trig, 1 frz, 2 voct
// cv: 0 poscv, 1 sizecv, 2 denscv, 3 texcv, 4 mixcv
// outputs: out (io.l), and io.r; gates: none; taps: none
//
// The input always runs onto two tapes: stereo at the full rate, and mono at a third of it (LOFI plays that one). Three modes
// are the same grain player with another plan for the next grain:
//   grains    many short windows, normalized by the windows that overlap right now, so more of them is not louder
//   stretch   two overlapping windows whose head walks slowly; each new one is moved to where it fits the last (WSOLA)
//   loop      one piece at a time with a crossfade at the seam; it repeats until a new piece is picked
//   spectral  frames from the tape, held and renewed as spectra (a phase vocoder), spread over four chunks of work
// DENSITY means the same everywhere: in the middle something new comes only from trig, to the left it comes steadily, to
// the right at random. A grain keeps its tape, speed and place until it ends, so knobs, LOFI and MODE never make it jump.
class CloudLab final : public PlugState
{
    static constexpr int kTape = 1 << 18, kMask = kTape - 1, kSlow = 3, kTick = 32, kGrains = 40, kBusy = 32;
    static constexpr int kSize = 2048, kHop = kSize / 4, kStage = kHop / 4, kBins = kSize / 2 + 1, kDice = 256;
    static constexpr int kFit = 512, kCoarse = 4, kFill = kTape / 16; // samples compared (and searched each way) to fit two windows
    enum Mode { grains, stretch, loop, spectral };
    using C = std::complex<float>;
    using Bins = std::array<C, kBins>;

    struct Grain
    {
        double pos = 0, step = 0;
        float age = 1, len = 0, ramp = 1; // ramp: 1 / the length of each edge
        float l = 1, r = 1, cut = 1, cutStep = 0;
        Mode kind = grains;
        bool slow = false, on = false;
    };
    struct Settings { double pos, size, density, texture; };

    // the tapes; three frames are repeated past the end so that a read never has to wrap
    std::vector<float> fast = std::vector<float>((size_t) (kTape + 4) * 2), slow = std::vector<float>((size_t) kTape + 4);
    int64_t fastW = 0, slowW = 0;
    int slowPhase = 0;
    Svf thin1, thin2; // before the slow tape
    float rec = 1;    // 0 while frozen

    std::array<Grain, kGrains> all {};
    int busy = 0;
    double sr = 0, midi = 60, freezeEnd = -1e30;
    int mode = -1;
    bool live = false; // something has started: a density away from the middle, or a trig
    double due1 = 1, need = 1, rate = 0; // grains: how much of the way to the next one is done
    Glide kin;                          // 1 = the grains play the same sound at the same time and add up in full
    float kinTo = 0;
    int wait = 0;                       // stretch, loop: samples to the next window
    double walk = 0, lastPos = -1, lastStep = 0;
    double pieceAt = 0;
    int repeats = 0, side = 1;
    float heard = 0; // the peak of the piece so far

    // spectral
    dsp::FFT fft { kSize };
    std::array<float, kSize> hann {};
    std::array<C, kSize> work {};
    std::array<C, kDice> circle {};
    std::array<Bins, 2> x {}, before {}, z {};
    Bins turn {};
    std::array<float, kBins> power {};
    std::array<int, kBins> peak {};
    std::array<uint32_t, kBins> dice {};
    std::array<std::array<float, kSize>, 2> out {};
    double framePos = 0, frameStep = 1;
    bool frameSlow = false, frameAll = false, ready = false, trigSeen = false;
    float fade = 0, frameSize = 0, frameDens = 0, frameTex = 0;
    int hopsLeft = 0;

    // after the players
    std::array<Svf, 2> tilt {};
    double tiltF = 0, tiltK = 1;
    bool tiltHigh = false;
    Glide tiltMix, blurMix, wide, dryG, wetG, verb, fbk;
    float tiltTo = 0, blurTo = 0, wideTo = 0, dryTo = 1, wetTo = 0;
    static constexpr int kRoom = 1 << 14, kAps = 14;
    struct Ap { std::vector<float> b = std::vector<float>((size_t) kRoom); int d = 1; };
    std::array<Ap, kAps> ap {};               // 0..2 blur left, 3..5 right, 6..7 width, 8..10 reverb left, 11..13 right
    std::array<Ap, 4> line {};                // the reverb
    std::array<float, 4> damp {}, lineG {};
    float dampK = 0.4f, low = 0;
    std::array<float, 2> back {}, bass {};
    int w = 0;

    static float smooth(float e) noexcept { return e * e * (3 - 2 * e); }
    static C mul(C a, C b) noexcept { return { a.real() * b.real() - a.imag() * b.imag(), a.real() * b.imag() + a.imag() * b.real() }; }
    static C one(C a) noexcept
    {
        const float n = std::sqrt(a.real() * a.real() + a.imag() * a.imag());
        return n > 1e-20f ? C { a.real() / n, a.imag() / n } : C { 1, 0 };
    }
    /** Straight up to 0.6, then a curve that never passes 1: feedback cannot run away. */
    static float soft(float v) noexcept
    {
        const float a = std::fabs(v);
        return a <= 0.6f ? v : std::copysign(0.6f + 0.4f * std::tanh((a - 0.6f) / 0.4f), v);
    }
    float through(Ap& a, float v, float g) noexcept
    {
        const float old = a.b[(size_t) ((w - a.d) & (kRoom - 1))], keep = v + old * g;
        a.b[(size_t) w] = keep;
        return old - keep * g;
    }

    double speed() const noexcept { return slow_ ? 1.0 / kSlow : 1.0; }
    double head() const noexcept { return slow_ ? (double) slowW + (double) slowPhase / kSlow : (double) fastW; }
    bool slow_ = false; // LOFI, for what starts now

    /** One stereo sample between the frames of a tape (cubic). */
    void read(bool fromSlow, double pos, float& l, float& r) const noexcept
    {
        const int64_t whole = (int64_t) pos; // (never negative, see backFrom)
        const float f = (float) (pos - (double) whole);
        const float a = f * (-0.5f + f * (1 - 0.5f * f)), b = 1 + f * f * (1.5f * f - 2.5f), c = f * (0.5f + f * (2 - 1.5f * f)), d = f * f * (0.5f * f - 0.5f);
        const size_t at = (size_t) ((whole - 1) & kMask);
        if (fromSlow)
        {
            const float* t = slow.data() + at;
            l = r = t[0] * a + t[1] * b + t[2] * c + t[3] * d;
            return;
        }
        const float* t = fast.data() + at * 2;
        l = t[0] * a + t[2] * b + t[4] * c + t[6] * d;
        r = t[1] * a + t[3] * b + t[5] * c + t[7] * d;
    }

    Settings settings(const PlugParams& p, const PlugIo& io, int i) const noexcept
    {
        return { clamp01(p.v[1] + cvAt(io, 0, i)), clamp01(p.v[2] + cvAt(io, 1, i)), clamp01(p.v[4] + cvAt(io, 2, i)), clamp01(p.v[5] + cvAt(io, 3, i)) };
    }
    /** How far DENSITY is from the middle, 0..1, with a small rest there. */
    static double away(double density) noexcept { return std::clamp((std::fabs(density - 0.5) - 0.02) / 0.48, 0.0, 1.0); }
    /** The chance that a repeat or a frame brings something new. */
    static double renew(double density) noexcept { const double a = away(density) / 0.8; return std::min(1.0, a * a); }
    double step(const PlugParams& p) const noexcept
    {
        const double semis = p.v[3] + (p.patched & 4 ? midi - 60 : 0);
        return std::exp2(std::clamp(semis, -48.0, 48.0) / 12) * speed();
    }
    /** Tape samples behind the recording head where `len` samples can play at `st` without touching it from either side. */
    double backFrom(double pos, double len, double st, double more = 0) const noexcept
    {
        const double reach = len * st + 8 + more, last = kTape - 64 - len * std::max(0.0, speed() - st), have = std::min(std::floor(head() / kFill) * kFill, last); // (in steps: the place holds still while the tape fills)
        return std::min(last, reach + pos * pos * std::max(0.0, have - reach));
    }
    /** The longest a grain can be: at high speeds it would use up the tape. */
    static double fits(double len, double st) noexcept { return std::floor(std::clamp(len, 64.0, 0.45 * kTape / st)); }

    Grain* spawn(Mode kind, double pos, double st, double len, double ramp, bool must) noexcept
    {
        if (!must && busy >= kBusy) return nullptr;
        for (Grain& g : all)
            if (!g.on)
            {
                g = {};
                g.pos = pos + 4.0 * kTape, g.step = st, g.age = 0, g.len = (float) len, g.ramp = (float) (1 / ramp);
                g.kind = kind, g.slow = slow_, g.on = true;
                ++busy;
                return &g;
            }
        return nullptr;
    }
    /** Fades out what plays, except grains of the mode `keep`. */
    void cutAll(int keep, double samples) noexcept
    {
        for (Grain& g : all)
            if (g.on && g.kind != keep && g.cutStep <= 0) g.cutStep = (float) (1 / samples);
    }
    static void pan(Grain& g, double p) noexcept { g.l = (float) std::sqrt(1 - p), g.r = (float) std::sqrt(1 + p); }

    void newGrain(const PlugParams& p, const Settings& s, bool frozen, bool must) noexcept
    {
        const double st = step(p), len = fits(grainSize(s.size), st), round = std::min(1.0, s.texture / 0.7);
        const double ramp = std::min(len / 2, std::max(0.002 * sr, len * (0.03 + 0.47 * round)));
        // the same place again and again, but not in step with the tape: a few ms apart, or the grains would hum at their own rate
        const double loose = !must && (frozen || std::fabs(st - speed()) > 1e-9) ? 0.008 * sr * speed() : 0;
        const double wander = bi() * (p.v[8] * p.v[8] * 0.06 * kTape + loose);
        const double back1 = std::clamp(backFrom(s.pos, len, st) + wander, len * st + 8, kTape - 64 - len * std::max(0.0, speed() - st));
        const double pos = head() - back1, place = bi() * p.v[8] * 0.95;
        bool same = false;
        for (const Grain& g : all)
            if (g.on && g.kind == grains && g.slow == slow_ && std::fabs(g.step - st) < 1e-9 && std::fabs(g.pos - 4.0 * kTape - pos) < 4) same = true;
        if (busy > 0) kinTo += ((same ? 1.0f : 0.0f) - kinTo) * 0.3f;
        if (Grain* g = spawn(grains, pos, st, len, ramp, must)) pan(*g, place);
    }
    double grainSize(double size) const noexcept { return 0.015 * std::exp2(6 * size) * sr; }

    /** Near `want`, the place on the tape that continues best from `from` (both are looked at `ahead` samples on). */
    double fit(double from, double want, double ahead) const noexcept
    {
        if (std::fabs(from - want) < 2) return from;
        const int n = kFit / kCoarse, wide1 = 3 * n;
        std::array<float, (size_t) kFit> a;
        std::array<float, (size_t) kFit * 3> b;
        const auto fetch = [&](double pos, int count, float* to) {
            const int64_t start = (int64_t) (pos + ahead) + 4 * (int64_t) kTape;
            for (int k = 0; k < count; ++k)
            {
                const size_t at = (size_t) ((start + k) & kMask);
                to[k] = slow_ ? slow[at] : fast[at * 2] + fast[at * 2 + 1];
            }
        };
        fetch(from - kFit / 2, kFit, a.data());
        fetch(want - kFit / 2 - kFit, kFit * 3, b.data());
        std::array<float, (size_t) (kFit / kCoarse)> ca;
        std::array<float, (size_t) (kFit / kCoarse) * 3> cb;
        for (int k = 0; k < n; ++k) ca[(size_t) k] = a[(size_t) k * 4] + a[(size_t) k * 4 + 1] + a[(size_t) k * 4 + 2] + a[(size_t) k * 4 + 3];
        for (int k = 0; k < wide1; ++k) cb[(size_t) k] = b[(size_t) k * 4] + b[(size_t) k * 4 + 1] + b[(size_t) k * 4 + 2] + b[(size_t) k * 4 + 3];
        const auto score = [](const float* u, const float* v, int count) {
            std::array<float, 8> c {}, e {};
            for (int k = 0; k < count; k += 8)
                for (size_t j = 0; j < 8; ++j) c[j] += u[(size_t) k + j] * v[(size_t) k + j], e[j] += v[(size_t) k + j] * v[(size_t) k + j];
            float cs = 0, es = 1e-9f;
            for (size_t j = 0; j < 8; ++j) cs += c[j], es += e[j];
            return cs / std::sqrt(es);
        };
        int best = n;
        float top = score(ca.data(), cb.data() + n, n) * 1.02f + 1e-9f; // (where it was wanted, unless another is better)
        for (int k = 0; k < 2 * n; ++k)
            if (const float s = score(ca.data(), cb.data() + k, n); s > top) top = s, best = k;
        const int mid = best * kCoarse;
        int fine = mid;
        top = -1e30f;
        for (int k = std::max(0, mid - kCoarse); k <= std::min(2 * kFit, mid + kCoarse); ++k)
            if (const float s = score(a.data(), b.data() + k, kFit); s > top) top = s, fine = k;
        // whole tape samples from one to the other: `from` keeps its fraction
        return std::floor(want + ahead) + (from + ahead - std::floor(from + ahead)) - ahead + (fine - kFit);
    }
    void newWindow(const PlugParams& p, const Settings& s, bool frozen, bool trig) noexcept // STRETCH
    {
        const double st = step(p), half = std::floor(fits(0.03 * std::exp2(3.75 * s.size) * sr, st) / 2), len = 2 * half;
        const double pace = std::min(1.0, 1.25 * away(s.density)), room = kFit * 1.5;
        wait = (int) half;
        if (trig) walk = 0, live = true;
        if (away(s.density) > 0) live = true;
        if (!live) { lastPos = -1; return; }
        double from = backFrom(s.pos, len, st, room), b = from + walk;
        const double last = kTape - 64 - room - len, first = len * st + 8 + room;
        if (b > last || b < first)
        {
            walk = 0, b = from;
            if (away(s.density) <= 0 && !frozen) { live = false, lastPos = -1; return; } // the tape has run over the place that it held
        }
        walk += half * speed() * ((frozen ? 0 : 1) - pace);
        if (s.density > 0.5) b = std::clamp(b + bi() * std::pow(away(s.density), 3) * 0.3 * sr * speed(), first, std::max(first, last));
        double pos = head() - b;
        if (lastPos > 0 && std::fabs(lastStep - st) < 1e-9) pos = fit(lastPos, pos, half * st / 2);
        else if (lastPos > 0) pos = std::floor(pos);
        spawn(stretch, pos, st, len, half, true);
        lastPos = pos + half * st, lastStep = st;
    }
    void newPiece(const PlugParams& p, const Settings& s, bool frozen, bool trig, bool again) noexcept // LOOP
    {
        const double st = step(p), len = fits(0.03 * std::exp2(7 * s.size) * sr, st), edge = std::floor(std::min(0.008 * sr, len / 4)), whole = len + edge;
        const double chance = renew(s.density), h = head();
        const bool first = !live;
        if (trig || chance > 0) live = true;
        wait = kTick; // (look again soon)
        if (!live) return;
        bool fresh = trig || first || chance >= 1 || (chance > 0 && !again && heard < 1e-4f); // (not five times the same silence)
        if (!fresh && !again) fresh = s.density < 0.5 ? repeats >= std::lround(1 / std::max(chance, 1e-6)) : unit() < chance;
        const double oldest = h + (frozen ? 0 : whole * speed()) - kTape + 64;
        if (!fresh && pieceAt < oldest) // the tape runs over it
        {
            if (chance <= 0) { live = false; return; }
            fresh = true;
        }
        if (fresh) pieceAt = h - backFrom(s.pos, whole, st), repeats = 0;
        else pieceAt = std::min(pieceAt, h - whole * st - 8);
        ++repeats, heard = 0;
        if (trig || again) cutAll(-1, edge);
        if (Grain* g = spawn(loop, pieceAt, st, whole, edge, true)) pan(*g, side * 0.8 * p.v[8]);
        side = -side;
        wait = (int) len;
    }

    // ---- spectral: one frame each kHop samples, made in four steps ----
    void grab(int ch) noexcept // two frames, one hop apart as they will sound, in one transform
    {
        const double b0 = framePos - kHop * frameStep;
        for (int i = 0; i < kSize; ++i)
        {
            float a[2], b[2];
            read(frameSlow, framePos + i * frameStep, a[0], a[1]);
            read(frameSlow, b0 + i * frameStep, b[0], b[1]);
            const float h = hann[(size_t) i];
            work[(size_t) i] = { a[ch] * h, b[ch] * h };
        }
        fft.transform(work.data(), false);
        Bins &now = x[(size_t) ch], &old = before[(size_t) ch];
        for (int k = 0; k < kBins; ++k)
        {
            const C u = work[(size_t) k], v = std::conj(work[(size_t) ((kSize - k) & (kSize - 1))]), d = (u - v) * 0.5f;
            now[(size_t) k] = (u + v) * 0.5f, old[(size_t) k] = { d.imag(), -d.real() };
        }
    }
    void renewBins() noexcept
    {
        for (size_t k = 0; k < kBins; ++k) power[k] = std::norm(x[0][k]) + std::norm(x[1][k]);
        // each bin belongs to the nearest peak and turns with it, so a tone stays one tone
        int prev = -1;
        const auto at = [&](int k) { return k < 0 || k >= kBins ? 0.0f : power[(size_t) k]; };
        for (int k = 0; k < kBins; ++k)
        {
            if (!(at(k) > at(k - 1) && at(k) >= at(k + 1) && at(k) > at(k - 2) && at(k) >= at(k + 2))) continue;
            for (int j = std::max(prev, 0); j <= k; ++j) peak[(size_t) j] = prev >= 0 && j <= (prev + k) / 2 ? prev : k;
            prev = k;
        }
        for (int j = std::max(prev, 0); j < kBins; ++j) peak[(size_t) j] = prev < 0 ? j : prev;

        const double ringTime = 0.05 * std::exp2(8 * frameSize), chance = renew(frameDens);
        const float ring = (float) std::pow(10, -3.0 * kHop / (sr * ringTime));
        const bool steady = frameDens < 0.5;
        bool every = frameAll || chance >= 1;
        if (!every && steady && chance > 0 && --hopsLeft <= 0) every = true;
        if (every) hopsLeft = (int) std::lround(1 / std::max(chance, 1e-6));
        const uint32_t limit = steady || chance <= 0 ? 0 : (uint32_t) (chance * 4294967295.0);
        for (uint32_t& d : dice) unit(), d = rng;

        int owner = -1;
        bool take = false;
        C rot { 1, 0 }, go { 1, 0 };
        for (int k = 0; k < kBins; ++k)
        {
            const size_t i = (size_t) k;
            if (peak[i] != owner)
            {
                owner = peak[i];
                const size_t q = (size_t) owner;
                take = every || dice[q] < limit;
                if (take)
                {
                    go = one(mul(x[0][q], std::conj(before[0][q])) + mul(x[1][q], std::conj(before[1][q])));
                    const float had = std::norm(z[0][q]) + std::norm(z[1][q]);
                    // go on from the phase that sounds now; a hit starts with its own
                    rot = had < 0.03f * power[q] ? C { 1, 0 } : one(mul(turn[q], mul(z[0][q], std::conj(x[0][q])) + mul(z[1][q], std::conj(x[1][q]))));
                }
            }
            const C t = turn[i];
            bool louder = false;
            if (take) louder = power[i] >= (std::norm(z[0][i]) + std::norm(z[1][i])) * ring * ring;
            for (size_t c = 0; c < 2; ++c) z[c][i] = louder ? mul(x[c][i], rot) : mul(z[c][i], t) * ring;
            if (louder) turn[i] = go;
            else if (std::norm(z[0][i]) + std::norm(z[1][i]) < 1e-16f) z[0][i] = z[1][i] = {};
        }
    }
    void render(int at) noexcept
    {
        // TEXTURE: to the left only the strongest stay, to the right the phases scatter into noise
        const float few = std::max(0.0f, 1 - 2 * frameTex), haze = std::max(0.0f, 2 * frameTex - 1);
        float top = 0;
        for (size_t k = 0; k < kBins; ++k) power[k] = std::norm(z[0][k]) + std::norm(z[1][k]), top = std::max(top, power[k]);
        const float least = top * 0.12f * few * few * few + 1e-30f, range = haze * haze * (kDice / 2);
        const float level = (1 + 0.45f * haze) / (1.5f * kSize);
        work.fill({});
        for (size_t k = 0; k < kBins; ++k)
        {
            const float g = level * (few > 0 ? power[k] / (power[k] + least) : 1);
            C l = z[0][k] * g, r = z[1][k] * g;
            if (haze > 0)
            {
                const C c = circle[(size_t) ((int) std::lround((float) ((int) (dice[k] >> 8 & 0xffff) - 32768) / 32768.0f * range) & (kDice - 1))];
                l = mul(l, c), r = mul(r, c);
            }
            if (k == 0 || k == kSize / 2) { work[k] = { l.real(), r.real() }; continue; }
            work[k] = { l.real() - r.imag(), l.imag() + r.real() };
            work[kSize - k] = { l.real() + r.imag(), r.real() - l.imag() };
        }
        fft.transform(work.data(), true);
        for (int i = 0; i < kSize; ++i)
        {
            const size_t to = (size_t) ((at + i) & (kSize - 1));
            const float h = hann[(size_t) i];
            out[0][to] += work[(size_t) i].real() * h, out[1][to] += work[(size_t) i].imag() * h;
        }
    }
    void spectralStage(int stage, int64_t f, const PlugParams& p, const Settings& s) noexcept
    {
        if (stage == 0)
        {
            ready = true;
            frameSlow = slow_, frameStep = step(p);
            framePos = head() - backFrom(s.pos, kSize + kHop, frameStep) + kHop * frameStep + 4.0 * kTape; // (the older frame reaches further back)
            frameAll = trigSeen, trigSeen = false;
            frameSize = (float) s.size, frameDens = (float) s.density, frameTex = (float) s.texture;
            grab(0);
        }
        else if (!ready) return; // came in the middle of a hop
        else if (stage == 1)
        {
            if (frameSlow) x[1] = x[0], before[1] = before[0];
            else grab(1);
        }
        else if (stage == 2) renewBins();
        else render((int) ((f + kStage) & (kSize - 1)));
    }

    void prepare(double rate1) noexcept
    {
        sr = rate1;
        const double ms = std::min(sr, 192000.0) / 1000;
        static constexpr double kMs[kAps] = { 4.3, 8.9, 14.7, 4.9, 8.1, 16.1, 5.9, 11.7, 2.3, 5.1, 7.9, 2.9, 4.7, 8.7 }, kLine[4] = { 29.3, 37.7, 43.1, 51.7 };
        for (size_t k = 0; k < kAps; ++k) ap[k].d = (int) (kMs[k] * ms) | 1;
        for (size_t k = 0; k < 4; ++k) line[k].d = (int) (kLine[k] * ms) | 1;
        thin1.set(0.138 * sr, 0.541, sr), thin2.set(0.138 * sr, 1.307, sr); // just under half the slow rate
        dampK = (float) (1 - std::exp(-kTau * 5200 / sr));
        low = (float) (1 - std::exp(-kTau * 25 / sr));
    }
    void tick(const PlugParams& p, const PlugIo& io, int i, bool first) noexcept
    {
        const Settings s = settings(p, io, i);
        // grains: how many overlap grows with the square of the way from the middle, so the middle is reached gradually
        const double a = away(s.density), st = step(p);
        rate = 16 * a * a / fits(grainSize(s.size), st);
        const bool tilted = mode == stretch || mode == loop;
        const double t = (s.texture - 0.5) * 2, f = t < 0 ? 18000 * std::exp2(6 * t) : 20 * std::exp2(8 * t);
        const bool high = t >= 0;
        tiltTo = tilted ? (float) std::min(1.0, std::fabs(t) * 6) : 0;
        if (tiltMix.now == 0 || first) tiltHigh = high, tiltF = f; // it changes sides while it is not heard
        else if (tiltHigh != high) tiltTo = 0;
        else tiltF += (f - tiltF) * 0.15;
        for (Svf& q : tilt) q.set(tiltF, 0.75, sr);
        tiltK = tilt[0].k;
        blurTo = mode == grains ? (float) clamp01((s.texture - 0.7) / 0.3) * 0.85f : 0;
        wideTo = mode == stretch || mode == spectral ? p.v[8] * 0.7f : 0;
        const double mix = clamp01(p.v[7] + cvAt(io, 4, i));
        dryTo = mix >= 1 ? 0 : (float) std::cos(mix * kTau / 4), wetTo = mix <= 0 ? 0 : (float) std::sin(mix * kTau / 4);
        for (size_t k = 0; k < 4; ++k) lineG[k] = (float) std::pow(10, -3 * line[k].d / (sr * (0.4 + 2.4 * verb.now)));
    }

public:
    explicit CloudLab(uint32_t h) : PlugState(h)
    {
        for (int i = 0; i < kSize; ++i) hann[(size_t) i] = (float) (0.5 - 0.5 * std::cos(kTau * i / kSize));
        for (int i = 0; i < kDice; ++i) circle[(size_t) i] = std::polar(1.0f, (float) (kTau * i / kDice));
        turn.fill({ 1, 0 });
    }
    void onStop() noexcept override { freezeEnd = -1e30; }
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        const auto& v = p.v;
        bool first = false;
        if (sr != io.grid->sr) prepare(io.grid->sr), first = true;
        const float quick = (float) (1 - std::exp(-1 / (0.004 * sr))), recStep = (float) (1 / (0.005 * sr)), fadeStep = (float) (1 / (0.015 * sr));
        const int wanted = std::clamp((int) std::lround(v[0]), 0, 3);
        slow_ = v[6] > 0.5;
        if (wanted != mode)
        {
            if (mode >= 0) cutAll(wanted, 0.015 * sr);
            mode = wanted, live = false, wait = 0, walk = 0, lastPos = -1, due1 = need = 1, trigSeen = false;
        }
        for (int i = 0; i < io.n; ++i)
        {
            const int64_t f = io.f0 + i;
            const double t = io.grid->at(f);
            Event e;
            bool trig = false, note = false;
            while (due(t, e))
            {
                if (e.port == 0) trig = true;
                else if (e.port == 1) freezeEnd = std::max(freezeEnd, e.time + std::max(0.02, e.dur));
                else note = note || e.midi != midi, midi = e.midi;
            }
            const bool frozen = v[11] > 0.5 || t < freezeEnd;
            if (first || f % kTick == 0)
            {
                tick(p, io, i, first);
                if (first) dryG.now = dryTo, wetG.now = wetTo, verb.now = v[10], fbk.now = v[9], wide.now = wideTo, blurMix.now = blurTo, tiltMix.now = tiltTo;
                first = false;
            }

            // record: the edges of a freeze are faded on the tape
            rec = std::clamp(rec + (frozen ? -recStep : recStep), 0.0f, 1.0f);
            const float dry[2] = { io.l[i], io.r[i] };
            if (rec > 0)
            {
                const float l = (dry[0] + back[0]) * rec, r = (dry[1] + back[1]) * rec;
                const size_t at = (size_t) (fastW & kMask);
                fast[at * 2] = l, fast[at * 2 + 1] = r;
                if (at < 4) fast[(at + kTape) * 2] = l, fast[(at + kTape) * 2 + 1] = r;
                ++fastW;
                const float m = (float) thin2.low(thin1.low((l + r) * 0.5));
                if (++slowPhase == kSlow)
                {
                    slowPhase = 0;
                    const size_t to = (size_t) (slowW & kMask);
                    slow[to] = m;
                    if (to < 4) slow[to + kTape] = m;
                    ++slowW;
                }
            }

            // what starts now
            if (mode == grains)
            {
                due1 += rate;
                if (trig) newGrain(p, settings(p, io, i), frozen, true);
                if (rate > 0 && due1 >= need)
                {
                    const Settings s = settings(p, io, i);
                    due1 = std::min(due1 - need, 1.0);
                    need = s.density < 0.5 ? 1 : std::clamp(-std::log(unit() + 1e-9), 0.05, 3.0); // steady or by chance
                    newGrain(p, s, frozen, false);
                }
                else if (rate <= 0) due1 = std::min(due1, 1.0);
            }
            else if (mode == stretch)
            {
                if (trig && !live) wait = 0;
                trigSeen = trigSeen || trig;
                if (--wait <= 0) newWindow(p, settings(p, io, i), frozen, trigSeen), trigSeen = false;
            }
            else if (mode == loop)
            {
                const bool again = note && live;
                if (--wait <= 0 || trig || again) newPiece(p, settings(p, io, i), frozen, trig, again);
            }
            else trigSeen = trigSeen || trig;

            // play the grains
            float L = 0, R = 0, cloudL = 0, cloudR = 0, sum = 0, squares = 0;
            if (busy > 0)
                for (Grain& g : all)
                {
                    if (!g.on) continue;
                    float win = smooth(std::min({ 1.0f, g.age * g.ramp, (g.len - g.age) * g.ramp }));
                    if (g.cutStep > 0) win *= smooth(g.cut), g.cut -= g.cutStep;
                    float a, b;
                    read(g.slow, g.pos, a, b);
                    a *= win * g.l, b *= win * g.r;
                    if (g.kind == grains) cloudL += a, cloudR += b, sum += win, squares += win * win;
                    else L += a, R += b, heard = std::max(heard, std::fabs(a) + std::fabs(b));
                    g.pos += g.step, g.age += 1;
                    if (g.age >= g.len || g.cut <= 0) g.on = false, --busy;
                }
            kin.to(kinTo, quick);
            if (sum > 0)
            {
                const float all2 = squares + kin.now * (sum * sum - squares), level = all2 > 1 ? 1 / std::sqrt(all2) : 1;
                L += cloudL * level, R += cloudR * level;
            }
            if (mode == spectral || fade > 0)
            {
                if (fade <= 0) // from silence
                {
                    for (Bins& b : z) b.fill({});
                    for (auto& o : out) o.fill(0);
                    turn.fill({ 1, 0 }), ready = false, hopsLeft = 0;
                }
                fade = std::clamp(fade + (mode == spectral ? fadeStep : -fadeStep), 0.0f, 1.0f);
                const size_t at = (size_t) (f & (kSize - 1));
                L += out[0][at] * smooth(fade), R += out[1][at] * smooth(fade);
                out[0][at] = out[1][at] = 0;
                if (f % kStage == 0) spectralStage((int) ((f / kStage) & 3), f, p, settings(p, io, i));
            }

            // tone, blur, width
            tiltMix.to(tiltTo, quick), blurMix.to(blurTo, quick), wide.to(wideTo, quick);
            float wet[2] = { L, R };
            for (size_t c = 0; c < 2; ++c)
            {
                if (tiltMix.now > 0)
                {
                    const double lowPart = tilt[c].low(wet[c]);
                    const float y = (float) (tiltHigh ? wet[c] - tiltK * tilt[c].band - lowPart : lowPart);
                    wet[c] += (y - wet[c]) * tiltMix.now;
                }
                float y = wet[c];
                for (size_t k = 0; k < 3; ++k) y = through(ap[c * 3 + k], y, 0.6f);
                wet[c] += (y - wet[c]) * blurMix.now;
            }
            const float apart = through(ap[7], through(ap[6], (wet[0] + wet[1]) * 0.5f, 0.5f), -0.5f) * wide.now;
            wet[0] = (wet[0] + apart), wet[1] = (wet[1] - apart); // left + right stays as it was

            // back onto the tape
            fbk.to(v[9], quick);
            for (size_t c = 0; c < 2; ++c)
            {
                bass[c] += (wet[c] - bass[c]) * low;
                back[c] = fbk.now > 0 ? soft((wet[c] - bass[c]) * fbk.now * 0.96f) : 0;
            }

            // the small reverb
            verb.to(v[10], quick);
            float room[2] = { wet[0], wet[1] };
            for (size_t c = 0; c < 2; ++c)
                for (size_t k = 0; k < 3; ++k) room[c] = through(ap[8 + c * 3 + k], room[c], 0.6f);
            std::array<float, 4> y;
            for (size_t k = 0; k < 4; ++k)
            {
                const float old = line[k].b[(size_t) ((w - line[k].d) & (kRoom - 1))];
                damp[k] += (old - damp[k]) * dampK;
                y[k] = damp[k] * lineG[k];
            }
            const float half = (y[0] + y[1] + y[2] + y[3]) * 0.5f;
            for (size_t k = 0; k < 4; ++k) line[k].b[(size_t) w] = room[k & 1] * 0.6f + y[k] - half;
            const float tail = verb.now, clear = 1 - 0.4f * tail * tail;
            wet[0] = wet[0] * clear + (y[0] - y[2]) * tail, wet[1] = wet[1] * clear + (y[1] - y[3]) * tail;
            w = (w + 1) & (kRoom - 1);

            dryG.to(dryTo, quick), wetG.to(wetTo, quick);
            io.l[i] = dry[0] * dryG.now + wet[0] * wetG.now;
            io.r[i] = dry[1] * dryG.now + wet[1] * wetG.now;
        }
    }
};

// ---------------- BINDER: a one-knob bus compressor ----------------
// v: amount, limit (0/1)
// events: none
// cv: none
// outputs: out (io.l), and io.r; gates: none; taps: none
//
// One gain for both sides. It follows the power of the louder side without its deep bass, so a kick does not pull the rest
// down. A long loud stretch loads a second, slow release: single hits let go at once, a dense mix is held evenly.
// The limiter looks 1 ms ahead: with LIMIT on, the sound comes that much later.
class Binder final : public PlugState
{
    static constexpr int kTick = 16, kMaxLook = 256;
    static constexpr float kTop = 0.94405f; // -0.5 dBFS
    double sr = 0;
    float bassK = 0, powerK = 0, upFast = 0, downFast = 0, upSlow = 0, downSlow = 0, power = 0;
    std::array<float, 2> bass {};
    double amount = 0, fastDb = 0, slowDb = 0;
    float gain = 1, gainEnd = 1, gainStep = 0;

    int look = 48;
    std::array<std::array<float, kMaxLook>, 2> late {};
    std::array<float, kMaxLook> least {}; // the lowest gain ahead: a rising queue of (value, time)
    std::array<uint32_t, kMaxLook> leastAt {};
    uint32_t from = 0, to = 0, now = 0;
    std::array<double, kMaxLook> eased {};
    double sum = 0, ease = 1, easeK = 0;
    float limit = -1;

    /** Level in, level lost (dB): a soft bend at the threshold. */
    static double lost(double db, double a) noexcept
    {
        constexpr double knee = 10;
        const double slope = 1 - 1 / (1 + 4 * a), over = db - (-9 - 22 * a);
        if (over <= -knee / 2) return 0;
        return slope * (over >= knee / 2 ? over : (over + knee / 2) * (over + knee / 2) / (2 * knee));
    }
    void prepare(double rate) noexcept
    {
        sr = rate;
        const auto k = [&](double sec, double per = 1) { return (float) (1 - std::exp(-per / (sec * sr))); };
        bassK = (float) (1 - std::exp(-kTau * 90 / sr)), powerK = k(0.003);
        upFast = k(0.008, kTick), downFast = k(0.12, kTick), upSlow = k(0.6, kTick), downSlow = k(1.0, kTick);
        easeK = 1 - std::exp(-1 / (0.07 * sr));
        look = std::clamp((int) std::lround(0.001 * sr), 8, kMaxLook - 2);
        eased.fill(1), sum = look, ease = 1, from = to = now = 0;
    }
    void tick(double wanted) noexcept
    {
        amount += (wanted - amount) * 0.05;
        if (std::fabs(wanted - amount) < 1e-4) amount = wanted;
        if (!std::isfinite(power)) power = 0, bass.fill(0);
        const double db = lost(10 * std::log10((double) power + 1e-12), amount);
        // the further over, the quicker: a gentle rise keeps its front, a hard hit does not jump out
        const double jump = db - fastDb;
        fastDb += jump * (jump > 0 ? std::min(0.5, upFast * (1 + jump / 3)) : downFast);
        slowDb += (db * 0.7 - slowDb) * (db * 0.7 > slowDb ? upSlow : amount <= 0 ? downFast : downSlow);
        if (amount <= 0 && fastDb < 1e-3 && slowDb < 1e-3) fastDb = slowDb = 0;
        // make-up: what a mix at a usual level loses comes back
        gain = gainEnd;
        gainEnd = (float) std::pow(10, (lost(-11.5, amount) * 0.9 - std::max(fastDb, slowDb)) / 20);
        gainStep = (gainEnd - gain) / kTick;
    }

public:
    using PlugState::PlugState;
    void process(const PlugParams& p, PlugIo& io) noexcept override
    {
        const auto& v = p.v;
        if (sr != io.grid->sr) prepare(io.grid->sr), amount = clamp01(v[0]), tick(amount), gain = gainEnd, gainStep = 0;
        const float on = v[1] > 0.5 ? 1.0f : 0.0f, limitStep = (float) (1 / (0.005 * sr));
        if (limit < 0) limit = on;
        for (int i = 0; i < io.n; ++i)
        {
            if ((io.f0 + i) % kTick == 0) tick(clamp01(v[0]));
            float x[2] = { io.l[i], io.r[i] }, most = 0;
            for (size_t c = 0; c < 2; ++c)
            {
                bass[c] += (x[c] - bass[c]) * bassK;
                const float h = x[c] - bass[c] * 0.8f;
                most = std::max(most, h * h);
            }
            power += (most - power) * powerK;
            gain += gainStep;
            x[0] *= gain, x[1] *= gain;

            // the limiter always runs, so that it can come in at any time
            const float top = std::max(std::fabs(x[0]), std::fabs(x[1])), need = top > kTop ? kTop / top : 1.0f;
            while (to != from && least[(to - 1) % kMaxLook] >= need) --to;
            least[to % kMaxLook] = need, leastAt[to % kMaxLook] = now, ++to;
            if (now - leastAt[from % kMaxLook] >= (uint32_t) look) ++from;
            const double low = least[from % kMaxLook];
            ease = std::min(low, ease + (1.0000001 - ease) * easeK);
            if (low >= 1 && ease > 1 - 1e-5) ease = 1;
            ease = std::floor(ease * 1073741824.0) / 1073741824.0; // whole steps: the running sum below stays exact
            const size_t slot = now % kMaxLook;
            sum += ease - eased[(now - (uint32_t) look) % kMaxLook];
            eased[slot] = ease;
            late[0][slot] = x[0], late[1][slot] = x[1];
            const size_t then = (now - (uint32_t) look + 1) % kMaxLook;
            const float hold = (float) (sum / look);
            ++now;

            limit = std::clamp(limit + (on > limit ? limitStep : on < limit ? -limitStep : 0.0f), 0.0f, 1.0f);
            for (size_t c = 0; c < 2; ++c)
            {
                const float y = limit > 0 ? std::clamp(late[c][then] * hold, -kTop, kTop) : 0.0f;
                (c ? io.r : io.l)[i] = limit >= 1 ? y : limit <= 0 ? x[c] : x[c] + (y - x[c]) * limit;
            }
        }
    }
};
} // namespace

std::shared_ptr<PlugState> makeCloudLab(uint32_t h) { return std::make_shared<CloudLab>(h); }
std::shared_ptr<PlugState> makeBinder(uint32_t h) { return std::make_shared<Binder>(h); }
} // namespace phase
