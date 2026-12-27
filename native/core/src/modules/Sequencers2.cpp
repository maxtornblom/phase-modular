#include "Sequencers2.h"

#include "Bass.h" // Harmony

#include <algorithm>
#include <cmath>
#include <numbers>

namespace phase
{
namespace
{
constexpr double kTwoPi = 2 * std::numbers::pi;
inline uint8_t midiByte(double m) noexcept { return (uint8_t) std::clamp(std::round(m), 0.0, 127.0); }
inline uint32_t xorshift(uint32_t& x) noexcept
{
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return x;
}
inline double bipolar(uint32_t& x) noexcept { return (double) xorshift(x) / 2147483648.0 - 1.0; }
} // namespace

// ---------------------------------------------------------------- STEPSEQ / SEQ16

void StepSeqState::onClock(const StepSeqParams& p, const Harmony& h, const Tick& tick, ModuleHost& host) noexcept
{
    if (p.count == 0) return;
    const int len = std::clamp(std::min(p.length, p.count), 1, kMaxSteps);
    const int64_t idx = tick.index < 0 ? 0 : tick.index;
    if (resetPending) resetPending = false, stepBase = idx;
    const int s = (int) (std::max<int64_t>(0, idx - stepBase) % len);
    const Step& st = p.steps[s];
    host.activity(handle, tick.time, (float) s);
    if (st.w <= 0) return; // a rest
    if (!p.simple && rng.next() >= std::clamp(p.chance, 0.0, 1.0)) return; // CHANCE
    double t = tick.time;
    if (!p.simple) // SWING (odd steps late), NUDGE (all late), PUSH (all early): each up to half a step
        t += ((s % 2) ? std::clamp(p.swing, 0.0, 1.0) * 0.5 : 0.0) * tick.dur + (std::clamp(p.nudge, 0.0, 1.0) - std::clamp(p.push, 0.0, 1.0)) * 0.5 * tick.dur;
    double vel = st.acc ? 1.0 : 0.8;
    if (!p.simple && p.human > 0) vel = std::clamp(vel * (1 - std::clamp(p.human, 0.0, 1.0) * 0.35 * rng.next()), 0.05, 1.0); // HUMAN
    const double midi = 12 * (p.octave + 1) + h.key + std::clamp(st.deg, 0, 12) + 12 * std::clamp(st.oct, -1, 1);
    const bool ratchet = !p.simple && st.slide; // (the pattern's slide flag is the ratchet here)
    const int n = ratchet ? 2 : 1;
    const double dur = tick.dur / n * std::clamp(p.gateLen, 0.05, 1.0);
    for (int k = 0; k < n; ++k)
    {
        const NoteEvent ev { t + k * tick.dur / n, midi, vel, dur, false, st.acc };
        host.note(handle, ev.time, midiByte(midi), (float) ev.vel, (float) ev.dur);
        host.emitNotePort(handle, 0, ev); // CV
        host.emitNotePort(handle, 1, ev); // GATE
        if (st.acc && !p.simple) host.emitNotePort(handle, 2, ev); // ACC
    }
    if (nHits < 16) hits[nHits++] = { t, vel }; // (the VEL out)
}

void StepSeqState::renderVel(float* out, int count, const TimeGrid& grid, int64_t f0) noexcept
{
    for (int i = 0; i < count; ++i)
    {
        const double t = grid.at(f0 + i);
        while (nHits > 0 && hits[0].time <= t)
        {
            held = hits[0].vel;
            std::move(hits + 1, hits + nHits, hits);
            --nHits;
        }
        out[i] = (float) held;
    }
}

// ---------------------------------------------------------------- SLIDERSEQ

void SliderSeqState::onClock(const SliderSeqParams& p, const Harmony& h, const Tick& tick, ModuleHost& host) noexcept
{
    const int len = std::clamp(p.length, 1, 8);
    if (p.order == 1) pos = (int) (rng.next() * len) % len; // RND
    else if (p.order == 2 && len > 1)                        // PEN: there and back, the ends once
    {
        if (pos < 0) pos = 0, dir = 1;
        else
        {
            if (pos + dir >= len || pos + dir < 0) dir = -dir;
            pos += dir;
        }
    }
    else pos = (pos + 1) % len; // FWD
    pos = std::clamp(pos, 0, len - 1);
    host.activity(handle, tick.time, (float) pos);
    if (!p.gate[pos]) return;
    const double semis = std::round(std::clamp(p.slider[pos], 0.0, 1.0) * 12 * std::clamp(p.oct, 1, 3));
    const double midi = 12 * (p.octave + 1) + h.key + semis;
    const NoteEvent ev { tick.time, midi, 0.8, tick.dur * 0.5, false, false };
    host.note(handle, ev.time, midiByte(midi), (float) ev.vel, (float) ev.dur);
    host.emitNotePort(handle, 0, ev);
    host.emitNotePort(handle, 1, ev);
}

// ---------------------------------------------------------------- METROSEQ

void MetroSeqState::onClock(const MetroSeqParams& p, const Harmony& h, const Tick& tick, ModuleHost& host) noexcept
{
    const int stages = std::clamp(p.stages, 1, 8);
    auto advance = [&] { // the next stage that is not skipped (all skipped: stay)
        for (int k = 0; k < stages; ++k)
        {
            stage = (stage + 1) % stages;
            if (!p.skip[stage]) return;
        }
    };
    if (stage < 0 || stage >= stages || ++pulse >= std::clamp(p.pulses[stage], 1, 8))
    {
        advance();
        pulse = 0;
    }
    const int st = stage, pulses = std::clamp(p.pulses[st], 1, 8), mode = std::clamp(p.mode[st], 0, 3);
    const double midi = 12 * (p.octave + 1) + h.key + std::clamp(p.pitch[st], -24.0, 24.0);
    const double gl = std::clamp(p.gateLen, 0.05, 1.0);
    if (pulse == 0)
    {
        host.emitNotePort(handle, 2, NoteEvent { tick.time, 60, 1, tick.dur * 0.25, false, false }); // STAGE
        host.activity(handle, tick.time, (float) st);
    }
    double dur = 0;
    if (mode == 0 && pulse == 0) dur = pulses * tick.dur * gl;   // hold: one long gate over the stage
    else if (mode == 1) dur = tick.dur * gl;                     // repeat: a gate every pulse
    else if (mode == 2 && pulse == 0) dur = tick.dur * gl;       // single: the first pulse only
    if (dur <= 0) return;                                        // (rest)
    const NoteEvent ev { tick.time, midi, 0.8, dur, p.slide[st], false };
    host.note(handle, ev.time, midiByte(midi), (float) ev.vel, (float) ev.dur);
    host.emitNotePort(handle, 0, ev);
    host.emitNotePort(handle, 1, ev);
}

// ---------------------------------------------------------------- QUANTIZER

double QuantizerState::quantize(const QuantizerParams& p, double midi) noexcept
{
    static constexpr uint16_t kMasks[9] = {
        0xfff,                                                        // chromatic
        (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11), // major
        (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10), // minor
        (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 10), // dorian
        (1 << 0) | (1 << 1) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10), // phrygian
        (1 << 0) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 10),                       // minor pentatonic
        (1 << 0) | (1 << 2) | (1 << 4) | (1 << 7) | (1 << 9),                        // major pentatonic
        (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 11), // harmonic minor
        (1 << 0) | (1 << 3) | (1 << 5) | (1 << 6) | (1 << 7) | (1 << 10),            // blues
    };
    const uint16_t mask = kMasks[std::clamp(p.scale, 0, 8)];
    const int root = std::clamp(p.root, 0, 11);
    const int center = (int) std::lround(midi);
    for (int d = 0; d <= 6; ++d) // the nearest scale note (ties go down)
        for (int sgn : { -1, 1 })
        {
            const int n = center + sgn * d;
            if (mask & (1 << (((n - root) % 12 + 12) % 12))) return n + 12 * std::clamp(p.oct, -2, 2);
        }
    return center + 12 * std::clamp(p.oct, -2, 2);
}

