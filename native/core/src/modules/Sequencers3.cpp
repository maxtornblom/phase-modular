#include "Sequencers3.h"

#include "Bass.h" // Harmony
#include "phase/Semantics.h" // chordRootAt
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

// ---------------------------------------------------------------- MULTISEQ

void MultiSeqState::restart() noexcept
{
    resetPending = false;
    for (Track& t : tr) t.workLoop = -1, t.hitsIn = 0, t.pos = 0, t.hasNote = false, t.n = 0;
}

void MultiSeqState::onStart() noexcept
{
    restart();
    stepBase = lastStep = 0;
    epoch = 0;
    tickEnd = 0;
    muted = false;
    for (Track& t : tr) t.nVel = 0, t.held = 0;
}

void MultiSeqState::mute() noexcept
{
    muted = true;
    for (Track& t : tr) t.n = 0;
}

void MultiSeqState::stop() noexcept
{
    for (Track& t : tr) t.n = 0, t.nVel = 0;
}

const Step* MultiSeqState::pattern(const MultiSeqParams& p, int t, int len, int64_t loop) noexcept
{
    const MultiSeqTrack& tp = p.track[t];
    const Step* home = p.steps + MultiSeqParams::kSteps * t;
    if (tp.evolve <= 0) return home;
    Track& s = tr[t];
    const bool edited = s.workLoop < 0 || s.workLen != len || s.workSeed != tp.seed || s.workEvolve != tp.evolve
                        || !std::equal(home, home + MultiSeqParams::kSteps, s.home, [](const Step& a, const Step& b) {
                               return a.w == b.w && a.deg == b.deg && a.oct == b.oct && a.slide == b.slide && a.tie == b.tie && a.rat == b.rat;
                           });
    if (!edited && s.workLoop == loop) return s.work;
    const bool accumulate = tp.evolve > 0.9;
    if (edited || !accumulate) std::copy(home, home + MultiSeqParams::kSteps, s.work);
    std::copy(home, home + MultiSeqParams::kSteps, s.home);
    s.workLoop = loop, s.workLen = len, s.workSeed = tp.seed, s.workEvolve = tp.evolve;
    // the amount grows over 8 loops; every 8th is home again (unless accumulating)
    const double amount = tp.evolve * (double) (loop % 8) / 7;
    Rng rng(mixSeed(((uint64_t) (tp.seed ? (uint32_t) tp.seed : moduleSeed) << 8) | (uint64_t) t, (uint64_t) loop));
    for (int i = 0; i < len; ++i)
    {
        if (rng.next() >= amount * 0.35) continue;
        Step& a = s.work[i];
        Step& b = s.work[(i + 1) % len];
        switch (rng.int_(0, 3))
        {
            case 0: // a ghost hit on a rest (or a ratchet on a step that plays)
                if (a.w <= 0) { a.w = 0.4f, a.tie = false, a.deg = b.deg; break; }
                [[fallthrough]];
            case 1: a.rat = std::max(a.rat, 2); break;
            case 2: std::swap(a.deg, b.deg), std::swap(a.oct, b.oct); break;
            default: a.oct = a.oct > 0 ? 0 : a.oct < 0 ? 0 : (rng.next() < 0.5 ? -1 : 1); break;
        }
    }
    return s.work;
}

bool MultiSeqState::passes(const MultiSeqTrack& tp, int t, int64_t n) const noexcept
{
    // CHANCE as a function of the step number, so a tie or a slide can look ahead
    return tp.chance >= 1 || mixSeed(moduleSeed ^ 0x9c3au ^ ((uint64_t) epoch << 32), (uint64_t) n * 4 + (uint64_t) t) / 4294967296.0 < tp.chance;
}

