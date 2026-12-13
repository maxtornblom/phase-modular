#include "Pad.h"

#include "phase/Semantics.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace phase
{
int padChordTones(const Harmony& h, int rootDeg, int size, double octave, double* midiOut) noexcept
{
    const int r = rootDeg > 3 ? rootDeg - scaleLength(*h.scale) : rootDeg;
    const int n = std::clamp(size, 0, kPadMaxTones);
    for (int i = 0; i < n; ++i) midiOut[i] = degreeToMidi(h.key, *h.scale, r + i * 2, octave); // chordDegrees(r, n)
    return n;
}

std::shared_ptr<const dsp::ConvolverIR> makePadSpaceIR(double sr)
{
    // makeImpulse (src/engine/synth/util.ts) with seconds 4.5, damp 0.6. Math.random() is a fixed-seed Rng
    // (TS caches one random IR per context; here it is deterministic and independent of the engine seed).
    constexpr double seconds = 4.5, damp = 0.6;
    const int len = std::max(1, (int) std::floor(sr * seconds));
    std::vector<float> ch[2] = { std::vector<float>((size_t) len), std::vector<float>((size_t) len) };
    Rng rnd(0x9AD5u);
    for (int c = 0; c < 2; ++c)
    {
        double lp = 0; // JS number state; samples stored as Float32
        for (int i = 0; i < len; ++i)
        {
            const double t = (double) i / len;
            const double env = std::pow(1 - t, 2.2) * std::exp(-t * 3);
            const double a = 0.9 - damp * 0.85 * t;
            lp = lp + a * (rnd.next() * 2 - 1 - lp);
            ch[c][(size_t) i] = (float) (lp * env);
        }
    }
    // ConvolverNode normalize = true (Web Audio spec "calculateNormalizationScale")
    double power = 0;
    for (const auto& v : ch)
        for (float x : v) power += (double) x * x;
    power = std::sqrt(power / (2.0 * len));
    if (!std::isfinite(power) || power < 0.000125) power = 0.000125;
    const double scale = 1 / power * std::pow(10.0, -58 * 0.05) * (44100.0 / sr);
    // stereo response, mono engine: (L*IR0 + R*IR1)/2 with L == R == mono mix -> mono * (IR0 + IR1)/2
    std::vector<float> mono((size_t) len);
    for (int i = 0; i < len; ++i) mono[(size_t) i] = (float) (0.5 * ((double) ch[0][(size_t) i] + ch[1][(size_t) i]) * scale);
    return dsp::ConvolverIR::make(mono);
}

bool PadVoice::render(float* out, int count, const TimeGrid& grid, int64_t f0) noexcept
{
    float g[kChunk];
    const double dt = grid.invSr;
    auto T = [&](int i) { return grid.at(f0 + i); };
    vca.renderAt(g, count, T, dt);
    for (int i = 0; i < count; ++i)
    {
        const double t = T(i);
        if (t < start || t >= stopAt) continue;
        float s = 0;
        for (int k = 0; k < n; ++k) s += osc[k].tick(freq[k], dt);
        out[i] += s * g[i];
    }
    return grid.at(f0 + count) < stopAt;
}

void PadState::adopt(const PadParams& p, double now) noexcept
{
    // PadModule.apply(): glideTo = cancelScheduledValues(now) + setTargetAtTime(v, now, tc)
    auto glide = [now](dsp::AutomatedParam& a, double v, double tc) {
        if (!std::isfinite(v)) return;
        a.cancelScheduledValues(now);
        a.setTargetAtTime(v, now, tc);
    };
    glide(ffreq, p.cutoff, 0.05);
    fq.setTargetAtTime(p.res, now, 0.05);
    glide(chorusG, p.chorus * 0.8, 0.015);
    glide(depthG, 0.0005 + p.chorus * 0.004, 0.015);
    glide(spaceG, p.space * 0.9, 0.015);
    glide(outG, p.level, 0.015);
}

void PadState::onClock(const PadParams& p, const Harmony& h, const Tick& tick, double bpm, ModuleHost& host) noexcept
{
    if (p.noteConnected) return;
    const int64_t g = tick.globalStep;
    if (g == lastG) return; // ignore sub-ticks from fast clocks
    lastG = g;
    const double stepDur = 60 / bpm / 4;
    // TS: per = 16 * barsPerChord (0 would make pos NaN and the chord throw); clamped to >= 1 bar here
    const int64_t per = 16 * (int64_t) std::max(1, h.barsPerChord);
    const int64_t pos = ((g % per) + per) % per;
    const int root = chordRootAt(h.progression, h.barsPerChord, g);
    switch (p.movement)
    {
        case PadParams::Movement::pulse:
            if (g % 2 == 0) chord(p, h, root, tick.time, stepDur * 1.2, g % 4 == 0 ? 0.9 : 0.6, true, host);
            break;
        case PadParams::Movement::stab:
            if (((g % 4) + 4) % 4 == 2) chord(p, h, root, tick.time, stepDur * 0.8, 0.9, true, host);
            break;
        default: // sustain, swell
            if (pos == 0 || !started) chord(p, h, root, tick.time, (double) (per - pos) * stepDur, 0.8, false, host);
            break;
    }
    started = true;
}

void PadState::onNote(const PadParams& p, const Harmony& h, const NoteEvent& ev, ModuleHost& host) noexcept
{
    // TS midi is a JS number; every note source here emits integer pitches (degreeToMidi + 12 * k)
    const int midi = (int) std::clamp(std::round(ev.midi), -100000.0, 100000.0);
    chord(p, h, midiToDegree(h.key, *h.scale, midi, (int) p.octave), ev.time, ev.dur, ev.vel, false, host);
}

void PadState::chord(const PadParams& p, const Harmony& h, int rootDeg, double t, double dur, double vel, bool shortEnv,
                     ModuleHost& host) noexcept
{
    const double now = host.now();
    double midi[kPadMaxTones];
    const int tones = padChordTones(h, rootDeg, p.size, p.octave, midi);
    const int r = rootDeg > 3 ? rootDeg - scaleLength(*h.scale) : rootDeg;
    PadVoice& v = pool.allocate();
    v.n = 0;
    const double det = p.detune;
    for (int i = 0; i < tones; ++i)
    {
        const double f = midiToHz(midi[i]);
        for (const double c : { -det, det })
        {
            const double cents = c + (rng.next() - 0.5) * 4;
            v.freq[v.n] = f * std::pow(2.0, cents / 1200); // OscillatorNode computedFrequency
            v.osc[v.n].reset(p.wave);
            ++v.n;
        }
    }
    const double a = shortEnv ? std::min(p.attack, 0.015) : p.attack;
    const double rel = shortEnv ? std::min(p.release, 0.25) : p.release;
    const double peak = (vel * 0.6) / std::sqrt((double) v.n);
    const double hold = t + std::max(a, dur);
    v.start = std::max(t, now); // start(t) in the past starts immediately
    v.stopAt = hold + rel * 1.7 + 0.05;
    v.vca.reset(1);
    v.vca.setValueAtTime(0, t);
    v.vca.linearRampToValueAtTime(peak, t + a);
    v.vca.setValueAtTime(peak, hold);
    v.vca.setTargetAtTime(0, hold, std::max(0.01, rel / 3));
    host.activity(handle, t, (float) r);

    ChordLog& L = log[(size_t) (chordCount++ % kLog)];
    L.time = t;
    L.dur = dur;
    L.vel = vel;
    L.root = r;
    L.n = tones;
    L.shortEnv = shortEnv;
    for (int i = 0; i < tones; ++i) L.midi[i] = midi[i];
    L.attack = a;
    L.release = rel;
    L.peak = peak;
    L.hold = hold;
    L.stopAt = v.stopAt;
    L.env = v.vca;
}

void PadState::render(const PadParams&, float* out, int count, const TimeGrid& grid, int64_t f0,
                      const float* cutCents) noexcept
{
    std::memset(voiceBuf, 0, sizeof(float) * (size_t) count);
    pool.forEachActive([&](PadVoice& v) {
        if (!v.render(voiceBuf, count, grid, f0)) v.active = false;
    });
    const double dt = grid.invSr, sr = grid.sr;
    auto T = [&](int i) { return grid.at(f0 + i); };
    float fb[kChunk], qb[kChunk], cg[kChunk], dg[kChunk], sg[kChunk], og[kChunk], gb[kChunk];
    ffreq.renderAt(fb, count, T, dt);
    fq.renderAt(qb, count, T, dt);
    chorusG.renderAt(cg, count, T, dt);
    depthG.renderAt(dg, count, T, dt);
    spaceG.renderAt(sg, count, T, dt);
    outG.renderAt(og, count, T, dt);
    gate.renderAt(gb, count, T, dt);
    static constexpr double kBase[2] = { 0.011, 0.017 };
    static constexpr double kRate[2] = { 0.23, 0.23 + 0.17 };
    constexpr double kMaxDelay = 0.05;
    for (int i = 0; i < count; ++i)
    {
        // computedFrequency = frequency * 2^(detune / 1200), detune = the `cut` input
        const float det = cutCents ? cutCents[i] : 0.0f;
        if (fb[i] != lastF || qb[i] != lastQ || det != lastDet)
        {
            lastF = fb[i];
            lastQ = qb[i];
            lastDet = det;
            filter.setLowpass(lastF * std::exp2(lastDet / 1200.0), sr, lastQ);
        }
        const float y = filter.process(voiceBuf[i]);
        dline[0][(size_t) dw] = dline[1][(size_t) dw] = y;
        float wetCh = 0;
        for (int c = 0; c < 2; ++c)
        {
            // DelayNode: delayTime = base + lfo * depth (a-rate), clamped to [0, maxDelay]; linear interpolation
            const double d = std::clamp(kBase[c] + lfo[c].tick(kRate[c], dt) * dg[i], 0.0, kMaxDelay) * sr;
            const double rp = (double) dw - d;
            const double fl = std::floor(rp);
            const float fr = (float) (rp - fl);
            const int i0 = ((int) fl % kDelayLen + kDelayLen) % kDelayLen;
            const int i1 = i0 + 1 == kDelayLen ? 0 : i0 + 1;
            wetCh += dline[c][(size_t) i0] + (dline[c][(size_t) i1] - dline[c][(size_t) i0]) * fr;
        }
        dw = dw + 1 == kDelayLen ? 0 : dw + 1;
        const float mix = y + cg[i] * 0.5f * wetCh; // (L + R) / 2 of [dry + c0, dry + c1]
        const float space = conv.process(mix);
        out[i] = (mix + sg[i] * space) * og[i] * gb[i];
    }
}

void PadState::stopVoices(double now) noexcept
{
    // EngineModule.onStop: hold, fade (20 ms TC), stop sources 150 ms later; chorus/space tails ring on
    pool.forEachActive([&](PadVoice& v) {
        if (v.start > now)
        {
            v.active = false; // scheduled but not sounding yet: drop (as Bass/Drums)
            return;
        }
        v.vca.cancelAndHoldAtTime(now);
        v.vca.setTargetAtTime(0, now, 0.02);
        if (v.stopAt > now) v.stopAt = now + 0.15; // a later stop() replaces the earlier one
    });
}
} // namespace phase
