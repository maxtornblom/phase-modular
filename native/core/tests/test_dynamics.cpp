#include "gen_compressor_ref.h"

#include "modules/Compressor.h"
#include "phase/dsp/Automation.h"
#include "phase/dsp/DynamicsCompressor.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>
#include <vector>

using namespace phase;
using namespace phase::dsp;
using doctest::Approx;

namespace
{
float dbToLin(float db) { return std::pow(10.0f, db / 20); }

// The reference input (see gen_compressor_ref.h): 220 Hz sine with stepped amplitude, Float32 storage.
std::vector<float> refInput(int sr, int n)
{
    auto amp = [](double t) { return t < 0.25 ? 0.02 : t < 0.75 ? 0.9 : t < 1.25 ? 0.05 : t < 1.6 ? 0.5 : 0.0; };
    std::vector<float> x((size_t) n);
    for (int i = 0; i < n; ++i)
        x[(size_t) i] = (float) (amp((double) i / sr) * std::sin(2 * std::numbers::pi * 220 * i / sr));
    return x;
}
} // namespace

TEST_CASE("DynamicsCompressor matches Chromium's DynamicsCompressorNode (rendered in Electron)")
{
    for (const auto& ref : gen::kCompRefs)
    {
        const std::string name = ref.name;
        CAPTURE(name);
        const int n = 2 * ref.sr;
        const auto x = refInput(ref.sr, n);
        std::vector<float> y((size_t) n);
        std::vector<float> reductions;
        AutomatedParam thr(ref.threshold), rat(ref.ratio);
        if (ref.automated)
        {
            // Chromium's k-rate params start an event's curve at the quantum that contains it (fitted with events
            // mid-quantum, on a boundary and 74 frames in; the exact-time curve is off by up to 0.06). A constant
            // ~2.6e-4 residual of unknown origin remains (curve shape, not timing).
            const double q = DynamicsCompressor::kQuantum;
            const double at = std::floor((double) ref.autoAt * ref.sr / q) * q / ref.sr;
            thr.setTargetAtTime(ref.autoThreshold, at, ref.autoTc);
            rat.setTargetAtTime(ref.autoRatio, at, ref.autoTc);
        }
        DynamicsCompressor c(ref.sr);
        // Odd chunk sizes split quanta and divisions; params are sampled at each quantum start (k-rate).
        int done = 0, chunk = 0;
        while (done < n)
        {
            const int nextRed = (done / ref.reductionStep + 1) * ref.reductionStep;
            int len = std::min({ 37 + (chunk++ % 5) * 29, n - done, nextRed - done });
            len = std::min(len, c.framesToQuantumEnd()); // one param set per call
            const double t = (double) (done - done % DynamicsCompressor::kQuantum) / ref.sr;
            const dsp::CompressorParams p { (float) thr.valueAt(t), ref.knee, (float) rat.valueAt(t), ref.attack, ref.release };
            c.process(x.data() + done, y.data() + done, len, p);
            done += len;
            if (done == nextRed && done < n) reductions.push_back(c.reduction());
        }

        double worst = 0, peak = 0;
        size_t i = 0;
        for (const float r : ref.out)
        {
            worst = std::max(worst, (double) std::fabs(r - y[i * (size_t) ref.decimation]));
            peak = std::max(peak, (double) std::fabs(r));
            ++i;
        }
        REQUIRE(i == (size_t) (n + ref.decimation - 1) / (size_t) ref.decimation);
        double worstRed = 0;
        REQUIRE(reductions.size() == ref.reduction.size());
        i = 0;
        for (const float r : ref.reduction) worstRed = std::max(worstRed, (double) std::fabs(r - reductions[i++]));
        MESSAGE(name << ": max |err| " << worst << " (peak " << peak << "), reduction max |err| " << worstRed
                         << " dB, latency " << c.latencyFrames());
        CHECK(peak > 0.1);
        // Fixed params: bit-exact against Chromium 130. The "module" case also runs libm (pow/exp for the makeup
        // and tone paths), which differs in the last bits between glibc versions (CI sees 2e-5 / 8e-4 dB).
        const bool libm = std::string(name) == "module";
        CHECK(worst < (ref.automated ? 1e-3 : libm ? 1e-4 : 1e-6));
        CHECK(worstRed < (ref.automated ? 0.05 : libm ? 2e-3 : 1e-4));
    }
}

TEST_CASE("DynamicsCompressor: steady state follows the static curve (ratio above the knee, makeup gain)")
{
    // 4 s: the detector starts at 0 (Chromium), so the first ms dip the gain and the meter releases over ~325 ms.
    const dsp::CompressorParams p { -30, 6, 5, 0.003f, 0.1f };
    auto settle = [&](float level) {
        DynamicsCompressor c(48000);
        std::vector<float> in(4 * 48000, level), out(in.size());
        c.process(in.data(), out.data(), (int) in.size(), p);
        return std::pair { out.back(), c };
    };
    const auto [lo, c0] = settle(dbToLin(-40));
    CHECK(lo == Approx(dbToLin(-40) * c0.makeupGain()).epsilon(1e-4)); // below the threshold: makeup only
    CHECK(c0.reduction() == Approx(0).epsilon(1e-3));
    const auto [a, ca] = settle(dbToLin(-12));
    const float b = settle(dbToLin(-6)).first;
    CHECK(a == Approx(ca.saturate(dbToLin(-12)) * ca.makeupGain()).epsilon(1e-4));
    CHECK(20 * std::log10(b / a) == Approx(6.0 / 5).epsilon(1e-3)); // slope 1 / ratio past the knee
    CHECK(ca.reduction() == Approx(20 * std::log10(ca.saturate(dbToLin(-12)) / dbToLin(-12))).epsilon(1e-3));
    CHECK(ca.makeupGain() == Approx(std::pow(1 / ca.saturate(1), 0.6f)));
}