void QuantizerState::send(double time, double midi, ModuleHost& host) noexcept
{
    if (midi == last) return;
    last = midi;
    show(time, midi, 1e300);
    const NoteEvent ev { time, midi, 0.8, 0.1, false, false };
    host.note(handle, time, midiByte(midi), 0.8f, 0.1f);
    host.emitNotePort(handle, 0, ev); // CV
    host.emitNotePort(handle, 1, NoteEvent { time, midi, 1, 0.005, false, false }); // CHANGE
    host.activity(handle, time, -1);
}

void QuantizerState::onNote(const QuantizerParams& p, const NoteEvent& ev, ModuleHost& host) noexcept
{
    NoteEvent q = ev;
    q.midi = quantize(p, ev.midi);
    show(q.time, q.midi, q.time + std::max(0.001, q.dur));
    host.emitNotePort(handle, 0, q); // a note in: always sent on (repeats too), CHANGE only when it changed
    if (q.midi != last) host.emitNotePort(handle, 1, NoteEvent { ev.time, q.midi, 1, 0.005, false, false }), last = q.midi;
    host.note(handle, q.time, midiByte(q.midi), (float) q.vel, (float) q.dur);
}

void QuantizerState::show(double time, double midi, double end) noexcept
{
    if (nComing < 16) queueInsert(coming, nComing, Shown { time, midi, end }, &Shown::time);
}

