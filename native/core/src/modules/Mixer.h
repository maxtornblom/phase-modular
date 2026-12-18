// Mixer module (modular workflow): sums six mono audio inputs (in1..in6) with per-input levels and a master
// level into one mono out. A summing node inside the graph, separate from the app's Mixer panel. Gains glide
// with a ~15 ms one-pole (as DrumsState's lane gains); the first render starts at the targets.
#pragma once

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
};

class MixerState
{
public:
    explicit MixerState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;

    // --- audio thread ---
    /** Scratch input bus for input port k (0..5); the engine sums the cables into it before process(). */
    float* bus(int k) noexcept { return busBuf[k]; }
    void clear(int count) noexcept
    {
        for (auto& b : busBuf) std::memset(b, 0, sizeof(float) * (size_t) count);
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
    double gain[kMixerInputs] = {};
    float busBuf[kMixerInputs][kChunk] {};
};
} // namespace phase