void MultiSeqState::advance(const MultiSeqParams& p, const Harmony& h, int t, int64_t n, double time, double dur, int64_t globalStep,
                            int depth) noexcept
{
    const MultiSeqTrack& tp = p.track[t];
    Track& s = tr[t];
    const int len = std::clamp(tp.len, 1, MultiSeqParams::kSteps);
    const int pos = (int) (n % len);
    const Step* steps = pattern(p, t, len, n / len);
    const Step& st = steps[pos];
    s.pos = pos;
    moved = true;
    if (st.tie || st.w <= 0 || !passes(tp, t, n)) return; // (a tied step: the note before is already long enough)

    int ties = 0;
    while (pos + ties + 1 < len && steps[pos + ties + 1].tie) ++ties;
    const int next = pos + ties + 1; // a slide into the step after holds this note into it
    const Step& after = steps[next % len];
    const bool slide = (next < len || tp.evolve <= 0) && after.slide && !after.tie && after.w > 0 && passes(tp, t, n + ties + 1);

    auto late = [&](int at) { return at % len % 2 ? tp.swing * 0.5 * dur : 0.0; }; // SWING
    time += late(pos);
    double midi;
    const double shift = p.transPatched ? trans.at(time) : 0.0;
    const int oct = 12 * (tp.oct + std::clamp(st.oct, -1, 1));
    if (tp.mode != MultiSeqTrack::arp) midi = 48 + std::clamp(st.deg, 0, 12) + oct + shift + p.mroot;
    else
    {
        const Scale& sc = p.scale >= 0 && p.scale < (int) std::size(kScales) ? kScales[p.scale] : *h.scale;
        const int key = h.key + p.mroot;
        // chord tones as scale-degree offsets; the step's note counts through them and on into the next octave
        static constexpr int kTones[5][5] = { { 0, 2, 4 }, { 0, 2, 4, 6 }, { 0, 2, 4, 6, 8 }, { 0, 3, 4 }, { 0, 4 } };
        static constexpr int kCount[5] = { 3, 4, 5, 3, 2 };
        const int type = std::min<int>(tp.type, 4), idx = std::clamp(st.deg, 0, 12);
        const int tone = kTones[type][idx % kCount[type]] + sc.n * (idx / kCount[type]);
        const int src = tp.src - 1;
        double root = 0;
        bool given = false;
        if (src >= 0 && src != t && tr[src].hasNote) root = tr[src].note, given = true;
        else if (src < 0 && p.chordPatched && hasChord && time >= chordFrom - 1e-9) root = 60 + chordIn.at(time) + shift, given = true;
        if (given) // the root stays exact; the other tones keep the scale's intervals from its nearest degree
        {
            const int pc = (((int) std::lround(root) - key) % 12 + 12) % 12;
            int deg = 0, best = 99;
            for (int i = 0; i < sc.n; ++i)
                if (const int d = std::abs(sc.steps[i] - pc); std::min(d, 12 - d) < best) best = std::min(d, 12 - d), deg = i;
            midi = root + degreeToSemis(sc, deg + tone) - degreeToSemis(sc, deg) + oct;
        }
        else
        {
            const int deg = chordRootAt(h.progression, h.barsPerChord, globalStep + tp.ahead);
            midi = 48 + key + degreeToSemis(sc, deg + tone) + oct + shift;
        }
    }
    s.note = midi;
    s.hasNote = true;

    const int rat = std::clamp(st.rat, 1, 4);
    const double period = dur / rat;
    const bool acc = st.w >= 0.8f;
    double vel = std::clamp((double) st.w, 0.0, 1.0);
    if (tp.human > 0) vel *= 1 - tp.human * 0.35 * (mixSeed(moduleSeed ^ 0x51e7u ^ ((uint64_t) epoch << 32), (uint64_t) n * 4 + (uint64_t) t) / 4294967296.0);
    for (int k = 0; k < rat; ++k)
    {
        const bool last = k == rat - 1;
        double length = period * tp.gateLen;
        if (last && slide) length = period + ties * dur + 0.02 * dur + late(next) - late(pos); // (into a swung step)
        else if (last && ties > 0) length = period + (ties - 1) * dur + tp.gateLen * dur;
        const double at = time + k * period;
        if (s.n < kQueue) s.queue[s.n++] = { at, midi, vel, length, last && slide, acc };
        for (int f = 0; f < MultiSeqParams::kTracks; ++f) // the FOLLOW tracks of this one (a follow cycle is never entered)
            if (p.track[f].mode == MultiSeqTrack::follow && p.track[f].src == t + 1 && f != t && depth < MultiSeqParams::kTracks)
                advance(p, h, f, tr[f].hitsIn++, at, period, globalStep, depth + 1);
    }
}

void MultiSeqState::flush(double before, unsigned mask, ModuleHost& host) noexcept
{
    for (int t = 0; t < MultiSeqParams::kTracks; ++t)
    {
        if (!(mask & (1u << t))) continue;
        Track& s = tr[t];
        // take the due hits out before sending any: a note can come back in through CHORD and queue more
        Hit due[kQueue];
        int nDue = 0, kept = 0;
        for (int i = 0; i < s.n; ++i)
            if (s.queue[i].time >= before - 1e-9) s.queue[kept++] = s.queue[i];
            else due[nDue++] = s.queue[i];
        s.n = kept;
        for (int i = 0; i < nDue; ++i)
        {
            const Hit q = due[i];
            const NoteEvent ev { q.time, q.midi, q.vel, q.dur, q.slide, q.acc };
            host.note(handle, ev.time, midiByte(q.midi), (float) ev.vel, (float) ev.dur);
            host.emitNotePort(handle, (uint8_t) (2 * t), ev);     // CV
            host.emitNotePort(handle, (uint8_t) (2 * t + 1), ev); // GATE
            if (q.acc) host.emitNotePort(handle, (uint8_t) (8 + t), ev);
            if (s.nVel == kVel) std::move(s.vel + 1, s.vel + kVel, s.vel), --s.nVel; // (uncabled: the oldest goes)
            queueInsert(s.vel, s.nVel, { q.time, q.vel }, &Vel::time);
        }
    }
}