const float* QuantizerState::melody(bool cvCabled, int count, const TimeGrid& grid, int64_t f0) noexcept
{
    if (!cvCabled && now.end >= 1e300) now = {}; // (the cable was pulled out)
    for (int i = 0; i < count; ++i)
    {
        const double t = grid.at(f0 + i);
        int k = 0;
        while (k < nComing && coming[k].time <= t) now = coming[k++];
        if (k > 0) std::move(coming + k, coming + nComing, coming), nComing -= k;
        line[i] = t < now.end && k == 0 ? /* (a sample of nothing where a note begins) */ (float) std::clamp(now.midi, 1.0, 127.0) : 0.0f;
    }
    return line;
}

void QuantizerState::trigger(double time) noexcept
{
    if (nTrig < 16) queueInsert(trigs, nTrig, time);
}

void QuantizerState::render(const QuantizerParams& p, const float* cv, int count, const TimeGrid& grid, int64_t f0, ModuleHost& host) noexcept
{
    if (!cv)
    {
        nTrig = 0;
        return;
    }
    for (int i = 0; i < count; ++i)
    {
        const double t = grid.at(f0 + i);
        const double midi = quantize(p, 60 + 12 * (double) cv[i]);
        if (p.trigCabled)
        {
            while (nTrig > 0 && trigs[0] <= t)
            {
                last = -1e9; // (a trigger always sends)
                send(t, midi, host);
                std::move(trigs + 1, trigs + nTrig, trigs);
                --nTrig;
            }
        }
        else if (i % 32 == 0) // (as the CV moves: checked every 32 samples)
            send(t, midi, host);
    }
}

// ---------------------------------------------------------------- COIN

void CoinState::onTrig(double prob, const NoteEvent& ev, ModuleHost& host) noexcept
{
    const bool b = rng.next() < std::clamp(prob, 0.0, 1.0);
    host.emitNotePort(handle, b ? 1 : 0, ev);
    host.activity(handle, ev.time, b ? 1.0f : 0.0f);
}

// ---------------------------------------------------------------- TWINDRUM

void TwinDrumState::trigger(int c, const NoteEvent& ev) noexcept
{
    if (c < 0 || c > 1 || nq[c] == 16) return;
    queueInsert(queue[c], nq[c], { ev.time, std::clamp(ev.vel, 0.0, 1.0), std::max(0.005, ev.dur) }, &Hit::time);
}

