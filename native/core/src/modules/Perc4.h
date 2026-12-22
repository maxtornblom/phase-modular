// PERC4 (native only): a four-voice percussion synth. Each voice is an FM pair (with modulator feedback) whose pitch
// bends during the hit, plus some noise; all four share one set of knobs, and VARI picks one of 8 character sets that
// give each voice its own FM ratio, length and noise share. TRIG 1-4 fire the voices (velocity from the event).
// OUT 1-4 are the voices on their own (tap outputs), the main OUT is MIX: all four, softly limited.
// Audio thread only; nothing allocates after construction.
#pragma once

#include "DrumInputs.h"
#include "NoteEvent.h"
#include "Tick.h"

#include <cstdint>

namespace phase
{
struct Perc4Params
{
    double tune = 120, spread = 0.5, fm = 0.4, fdbk = 0.2, bend = -0.3, decay = 0.4, noise = 0.2, level = 0.7;
    int vari = 0; // 0..7
};

class Perc4State
{
public:
    explicit Perc4State(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;

    // --- audio thread ---
    void seed(uint32_t s) noexcept { noiseState = s ? s : 1; }
    /** A hit on voice `k` (0..3) at engine time ev.time (`live`: see isLive). */
    void trigger(int k, const NoteEvent& ev, bool live = false) noexcept;
    /** MIX into `out`; each voice alone is kept for the OUT 1-4 taps (voice(k)). */
    /** `fmCv` / `decCv`: the FM and DEC inputs (nullptr = unpatched), added to FM / DECAY (read per chunk). */
    void render(const Perc4Params& p, float* out, int count, const TimeGrid& grid, int64_t f0, const float* fmCv = nullptr, const float* decCv = nullptr) noexcept;
    DrumInputs in; // V/OCT (all voices) and VEL
    const float* voice(int k) const noexcept { return chan[k]; }
    void stop(double now) noexcept;
    int activeVoices() const noexcept;

private:
    struct Voice
    {
        bool active = false;
        double start = 0, vel = 1, fadeAt = 1e300;
        double pitch = 1; // V/OCT at the hit
        double cph = 0, mph = 0, prevMod = 0;
        uint32_t nz = 1; // the hit's own noise (seeded at the trigger: block-size independent)
        bool live = false;
    };
    static constexpr int kPending = 8;
    Voice v[4];
    Voice pending[4][kPending]; // the next hits per voice, in time order: each replaces the playing one at its start time
    int nPending[4] {};         // (of those scheduled ahead only the newest is kept)
    uint32_t noiseState = 1;
    float chan[4][kChunk] {};
};
} // namespace phase
