// Mixer module (modular workflow): sums six mono audio inputs (in1..in6) with per-input levels and a master
// level into one mono out. A summing node inside the graph, separate from the app's Mixer panel. Gains glide
// with a ~15 ms one-pole (as DrumsState's lane gains); the first render starts at the targets.
// Stereo (engine part 1): while any pan1..pan6 is (or was) non-zero, or any input carries stereo, the engine calls
// processStereo() instead: a mono input is placed with the constant-power pan law (Pan.h), a stereo input is
// balanced. process() (the mono path) is unchanged, so an unpanned all-mono mixer renders exactly as before.
#pragma once

#include "Pan.h"
#include "Tick.h"

#include <cmath>
#include <cstdint>
#include <cstring>

namespace phase
{
constexpr int kMixerInputs = 6;

struct MixerParams
{
    double level[kMixerInputs] = { 0.8, 0.8, 0.8, 0.8, 0.8, 0.8 };
    double master = 0.8;
    double pan[kMixerInputs] = {}; // -1..1 (pan1..pan6)
};

class MixerState
{
public:
    explicit MixerState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;

    // --- audio thread ---
    /** Scratch input bus for input port k (0..5); the engine sums the cables into it before process(). */
    float* bus(int k) noexcept { return busBuf[k]; }
    /** Right-channel scratch bus for a stereo input port k (only read by processStereo for ports in `stereoMask`). */
    float* busR(int k) noexcept { return busBufR[k]; }
    void clear(int count) noexcept
    {
        for (auto& b : busBuf) std::memset(b, 0, sizeof(float) * (size_t) count);
    }
    void clearStereo(int count) noexcept
    {
        clear(count);
        for (auto& b : busBufR) std::memset(b, 0, sizeof(float) * (size_t) count);
    }
    /** Stereo sum: port k is stereo when bit k of `stereoMask` is set (bus / busR hold L / R), else mono (bus). */
    void processStereo(const MixerParams& p, float* outL, float* outR, int count, const TimeGrid& grid,
                       uint32_t stereoMask) noexcept
    {
        double target[kMixerInputs], tL[kMixerInputs], tR[kMixerInputs];
        for (int k = 0; k < kMixerInputs; ++k)
        {
            const double t = p.level[k] * p.master;
            target[k] = std::isfinite(t) ? t : 0.0;
            if (stereoMask & (1u << k)) panBalance(p.pan[k], tL[k], tR[k]);
            else panGains(p.pan[k], tL[k], tR[k]);
        }
        if (!init)
        {
            init = true;
            for (int k = 0; k < kMixerInputs; ++k) gain[k] = target[k];
        }
        if (!panInit)
        {
            panInit = true;
            for (int k = 0; k < kMixerInputs; ++k)
            {
                panL[k] = tL[k];
                panR[k] = tR[k];
            }
        }
        const double c = std::exp(-grid.invSr / 0.015);
        for (int i = 0; i < count; ++i)
        {
            double sl = 0, sr = 0;
            for (int k = 0; k < kMixerInputs; ++k)
            {
                gain[k] = target[k] + (gain[k] - target[k]) * c;
                panL[k] = tL[k] + (panL[k] - tL[k]) * c;
                panR[k] = tR[k] + (panR[k] - tR[k]) * c;
                const double xl = busBuf[k][i] * gain[k];
                const double xr = (stereoMask & (1u << k)) ? busBufR[k][i] * gain[k] : xl;
                sl += xl * panL[k];
                sr += xr * panR[k];
            }
            outL[i] = (float) sl;
            outR[i] = (float) sr;
        }
    }
    void process(const MixerParams& p, float* out, int count, const TimeGrid& grid) noexcept
    {
        double target[kMixerInputs];
        for (int k = 0; k < kMixerInputs; ++k)
        {
            const double t = p.level[k] * p.master;
            target[k] = std::isfinite(t) ? t : 0.0;
        }
        if (!init)
        {
            init = true;
            for (int k = 0; k < kMixerInputs; ++k) gain[k] = target[k];
        }
        const double c = std::exp(-grid.invSr / 0.015);
        for (int i = 0; i < count; ++i)
        {
            double s = 0;
            for (int k = 0; k < kMixerInputs; ++k)
            {
                gain[k] = target[k] + (gain[k] - target[k]) * c;
                s += busBuf[k][i] * gain[k];
            }
            out[i] = (float) s;
        }
    }

private:
    bool init = false;
    bool panInit = false;
    double gain[kMixerInputs] = {};
    double panL[kMixerInputs] = {}, panR[kMixerInputs] = {};
    float busBuf[kMixerInputs][kChunk] {};
    float busBufR[kMixerInputs][kChunk] {};
};
} // namespace phase
