// Bounded lock-free single-producer / single-consumer ring. Wait-free push/pop, no allocation after
// construction. N must be a power of two; capacity is exactly N.
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace phase
{
template <class T, size_t N>
class SpscRing
{
    static_assert(N >= 2 && (N & (N - 1)) == 0, "N must be a power of two");
    static_assert(std::is_trivially_copyable_v<T> || std::is_nothrow_move_assignable_v<T>);

public:
    static constexpr size_t capacity = N;

    bool push(const T& v) noexcept // producer
    {
        const size_t h = head.load(std::memory_order_relaxed);
        if (h - tailCache == N)
        {
            tailCache = tail.load(std::memory_order_acquire);
            if (h - tailCache == N) return false;
        }
        buf[h & (N - 1)] = v;
        head.store(h + 1, std::memory_order_release);
        return true;
    }

    bool pop(T& out) noexcept // consumer
    {
        const size_t t = tail.load(std::memory_order_relaxed);
        if (t == headCache)
        {
            headCache = head.load(std::memory_order_acquire);
            if (t == headCache) return false;
        }
        out = std::move(buf[t & (N - 1)]);
        tail.store(t + 1, std::memory_order_release);
        return true;
    }

    // Approximate; exact when called from the producer (lower bound of free space) or consumer.
    size_t size() const noexcept { return head.load(std::memory_order_acquire) - tail.load(std::memory_order_acquire); }
    bool full() const noexcept { return size() >= N; } // producer side: exact upper bound

private:
    alignas(64) std::atomic<size_t> head { 0 };
    size_t tailCache = 0; // producer-local
    alignas(64) std::atomic<size_t> tail { 0 };
    size_t headCache = 0; // consumer-local
    alignas(64) std::array<T, N> buf {};
};
} // namespace phase
