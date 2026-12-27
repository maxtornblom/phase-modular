// What a module's display shows of its sound (Funnel and Quantizer: of its notes, as MIDI numbers, 0 = none): the lowest and the highest sample of every few milliseconds (or less), in a ring.
// The audio thread writes, the message thread reads: no locks, nothing allocated. A reader that comes late misses columns, it never gets
// half of one.
#pragma once

#include "phase/PatchSnapshot.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>

namespace phase
{
struct ModuleScope
{
    static constexpr uint64_t kColumns = 1024; // (a power of two)

    explicit ModuleScope(double secondsPerColumn) : seconds(secondsPerColumn) {}

    /** How long a column of this module's display is; 0 = it shows no sound. Tones that never stop are shown wave by wave, the rest passing by. */
    static double columnSeconds(ModuleType t)
    {
        switch (t)
        {
            case ModuleType::drone: case ModuleType::noise: return 0.0001;
            case ModuleType::adsr: case ModuleType::duck: return 0.004;
            case ModuleType::kick: case ModuleType::deepkick: case ModuleType::hardkick: case ModuleType::snare: case ModuleType::asnare: case ModuleType::clap:
            case ModuleType::aclap: case ModuleType::hat: case ModuleType::metal: case ModuleType::perc: case ModuleType::fmdrum: case ModuleType::resonator:
            case ModuleType::compressor: case ModuleType::tremolo: case ModuleType::delay: case ModuleType::reverb:
            case ModuleType::voiceprint: case ModuleType::warmwash: case ModuleType::chorus: case ModuleType::flanger: case ModuleType::xmod: case ModuleType::lpg: return 0.007;
            case ModuleType::stumble: case ModuleType::vca: return 0.014;
            case ModuleType::lfo: case ModuleType::risefall: case ModuleType::gaterule: case ModuleType::funnel: case ModuleType::quantizer: return 0.015;
            default: return 0;
        }
    }
    void setRate(double sampleRate) { hop.store(std::max(1, (int) std::lround(seconds * sampleRate)), std::memory_order_relaxed); }

    /** Audio thread. `r` is null for a mono module. */
    void feed(const float* l, const float* r, int n) noexcept
    {
        const int every = hop.load(std::memory_order_relaxed);
        for (int i = 0; i < n; ++i)
        {
            const float x = r ? 0.5f * (l[i] + r[i]) : l[i];
            if (count == 0) lo = hi = x;
            else lo = std::min(lo, x), hi = std::max(hi, x);
            if (++count < every) continue;
            count = 0;
            const uint64_t at = head.load(std::memory_order_relaxed);
            ring[at % kColumns].store(((uint64_t) std::bit_cast<uint32_t>(lo) << 32) | std::bit_cast<uint32_t>(hi), std::memory_order_relaxed);
            head.store(at + 1, std::memory_order_release);
        }
    }
    /** Message thread: how many columns there have been. */
    uint64_t written() const noexcept { return head.load(std::memory_order_acquire); }
    /** Message thread: column number `at` (one of the last kColumns). */
    void column(uint64_t at, float& low, float& high) const noexcept
    {
        const uint64_t v = ring[at % kColumns].load(std::memory_order_relaxed);
        low = std::bit_cast<float>((uint32_t) (v >> 32)), high = std::bit_cast<float>((uint32_t) v);
    }

private:
    const double seconds;
    std::atomic<int> hop { 336 };
    int count = 0;           // (audio thread)
    float lo = 0, hi = 0;
    std::atomic<uint64_t> head { 0 };
    std::array<std::atomic<uint64_t>, kColumns> ring {};
};
} // namespace phase
