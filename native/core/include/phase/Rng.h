// mulberry32 PRNG, bit-identical to src/core/rng.ts (Rng.next/range/int/chance/seed).
#pragma once

#include <cmath>
#include <cstdint>

namespace phase
{
class Rng
{
public:
    explicit Rng(uint32_t seed = 0) noexcept : s(seed) {}

    // Raw 32-bit output; next() == nextU32() / 2^32.
    uint32_t nextU32() noexcept
    {
        s += 0x6d2b79f5u;
        uint32_t t = s;
        t = (t ^ (t >> 15)) * (t | 1u);           // Math.imul wraps mod 2^32
        t ^= t + (t ^ (t >> 7)) * (t | 61u);
        return t ^ (t >> 14);
    }
    double next() noexcept { return (double) nextU32() / 4294967296.0; }
    double range(double a, double b) noexcept { return a + (b - a) * next(); }
    int int_(int a, int b) noexcept { return (int) std::floor(range(a, b + 1.0)); }
    bool chance(double p) noexcept { return next() < p; }
    uint32_t seed() noexcept { return (uint32_t) (next() * 4294967296.0); }
    uint32_t state() const noexcept { return s; }

private:
    uint32_t s;
};

// splitmix64 finaliser; used to derive independent per-module / per-voice seeds.
inline uint32_t mixSeed(uint64_t a, uint64_t b) noexcept
{
    uint64_t z = a + 0x9e3779b97f4a7c15ull * (b + 1);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    z ^= z >> 31;
    return (uint32_t) (z ^ (z >> 32));
}
} // namespace phase
