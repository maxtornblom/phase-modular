#include "DrumSeq.h"

#include "Drums.h" // LaneIdx
#include "phase/Semantics.h"

#include <algorithm>
#include <cmath>

namespace phase
{
// Same as DrumsState::vary (kept as a copy so the drum machine's byte-identical behaviour cannot drift).
void DrumSeqState::vary(const DrumSeqParams& p, int64_t bar) noexcept
{
    if (!p.hasPattern) return;
    const double v = p.variation;
    runtime = p.pattern;
    const int len = runtime.length;
    auto& L = runtime.lanes;
    for (int l : { kChh, kPerc, kSnare, kOhh })
    {
        if (rng.next() < v * 0.6)
        {
            const int s = (int) std::floor(rng.next() * len);
            L[(size_t) l].w[(size_t) s] = std::max(L[(size_t) l].w[(size_t) s], 0.85f);
            L[(size_t) l].v[(size_t) s] = (float) (0.45 + rng.next() * 0.3);
        }
        if (rng.next() < v * 0.3)
        {
            const int s = (int) std::floor(rng.next() * len);
            if (s % 4 != 0) L[(size_t) l].w[(size_t) s] = 0;
        }
    }
    if (bar % 8 == 7 && rng.next() < v * 1.6)
    {
        const int lane = rng.next() < 0.5 ? kSnare : kClap;
        for (int s = len - 4; s < len; ++s)
        {
            if (rng.next() < 0.8 && s >= 0)
            {
                L[(size_t) lane].w[(size_t) s] = 1;
                L[(size_t) lane].v[(size_t) s] = (float) (0.5 + (s - (len - 4)) * 0.12);
            }
        }
    }
    if (bar % 4 == 3 && rng.next() < v && len >= 2)
    {
        L[kOhh].w[(size_t) (len - 2)] = 1;
        L[kOhh].v[(size_t) (len - 2)] = 0.8f;
    }
    hasRuntime = true;
}

void DrumSeqState::onClock(const DrumSeqParams& p, const Tick& tick, double groove, ModuleHost& host) noexcept
{
    if (!p.hasPattern) return;
    const int64_t len = p.pattern.length;
    const int64_t idx = tick.index < 0 ? 0 : tick.index;
    if (resetPending)
    {
        resetPending = false;
        stepBase = idx;
    }
    const int64_t rel = idx - stepBase;
    const int step = (int) (((rel % len) + len) % len);
    const int64_t bar = (rel - step) / len; // floor(rel / len)
    if (step == 0 || !hasRuntime) vary(p, ((bar % 8) + 8) % 8);
    auto rnd = [this] { return rng.next(); };
    NoteEvent out[kDrumLanes];
    bool fired[kDrumLanes] {};
    for (int lane = 0; lane < kDrumLanes; ++lane)
    {
        const double w = runtime.lanes[(size_t) lane].w[(size_t) step];
        if (!stepFires(w, p.density, p.prob, rng.next())) continue;
        const double v0 = runtime.lanes[(size_t) lane].v[(size_t) step];
        const double vel = (v0 != 0 && !std::isnan(v0)) ? v0 : 0.8;
        const Humanized h = humanize(tick.time, vel, groove, lane == kKick, rnd);
        out[lane] = NoteEvent { h.time, (double) kDrumMidi[lane], h.vel, 0.1, false, false };
        fired[lane] = true;
        if (nHits[lane] < kHits) hits[lane][nHits[lane]++] = { h.time, h.vel }; // (the VEL outs)
        if (vel >= 0.9) accent = true;                                          // an accented step: ACC
    }
    if (accent) // ACC first (a gate on steps with an accented hit, velocity 0.9 and up), so a voice's ACC input sees it before the hit
    {
        host.emitNotePort(handle, kDrumLanes, NoteEvent { tick.time, 60, 1, tick.dur * 0.5, false, true });
        accent = false;
    }
    for (int lane = 0; lane < kDrumLanes; ++lane)
        if (fired[lane]) host.emitNotePort(handle, (uint8_t) lane, out[lane]);
    host.activity(handle, tick.time, (float) step);
}
void DrumSeqState::renderVel(int lane, float* out, int count, const TimeGrid& grid, int64_t f0) noexcept
{
    Hit* q = hits[lane];
    int& n = nHits[lane];
    for (int i = 0; i < count; ++i)
    {
        const double t = grid.at(f0 + i);
        while (n > 0 && q[0].time <= t)
        {
            held[lane] = q[0].vel;
            std::move(q + 1, q + n, q);
            --n;
        }
        out[i] = (float) held[lane];
    }
}
} // namespace phase
