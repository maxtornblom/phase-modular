#include "MasterAnalyser.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace phase
{
namespace
{
constexpr double kSmoothing = 0.75; // src/engine/MasterBus.ts
constexpr double kMinDb = -100.0, kMaxDb = -30.0;  // AnalyserNode defaults
} // namespace

MasterAnalyser::MasterAnalyser() : buf ((size_t) kFftSize), bitrev ((size_t) kFftSize)
{
    // Blackman window as specified for AnalyserNode (alpha = 0.16).
    const double a0 = 0.42, a1 = 0.5, a2 = 0.08;
    for (int i = 0; i < kFftSize; ++i)
    {
        const double x = (double) i / kFftSize;
        window[(size_t) i] = a0 - a1 * std::cos (2 * std::numbers::pi * x) + a2 * std::cos (4 * std::numbers::pi * x);
    }
    int bits = 0;
    while ((1 << bits) < kFftSize)
        ++bits;
    for (int i = 0; i < kFftSize; ++i)
    {
        int r = 0;
        for (int b = 0; b < bits; ++b)
            if (i & (1 << b))
                r |= 1 << (bits - 1 - b);
        bitrev[(size_t) i] = r;
    }
}

void MasterAnalyser::reset() { smoothed.fill (0); }

void MasterAnalyser::fft (std::vector<std::complex<double>>& a) const
{
    const int n = (int) a.size();
    for (int i = 0; i < n; ++i)
        if (i < bitrev[(size_t) i])
            std::swap (a[(size_t) i], a[(size_t) bitrev[(size_t) i]]);
    for (int len = 2; len <= n; len <<= 1)
    {
        const double ang = -2 * std::numbers::pi / len;
        const std::complex<double> wl (std::cos (ang), std::sin (ang));
        for (int i = 0; i < n; i += len)
        {
            std::complex<double> w (1);
            for (int j = 0; j < len / 2; ++j)
            {
                auto u = a[(size_t) (i + j)];
                auto v = a[(size_t) (i + j + len / 2)] * w;
                a[(size_t) (i + j)] = u + v;
                a[(size_t) (i + j + len / 2)] = u - v;
                w *= wl;
            }
        }
    }
}

void MasterAnalyser::analyse (const float* td, double sampleRate, codec::MasterTelemetry& out)
{
    const int n = kFftSize;
    double sum = 0, peak = 0;
    for (int i = 0; i < n; ++i)
    {
        const double s = std::isfinite (td[i]) ? td[i] : 0.0;
        sum += s * s;
        peak = std::max (peak, std::abs (s));
        buf[(size_t) i] = { s * window[(size_t) i], 0.0 };
    }
    out.rms = std::sqrt (sum / n);
    out.peak = peak;

    const double stride = (double) n / 128.0;
    for (int i = 0; i < 128; ++i)
    {
        const double s = std::clamp ((double) td[(int) std::floor (i * stride)], -1.0, 1.0);
        out.scope[(size_t) i] = (int) std::lround (std::isfinite (s) ? s * 127 : 0);
    }
    out.hasScope = true;

    fft (buf);
    std::array<int, kFftSize / 2> bytes {};
    for (int k = 0; k < n / 2; ++k)
    {
        const double mag = std::abs (buf[(size_t) k]) / n;
        auto& sm = smoothed[(size_t) k];
        sm = kSmoothing * sm + (1 - kSmoothing) * (std::isfinite (mag) ? mag : 0.0);
        const double db = sm > 0 ? 20 * std::log10 (sm) : -1000.0;
        bytes[(size_t) k] = std::clamp ((int) std::floor (255.0 / (kMaxDb - kMinDb) * (db - kMinDb)), 0, 255);
    }

    const double binHz = sampleRate / n;
    const double lo = std::log (30.0), hi = std::log (16000.0);
    const int last = n / 2 - 1;
    for (int b = 0; b < 64; ++b)
    {
        const double f0 = std::exp (lo + (hi - lo) * b / 64);
        const double f1 = std::exp (lo + (hi - lo) * (b + 1) / 64);
        const int i0 = std::min (last, (int) std::floor (f0 / binHz));
        const int i1 = std::min (last, std::max (i0, (int) std::ceil (f1 / binHz) - 1));
        int m = 0;
        for (int i = i0; i <= i1; ++i)
            m = std::max (m, bytes[(size_t) i]);
        out.spectrum[(size_t) b] = m;
    }
    out.hasSpectrum = true;

    double wsum = 0, msum = 0;
    for (int i = 1; i < n / 2; ++i)
    {
        wsum += bytes[(size_t) i] * i * binHz;
        msum += bytes[(size_t) i];
    }
    out.centroidHz = msum > 0 ? wsum / msum : 0;
}
} // namespace phase
