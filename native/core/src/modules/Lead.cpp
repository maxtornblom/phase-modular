#include "Lead.h"

#include "phase/Semantics.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace phase
{
void LeadState::adopt(const LeadParams& p, double now) noexcept
{
    // apply(): Q glides on every apply; cutoff glides only when it changed (glideTo cancels scheduled
    // values, i.e. also a pending note envelope, as in Web Audio). amp / LFO rate / LFO depth glides are
    // per-sample one-poles toward the current params in render(). The pattern resets when it changes.
    fq.setTargetAtTime(p.res, now, 0.02);
    if (!applied || p.cutoff != lastCutoff)
    {
        ffreq.cancelScheduledValues(now);
        ffreq.setTargetAtTime(p.cutoff, now, 0.015);
        lastCutoff = p.cutoff;
    }
    if (!applied) lfo.reset(dsp::Osc::Wave::sine);
    applied = true;
    if (p.patternRev != runtimeRev)
    {
        runtimeRev = p.patternRev;
        rt.reset(p.pattern);
    }
}

void LeadState::onClock(const LeadParams& p, const Harmony& h, const Tick& tick, double groove, ModuleHost& host) noexcept
{
    if (p.noteConnected) return;
    const int len = rt.length();
    if (!len) return;
    nowT = host.now();
    const int64_t idx = tick.index < 0 ? 0 : tick.index;
    const int s = (int) (idx % len);
    if (s == 0) rt.evolve(p.variation, p.pattern, rng);
    const Step st = rt.step(s);
    if (!stepFires(st.w, p.density, p.prob, rng.next())) return;
    const int root = chordRootAt(h.progression, h.barsPerChord, tick.globalStep);
    const int L = scaleLength(*h.scale);
    const int r = root > 4 ? root - L : root;
    const double oct = p.octave + st.oct;
    const Humanized hz = humanize(tick.time, st.acc ? 1 : 0.8, groove, false, [this] { return rng.next(); });
    double notes[3];
    int n = 0;
    double dur = st.len * tick.dur * 0.9;
    switch (p.mode)
    {
        case LeadParams::Mode::stab:
            for (int i = 0; i < 3; ++i) notes[n++] = degreeToMidi(h.key, *h.scale, r + st.deg + i * 2, oct); // chordDegrees(r + deg, 3)
            dur = st.len * tick.dur * 0.7;
            break;
        case LeadParams::Mode::arp:
        {
            // up = chordDegrees(r, 4) then the same an octave of the scale higher
            auto up = [&](int k) { return r + (k & 3) * 2 + (k >= 4 ? L : 0); };
            int deg;
            switch (p.arpDir)
            {
                case LeadParams::ArpDir::random: deg = up((int) std::floor(rng.next() * 8)); break;
                case LeadParams::ArpDir::down: deg = up(7 - (int) (arpIdx++ % 8)); break;
                case LeadParams::ArpDir::updown:
                {
                    const int k = (int) (arpIdx++ % 14); // [...up, ...up.slice(1, -1).reverse()]
                    deg = up(k < 8 ? k : 14 - k);
                    break;
                }
                default: deg = up((int) (arpIdx++ % 8)); break;
            }
            notes[n++] = degreeToMidi(h.key, *h.scale, deg, oct);
            dur = tick.dur * 0.9;
            break;
        }
        default: notes[n++] = degreeToMidi(h.key, *h.scale, r + st.deg, oct); break;
    }
    filterEnv(p, hz.time, st.acc);
    for (int i = 0; i < n; ++i)
    {
        voice(p, hz.time, notes[i], hz.vel, dur, n == 1, nowT);
        const double m = std::clamp(std::round(notes[i]), 0.0, 127.0);
        host.note(handle, hz.time, (uint8_t) m, (float) hz.vel, (float) dur); // emitNote(id, 'nout', ev)
        host.emitNote(handle, NoteEvent { hz.time, notes[i], hz.vel, dur, false, st.acc });
    }
    host.activity(handle, hz.time, (float) s);
}

void LeadState::onNote(const LeadParams& p, const NoteEvent& ev, ModuleHost& host) noexcept
{
    nowT = host.now(); // a note-driven lead never runs onClock
    NoteEvent e = ev;
    e.midi = ev.midi + 12 * (p.octave - 4);
    filterEnv(p, e.time, e.accent);
    voice(p, e.time, e.midi, e.vel, e.dur, true, nowT);
    host.note(handle, e.time, (uint8_t) std::clamp(std::round(e.midi), 0.0, 127.0), (float) e.vel, (float) e.dur);
    host.emitNote(handle, e);
    host.activity(handle, e.time, -1);
}

void LeadState::filterEnv(const LeadParams& p, double t, bool accent) noexcept
{
    t = std::max(t, nowT); // AudioParam events in the past take effect immediately
    const double cut = p.cutoff;
    const LeadVoice* next = ahead(t);
    if (!next) ffreq.cancelAndHoldAtTime(t);
    ffreq.setValueAtTime(std::min(18000.0, cut * (1 + p.envAmt * (accent ? 9 : 6))), t);
    if (next && next->start <= t + 0.003) return;
    ffreq.setTargetAtTime(cut, t + 0.003, std::max(0.01, p.decay / 2.5));
}

void LeadState::voice(const LeadParams& p, double time, double midi, double vel, double dur, bool mono, double now) noexcept
{
    nowT = now;
    const double t = std::max(time, now);
    auto cut = [this](LeadVoice& m, double at) {
        m.vca.cancelAndHoldAtTime(at);
        m.vca.setTargetAtTime(0, at, 0.006);
        if (m.stopAt > nowT) m.stopAt = at + 0.06; // a later stop() replaces the earlier one unless ended
    };
    const LeadVoice* next = mono ? ahead(t) : nullptr;
    if (next)
    {
        if (prevV && prevV->active && prevV->serial == prevSerial && prevEnd > t) cut(*prevV, t);
    }
    else if (mono && monoV && monoV->active && monoV->serial == monoSerial && monoEnd > t) cut(*monoV, t);
    const double freq = midiToHz(midi);
    const double det = p.detune;
    LeadVoice& v = pool.allocate();
    v.start = t;
    v.freq = freq;
    v.detA = std::exp2(-det / 2 / 1200);
    v.detB = std::exp2(det / 2 / 1200);
    v.hasB = p.hasWave2;
    v.gainA = p.hasWave2 ? 0.6f : 1.0f;
    v.gainB = 0.5f;
    v.oscA.reset(p.wave);
    v.oscB.reset(p.wave2);
    v.fm = p.fmAmt > 0.001;
    v.modFreq = freq * p.fmRatio;
    v.fmDepth = p.fmAmt * freq * 3;
    v.mod.reset(dsp::Osc::Wave::sine);
    // adsr(vca.gain, t, dur, a, d, s, r, vel * 0.35)
    const double a = p.attack, d = p.decay, s = p.sustain, r = p.release, peak = vel * 0.35;
    v.vca.reset(1);
    v.vca.setValueAtTime(0, t);
    v.vca.linearRampToValueAtTime(peak, t + a);
    v.vca.setTargetAtTime(peak * s, t + a, std::max(0.005, d / 3));
    const double off = t + std::max(dur, a);
    v.vca.setTargetAtTime(0, off, std::max(0.005, r / 3));
    v.stopAt = off + r * 1.6 + 0.05;
    if (next)
    {
        prevV = &v, prevSerial = v.serial, prevEnd = t + dur;
        if (prevEnd > next->start) cut(v, next->start);
    }
    else if (mono)
    {
        prevV = monoV, prevSerial = monoSerial, prevEnd = monoEnd;
        monoV = &v;
        monoSerial = v.serial;
        monoEnd = t + dur;
    }
}

void LeadState::render(const LeadParams& p, float* out, int count, const TimeGrid& grid, int64_t f0,
                       const float* cutCents, const float* pitchCents) noexcept
{
    const double dt = grid.invSr;
    const double k = std::exp(-dt / 0.015); // glideTo default time constant
    const double depth = p.modDepth * (p.modPitch ? 50 : 2400);
    float pf[kChunk], cents[kChunk]; // pitch factor for the oscillators; filter detune (cents)
    for (int i = 0; i < count; ++i)
    {
        lfoFreq = p.modRate + (lfoFreq - p.modRate) * k;
        lfoGain = depth + (lfoGain - depth) * k;
        const double m = lfo.tick(lfoFreq, dt) * lfoGain;
        // pitchBus = internal LFO (pitch mode) + `pitch` input; filter.detune = internal LFO (cutoff mode) + `cut`
        const double pc = (p.modPitch ? m : 0.0) + (pitchCents ? pitchCents[i] : 0.0);
        pf[i] = p.modPitch || pitchCents ? (float) std::exp2(pc / 1200) : 1.0f;
        cents[i] = (float) ((p.modPitch ? 0.0 : m) + (cutCents ? cutCents[i] : 0.0));
    }

    std::memset(voiceBuf, 0, sizeof(float) * (size_t) count);
    pool.forEachActive([&](LeadVoice& v) {
        if (!v.render(voiceBuf, pf, count, grid, f0)) v.active = false;
    });
    auto T = [&](int i) { return grid.at(f0 + i); };
    float fb[kChunk], qb[kChunk], gb[kChunk];
    ffreq.renderAt(fb, count, T, dt);
    fq.renderAt(qb, count, T, dt);
    gate.renderAt(gb, count, T, dt);
    for (int i = 0; i < count; ++i)
    {
        // a-rate frequency/detune/Q: computedFrequency = frequency * 2^(detune / 1200), per sample
        if (fb[i] != lastF || qb[i] != lastQ || cents[i] != lastDet)
        {
            lastF = fb[i];
            lastQ = qb[i];
            lastDet = cents[i];
            filter.setLowpass(lastF * std::exp2(lastDet / 1200), grid.sr, lastQ);
        }
        const float y = filter.process(voiceBuf[i]);
        ampGain = p.level + (ampGain - p.level) * k;
        out[i] = (float) (y * ampGain * gb[i]);
    }
}

void LeadState::stopVoices(double now) noexcept
{
    nowT = now;
    pool.forEachActive([&](LeadVoice& v) {
        if (v.start > now)
        {
            v.active = false; // scheduled but not sounding yet: drop (as BassState::stopVoices)
            return;
        }
        v.vca.cancelAndHoldAtTime(now);
        v.vca.setTargetAtTime(0, now, 0.02);
        if (v.stopAt > now) v.stopAt = now + 0.15;
    });
    monoV = prevV = nullptr;
    arpIdx = 0;
}
} // namespace phase
