// Filters & shapers (native only, no Web Audio counterpart):
//  - RAWVCF: a 2-pole state-variable filter that clips inside its loop (so it whistles by itself at full RES);
//    FREQ, RES, DRIVE, LP / BP, ANALOG (a heavier curve in the loop). CV moves the cutoff through CV AMT.
//  - LPG: a vactrol-style low pass gate. TRIG pings it, CV opens it like a slow voltage; the vactrol opens fast and
//    closes slowly (RESP), OFFSET keeps it a little open. MODE: VCA (volume only), LP (filter only) or BOTH.
//  - MULTIFOLD: two folders. OUT A: a triangle folder (FOLD A, hard and bright) on IN 1; OUT B: a sine folder
//    (FOLD B, soft) on IN 2 (IN 1 when unpatched); OUT C: |A| x B (rectify and multiply). SYMM, CV (fold, CV AMT).
//  - CARVE: an envelope that carves the sound: a TRIG (or the input itself above THRESH) fires attack / hold /
//    decay, which opens a filter (ENV AMT octaves from CUTOFF) and a VCA (VCA = how far it closes between hits).
//    GATE holds it open while the trigger is high. ENV is the envelope as a mod signal.
// Audio thread only; nothing allocates after construction.
#pragma once

#include "NoteEvent.h"
#include "Tick.h"

#include <cstdint>

namespace phase
{
struct RawVcfParams
{
    double freq = 1000, res = 0.3, drive = 0.2, cvAmt = 1;
    bool bp = false, analog = false;
};

class RawVcfState
{
public:
    explicit RawVcfState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    /** In place; `cutCents`: the CV input in cents (nullptr = unpatched). */
    void process(const RawVcfParams& p, float* buf, int count, const TimeGrid& grid, const float* cutCents) noexcept;

private:
    double ic1 = 0, ic2 = 0;
};

struct LpgParams
{
    double resp = 0.4, offset = 0;
    int mode = 2; // 0 VCA, 1 LP, 2 BOTH
    bool analog = false;
};

class LpgState
{
public:
    explicit LpgState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    void trigger(double time, double vel) noexcept;
    /** In place; `cv`: the CV input (nullptr = unpatched). */
    void process(const LpgParams& p, float* buf, int count, const TimeGrid& grid, int64_t f0, const float* cv) noexcept;
    void stop() noexcept { nq = 0; }

private:
    static constexpr int kQueue = 16;
    struct Hit { double time, vel; };
    Hit hits[kQueue] {};
    int nq = 0;
    double ping = 0, pingLeft = 0; // the trigger's short pulse into the vactrol
    double vac = 0;                // vactrol state 0..1
    double lp1 = 0, lp2 = 0;
};

struct MultiFoldParams
{
    double foldA = 2, foldB = 2, symm = 0, cvAmt = 1;
    bool analog = false;
};

class MultiFoldState
{
public:
    explicit MultiFoldState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    /** OUT A into `buf` (which holds IN 1); `in2`: IN 2 (nullptr = unpatched: IN 1); `cv`: the CV input. OUT B / C: out(k). */
    void process(const MultiFoldParams& p, float* buf, int count, const TimeGrid& grid, const float* in2, const float* cv) noexcept;
    const float* out(int k) const noexcept { return outs[k]; }

private:
    float outs[2][kChunk] {};
    double lpA = 0, lpB = 0;
};

struct CarveParams
{
    double attack = 0.005, hold = 0, decay = 0.3, thresh = 0, cutoff = 800, res = 0.3, envAmt = 4, levelDb = 0, drive = 0, vca = 1;
    int filter = 0; // 0 LP, 1 BP, 2 HP
    bool gate = false;
};

class CarveState
{
public:
    explicit CarveState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    /** TRIG: fires the envelope at `time`; with GATE it holds for `dur`. */
    void trigger(double time, double dur) noexcept;
    /** In place; cutCv (1 unit = 1 octave), decCv, driveCv: the CV inputs (nullptr = unpatched). */
    void process(const CarveParams& p, float* buf, int count, const TimeGrid& grid, int64_t f0, const float* cutCv, const float* decCv,
                 const float* driveCv) noexcept;
    const float* env() const noexcept { return envBuf; }
    void stop() noexcept { nq = 0; }

private:
    static constexpr int kQueue = 16;
    struct Hit { double time, dur; };
    Hit hits[kQueue] {};
    int nq = 0;
    enum class Stage : uint8_t { idle, attack, hold, decay } stage = Stage::idle;
    double level = 0, holdLeft = 0, gateUntil = -1, follow = 0;
    bool above = false;
    double ic1 = 0, ic2 = 0;
    float envBuf[kChunk] {};
};
} // namespace phase
