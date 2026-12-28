// More filters & shapers (native only, no Web Audio counterpart):
//  - DUALFILTER: two state-variable filters (each LP / BP / HP / notch, 2- or 4-pole) in series or parallel, FREQ 2
//    as an offset when LINK is on, and a built-in modulator (sine, triangle, saw up / down, square, S&H, envelope
//    follower) on both cutoffs: MOD (+-4 octaves), RATE (Hz, or note values with SYNC). DRIVE, MIX, ANALOG.
//    The CV input moves both cutoffs, MOD CV the modulation depth; LFO is the modulator as a mod output.
//  - MORPHFILTER: four resonant peaks; FRAME picks two shapes (vowels, phaser, comb, ...), MORPH moves between them,
//    FREQ shifts the peaks (+-4 octaves), EMPH sharpens them. DRIVE, MIX; MORPH CV / FREQ CV.
//  - MORPHXY: seven resonant stages morphing between four frames (X: A-B / C-D, Y: bottom pair - top pair) of a SET.
//    FREQ (+-3 octaves), EMPH, DRIVE, SPREAD (R at a slightly different X and pitch), MIX, X AMT / Y AMT. Stereo.
//  - SIEVE: 2..10 notches (or peaks, or phaser stages) at FREQ x a SPACING pattern, every second one moved by MORPH,
//    WIDTH / DEPTH, FDBK, a built-in sweep (RATE / SWEEP), SPREAD for the right channel. Stereo.
//  - XMOD: two sounds combined by one of nine ALGOs, moving smoothly between neighbours (crossfade, fold, analog
//    ring, digital ring, XOR, compare, and three 8-band vocoders: short, long, frozen). TIMBRE shapes the current one,
//    LEVEL 1 / 2 drive the carrier / modulator, OSC 1-3 replaces the carrier with a built-in oscillator (FREQ, V/OCT).
//    AUX: the built-in oscillator when on, else the two inputs mixed.
// Audio thread only; nothing allocates after construction.
#pragma once

#include "NoteEvent.h"
#include "SvfUtil.h"
#include "Tick.h"

#include <cstdint>
#include <limits>

namespace phase
{
struct DualFilterParams
{
    double freq1 = 800, res1 = 0.3, freq2 = 2400, res2 = 0.3, mod = 0, rate = 1, drive = 0, mix = 1;
    int shape1 = 0, shape2 = 0, wave = 0; // shapes: 0 LP, 1 BP, 2 HP, 3 notch; wave: sine, tri, saw up, saw down, square, S&H, env
    bool par = false, pole1 = false, pole2 = false, link = false, sync = false, analog = false;
};

class DualFilterState
{
public:
    explicit DualFilterState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    void seed(uint32_t s) noexcept { rng = s ? s : 1; }
    /** In place. `cutCents`: CV (cents, both cutoffs), `modCv`: MOD CV (adds to MOD), `bpm` for SYNC. */
    void process(const DualFilterParams& p, float* buf, int count, const TimeGrid& grid, int64_t f0, double bpm, const float* cutCents,
                 const float* modCv) noexcept;
    const float* lfo() const noexcept { return lfoBuf; }

private:
    svf::State f1[2], f2[2];
    double ph = 0, sh = 0, envF = 0, lastPh = 0;
    uint32_t rng = 1;
    float lfoBuf[kChunk] {};
};

struct MorphFilterParams
{
    double morph = 0, freq = 0, emph = 0.5, drive = 0, mix = 1; // freq: octaves
    int frame = 0;                                              // 0..7
};

class MorphFilterState
{
public:
    explicit MorphFilterState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    /** In place; `morphCv` / `freqCv` (1 unit = 1 octave): nullptr = unpatched. */
    void process(const MorphFilterParams& p, float* buf, int count, const TimeGrid& grid, const float* morphCv, const float* freqCv) noexcept;

private:
    svf::State st[4];
};

struct MorphXYParams
{
    double x = 0.5, y = 0.5, freq = 0, emph = 0.5, drive = 0, spread = 0, mix = 1, xAmt = 1, yAmt = 1;
    int set = 0; // 0..7
};

class MorphXYState
{
public:
    explicit MorphXYState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    /** `l` holds IN L and becomes L; `inR`: IN R (nullptr = IN L); `r` receives R. X CV / Y CV / FREQ (1 unit = 1 octave). */
    void process(const MorphXYParams& p, float* l, float* r, const float* inR, int count, const TimeGrid& grid, const float* xCv, const float* yCv,
                 const float* freqCv) noexcept;

private:
    static constexpr int kStages = 7;
    svf::State st[2][kStages];
};

struct SieveParams
{
    double freq = 400, spacing = 0.5, morph = 0, width = 0.3, depth = 1, fdbk = 0, mix = 1, rate = 0.2, sweep = 0, spread = 0;
    int count = 6, mode = 0; // mode: 0 notch, 1 peak, 2 phaser
};

class SieveState
{
public:
    explicit SieveState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    /** As MorphXYState::process; FREQ CV (1 unit = 1 octave), SPACING CV, MORPH CV. */
    void process(const SieveParams& p, float* l, float* r, const float* inR, int count, const TimeGrid& grid, int64_t f0, const float* freqCv,
                 const float* spaceCv, const float* morphCv) noexcept;

private:
    static constexpr int kMax = 10;
    svf::State st[2][kMax];
    double fb[2] {};
    // worked out again only when what they come from has changed (NaN: never yet)
    static constexpr double kNever = std::numeric_limits<double>::quiet_NaN();
    double ratioSpacing = kNever, ratioMorph = kNever, ratio[kMax] {}, bend[kMax] {}; // SPACING and MORPH: each filter's place above FREQ
    double octave[2] { kNever, kNever }, octaveMul[2] {};
    double gSr = kNever, gHz[2][kMax] {}, g[2][kMax] {};
};

struct XModParams
{
    double algo = 0, timbre = 0.5, level1 = 0.5, level2 = 0.5, freq = 220; // algo 0..8
    int osc = 0;                                                            // 0 CARRIER in, 1..3 built-in sine / saw / square
};

class XModState
{
public:
    explicit XModState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    void onNote(const NoteEvent& ev) noexcept;
    /** `buf` holds CARRIER and becomes OUT; `mod`: MOD (nullptr = silence). CVs (nullptr = unpatched). AUX: aux(). */
    void process(const XModParams& p, float* buf, const float* mod, int count, const TimeGrid& grid, int64_t f0, const float* algoCv,
                 const float* timbCv, const float* lvl1Cv, const float* lvl2Cv) noexcept;
    const float* aux() const noexcept { return auxBuf; }

private:
    static constexpr int kBands = 8;
    svf::State carBand[kBands], modBand[kBands];
    double env[kBands] {};
    double oscPh = 0, semis = 0, cmpHold = 0;
    struct Pending { double time, midi; };
    Pending notes[8] {};
    int nNotes = 0;
    float auxBuf[kChunk] {};
};
} // namespace phase
