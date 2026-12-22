#include "Drums.h"

#include "phase/Semantics.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace phase
{
void DrumsState::adopt(const DrumsParams& p) noexcept
{
    // TS resets the varied runtime when the pattern changes (by reference there, by value here).
    if (p.patternRev != runtimeRev)
    {
        runtimeRev = p.patternRev;
        hasRuntime = false;
    }
}

void DrumsState::vary(const DrumsParams& p, int64_t bar) noexcept
{
    if (!p.hasPattern) return;
    const double v = p.variation;
    runtime = p.pattern; // clonePattern(base), into preallocated storage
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
            if (rng.next() < 0.8 && s >= 0) // JS writes to a negative index are no-ops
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

void DrumsState::onClock(const DrumsParams& p, const Tick& tick, double groove, ModuleHost& host) noexcept
{
    if (!p.hasPattern) return;
    const int64_t len = p.pattern.length;
    const int64_t idx = tick.index < 0 ? 0 : tick.index;
    const int step = (int) (idx % len);
    if (step == 0 || !hasRuntime) vary(p, idx / len);
    auto rnd = [this] { return rng.next(); };
    for (int lane = 0; lane < kDrumLanes; ++lane)
    {
        const double w = runtime.lanes[(size_t) lane].w[(size_t) step];
        if (!stepFires(w, p.density, p.prob, rng.next())) continue; // drawn for every lane, as in TS
        const double v0 = runtime.lanes[(size_t) lane].v[(size_t) step];
        const double vel = (v0 != 0 && !std::isnan(v0)) ? v0 : 0.8; // `v || 0.8`
        const Humanized h = humanize(tick.time, vel, groove, lane == kKick, rnd);
        trigger(p, lane, h.time, h.vel, host);
    }
    host.activity(handle, tick.time, (float) step);
}

int DrumsState::laneForMidi(double midi) noexcept
{
    for (int l = 0; l < kDrumLanes; ++l)
        if (kDrumMidi[l] == midi) return l;
    return kPerc;
}

void DrumsState::onNote(const DrumsParams& p, const NoteEvent& ev, ModuleHost& host) noexcept
{
    trigger(p, laneForMidi(ev.midi), ev.time, ev.vel, host);
    host.activity(handle, ev.time, -1);
}

void DrumsState::choke(double t, bool live) noexcept
{
    chokeAt = std::max(chokeAt, t);
    pool.forEachActive([&](DrumVoice& v) {
        if (!(live && v.start > t)) v.choke(t);
    });
}

void DrumsState::trigger(const DrumsParams& p, int lane, double t, double vel, ModuleHost& host) noexcept
{
    const double sr = host.sampleRate();
    const bool live = isLive(t, host.now());
    float dur = 0.1f;
    vel = in.velAt(t, vel);
    const double pitch = in.pitchAt(t);
    // Choke first: the open hat must be looked up before allocate() could steal it.
    if (lane == kChh && openHat && !(live && openHat->start > t))
    {
        if (openHat->active && openHat->serial == openHatSerial) openHat->choke(t);
        openHat = nullptr;
    }
    DrumVoice& v = pool.allocate();
    if (&v == openHat) openHat = nullptr;
    switch (lane)
    {
        case kKick:
            v.kick(t, vel, p.kickTune * pitch, p.kickDecay, rng.nextU32(), sr, p.kickSweep, p.kickPTime, p.kickClick, p.kickToneHz);
            dur = (float) p.kickDecay;
            break;
        case kSnare:
            v.snare(t, vel, p.snareTone, rng.nextU32(), sr);
            dur = (float) (0.12 + p.snareTone * 0.14);
            break;
        case kClap:
            v.clap(t, vel, rng.nextU32(), sr);
            dur = 0.3f;
            break;
        case kChh:
        {
            const double d = 0.025 + p.hatDecay * 0.12;
            v.hat(kChh, t, vel * 0.8, d, p.hatTone, rng.nextU32(), sr, p.hatTune * pitch, p.hatNoise);
            dur = (float) d;
            break;
        }
        case kOhh:
        {
            const double d = 0.15 + p.hatDecay * 0.6;
            v.hat(kOhh, t, vel * 0.7, d, p.hatTone, rng.nextU32(), sr, p.hatTune * pitch, p.hatNoise);
            openHat = &v;
            openHatSerial = v.serial;
            dur = (float) d;
            break;
        }
        default:
            v.perc(t, vel, p.percTune);
            dur = (float) (0.08 + (1 - p.percTune) * 0.15);
            break;
    }
    if (live && chokeAt > t) v.choke(chokeAt);
    host.note(handle, t, kDrumMidi[lane], (float) vel, dur);
}

void DrumsState::render(const DrumsParams& p, float* out, int count, const TimeGrid& grid, int64_t f0) noexcept
{
    for (auto& b : laneBuf) std::memset(b, 0, sizeof(float) * (size_t) count);
    pool.forEachActive([&](DrumVoice& v) {
        if (!v.render(laneBuf[v.lane], count, grid, f0))
        {
            v.active = false;
            if (&v == openHat) openHat = nullptr;
        }
    });
    const double dt = grid.invSr;
    const double k = std::exp(-dt / 0.015); // glideTo default time constant
    const float* curve = p.kickCurve ? p.kickCurve->data() : nullptr;
    const int curveN = p.kickCurve ? (int) p.kickCurve->size() : 0;
    float gateBuf[kChunk];
    gate.renderAt(gateBuf, count, [&](int i) { return grid.at(f0 + i); }, dt);
    for (int i = 0; i < count; ++i)
    {
        for (int l = 0; l < kDrumLanes; ++l) laneGain[l] = p.laneLevel[l] + (laneGain[l] - p.laneLevel[l]) * k;
        outGain = p.level + (outGain - p.level) * k;
        double s = shaper.process((float) (laneBuf[kKick][i] * laneGain[kKick]), curve, curveN);
        for (int l = 1; l < kDrumLanes; ++l) s += laneBuf[l][i] * laneGain[l];
        out[i] = (float) (s * outGain * gateBuf[i]);
    }
}

void DrumsState::stopVoices(double now) noexcept
{
    pool.forEachActive([&](DrumVoice& v) {
        if (v.start > now) v.active = false; // scheduled but not sounding yet: drop
        else v.release(now);
    });
    openHat = nullptr;
}
} // namespace phase
