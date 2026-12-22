// A note travelling over a note cable (NoteEvent in src/core/types.ts). Delivered synchronously, at
// schedule time, to the cabled modules' onNote (Engine.ts emitNote), so it lands in the same chunk.
#pragma once

#include <functional>

namespace phase
{
struct NoteEvent
{
    double time = 0; // engine seconds
    double midi = 0;
    double vel = 0;
    double dur = 0;
    bool slide = false;
    bool accent = false;
};

/** The sequencers send their events about 20 ms ahead (never less than 13 ms, humanized); an event made while audio is
 *  rendered (a plug module's gate, the quantizer) is due within a chunk. So one of these can start before events that a
 *  target already holds: it must neither wait behind them nor replace them. */
inline bool isLive(double time, double now) noexcept { return time < now + 0.005; }

/** Adds `x` to the `n` events of `q` in time order, after those at the same time (the caller makes room). */
template <class T, class Time = std::identity>
inline void queueInsert(T* q, int& n, const T& x, Time time = {}) noexcept
{
    int k = n++;
    while (k > 0 && std::invoke(time, q[k - 1]) > std::invoke(time, x)) q[k] = q[k - 1], --k;
    q[k] = x;
}
} // namespace phase
