// Synth drum voices (native only, no Web Audio counterpart): hard kick, deep kick, analog snare, analog clap,
// metal (hats / ride / crash) and FM drum. Each module owns a small voice pool and is played from `trig` (gate
// events, velocity from the event). Mono out; panning happens in the engine like the other drum voices.
// Audio thread only; nothing allocates after construction.
#pragma once

#include "DrumInputs.h"
#include "Tick.h"

#include <cstdint>

namespace phase
{
enum class SynthDrumKind : uint8_t { hardkick, deepkick, asnare, aclap, metal, fmdrum };
enum class MetalMode : uint8_t { closed, open, ride, crash };

/** Knob values, meaning per kind (see SPECS in src/core/moduleSpecs.ts):
 *  hardkick: a pitch, b punch, c ptime, d decay, e dist, f tailAt, g tailTone, h clip
 *  deepkick: a tune, b sweep, c pdecay, d decay, e click, f drive
 *  asnare:   a tune, b decay, c snappy, d tone, e drop
 *  aclap:    a tone, b decay, c spread, d body
 *  metal:    a tune, b decay, c tone, d grit (mode in `metal`)
 *  fmdrum:   a pitch, b fm, c modRatio, d decay, e snap, f drive */
struct SynthDrumParams
{
    SynthDrumKind kind = SynthDrumKind::hardkick;
    MetalMode metal = MetalMode::closed;
    double a = 0, b = 0, c = 0, d = 0, e = 0, f = 0, g = 0, h = 0;
    double level = 0.8;
};

class SynthDrumState
{
public:
    explicit SynthDrumState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;

    // --- audio thread ---
    void seed(uint32_t s) noexcept { rng = s ? s : 0x9e3779b9u; }
    /** A hit at engine time t (velocity 0..1). A closed metal hit chokes a ringing open one of the same module.
     *  `live` (see isLive): hits and chokes scheduled for later stay as they are, and this hit gives way to them. */
    void trigger(const SynthDrumParams& p, double t, double vel, bool live = false) noexcept;
    /** CHOKE: every hit fades out from `t`. */
    void choke(double t, bool live = false) noexcept;
    /** ACC: hits within 20 ms of `t` play stronger (also one triggered just before, when it has not started yet). */
    void accent(double t) noexcept;
    DrumInputs in; // V/OCT, VEL, ACC
    /** Mono output for frames [f0, f0 + count), count <= kChunk; overwrites `out`. */
    void render(const SynthDrumParams& p, float* out, int count, const TimeGrid& grid, int64_t f0) noexcept;
    /** Hits that have started fade out over 5 ms; hits not yet started are dropped. now < 0: silence at once. */
    void stopVoices(double now) noexcept;
    int activeVoices() const noexcept;

    struct Svf // Simper / Cytomic state-variable filter
    {
        double ic1 = 0, ic2 = 0;
        void reset() noexcept { ic1 = ic2 = 0; }
        /** One sample; writes low, band and high. g = tan(pi fc / sr), k = 1 / Q. */
        void tick(double x, double g, double k, double& lo, double& bp, double& hi) noexcept;
    };
    struct Voice
    {
        bool active = false;
        double start = 0, vel = 1, fadeAt = 1e300; // fadeAt: stopVoices / choke time
        double pitch = 1;                          // V/OCT: the hit's pitch factor
        bool accented = false;
        double ph[8] {};                           // oscillator phases (0..1)
        Svf f1, f2;
        double lp = 0;                             // one-pole state (tail tone)
        uint32_t noise = 1;                        // the hit's own noise (seeded at the trigger: block-size independent)
        MetalMode mode = MetalMode::closed;
    };

private:
    static constexpr int kVoices = 8;
    double renderedTo = 0; // engine time the last render reached
    double chokeAt = -1e300; // the latest CHOKE
    static double noise(uint32_t& state) noexcept;
    double voiceSample(const SynthDrumParams& p, Voice& v, double t, double sr) noexcept;

    uint32_t rng = 0x9e3779b9u;
    Voice voices[kVoices];
};
} // namespace phase
