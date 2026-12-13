#pragma once

#include <cstdint>

namespace phase
{
struct Tick
{
    int64_t index;      // step index in the receiving clock's resolution
    int64_t globalStep; // master 16th-note step this tick belongs to
    double time;
    double dur;         // seconds per step at this clock's resolution
};

constexpr int kChunk = 128; // internal render quantum (frames)

/** Canonical sample-time mapping: the time of an absolute frame never depends on block boundaries. */
struct TimeGrid
{
    double timeBase = 0;
    int64_t frameBase = 0;
    double sr = 48000;
    double invSr = 1.0 / 48000;
    double at(int64_t frame) const noexcept { return timeBase + (double) (frame - frameBase) * invSr; }
};
} // namespace phase
