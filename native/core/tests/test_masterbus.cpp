// MasterBusState on steady tones: the glue compressor must reduce a loud steady signal (web parity: bass-only exports).
#include "TestUtil.h"
#include "modules/MasterBus.h"

#include <doctest/doctest.h>

#include <cmath>
#include <numbers>

using namespace phase;

namespace
{
double run(double glueAmt, double driveAmt, double amp, float* reduction)
{
    MasterBusState bus;
    MasterParams p;
    p.glue = glueAmt;
    p.drive = driveAmt;
    p.curve = std::make_shared<const std::vector<float>>(dsp::shaperCurve(driveAmt * 0.5, 0));
    TimeGrid g;
    g.sr = 48000;
    g.invSr = 1 / 48000.0;
    bus.adopt(p, 0);
    double sumSq = 0;
    int64_t f = 0;
    for (int block = 0; block < 400; ++block)
    {
        float buf[kChunk];
        for (int i = 0; i < kChunk; ++i) buf[i] = (float) (amp * std::sin(2 * std::numbers::pi * 150 * (double) (f + i) / 48000));
        bus.process(buf, kChunk, g, f);
        f += kChunk;
        if (block >= 300)
            for (float v : buf) sumSq += (double) v * v;
    }
    if (reduction) *reduction = bus.reduction();
    return std::sqrt(sumSq / (100.0 * kChunk));
}
} // namespace

TEST_CASE("MasterBus: glue compresses a steady loud tone")
{
    float r0 = 0, r1 = 0;
    const double off = run(0.0, 0, 0.5, &r0), on = run(1.0, 0, 0.5, &r1);
    MESSAGE("glue 0: rms " << off << " reduction " << r0 << "; glue 1: rms " << on << " reduction " << r1);
    CHECK(r1 < r0 - 3);
}

// Reference levels (rms of the last 1 s of a 2 s, 150 Hz tone of amplitude A) from src/engine/MasterBus.ts rendered in
// Chromium: npx electron . --selftest --master-probe (volume 1, lowcut 25, highcut 18000).
TEST_CASE("MasterBus: steady-tone levels match the Web Audio MasterBus")
{
    struct Row { double glue, drive, amp, web; };
    const Row rows[] = {
        { 0.4, 0.1, 0.05, 0.0336 }, { 0.4, 0.1, 0.1, 0.0673 }, { 0.4, 0.1, 0.24, 0.1633 }, { 0.4, 0.1, 0.5, 0.3438 }, { 0.4, 0.1, 1, 0.6625 },
        { 0, 0, 0.05, 0.0399 }, { 0, 0, 0.1, 0.0799 }, { 0, 0, 0.24, 0.1917 }, { 0, 0, 0.5, 0.3993 }, { 0, 0, 1, 0.6742 },
        { 1, 0, 0.05, 0.0719 }, { 1, 0, 0.1, 0.1372 }, { 1, 0, 0.24, 0.2795 }, { 1, 0, 0.5, 0.4427 }, { 1, 0, 1, 0.5610 },
        { 0.4, 0.8, 0.05, 0.2995 }, { 0.4, 0.8, 0.1, 0.4624 }, { 0.4, 0.8, 0.24, 0.5647 }, { 0.4, 0.8, 0.5, 0.5378 }, { 0.4, 0.8, 1, 0.4621 },
    };
    for (const Row& r : rows)
    {
        const double n = run(r.glue, r.drive, r.amp, nullptr);
        MESSAGE("glue " << r.glue << " drive " << r.drive << " amp " << r.amp << ": native " << n << " web " << r.web);
        CHECK(n == doctest::Approx(r.web).epsilon(0.03));
    }
}
