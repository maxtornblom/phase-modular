// Tempo-synced LFO (port of LfoModule in src/engine/modules/control.ts). LfoParams is compiled on the message
// thread and immutable; LfoState is the persistent per-module state, mutated only by the audio thread.
//
// TS graph: source (OscillatorNode, or ConstantSourceNode for 'random') -> out GainNode (depth) -> mod cables.
//  - frequency = bpm / 60 / Number(rate): `rate` counts quarter notes ('4' = one 4/4 bar, '0.25' = a 16th).
//  - build(at) (first apply, shape change, play): a fresh source starts at `at` with phase 0 (the old one
//    plays until then); on play `at` is the transport start, so the cycle is aligned to the downbeat.
//  - rate / BPM change: glideTo(frequency, f, 0.05), phase continuous.
//  - depth: out.gain (GainNode default 1) glideTo(depth, 0.03) on every apply.
//  - 'random' (S&H): offset starts at 0; every max(1, round(rate * 4)) master steps (onStep, transport
//    running) offset.setTargetAtTime(Math.random() * 2 - 1, tick.time, 0.004). Holds while stopped.
//  - onStep emits activity(id, tick.time, 0) on every period boundary, for every shape.
//  - stop: nothing (the LFO free-runs).
// Output range: [-depth, +depth] (an ideal Web Audio waveform times the depth gain).
#pragma once

#include "NoteEvent.h"
#include "Tick.h"
#include "Track.h"
#include "phase/Rng.h"
#include "phase/dsp/Automation.h"
#include "phase/dsp/Osc.h"

#include <cstdint>

namespace phase
{
struct LfoParams
{
    enum class Shape : uint8_t { sine, triangle, sawtooth, square, random };
    Shape shape = Shape::sine;
    double rate = 4;    // quarter notes per cycle (Number(rate); may be NaN for a bogus string)
    double depth = 0.4;

    bool operator==(const LfoParams&) const = default;

    /** 'random' -> S&H; anything else through oscType (unknown names are sawtooth). */
    static Shape shapeOf(const char* name) noexcept;
    /** OscillatorNode frequency for this rate at `bpm` (NaN / inf when rate is 0 or not a number). */
    double freq(double bpm) const noexcept { return bpm / 60 / rate; }
};

class LfoState
{
public:
    explicit LfoState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    bool seen = false; // set once the audio thread has adopted this state

    // --- audio thread ---
    void seed(uint32_t s) noexcept { rng = Rng(s); }
    /** EngineModule.update(apply) + onGlobal for a newly adopted graph (`now` = engine time at adoption). */
    void adopt(const LfoParams& p, double bpm, double now) noexcept;
    /** LfoModule.onStart: rebuild the source so phase 0 lands on `at` (the transport start). */
    void start(const LfoParams& p, double bpm, double at) noexcept { build(p, bpm, at); }
    /** LFO RESET: the source starts again at `at`; a live reset (isLive) leaves what is scheduled after it. */
    void reset(const LfoParams& p, double bpm, double at, double now) noexcept { build(p, bpm, at, isLive(at, now)); }
    /** LfoModule.onStep (every master step while the transport runs). */
    void onStep(const LfoParams& p, const Tick& tick, ModuleHost& host) noexcept;
    /** Write the LFO output (the out GainNode) for frames [f0, f0 + count). */
    /** `rateCv`: the RATE input (nullptr = unpatched), 1 unit = 1 octave faster. */
    void render(float* out, int count, const TimeGrid& grid, int64_t f0, const float* rateCv = nullptr) noexcept;
    /** SIN / TRI / SAW / SQR outs (0..3) of the last render, times the depth; they share the cycle of the main out. */
    const float* wave(int k) const noexcept { return waves[k]; }

private:
    void build(const LfoParams& p, double bpm, double at, bool keepLater = false) noexcept;
    void glideFreq(const LfoParams& p, double bpm, double now) noexcept;
    void renderSource(float* v, int count, const TimeGrid& grid, int64_t f0, int off) noexcept;
    float waves[4][kChunk] {};
    double wph = 0; // phase of the SIN / TRI / SAW / SQR outs (restarts with the main source)
    const float* rateCv_ = nullptr; // (render's RATE input, for renderSource)
    bool builtRandom() const noexcept { return nq ? queue[nq - 1].random : random; }

    Rng rng;
    bool applied = false;
    LfoParams last;
    double lastBpm = 0;

    // the running source
    bool random = false;
    dsp::Osc osc;
    dsp::AutomatedParam freq { 440 };  // OscillatorNode.frequency
    dsp::AutomatedParam offset { 0 };  // ConstantSourceNode.offset (S&H value)
    // sources built for a future start (Web Audio: each starts at `at`, stopping its predecessor there)
    struct Restart
    {
        double at;
        bool random;
        dsp::Osc::Wave wave;
        double freq;
    };
    static constexpr int kQueue = 4;
    Restart queue[kQueue] {};
    int nq = 0;

    dsp::AutomatedParam gain { 1 }; // out GainNode (depth)
};
} // namespace phase
