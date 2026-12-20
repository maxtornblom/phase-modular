#include "Sequencers.h"

#include "phase/Theory.h"

#include <algorithm>
#include <cmath>

namespace phase
{
namespace
{
/** Steps since the start (or the last reset) for `tick` (a reset makes the next tick step 0). */
int64_t relOf(const Tick& tick, int64_t& stepBase, bool& resetPending) noexcept
{
    const int64_t idx = tick.index < 0 ? 0 : tick.index;
    if (resetPending)
    {
        resetPending = false;
        stepBase = idx;
    }
    return std::max<int64_t>(0, idx - stepBase);
}
inline uint8_t midiByte(double m) noexcept { return (uint8_t) std::clamp(std::round(m), 0.0, 127.0); }
} // namespace

void AcidSeqState::onClock(const AcidSeqParams& p, const Harmony& h, const Tick& tick, ModuleHost& host) noexcept
{
    const int len = std::clamp(std::min(p.length, p.count), 1, kMaxSteps);
    if (p.count == 0) return;
    const int s = (int) (relOf(tick, stepBase, resetPending) % len);
    const Step& st = p.steps[s];
    if (st.w <= 0) return; // a rest: no gate
    const double midi = 12 * (p.octave + 1) + h.key + std::clamp(st.deg, 0, 12) + 12 * std::clamp(st.oct, -1, 1) + p.transpose + key.at(tick.time);
    const NoteEvent ev { tick.time, midi, st.acc ? 1.0 : 0.75, tick.dur * (st.slide ? 1.02 : 0.5), st.slide, st.acc };
    host.note(handle, ev.time, midiByte(midi), (float) ev.vel, (float) ev.dur);
    host.emitNotePort(handle, 0, ev); // CV (with the slide / accent flags)
    host.emitNotePort(handle, 1, ev); // GATE
    if (st.acc) host.emitNotePort(handle, 2, ev);
    if (st.slide) host.emitNotePort(handle, 3, ev);
    host.activity(handle, ev.time, (float) s);
}

void ChordArpState::tones(ChordArpParams::Type type, int out[4]) noexcept
{
    static constexpr int kTones[5][4] = { { 0, 2, 4, 7 }, { 0, 2, 4, 6 }, { 0, 2, 4, 8 }, { 0, 3, 4, 7 }, { 0, 4, 7, 11 } };
    for (int i = 0; i < 4; ++i) out[i] = kTones[(int) type][i];
}

void ChordArpState::onClock(const ChordArpParams& p, const Harmony& h, const Tick& tick, ModuleHost& host) noexcept
{
    const int len = std::clamp(p.arpLen, 1, kMaxSteps), every = std::clamp(p.every, 1, 8);
    const int64_t rel = relOf(tick, stepBase, resetPending);
    const int s = (int) (rel % len);
    const int64_t loop = rel / len;
    const int nChords = std::max<int>(1, (int) h.progression.size());
    const int root = h.progression.empty() ? 0 : h.progression[(size_t) ((loop / every) % nChords)];
    int t[4];
    tones(p.type, t);
    const double oct = 3 + std::clamp(p.oct, -2, 2), ks = key.at(tick.time);
    if (s == 0 && loop % every == 0) // a new chord: C1-C4, ROOT and C GATE for the whole chord
    {
        const double chordDur = len * every * tick.dur * std::clamp(p.gate, 0.05, 1.0);
        for (int k = 0; k < 4; ++k)
        {
            const double m = degreeToMidi(h.key, *h.scale, root + t[k], oct) + ks;
            host.emitNotePort(handle, (uint8_t) (2 + k), NoteEvent { tick.time, m, 0.7, chordDur, false, false });
        }
        const double rm = degreeToMidi(h.key, *h.scale, root, oct - 1) + ks;
        host.emitNotePort(handle, 6, NoteEvent { tick.time, rm, 0.8, chordDur, false, false });
        host.emitNotePort(handle, 7, NoteEvent { tick.time, rm, 0.8, chordDur, false, false });
    }
    if (!p.hasGrid) return;
    int row = -1;
    for (int r = kDrumLanes - 1; r >= 0; --r)
        if (p.grid.lanes[(size_t) r].w[(size_t) (s % kMaxSteps)] > 0)
        {
            row = r;
            break;
        }
    if (row < 0) return; // an empty column rests
    const int deg = root + t[row % 3] + (row >= 3 ? 7 : 0);
    const double midi = degreeToMidi(h.key, *h.scale, deg, oct) + ks;
    const double vel = std::clamp((double) p.grid.lanes[(size_t) row].v[(size_t) (s % kMaxSteps)], 0.3, 1.0);
    const NoteEvent ev { tick.time, midi, vel, tick.dur * std::clamp(p.gate, 0.05, 1.0), false, false };
    host.note(handle, ev.time, midiByte(midi), (float) ev.vel, (float) ev.dur);
    host.emitNotePort(handle, 0, ev); // CV
    host.emitNotePort(handle, 1, ev); // GATE
    host.activity(handle, ev.time, (float) s);
}

void ChanceSeqState::seed(uint32_t s) noexcept
{
    rng = Rng(s);
    for (int i = 0; i < kSteps; ++i)
    {
        for (int k = 0; k < 3; ++k)
        {
            t[i][k] = rng.next();
            x[i][k] = rng.next();
        }
        jit[i] = rng.next();
    }
}

void ChanceSeqState::onClock(const ChanceSeqParams& p, const Harmony& h, const Tick& tick, ModuleHost& host) noexcept
{
    const int s = (int) (relOf(tick, stepBase, resetPending) % std::clamp(p.length, 1, kSteps));
    if (rng.next() >= p.loop) // not kept: this step gets new values
    {
        for (int k = 0; k < 3; ++k)
        {
            t[s][k] = rng.next();
            x[s][k] = rng.next();
        }
        jit[s] = rng.next();
    }
    const double bias = std::clamp(p.tbias, 0.0, 1.0);
    const double chance[3] = { 0.15 + 0.6 * (1 - bias), 0.35, 0.15 + 0.6 * bias };
    const double at = tick.time + jit[s] * std::clamp(p.jitter, 0.0, 1.0) * tick.dur * 0.4;
    bool any = false;
    for (int k = 0; k < 3; ++k)
        if (t[s][k] < chance[k])
        {
            host.emitNotePort(handle, (uint8_t) k, NoteEvent { at, 60, 0.85, tick.dur * 0.5, false, false }); // T1-T3
            any = true;
        }
    for (int k = 0; k < 3; ++k) // X1-X3: a note every step
    {
        const double v = std::clamp(p.xbias + (x[s][k] - 0.5) * std::clamp(p.spread, 0.0, 1.0), 0.0, 1.0);
        const double midi = p.scale == -2 ? 36 + h.key + std::lround(v * 36)
                                          : degreeToMidi(h.key, p.scale >= 0 ? kScales[p.scale] : *h.scale, (int) std::lround(v * 21), 2);
        const NoteEvent ev { tick.time, midi, 0.8, tick.dur, false, false };
        if (k == 0) host.note(handle, ev.time, midiByte(midi), (float) ev.vel, (float) ev.dur);
        host.emitNotePort(handle, (uint8_t) (3 + k), ev);
    }
    if (any) host.activity(handle, at, (float) s);
}
} // namespace phase
