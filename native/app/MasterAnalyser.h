// Message-thread master telemetry: mirrors AudioEngine.masterTelemetry() (src/engine/Engine.ts)
// on top of Web Audio AnalyserNode semantics (fftSize 2048, Blackman window, smoothing 0.75,
// byte data over -100..-30 dB), so the UI draws the same thing for both engines.
#pragma once

#include "ProtocolCodec.h"

#include <array>
#include <complex>
#include <vector>

namespace phase
{
class MasterAnalyser
{
public:
    static constexpr int kFftSize = 2048;

    MasterAnalyser();

    /** samples: the newest kFftSize mono samples, oldest first. */
    void analyse (const float* samples, double sampleRate, codec::MasterTelemetry& out);
    void reset();

private:
    void fft (std::vector<std::complex<double>>& a) const;

    std::array<double, kFftSize> window {};
    std::array<double, kFftSize / 2> smoothed {};
    std::vector<std::complex<double>> buf;
    std::vector<int> bitrev;
};
} // namespace phase
