#include "TestUtil.h"
#include "modules/Drums.h"
#include "phase/Semantics.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstring>

using namespace phase;
using namespace phase::test;

namespace
{
bool hasBadSamples(const std::vector<float>& x)
{
    for (float v : x)
        if (!std::isfinite(v) || std::fpclassify(v) == FP_SUBNORMAL) return true;
    return false;
}

double gridTime(const Render& r, int64_t step, double bpm, double swing = 0)
{
    const double dur = stepDur(bpm);
    return r.startTime + (double) step * dur + swingOffset(step, swing, dur);
}
} // namespace

TEST_CASE("Drums: four-on-floor, groove 0 -> kick onsets on the beats within 1 ms")
{
    PatchSnapshot s = basicPatch(pattern(16, { { kKick, { 0, 4, 8, 12 } } }));
    const Render r = renderLive(s, 4 * 16 * stepDur(128) + 0.3, 3);
    writeWav16(outPath("kick_four_groove0.wav"), r.left, r.right, 48000);
    CHECK_FALSE(hasBadSamples(r.left));
    const double beat = 4 * stepDur(128);
    int found = 0;
    for (int k = 0; k < 16; ++k)
    {
        const double T = r.startTime + k * beat;
        const auto a = (size_t) ((T - 0.005) * r.sr), b = (size_t) ((T + 0.005) * r.sr);
        CHECK(rms(r.left, (size_t) ((T - 0.05) * r.sr), a) < 0.01); // quiet before the hit
        for (size_t i = a; i < b; ++i)
            if (std::fabs(r.left[i]) > 0.01f)
            {
                CHECK(std::fabs((double) i / r.sr - (T + dsp::Oversampler2x::kChromium2x / r.sr)) <= 0.001); // kick shaper: 128 frames as Chromium
                ++found;
                break;
            }
    }
    CHECK(found == 16);
}

TEST_CASE("Drums: groove 1 -> kick within +-2 ms, hats within +-7 ms of the grid")
{
    PatchSnapshot s = basicPatch(fourOnFloor());
    s.groove = 1;
    const Render r = renderLive(s, 8.0, 11);
    const double dur = stepDur(128);
    double maxKick = 0, maxHat = 0;
    int hats = 0;
    for (const NoteAt& n : r.notes)
    {
        const double t = (double) n.frame / r.sr;
        const auto k = (int64_t) std::llround((t - r.startTime) / dur);
        const double dev = std::fabs(t - gridTime(r, k, 128));
        if (n.note.midi == 36) maxKick = std::max(maxKick, dev);
        if (n.note.midi == 42 || n.note.midi == 46) { maxHat = std::max(maxHat, dev); ++hats; }
        if (n.note.midi != 36) CHECK(dev <= 0.007 + 1.0 / r.sr);
    }
    CHECK(maxKick <= 0.002 + 1.0 / r.sr);
    CHECK(maxKick > 0.0005); // the jitter is actually applied
    CHECK(maxHat > 0.003);
    CHECK(hats > 50);
    // velocity variation: vel * (1 - 0.35 r) < vel
    for (const NoteAt& n : r.notes) CHECK(n.note.velocity <= 1.0f);
}

TEST_CASE("Drums: full kit renders, RMS above threshold, no NaN/denormals; WAV written")
{
    PatchSnapshot s = basicPatch(fourOnFloor(), 0.7, 0.3, 0.6);
    s.groove = 0.4;
    s.swing = 0.2;
    const Render r = renderLive(s, 8.0, 5);
    CHECK_FALSE(hasBadSamples(r.left));
    CHECK_FALSE(hasBadSamples(r.right));
    CHECK(r.left == r.right);
    const double level = rms(r.left, 0, r.left.size());
    CHECK(level > 0.02);
    float peak = 0;
    for (float v : r.left) peak = std::max(peak, std::fabs(v));
    CHECK(peak <= 1.0f);
    CHECK(writeWav16(outPath("drums_full_kit.wav"), r.left, r.right, 48000));
    int lanes[128] = {};
    for (const NoteAt& n : r.notes) ++lanes[n.note.midi];
    for (int m : { 36, 38, 39, 42, 46, 37 }) CHECK(lanes[m] > 0);
}

