#include "Bass.h"

#include "phase/Semantics.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace phase
{
void BassState::adopt(const BassParams& p, double now) noexcept
{
    // apply(): Q glides on every apply; cutoff glides only when it changed (glideTo cancels scheduled
    // values, i.e. also a pending note envelope, exactly as in Web Audio). Post gain is a per-sample
    // one-pole toward the current param in render(). The runtime pattern resets when the pattern changes.
    fq.setTargetAtTime(p.res, now, 0.02);
    if (!applied || p.cutoff != lastCutoff)
    {
        ffreq.cancelScheduledValues(now);
        ffreq.setTargetAtTime(p.cutoff, now, 0.015);
        lastCutoff = p.cutoff;
    }
    applied = true;
    if (p.patternRev != runtimeRev)
    {
        runtimeRev = p.patternRev;
        rt.reset(p.pattern);
    }
}

void BassState::onClock(const BassParams& p, const Harmony& h, const Tick& tick, double groove, ModuleHost& host) noexcept
{
    if (p.noteConnected) return;
    const int len = rt.length();
    if (!len) return;
    nowT = host.now();
    const int64_t idx = tick.index < 0 ? 0 : tick.index;
    const int s = (int) (idx % len);
    if (s == 0) rt.evolve(p.variation, p.pattern, rng);
    const Step st = rt.step(s);
    if (!stepFires(st.w, p.density, p.prob, rng.next()))
    {
        if (BassVoice* sl = live(slideV, slideSerial); sl && sl->end <= tick.time + 0.08) release(*sl, sl->end);
        return;
    }
    const int root = chordRootAt(h.progression, h.barsPerChord, tick.globalStep);
    const int r = root > 3 ? root - scaleLength(*h.scale) : root;
    const double midi = degreeToMidi(h.key, *h.scale, r + st.deg, p.octave + 1 + st.oct);
    const Humanized hz = humanize(tick.time, st.acc ? 1 : 0.72, groove, true, [this] { return rng.next(); });
    const double dur = st.len * tick.dur * (st.slide ? 1 : 0.85);
    play(p, hz.time, midi, hz.vel, dur, st.slide, st.acc, nowT);
    const double m = std::clamp(std::round(midi), 0.0, 127.0);
    host.note(handle, hz.time, (uint8_t) m, (float) hz.vel, (float) dur); // emitNote(id, 'nout', ev)
    host.emitNote(handle, NoteEvent { hz.time, midi, hz.vel, dur, st.slide, st.acc });
    host.activity(handle, hz.time, (float) s);
}

void BassState::onNote(const BassParams& p, const NoteEvent& ev, ModuleHost& host) noexcept { sound(p, ev, host.now(), host); }

void BassState::sound(const BassParams& p, const NoteEvent& ev, double now, ModuleHost& host) noexcept
{
    NoteEvent e = ev;
    e.midi = ev.midi + 12 * (p.octave - 1);
    play(p, e.time, e.midi, e.vel, e.dur, e.slide, e.accent, now);
    host.note(handle, e.time, (uint8_t) std::clamp(std::round(e.midi), 0.0, 127.0), (float) e.vel, (float) e.dur);
    host.emitNote(handle, e);
    host.activity(handle, ev.time, -1);
}

void BassState::hold(const NoteEvent& ev) noexcept
{
    if (nHeld == kHeld) std::move(held + 1, held + kHeld, held), --nHeld;
    queueInsert(held, nHeld, ev, &NoteEvent::time);
}

void BassState::mark(const NoteEvent& gate, bool slide) noexcept
{
    if (nMarks == kHeld) std::move(marks + 1, marks + kHeld, marks), --nMarks;
    queueInsert(marks, nMarks, Mark { gate.time, gate.time + std::max(0.002, gate.dur), slide }, &Mark::on);
}

void BassState::playHeld(const BassParams& p, double until, ModuleHost& host) noexcept
{
    int k = 0;
    for (; k < nHeld && held[k].time < until; ++k)
    {
        NoteEvent ev = held[k];
        for (int m = 0; m < nMarks; ++m)
            if (marks[m].on < ev.time + 0.001 && marks[m].off > ev.time + 0.0005) (marks[m].slide ? ev.slide : ev.accent) = true;
        sound(p, ev, std::max(ev.time, host.now()), host); // (its own time, not that of the chunk: the same at every block size)
    }
    if (k) std::move(held + k, held + nHeld, held), nHeld -= k;
    int left = 0;
    for (int m = 0; m < nMarks; ++m)
        if (marks[m].off > until - 0.05) marks[left++] = marks[m];
    nMarks = left;
}

void BassState::stopAt(BassVoice& v, double t) noexcept
{
    if (v.stopAt > nowT) v.stopAt = t; // a later stop() replaces the earlier one unless the source has ended
}

void BassState::release(BassVoice& v, double t) noexcept
{
    t = std::max(t, nowT); // AudioParam events in the past take effect immediately
    v.vca.cancelAndHoldAtTime(t);
    v.vca.setTargetAtTime(0, t, 0.012);
    stopAt(v, t + 0.15);
    if (&v == slideV) slideV = nullptr;
}

void BassState::cut(BassVoice& v, double t) noexcept
{
    v.vca.cancelAndHoldAtTime(t);
    v.vca.setTargetAtTime(0, t, 0.004);
    stopAt(v, t + 0.05);
}

BassVoice& BassState::strike(const BassParams& p, double t, double freq, double vel, double dur) noexcept
{
    BassVoice& v = pool.allocate();
    if (&v == slideV) slideV = nullptr;
    v.start = t;
    v.end = t + dur;
    v.stopAt = std::numeric_limits<double>::infinity();
    v.subGain = p.sub;
    v.osc.reset(p.wave);
    v.sub.reset(dsp::Osc::Wave::sine);
    v.freq.reset(freq);
    v.vca.reset(1);
    v.vca.setValueAtTime(0, t);
    const double atk = p.softAtk ? 0.02 : 0.004;
    v.vca.linearRampToValueAtTime(vel * 0.5, t + atk);
    if (p.vcaDec > 0) v.vca.setTargetAtTime(0, t + atk, p.vcaDec / 3); // VCA DEC: the level falls while the note is held
    return v;
}

void BassState::play(const BassParams& p, double time, double midi, double vel, double dur, bool slide, bool accent,
                     double now) noexcept
{
    nowT = now;
    const double t = std::max(time, now);
    const double freq = midiToHz(midi);
    const double cutoff = p.tracking > 0 ? std::min(18000.0, p.cutoff * std::pow(freq / 130.81, std::clamp(p.tracking, 0.0, 1.0))) : p.cutoff;
    const double amt = p.envAmt * (accent ? 1 + p.accent : 1);
    const double decay = (accent && p.accDec > 0 ? p.accDec : p.decay) * (accent ? p.accSweep * p.sweep : p.sweep);
    if (accent && p.accent > 0.5) vel = std::min(1.0, vel * (1 + (p.accent - 0.5) * 0.8)); // ACCENT above half: louder too
    const double peak = std::min(18000.0, cutoff * (1 + amt * 10)), tc = std::max(0.01, decay / 3);
    if (const BassVoice* next = live(lastV, lastSerial); next && next->start > t && isLive(time, now))
    { // the note in front was scheduled ahead: this one plays up to it
        const double until = next->start;
        ffreq.setValueAtTime(peak, t);
        if (t + 0.002 < until) ffreq.setTargetAtTime(cutoff, t + 0.002, tc);
        pool.forEachActive([&](BassVoice& v) {
            if (v.start <= t && v.end > t) cut(v, t);
        });
        BassVoice& v = strike(p, t, freq, vel, dur);
        if (v.end > until) cut(v, until);
        else release(v, v.end);
        return;
    }
    ffreq.cancelAndHoldAtTime(t);
    ffreq.setValueAtTime(peak, t);
    ffreq.setTargetAtTime(cutoff, t + 0.002, tc);

    // continue a sliding note (303-style glide)
    BassVoice* sl = live(slideV, slideSerial);
    if (sl && std::fabs(sl->end - t) < 0.08)
    {
        const double g = std::max(0.004, p.glide / 3);
        sl->freq.setTargetAtTime(freq, t, g); // sub follows at freq / 2 with the same time constant
        sl->vca.cancelAndHoldAtTime(t);
        sl->vca.setTargetAtTime(vel * 0.5, t, 0.01);
        sl->end = t + dur;
        if (!slide) release(*sl, t + dur);
        return;
    }
    if (sl) release(*sl, std::min(sl->end, t));
    if (BassVoice* last = live(lastV, lastSerial); last && last->end > t) cut(*last, t);
    BassVoice& v = strike(p, t, freq, vel, dur);
    if (slide)
    {
        slideV = &v;
        slideSerial = v.serial;
    }
    else
        release(v, t + dur);
    lastV = &v;
    lastSerial = v.serial;
}

void BassState::render(const BassParams& p, float* out, int count, const TimeGrid& grid, int64_t f0,
                       const float* cutCents) noexcept
{
    std::memset(voiceBuf, 0, sizeof(float) * (size_t) count);
    pool.forEachActive([&](BassVoice& v) {
        if (!v.render(voiceBuf, count, grid, f0)) v.active = false;
    });
    const double dt = grid.invSr;
    auto T = [&](int i) { return grid.at(f0 + i); };
    float fb[kChunk], qb[kChunk], gb[kChunk];
    ffreq.renderAt(fb, count, T, dt);
    fq.renderAt(qb, count, T, dt);
    gate.renderAt(gb, count, T, dt);
    const double k = std::exp(-dt / 0.015); // glideTo default time constant
    const double post = p.level * (1 - p.drive * 0.45);
    const float* curve = p.curve ? p.curve->data() : nullptr;
    const int curveN = p.curve ? (int) p.curve->size() : 0;
    for (int i = 0; i < count; ++i)
    {
        // a-rate frequency/detune/Q: coefficients follow the automation per sample (as Chrome's
        // BiquadFilterNode); computedFrequency = frequency * 2^(detune / 1200), detune = the `cut` input
        const float det = cutCents ? (float) (cutCents[i] * p.filterFm) : 0.0f;
        if (fb[i] != lastF || qb[i] != lastQ || det != lastDet)
        {
            lastF = fb[i];
            lastQ = qb[i];
            lastDet = det;
            filter.setLowpass(lastF * std::exp2(lastDet / 1200.0), grid.sr, lastQ);
        }
        float y = shaper.process(filter.process(voiceBuf[i]), curve, curveN);
        if (p.muffler > 0) // MUFFLER: an output stage after the VCA (soft, or heavy with a 2.5 kHz pole)
        {
            const double d = p.muffler == 1 ? 1.5 : 3.0;
            double m = std::tanh(y * d) / std::tanh(d);
            if (p.muffler >= 2)
            {
                mufflerLp += (m - mufflerLp) * (1 - std::exp(-2 * 3.14159265358979 * 2500 * dt));
                m = mufflerLp;
            }
            y = (float) m;
        }
        postGain = post + (postGain - post) * k;
        out[i] = (float) (y * postGain * gb[i]);
    }
}

void BassState::stopVoices(double now) noexcept
{
    nHeld = nMarks = 0;
    nowT = now;
    pool.forEachActive([&](BassVoice& v) {
        if (v.start > now)
        {
            v.active = false; // scheduled but not sounding yet: drop (as DrumsState::stopVoices)
            return;
        }
        v.vca.cancelAndHoldAtTime(now);
        v.vca.setTargetAtTime(0, now, 0.02);
        stopAt(v, now + 0.15);
    });
    slideV = nullptr;
    lastV = nullptr;
}
} // namespace phase
