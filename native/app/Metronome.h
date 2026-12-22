// A click on every beat (a higher one on the first of a bar), mixed into what the speakers play: never in an export.
#pragma once

#include <phase/Engine.h>

#include <atomic>
#include <cmath>

class Metronome
{
public:
    std::atomic<bool> on { false };
    std::atomic<double> bpm { 120 };

    /** Audio thread, right after the engine rendered these n frames; `t` = its transport after them. */
    void process(const phase::TransportView& t, float* l, float* r, int n, double sr) noexcept
    {
        if (!on.load(std::memory_order_relaxed) || !t.playing || sr <= 0) { left_ = 0; return; }
        const double beat = 60.0 / bpm.load(std::memory_order_relaxed), from = t.now - n / sr;
        int at = -1;
        bool first = false;
        // beats count back from the next bar line, so a tempo change moves them with the music
        for (int k = 0; k <= 8; ++k)
        {
            const double when = t.nextBarTime - k * beat;
            if (when < from || when >= t.now || when < t.startTime - 1e-6) continue;
            at = (int) ((when - from) * sr);
            first = k % 4 == 0;
        }
        for (int i = 0; i < n; ++i)
        {
            if (i == at) { left_ = length_ = (int) (sr * 0.03); step_ = 2 * 3.14159265358979 * (first ? 1800 : 1200) / sr; phase_ = 0; }
            if (left_ <= 0) continue;
            const double env = (double) left_ / length_;
            const float y = (float) (0.35 * env * env * std::sin(phase_));
            phase_ += step_;
            --left_;
            l[i] += y;
            r[i] += y;
        }
    }

private:
    int left_ = 0, length_ = 1;
    double phase_ = 0, step_ = 0;
};
