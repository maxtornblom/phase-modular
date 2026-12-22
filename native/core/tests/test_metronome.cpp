#include "../../app/Metronome.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <vector>

using phase::TransportView;

TEST_CASE("Metronome: a click on every beat, on time, the bar's first one higher, silent when off or stopped")
{
    const double sr = 48000, bpm = 120;
    const int block = 128, total = (int) (sr * 4);
    auto run = [&](bool on, bool playing) {
        Metronome m;
        m.on = on;
        m.bpm = bpm;
        std::vector<float> l((size_t) total), r((size_t) total);
        for (int at = 0; at + block <= total; at += block)
        {
            TransportView t;
            t.playing = playing;
            t.now = (at + block) / sr;
            t.nextBarTime = (std::floor(t.now / 2.0) + 1) * 2.0; // a bar is 2 s
            m.process(t, l.data() + at, r.data() + at, block, sr);
        }
        CHECK(l == r);
        return l;
    };
    const auto x = run(true, true);
    int clicks = 0, last = -10000;
    for (int i = 0; i < total; ++i)
        if (x[(size_t) i] != 0)
        {
            if (i - last > 4000)
            {
                CHECK(std::abs(i - clicks * 24000) <= 2);
                int up = 0;
                for (int k = i; k < i + 400; ++k) up += x[(size_t) k] <= 0 && x[(size_t) k + 1] > 0;
                CHECK(up == (clicks % 4 == 0 ? 15 : 10)); // 1800 or 1200 Hz over 400 frames
                ++clicks;
            }
            last = i;
        }
    CHECK(clicks == 8);
    { const auto q = run(false, true); CHECK(std::all_of(q.begin(), q.end(), [](float v) { return v == 0; })); }
    { const auto q = run(true, false); CHECK(std::all_of(q.begin(), q.end(), [](float v) { return v == 0; })); }
}
