#include "Sequencers3.h"

#include "Bass.h" // Harmony
#include "phase/Theory.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace phase
{
namespace
{
inline uint8_t midiByte(double m) noexcept { return (uint8_t) std::clamp(std::round(m), 0.0, 127.0); }
inline double clamp01(double v) noexcept { return std::clamp(v, 0.0, 1.0); }

// SCALE: major, minor, pentatonic (minor), pelog (5 of its 7 notes in 12-TET), raga 1 (Bhairav), raga 2 (Todi)
constexpr Scale kRmScales[RandMemState::kScaleCount] = {
    { "major", 7, { 0, 2, 4, 5, 7, 9, 11 } }, { "minor", 7, { 0, 2, 3, 5, 7, 8, 10 } }, { "pent", 5, { 0, 3, 5, 7, 10 } },
    { "pelog", 5, { 0, 1, 3, 7, 8 } },        { "raga1", 7, { 0, 1, 4, 5, 7, 8, 11 } }, { "raga2", 7, { 0, 1, 3, 6, 7, 8, 11 } },
};

/** The scale note (key root `key`) nearest to MIDI note `m`. */
double nearestInScale(double m, int key, const Scale& s) noexcept
{
    const double rel = m - key;
    const int oct = (int) std::floor(rel / 12);
    double best = m, bestD = 1e9;
    for (int o = oct - 1; o <= oct + 1; ++o)
        for (int i = 0; i < s.n; ++i)
        {
            const double c = key + 12.0 * o + s.steps[i];
            if (const double dd = std::fabs(c - m); dd < bestD) bestD = dd, best = c;
        }
    return best;
}
} // namespace

const char* const RandMemState::kScaleIds[RandMemState::kScaleCount] = { "major", "minor", "pent", "pelog", "raga1", "raga2" };

// ---------------------------------------------------------------- glide queue

void RandMemState::Glide::push(double time, double v, double glide) noexcept
{
    if (n == kQueue) std::move(q + 1, q + kQueue, q), --n; // (full: the oldest goes)
    q[n++] = { time, v, glide };
}

double RandMemState::Glide::value(double t) const noexcept
{
    if (len <= 0 || t >= start + len) return to;
    double f = std::max(0.0, (t - start) / len);
    if (cosine) f = 0.5 - 0.5 * std::cos(std::numbers::pi * f);
    return from + (to - from) * f;
}

double RandMemState::Glide::at(double t) noexcept
{
    while (n > 0 && q[0].time <= t)
    {
        from = value(q[0].time);
        to = q[0].value, start = q[0].time, len = q[0].glide;
        std::move(q + 1, q + n, q);
        --n;
    }
    return value(t);
}

// ---------------------------------------------------------------- RANDMEM

void RandMemState::seed(uint32_t s) noexcept
{
    rng = Rng(s);
    ryRng = Rng(s ^ 0x5bd1e995u);
    for (Entry& e : mem) e = Entry {};
    for (Entry& e : xmem) e = Entry {};
    yq.cosine = true;
    slots = xticks = divCount = 0;
    last = state3 = 0;
    dirty = false;
    drawMarkov();
}

void RandMemState::stop() noexcept
{
    for (Glide& g : xq) g.n = 0;
    yq.n = 0;
}

void RandMemState::drawMarkov() noexcept
{
    for (auto& row : mk)
    {
        double sum = 0;
        for (double& v : row) sum += (v = 0.05 + rng.next());
        for (double& v : row) v /= sum;
    }
}

int RandMemState::selfSteps(const RandMemParams& p) const noexcept
{
    static constexpr int kSteps16[] = { 1, 2, 4, 8, 16 };
    return kSteps16[std::clamp(p.rate + (int) std::lround(cv[0] * 2), 0, 4)];
}

double RandMemState::pNew(const RandMemParams& p) const noexcept
{
    const double m = clamp01(p.memory + cv[4]);
    return (2 * m - 1) * (2 * m - 1);
}

uint8_t RandMemState::drawGates(const RandMemParams& p, double b) noexcept
{
    const double w[3] = { (1 - b) * (1 - b), 2 * b * (1 - b), b * b };
    auto pick = [&](const double* weights) {
        double sum = 0;
        for (int k = 0; k < 3; ++k) sum += weights[k];
        double u = rng.next() * sum;
        for (int k = 0; k < 2; ++k)
            if ((u -= weights[k]) < 0) return k;
        return 2;
    };
    auto one = [&](int k) {
        last = k;
        return (uint8_t) (1u << k);
    };
    switch (p.tmode)
    {
        default:
        case RandMemParams::coin: return one(pick(w));
        case RandMemParams::cluster: return one(slots > 0 && rng.next() < 0.6 ? last : pick(w));
        case RandMemParams::drums: // T1 on the beats, T2 on the backbeats, T3 fills (denser with BIAS)
        {
            const int pos = (int) (slots % 4);
            uint8_t g = 0;
            if (rng.next() < (pos == 0 ? 0.9 : pos == 3 ? 0.15 * b : 0.04)) g |= 1;
            if (rng.next() < (pos == 2 ? 0.85 : 0.04)) g |= 2;
            if (rng.next() < 0.1 + 0.75 * b) g |= 4;
            return g;
        }
        case RandMemParams::indep:
        {
            const double lean = b - 0.5, pk[3] = { 0.5 - lean, 0.5, 0.5 + lean };
            uint8_t g = 0;
            for (int k = 0; k < 3; ++k)
                if (rng.next() < pk[k]) g |= (uint8_t) (1u << k);
            return g;
        }
        case RandMemParams::divider: // T1 by chance, T2 every 2nd T1, T3 every 4th
        {
            if (rng.next() >= 1 - 0.8 * b) return 0;
            ++divCount;
            return (uint8_t) (1u | (divCount % 2 == 0 ? 2u : 0u) | (divCount % 4 == 0 ? 4u : 0u));
        }
        case RandMemParams::three: // a walk over three states, moving on with p = BIAS
            if (rng.next() < b) state3 = (state3 + (rng.next() < 0.5 ? 1 : 2)) % 3;
            return one(state3);
        case RandMemParams::markov:
        {
            double r[3];
            for (int k = 0; k < 3; ++k) r[k] = mk[last][k] * (w[k] + 0.1);
            return one(pick(r));
        }
    }
}

void RandMemState::emitX(const RandMemParams& p, const Harmony& h, double at, double dur, const double d[3], ModuleHost& host) noexcept
{
    const double b = clamp01(p.xbias), s = clamp01(p.spread + cv[2]), st = clamp01(p.steps + cv[3]);
    const Scale& sc = p.scale >= 0 && p.scale < kScaleCount ? kRmScales[p.scale] : *h.scale;
    for (int k = 0; k < 3; ++k)
    {
        double bk = b, sk = s;
        if (p.xmode == 1 && k == 1) bk = 1 - b, sk = s * 0.5;           // mid: X2 the other way, half as wide
        else if (p.xmode == 2) sk = s * (k + 1) / 3.0, bk = b + 0.25 * (k - 1); // tilt: X1 narrow and low .. X3 wide and high
        const double v01 = clamp01(bk + d[k] * sk);
        const double volts = p.xrange == 2 ? 10 * v01 - 5 : (p.xrange == 1 ? 5 : 2) * v01;
        const double raw = (p.xrange == 2 ? 60 : 48) + 12 * volts;
        const double midi = raw + st * (nearestInScale(raw, h.key, sc) - raw);
        xq[k].push(at, (midi - 60) / 12, (1 - st) * dur);
        const NoteEvent ev { at, midi, 0.8, dur, false, false };
        if (k == 0) host.note(handle, ev.time, midiByte(midi), (float) ev.vel, (float) ev.dur);
        host.emitNotePort(handle, (uint8_t) (3 + k), ev); // X1-X3
    }
}

void RandMemState::slot(const RandMemParams& p, const Harmony& h, double time, double dur, ModuleHost& host) noexcept
{
    const int len = std::clamp(p.length, 1, kSteps);
    const int s = (int) (slots % len);
    if (s == 0)
    {
        if (dirty && p.tmode == RandMemParams::markov && slots > 0) drawMarkov(); // a new loop after new values
        dirty = false;
    }
    Entry& e = mem[s];
    if (!e.valid || rng.next() < pNew(p))
    {
        e.valid = true;
        e.gates = drawGates(p, clamp01(p.tbias + cv[1]));
        for (double& v : e.d) v = (rng.next() + rng.next()) * 0.5 - 0.5;
        e.jit = rng.next();
        dirty = true;
    }
    else if (e.gates) // replayed: the stateful modes go on from what played
    {
        last = (e.gates & 1) ? 0 : (e.gates & 2) ? 1 : 2;
        state3 = last;
    }
    const double at = time + e.jit * clamp01(p.jitter) * 0.5 * dur;
    const double glen = std::clamp(p.gwidth, 0.05, 1.0) * dur;
    for (int k = 0; k < 3; ++k)
        if (e.gates & (1u << k)) host.emitNotePort(handle, (uint8_t) k, NoteEvent { at, 60, 0.85, glen, false, false }); // T1-T3
    if (e.gates)
    {
        if (!p.xclkPatched) emitX(p, h, at, dur, e.d, host);
        host.activity(handle, at, (float) s);
    }
    if (slots % 4 == 0) yq.push(time, 2 * ryRng.next() - 1, 4 * dur); // RY: a new target every 4 slots
    ++slots;
}

void RandMemState::onClock(const RandMemParams& p, const Harmony& h, const Tick& tick, ModuleHost& host) noexcept
{
    const int64_t idx = tick.index < 0 ? 0 : tick.index;
    if (p.trange == 0)
    {
        if (idx % 4 == 0) slot(p, h, tick.time, tick.dur * 4, host);
    }
    else if (p.trange == 2)
        for (int k = 0; k < 4; ++k) slot(p, h, tick.time + k * tick.dur / 4, tick.dur / 4, host);
    else
        slot(p, h, tick.time, tick.dur, host);
}

void RandMemState::onXClock(const RandMemParams& p, const Harmony& h, const Tick& tick, ModuleHost& host) noexcept
{
    const int s = (int) (xticks % std::clamp(p.length, 1, kSteps));
    Entry& e = xmem[s];
    if (!e.valid || rng.next() < pNew(p))
    {
        e.valid = true;
        for (double& v : e.d) v = (rng.next() + rng.next()) * 0.5 - 0.5;
    }
    emitX(p, h, tick.time, tick.dur, e.d, host);
    ++xticks;
}

void RandMemState::render(int count, const TimeGrid& grid, int64_t f0) noexcept
{
    for (int i = 0; i < count; ++i)
    {
        const double t = grid.at(f0 + i);
        for (int k = 0; k < 3; ++k) out[k][i] = (float) xq[k].at(t);
        out[3][i] = (float) yq.at(t);
    }
}

// ---------------------------------------------------------------- HARMONY

void HarmonyModState::tones(int color, int out[4]) noexcept
{
    static constexpr int kTones[6][4] = { { 0, 2, 4, 6 }, { 0, 2, 4, 7 }, { 0, 2, 6, 8 }, { 0, 3, 4, 6 }, { 0, 1, 2, 4 }, { 0, 4, 6, 10 } };
    const int c = std::clamp(color, 0, 5);
    for (int i = 0; i < 4; ++i) out[i] = kTones[c][i];
}

const HarmonyModState::Chord* HarmonyModState::chordAt(double t) const noexcept
{
    for (int i = nq - 1; i >= 0; --i)
        if (q[i].time <= t + 1e-9) return &q[i];
    return nq > 0 ? &q[0] : nullptr;
}

void HarmonyModState::onClock(const HarmonyModParams& p, const Harmony& h, const Tick& tick, ModuleHost& host) noexcept
{
    const int64_t idx = tick.index < 0 ? 0 : tick.index;
    if (resetPending)
    {
        resetPending = false;
        stepBase = idx;
        block = -1;
    }
    const int64_t span = 16 * (int64_t) std::clamp(p.bars, 1, 8);
    const int64_t pos = std::max<int64_t>(0, idx - stepBase) + std::clamp(p.push, 0, 4);
    const int64_t b = pos / span;
    if (b == block) return;
    block = b;
    const int len = std::clamp(p.len, 1, 8);
    const int slot = (int) (b % len);
    const int deg = p.deg[slot];
    const int key = p.key >= 0 ? p.key % 12 : h.key;
    const Scale& sc = p.scale >= 0 && p.scale < (int) std::size(kScales) ? kScales[p.scale] : *h.scale;
    int off[4];
    tones(p.color, off);

    double root = degreeToMidi(key, sc, deg, 4);
    while (root >= 60) root -= 12;
    while (root < 48) root += 12;
    Chord c;
    c.time = tick.time, c.key = key, c.sc = &sc, c.rootPc = ((int) root % 12 + 12) % 12;
    double stacked[4];
    for (int i = 0; i < 4; ++i)
    {
        c.degs[i] = deg + off[i];
        stacked[i] = root + degreeToSemis(sc, c.degs[i]) - degreeToSemis(sc, deg);
    }
    double out[4];
    std::copy(stacked, stacked + 4, out);
    if (p.lead && havePrev) // voice leading: the assignment (and octaves) with the least total movement
    {
        int perm[4] = { 0, 1, 2, 3 };
        double bestCost = 1e9, bestM[4] {};
        do
        {
            double cost = 0, m[4];
            for (int o = 0; o < 4; ++o)
            {
                const int pc = ((int) stacked[perm[o]] % 12 + 12) % 12;
                double bm = pc, bd = 1e9;
                for (int mm = pc + 36; mm <= 84; mm += 12) // the octaves of this pitch class inside 48..84
                {
                    if (mm < 48) continue;
                    if (const double d = std::fabs(mm - prev[o]); d < bd) bd = d, bm = mm;
                }
                m[o] = bm, cost += bd;
            }
            if (cost < bestCost - 1e-9) bestCost = cost, std::copy(m, m + 4, bestM);
        } while (std::next_permutation(perm, perm + 4));
        std::copy(bestM, bestM + 4, out);
    }
    std::copy(out, out + 4, prev);
    havePrev = true;

    if (nq == kQueue) std::move(q + 1, q + kQueue, q), --nq;
    q[nq++] = c;

    const double dur = (double) span * tick.dur;
    host.emitNotePort(handle, outChange, NoteEvent { tick.time, root, 1, 0.005, false, false });
    for (int i = 0; i < 4; ++i) host.emitNotePort(handle, (uint8_t) (outRoot + i), NoteEvent { tick.time, out[i], 0.7, dur, false, false });
    host.emitNotePort(handle, outBass, NoteEvent { tick.time, root - 12, 0.8, dur, false, false });
    host.activity(handle, tick.time, (float) slot);
}

void HarmonyModState::onNote(const HarmonyModParams& p, int input, const NoteEvent& ev, ModuleHost& host) noexcept
{
    if (input < 0 || input > 3) return;
    NoteEvent o = ev;
    if (const Chord* c = chordAt(ev.time))
    {
        if (p.bassIn == input) // the chord root in the octave nearest the input (a tie goes up)
        {
            const double lo = c->rootPc + 12 * std::floor((ev.midi - c->rootPc) / 12);
            o.midi = ev.midi - lo >= lo + 12 - ev.midi ? lo + 12 : lo;
        }
        else
        {
            const Scale& sc = *c->sc;
            const double rel = ev.midi - c->key;
            const int oct = (int) std::floor(rel / 12);
            double bestD = 1e9;
            int deg = 0;
            for (int ob = oct - 1; ob <= oct + 1; ++ob)
                for (int i = 0; i < sc.n; ++i)
                    if (const double d = std::fabs(c->key + 12.0 * ob + sc.steps[i] - ev.midi); d <= bestD) bestD = d, deg = ob * sc.n + i; // (ascending: a tie goes up)
            bool tone[12] {};
            for (int degc : c->degs) tone[((c->key + degreeToSemis(sc, degc)) % 12 + 12) % 12] = true;
            int found = deg;
            for (int j = 0; j <= sc.n; ++j) // along the scale: up first, so a tie goes up
            {
                if (tone[((c->key + degreeToSemis(sc, deg + j)) % 12 + 12) % 12]) { found = deg + j; break; }
                if (tone[((c->key + degreeToSemis(sc, deg - j)) % 12 + 12) % 12]) { found = deg - j; break; }
            }
            o.midi = c->key + degreeToSemis(sc, found);
        }
    }
    host.emitNotePort(handle, (uint8_t) (outIn + input), o);
}
} // namespace phase