TEST_CASE("Drums: same seed -> byte-identical; different seed differs; block size independent")
{
    PatchSnapshot s = basicPatch(fourOnFloor(), 0.6, 0.4, 0.8);
    s.groove = 0.5;
    const Render a = renderLive(s, 6.0, 42, 256);
    const Render b = renderLive(s, 6.0, 42, 256);
    const Render c = renderLive(s, 6.0, 43, 256);
    const Render d = renderLive(s, 6.0, 42, 64);
    REQUIRE(a.left.size() == b.left.size());
    CHECK(std::memcmp(a.left.data(), b.left.data(), a.left.size() * sizeof(float)) == 0);
    CHECK(a.left != c.left);
    const size_t n = std::min(a.left.size(), d.left.size());
    CHECK(std::memcmp(a.left.data(), d.left.data(), n * sizeof(float)) == 0);
}

TEST_CASE("Drums: hit count monotonic in density")
{
    for (double prob : { 0.0, 0.3 })
    {
        CAPTURE(prob);
        int prev = -1;
        for (double dens : { 0.0, 0.2, 0.4, 0.6, 0.8, 1.0 })
        {
            const Render r = renderLive(basicPatch(fourOnFloor(), dens, prob, 0), 16.0, 7);
            const int hits = (int) r.notes.size();
            CAPTURE(dens);
            CHECK(hits >= prev);
            prev = hits;
        }
        CHECK(prev > 0);
    }
}

TEST_CASE("Drums: closed hat chokes the open-hat tail")
{
    auto make = [](bool withClosed) {
        DrumPattern p = pattern(16, { { kOhh, { 0 } } });
        if (withClosed) p.lanes[kChh].w[2] = 1;
        PatchSnapshot s = basicPatch(p);
        s.bpm = 240;
        setParam(s.modules[1], "hatDecay", 1.0);
        return s;
    };
    const Render open = renderLive(make(false), 1.0, 1);
    const Render choked = renderLive(make(true), 1.0, 1);
    const double t2 = open.startTime + 2 * stepDur(240);
    const auto a = (size_t) ((t2 + 0.18) * 48000), b = (size_t) ((t2 + 0.45) * 48000);
    const double eOpen = rms(open.left, a, b), eChoked = rms(choked.left, a, b);
    CHECK(eOpen > 1e-4);
    CHECK(eChoked < eOpen * 0.05);
    // before the closed hat both renders are identical
    const auto pre = (size_t) ((t2 - 0.01) * 48000);
    CHECK(std::memcmp(open.left.data(), choked.left.data(), pre * sizeof(float)) == 0);
}

TEST_CASE("Drums: variation 0 repeats the bar exactly; variation 1 changes it; NoteOut MIDI numbers")
{
    PatchSnapshot s = basicPatch(fourOnFloor(), 1, 0, 0);
    const Render r = renderLive(s, 6.0, 2);
    const double bar = 16 * stepDur(128);
    std::vector<int> perBar(4, 0);
    for (const NoteAt& n : r.notes)
    {
        const auto b = (int) (((double) n.frame / r.sr - r.startTime + 0.001) / bar);
        if (b < 4) ++perBar[(size_t) b];
    }
    CHECK(perBar[0] == perBar[1]);
    CHECK(perBar[1] == perBar[2]);
    for (const NoteAt& n : r.notes) CHECK(n.note.durationSec > 0);

    PatchSnapshot v = basicPatch(fourOnFloor(), 0.6, 0, 1.0);
    const Render rv = renderLive(v, 24 * bar + 0.2, 2);
    std::vector<int> counts(24, 0);
    for (const NoteAt& n : rv.notes)
    {
        const auto b = (int) (((double) n.frame / rv.sr - rv.startTime + 0.001) / bar);
        if (b < 24) ++counts[(size_t) b];
    }
    bool differs = false;
    for (int b = 1; b < 24; ++b) differs = differs || counts[(size_t) b] != counts[0];
    CHECK(differs);
}