TEST_CASE("DynamicsCompressor: 6 ms look-ahead, non-finite input recovers")
{
    for (const int sr : { 44100, 48000 })
    {
        DynamicsCompressor c(sr);
        std::vector<float> in(1024, 0.0f), out(in.size());
        in[10] = 0.001f; // below the threshold
        c.process(in.data(), out.data(), (int) in.size(), {});
        const int lat = (int) (0.006f * (float) sr);
        CHECK(c.latencyFrames() == lat);
        CHECK(out[(size_t) (10 + lat)] != 0);
        CHECK(std::count_if(out.begin(), out.end(), [](float v) { return v != 0; }) == 1);
    }
    DynamicsCompressor c(48000);
    std::vector<float> in(48000, 0.5f), out(in.size());
    in[100] = std::nanf("");
    c.process(in.data(), out.data(), (int) in.size(), {});
    CHECK(std::isfinite(out.back()));
    CHECK(out.back() > 0);
}

TEST_CASE("CompressorState matches the TS CompressorModule graph (rendered in Electron)")
{
    for (const auto& ref : gen::kCompModuleRefs)
    {
        const std::string name = ref.name;
        CAPTURE(name);
        const int n = 2 * ref.sr;
        const auto x = refInput(ref.sr, n);
        std::vector<float> y(x);
        std::vector<float> reductions;
        TimeGrid grid;
        grid.sr = ref.sr;
        grid.invSr = 1.0 / ref.sr;
        CompressorState c(1);
        c.adopt(phase::CompressorParams {}, 0); // moduleSpecs defaults: -18, 4, 0.01, 0.2, makeup 4
        // Odd chunk sizes (<= kChunk) split quanta and divisions; the knob edit lands on a chunk start at 1 s.
        int done = 0, chunk = 0;
        bool edited = false;
        while (done < n)
        {
            if (!edited && done == ref.sr)
            {
                c.adopt(phase::CompressorParams { -30, 8, 0.01, 0.2, 8 }, 1.0);
                edited = true;
            }
            const int nextRed = (done / ref.reductionStep + 1) * ref.reductionStep;
            int len = std::min({ 37 + (chunk++ % 4) * 30, n - done, nextRed - done });
            if (!edited) len = std::min(len, ref.sr - done);
            c.process(y.data() + done, len, grid, done);
            done += len;
            if (done == nextRed && done < n) reductions.push_back(c.reduction());
        }

        double worst = 0, peak = 0;
        size_t i = 0;
        for (const float r : ref.out)
        {
            worst = std::max(worst, (double) std::fabs(r - y[i * (size_t) ref.decimation]));
            peak = std::max(peak, (double) std::fabs(r));
            ++i;
        }
        double worstRed = 0;
        REQUIRE(reductions.size() == ref.reduction.size());
        i = 0;
        for (const float r : ref.reduction) worstRed = std::max(worstRed, (double) std::fabs(r - reductions[i++]));
        MESSAGE(name << ": max |err| " << worst << " (peak " << peak << "), reduction max |err| " << worstRed << " dB");
        CHECK(peak > 0.1);
        CHECK(worst < 1e-3); // same k-rate automation residual as the automated DynamicsCompressor cases
        CHECK(worstRed < 0.05);
    }
}

TEST_CASE("CompressorState: edits never exhaust the event slots; a non-finite value stops apply() (setTargetAtTime throws)")
{
    TimeGrid grid;
    CompressorState c(1), twin(2);
    std::vector<float> a(kChunk), b(kChunk);
    auto run = [&](int q, double* maxDiff) {
        std::fill(a.begin(), a.end(), 0.5f);
        std::fill(b.begin(), b.end(), 0.5f);
        c.process(a.data(), kChunk, grid, (int64_t) q * kChunk);
        twin.process(b.data(), kChunk, grid, (int64_t) q * kChunk);
        for (int i = 0; i < kChunk; ++i) *maxDiff = std::max(*maxDiff, (double) std::fabs(a[(size_t) i] - b[(size_t) i]));
    };
    double diff = 0;
    for (int q = 0; q < 2000; ++q) // a new value every quantum (16 slots per param, folded at each quantum start)
    {
        phase::CompressorParams p;
        p.threshold = q < 1999 ? -18 + (q % 7) : -40;
        c.adopt(p, q * kChunk / grid.sr);
        twin.adopt(p, q * kChunk / grid.sr);
        run(q, &diff);
    }
    for (int q = 2000; q < 2200; ++q) run(q, &diff);
    CHECK(diff == 0);
    CHECK(c.reduction() < -10); // the last edit (-40 dB) still landed

    phase::CompressorParams bad;
    bad.threshold = -40;
    bad.ratio = std::nan("");
    bad.makeup = 0; // never applied: the NaN ratio aborts apply() first
    c.adopt(bad, 2200 * kChunk / grid.sr);
    for (int q = 2200; q < 2400; ++q) run(q, &diff);
    CHECK(diff < 1e-6);
}
