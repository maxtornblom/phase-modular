// Master telemetry for the level display: AnalyserNode semantics (fftSize 2048, Blackman window, smoothing 0.75,
// byte data over -100..-30 dB). Message thread.
#pragma once

#include <array>
#include <complex>
#include <vector>

namespace phase
{
/** What the analyser fills in: level, a 128 point scope (-127..127) and 64 log-frequency bands (0..255). */
struct MasterTelemetry
{
    double rms = 0, peak = 0, reductionDb = 0, centroidHz = 0;
    bool hasScope = false, hasSpectrum = false;
    std::array<int, 128> scope {};
    std::array<int, 64> spectrum {};
};

class MasterAnalyser
{
public:
    static constexpr int kFftSize = 2048;

    MasterAnalyser();

    /** samples: the newest kFftSize mono samples, oldest first. */
    void analyse (const float* samples, double sampleRate, MasterTelemetry& out);
    void reset();

private:
    void fft (std::vector<std::complex<double>>& a) const;

    std::array<double, kFftSize> window {};
    std::array<double, kFftSize / 2> smoothed {};
    std::vector<std::complex<double>> buf;
    std::vector<int> bitrev;
};
} // namespace phase