void MultiSeqState::activity(double time, ModuleHost& host) noexcept
{
    if (!moved) return;
    moved = false;
    host.activity(handle, time, (float) (tr[0].pos | tr[1].pos << 5 | tr[2].pos << 10 | tr[3].pos << 15)); // the four playheads, 0..31
}

void MultiSeqState::onClock(const MultiSeqParams& p, const Harmony& h, const Tick& tick, ModuleHost& host) noexcept
{
    const int64_t idx = tick.index < 0 ? 0 : tick.index;
    if (resetPending)
    {
        restart();
        stepBase = idx;
        ++epoch;
    }
    muted = false;
    lastStep = tick.globalStep;
    tickEnd = tick.time + tick.dur;
    const int64_t rel = std::max<int64_t>(0, idx - stepBase);
    if (p.count > 0)
    {
        bool done[MultiSeqParams::kTracks] {};
        for (int pass = 0; pass <= MultiSeqParams::kTracks; ++pass)
            for (int t = 0; t < MultiSeqParams::kTracks; ++t)
            {
                const MultiSeqTrack& tp = p.track[t];
                if (done[t] || tp.mode == MultiSeqTrack::follow) continue;
                // an ARP track waits for the track it takes its root from (cycles go in the last pass)
                int dep = tp.mode == MultiSeqTrack::arp ? tp.src - 1 : -1;
                for (int k = 0; k < MultiSeqParams::kTracks && dep >= 0 && p.track[dep].mode == MultiSeqTrack::follow; ++k) dep = p.track[dep].src - 1;
                if (pass < MultiSeqParams::kTracks && dep >= 0 && dep != t && !done[dep]) continue;
                done[t] = true;
                const int div = std::clamp(tp.div, 1, 128);
                if (rel % div == 0) advance(p, h, t, rel / div, tick.time, tick.dur * div, tick.globalStep);
            }
    }
    flush(tickEnd, 0xf, host);
    activity(tick.time, host);
}

void MultiSeqState::onNote(const MultiSeqParams& p, const Harmony& h, int input, const NoteEvent& ev, ModuleHost& host) noexcept
{
    if (input == 0) return trans.on(ev);
    if (!hasChord) hasChord = true, chordFrom = ev.time;
    chordIn.on(ev);
    if (p.count == 0 || muted) return;
    unsigned mask = 0; // the tracks a CHORD note drives: FOLLOW with SRC CHORD and their followers
    for (int f = 0; f < MultiSeqParams::kTracks; ++f)
    {
        int root = f;
        for (int k = 0; k < MultiSeqParams::kTracks && p.track[root].mode == MultiSeqTrack::follow && p.track[root].src > 0; ++k)
            root = p.track[root].src - 1;
        if (p.track[root].mode == MultiSeqTrack::follow && p.track[root].src == 0) mask |= 1u << f;
    }
    if (!mask) return;
    for (int f = 0; f < MultiSeqParams::kTracks; ++f)
        if (p.track[f].mode == MultiSeqTrack::follow && p.track[f].src == 0)
            advance(p, h, f, tr[f].hitsIn++, ev.time, ev.dur, lastStep);
    // up to the end of the current tick, later ticks send the rest (without a clock: the chord note's length)
    flush(tickEnd > ev.time ? tickEnd : ev.time + (tickEnd > 0 ? 1e-6 : ev.dur), mask, host);
    activity(ev.time, host);
}

void MultiSeqState::renderVel(int track, float* out, int count, const TimeGrid& grid, int64_t f0) noexcept
{
    Track& s = tr[std::clamp(track, 0, MultiSeqParams::kTracks - 1)];
    for (int i = 0; i < count; ++i)
    {
        const double t = grid.at(f0 + i);
        while (s.nVel > 0 && s.vel[0].time <= t)
        {
            s.held = s.vel[0].vel;
            std::move(s.vel + 1, s.vel + s.nVel, s.vel);
            --s.nVel;
        }
        out[i] = (float) s.held;
    }
}
} // namespace phase
