// Fixed-capacity voice pool; when full, the oldest voice is stolen. Real-time safe.
#pragma once

#include <array>
#include <cstdint>

namespace phase::dsp
{
template <class Voice, int N = 64>
class VoicePool
{
public:
    static constexpr int capacity = N;

    /** Returns a free (or the oldest, stolen) voice, marked active with a fresh serial. */
    Voice& allocate() noexcept
    {
        int pick = -1;
        uint64_t oldest = UINT64_MAX;
        for (int i = 0; i < N; ++i)
        {
            Voice& v = voices[(size_t) i];
            if (!v.active) { pick = i; break; }
            if (v.serial < oldest) { oldest = v.serial; pick = i; }
        }
        Voice& v = voices[(size_t) pick];
        if (v.active) ++stolen;
        v.active = true;
        v.serial = ++counter;
        return v;
    }

    template <class F>
    void forEachActive(F&& f) noexcept
    {
        for (auto& v : voices)
            if (v.active) f(v);
    }

    int activeCount() const noexcept
    {
        int c = 0;
        for (const auto& v : voices) c += v.active ? 1 : 0;
        return c;
    }

    void clear() noexcept
    {
        for (auto& v : voices) v.active = false;
    }

    Voice& at(int i) noexcept { return voices[(size_t) i]; }
    uint64_t stolen = 0;

private:
    std::array<Voice, N> voices {};
    uint64_t counter = 0;
};
} // namespace phase::dsp