void TwinDrumState::render(const TwinDrumParams& p, float* outA, int count, const TimeGrid& grid, int64_t f0, const float* cvA, const float* cvB) noexcept
{
    const double sr = grid.sr, dt = 1 / sr;
    static constexpr double kHatRatio[6] = { 2, 3, 4.16, 5.43, 6.79, 8.21 };
    for (int c = 0; c < 2; ++c)
    {
        Chan& x = ch[c];
        float* audio = c == 0 ? outA : bufB;
        float* mod = modBuf[c];
        const int mode = std::clamp(p.mode[c], 0, 5);
        const double* k = p.k[c];
        const float* cv = c == 0 ? cvA : cvB;
        for (int i = 0; i < count; ++i)
        {
            const double now = grid.at(f0 + i);
            while (nq[c] > 0 && queue[c][0].time <= now)
            {
                const Hit& h = queue[c][0];
                x.t = 0, x.vel = h.vel, x.gateUntil = now + h.dur, x.stage = 1;
                if (mode <= 3) x.ph = x.ph2 = 0, x.bp1 = x.bp2 = 0;
                if (mode == 5) x.ph = std::clamp(k[3], 0.0, 1.0); // LFO: TRIG restarts it at PHASE
                std::move(queue[c] + 1, queue[c] + nq[c], queue[c]);
                --nq[c];
            }
            const double k1 = std::clamp(k[0] + (cv ? cv[i] : 0.0), 0.0, 1.0);
            double y = 0, m = 0;
            switch (mode)
            {
                case 0: // bass drum: 1 pitch, 2 punch (sweep), 3 tone (click), 4 decay
                {
                    const double f0Hz = 30 + k1 * 90, decay = 0.08 + k[3] * 1.2;
                    const double f = f0Hz * (1 + k[1] * 6 * std::exp(-x.t / 0.025));
                    x.ph += f * dt;
                    x.ph -= std::floor(x.ph);
                    const double click = k[2] * std::exp(-x.t / 0.002) * bipolar(x.nz);
                    y = (std::sin(kTwoPi * x.ph) + click) * std::exp(-x.t / (decay / 4.6)) * x.vel;
                    break;
                }
                case 1: // snare: 1 pitch, 2 tone (body / noise), 3 noise brightness, 4 decay
                {
                    const double f = 120 + k1 * 260, decay = 0.05 + k[3] * 0.5;
                    x.ph += f * (1 + 0.5 * std::exp(-x.t / 0.01)) * dt;
                    x.ph -= std::floor(x.ph);
                    const double a = 1 - std::exp(-kTwoPi * (1500 + k[2] * 9000) * dt);
                    const double nz = bipolar(x.nz);
                    x.lp += (nz - x.lp) * a;
                    const double noise = nz - x.lp * (1 - k[2]); // (darker with low NOISE)
                    y = ((1 - k[1]) * std::sin(kTwoPi * x.ph) * std::exp(-x.t / 0.04) + k[1] * noise) * std::exp(-x.t / (decay / 4.6)) * x.vel;
                    break;
                }
                case 2: // hat: 1 pitch, 2 tone, 3 noise, 4 decay
                {
                    const double base = 300 + k1 * 500, decay = 0.02 + k[3] * 0.8;
                    double metal = 0;
                    for (int j = 0; j < 6; ++j)
                    {
                        x.hat[j] += base * kHatRatio[j] * dt;
                        x.hat[j] -= std::floor(x.hat[j]);
                        metal += x.hat[j] < 0.5 ? 1 : -1;
                    }
                    const double s = metal / 6 * (1 - k[2]) + bipolar(x.nz) * k[2];
                    const double fc = 5000 + k[1] * 9000, g = std::tan(std::numbers::pi * std::min(fc, sr * 0.45) / sr);
                    // a simple high-pass (one-pole) for the brightness
                    x.lp += (s - x.lp) * (g / (1 + g));
                    y = (s - x.lp) * std::exp(-x.t / (decay / 4.6)) * x.vel;
                    break;
                }
                case 3: // FM drum: 1 pitch, 2 FM index, 3 ratio, 4 decay
                {
                    const double f = 60 + k1 * 400, decay = 0.05 + k[3] * 1.0, ratio = 0.5 + k[2] * 4;
                    x.ph2 += f * ratio * dt;
                    x.ph2 -= std::floor(x.ph2);
                    const double env = std::exp(-x.t / (decay / 4.6));
                    x.ph += f * (1 + 0.4 * std::exp(-x.t / 0.015)) * dt;
                    x.ph -= std::floor(x.ph);
                    y = std::sin(kTwoPi * x.ph + k[1] * 6 * env * std::sin(kTwoPi * x.ph2)) * env * x.vel;
                    break;
                }
                case 4: // envelope: 1 attack, 2 decay, 3 sustain, 4 release (gated by TRIG)
                {
                    const double a = 0.001 + k1 * k1 * 2, d = 0.005 + k[1] * k[1] * 3, s = std::clamp(k[2], 0.0, 1.0), r = 0.005 + k[3] * k[3] * 4;
                    if (x.stage != 0 && now >= x.gateUntil) x.stage = 3;
                    if (x.stage == 1)
                    {
                        x.env += dt / a;
                        if (x.env >= 1) x.env = 1, x.stage = 2;
                    }
                    else if (x.stage == 2) x.env = s + (x.env - s) * std::exp(-dt * 4.6 / d);
                    else if (x.stage == 3)
                    {
                        x.env *= std::exp(-dt * 4.6 / r);
                        if (x.env < 1e-4) x.env = 0, x.stage = 0;
                    }
                    m = x.env * (x.vel > 0 ? x.vel : 1);
                    break;
                }
                default: // LFO: 1 rate (0.05 .. 20 Hz), 2 shape (sine > triangle > saw > square), 3 skew, 4 phase
                {
                    const double rate = 0.05 * std::pow(400.0, k1);
                    x.ph += rate * dt;
                    x.ph -= std::floor(x.ph);
                    const double skew = 0.05 + std::clamp(k[2], 0.0, 1.0) * 0.9; // where the wave peaks
                    const double u = x.ph < skew ? x.ph / skew * 0.5 : 0.5 + (x.ph - skew) / (1 - skew) * 0.5;
                    const double shapes[4] = { std::sin(kTwoPi * u), u < 0.25 ? 4 * u : u < 0.75 ? 2 - 4 * u : 4 * u - 4, 2 * u - 1, u < 0.5 ? 1.0 : -1.0 };
                    const double sh = std::clamp(k[1], 0.0, 1.0) * 3;
                    const int a = std::min(2, (int) sh);
                    m = shapes[a] * (1 - (sh - a)) + shapes[a + 1] * (sh - a);
                    break;
                }
            }
            x.t += dt;
            audio[i] = (float) (std::isfinite(y) ? std::tanh(y) : 0.0);
            mod[i] = (float) m;
        }
    }
}
} // namespace phase
