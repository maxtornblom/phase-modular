// Runtime copy of a melodic pattern that slowly evolves away from (and back to) its saved base.
// Port of src/engine/modules/noteRuntime.ts; Math.random() is the module's Rng, drawn in the same order.
#pragma once

#include "phase/PatchSnapshot.h"
#include "phase/Rng.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace phase
{
/** Fixed-capacity melodic pattern (length 1..kMaxSteps, or 0 = no pattern). */
struct StepPattern
{
    int length = 0;
    std::array<Step, kMaxSteps> steps {};

    static StepPattern from(const NotePattern& p)
    {
        StepPattern s;
        s.length = std::clamp(p.length, 0, kMaxSteps);
        // TS would index past a short steps array and throw; missing steps are silent (w = 0) here.
        for (int i = 0; i < s.length && i < (int) p.steps.size(); ++i) s.steps[(size_t) i] = p.steps[(size_t) i];
        return s;
    }
    bool operator==(const StepPattern& o) const noexcept
    {
        if (length != o.length) return false;
        for (int i = 0; i < length; ++i)
        {
            const Step &a = steps[(size_t) i], &b = o.steps[(size_t) i];
            if (a.w != b.w || a.deg != b.deg || a.oct != b.oct || a.len != b.len || a.acc != b.acc || a.slide != b.slide || a.tie != b.tie || a.rat != b.rat)
                return false;
        }
        return true;
    }
};

class NoteRuntime
{
public:
    /** NoteRuntime.sync for a changed pattern: copy the base (length 0 = no pattern). */
    void reset(const StepPattern& base) noexcept { rt = base; }

    int length() const noexcept { return rt.length; }
    const Step& step(int64_t i) const noexcept { return rt.steps[(size_t) (i % rt.length)]; }

    /** Called at each loop start. amount 0..1 controls how fast the pattern mutates. */
    void evolve(double amount, const StepPattern& base, Rng& rng) noexcept
    {
        if (base.length <= 0 || rt.length <= 0 || !(amount > 0)) return;
        if (rng.next() < amount * 0.15)
        {
            rt = base;
            return;
        }
        if (rng.next() > amount) return;
        const int n = 1 + (int) std::floor(rng.next() * amount * 3);
        for (int k = 0; k < n; ++k)
        {
            Step& st = rt.steps[(size_t) std::floor(rng.next() * rt.length)];
            const double r = rng.next();
            if (r < 0.45)
            {
                static constexpr int kDeg[4] = { -2, -1, 1, 2 };
                st.deg += kDeg[(int) std::floor(rng.next() * 4)];
            }
            else if (r < 0.6)
                st.oct = st.oct ? 0 : (rng.next() < 0.5 ? 1 : 0);
            else if (r < 0.85)
            {
                if (st.w > 0)
                    st.w = 0;
                else
                {
                    static constexpr int kRoot[3] = { 0, 2, 4 };
                    st.w = 0.8f;
                    st.deg = kRoot[(int) std::floor(rng.next() * 3)];
                    st.len = 1;
                }
            }
            else
                st.acc = !st.acc;
        }
    }

private:
    StepPattern rt;
};
} // namespace phase
