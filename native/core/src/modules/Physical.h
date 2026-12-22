// Physical-ish sources (native only, no Web Audio counterpart):
//  - RESONATOR: 16 two-pole resonant modes tuned like a string (harmonics), a stiff bar or a bell (STRUCT blends them).
//    Audio on IN excites the modes (any sound gets a tuned body); a gate on TRIG strikes them with a short click.
//    FREQ sets the pitch, V/OCT notes retune it (the note's pitch, FREQ then transposes around 220 Hz). DECAY is the
//    ring time, BRIGHT how many high modes ring and for how long. Mono.
//  - FRACTURE: particle percussion. Each trigger fires a burst of up to 22 tiny hits (SURFACE: clicks, sticks, ping
//    pong, claps, snaps, metal, wood, glass) spread in pitch and stereo (SPREAD) around FREQ; DENSITY sets the rate,
//    DECAY the length of the burst, INF keeps an endless cloud going. TAIL: 0 the burst fades in level, 1 in level and
//    likelihood, 2 only in likelihood (random levels). PUNCH: 0 particles at their own pitch, 1 FREQ also sets a
//    shared body pitch, 2 adds a parallel low band (a thump at each trigger). REVERB: a small built-in stereo reverb
//    (comb / allpass), from a room (left) to a hall (right); 0 = dry. Stereo out.
// Audio thread only; nothing allocates after construction.
#pragma once

#include "DrumInputs.h"
#include "NoteEvent.h"
#include "Tick.h"

#include <cstdint>

namespace phase
{
struct ResonatorParams
{
    double freq = 220, structure = 0.3, decay = 1.5, bright = 0.5, level = 0.6;
};

class ResonatorState
{
public:
    explicit ResonatorState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;

    // --- audio thread ---
    void strike(double time, double vel) noexcept;
    void onNote(const NoteEvent& ev) noexcept;
    /** In place: `buf` holds the summed IN (or zeros) and receives the resonator output. */
    void process(const ResonatorParams& p, float* buf, int count, const TimeGrid& grid, int64_t f0) noexcept;
    void stop() noexcept { nq = 0, nn = 0; }

private:
    static constexpr int kModes = 16, kQueue = 16;
    struct Hit { double time, vel; };
    struct Note { double time, midi; };
    Hit hits[kQueue] {};
    Note notes[kQueue] {};
    int nq = 0, nn = 0;
    double midi = -1;                       // the V/OCT note (-1: none, FREQ alone)
    double y1[kModes] {}, y2[kModes] {};
    double clickLeft = 0, clickVel = 0;     // samples left of the strike click
    uint32_t noise = 0x1234567u;
};

struct FractureParams
{
    int surface = 0; // 0 clicks, 1 sticks, 2 ping pong, 3 claps, 4 snaps, 5 metal, 6 wood, 7 glass
    int tail = 0, punch = 0; // 0..2 each (see above)
    double reverb = 0;       // 0 dry .. 1 hall
    double spread = 0.5, decay = 0.5, freq = 1500, density = 0.5, level = 0.6;
    bool inf = false;
};

class FractureState
{
public:
    explicit FractureState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;

    // --- audio thread ---
    void seed(uint32_t s) noexcept { rng = s ? s : 1; }
    void trigger(double time, double vel, bool live = false) noexcept; // (live: see isLive)
    /** ACC: a burst within 20 ms of `time` plays stronger. */
    void accent(double time) noexcept { in.onAccent(time); }
    /** Stereo out (`l`, `r`), overwritten. `densCv` / `decCv`: the DENS CV / DEC CV inputs (nullptr = unpatched), per chunk. */
    void render(const FractureParams& p, float* l, float* r, int count, const TimeGrid& grid, int64_t f0, const float* densCv = nullptr,
                const float* decCv = nullptr) noexcept;
    void stop() noexcept;

private:
    double next() noexcept;
    struct Burst { double start = 0, vel = 0; bool active = false; int left = 0; double nextAt = 0; bool checked = false; }; // checked: ACC looked at
    struct Particle { bool active = false; double t = 0, len = 0, f = 0, ph = 0, amp = 0, gl = 0, gr = 0; uint32_t nz = 1; double bp1 = 0, bp2 = 0; };
    static constexpr int kBursts = 4, kParticles = 48;
    Burst bursts[kBursts];
    Particle parts[kParticles];
    double infNext = 0;
    DrumInputs in; // (ACC)
    double thumpT = 1e9, thumpVel = 0, thumpPh = 0; // PUNCH 2: the low band of the last trigger
    double pendingThump = -1, pendingThumpVel = 0;
    struct Thump { double time, vel; };
    static constexpr int kThumps = 8;
    Thump liveThumps[kThumps] {}; // (those of live triggers, beside the one scheduled ahead)
    int nThumps = 0;
    // REVERB: 4 damped combs + 2 allpasses per side (Freeverb-style), fixed buffers
    static constexpr int kCombMax = 5200, kApMax = 1300;
    struct Comb { float buf[kCombMax] {}; int idx = 0; float lp = 0; };
    struct Allpass { float buf[kApMax] {}; int idx = 0; };
    Comb combs[2][4];
    Allpass aps[2][2];
    float verb(int side, float x, double size, double fb, double sr) noexcept;
    uint32_t rng = 1;
};
} // namespace phase
