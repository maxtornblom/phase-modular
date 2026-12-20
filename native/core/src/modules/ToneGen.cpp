#include "ToneGen.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace phase
{
void ToneGenState::render(const ToneParams& p, float* out, int n, const TimeGrid& grid, int64_t f0, int key, const float* cutCents, const float* pitchCents,
                          const float* in) noexcept
{
    const double dt = grid.invSr, sr = grid.sr;
    auto lowpass = [&](double x, double cutoffHz, int i) {
        const double fc = std::clamp(cutoffHz * (cutCents ? std::exp2(cutCents[i] / 1200) : 1.0), 20.0, sr * 0.45);
        lp += (1 - std::exp(-2 * std::numbers::pi * fc / sr)) * (x - lp);
        return lp;
    };
    switch (p.kind)
    {
        case ToneKind::noise:
        {
            const int colour = (int) std::lround(p.a);
            const double level = std::clamp(p.c, 0.0, 1.0);
            for (int i = 0; i < n; ++i)
            {
                // every colour each sample (the filter states only depend on the white noise): the colour outs read them
                const double w = white.next();
                pink[0] = 0.99886 * pink[0] + w * 0.0555179;
                pink[1] = 0.99332 * pink[1] + w * 0.0750759;
                pink[2] = 0.96900 * pink[2] + w * 0.1538520;
                pink[3] = 0.86650 * pink[3] + w * 0.3104856;
                pink[4] = 0.55000 * pink[4] + w * 0.5329522;
                pink[5] = -0.7616 * pink[5] - w * 0.0168980;
                const double pk = (pink[0] + pink[1] + pink[2] + pink[3] + pink[4] + pink[5] + pink[6] + w * 0.5362) * 0.11;
                pink[6] = w * 0.115926;
                brown = (brown + 0.02 * w) / 1.02;
                const double rd = brown * 3.5;
                cols[0][i] = (float) (w * level * 0.5), cols[1][i] = (float) (pk * level * 0.5), cols[2][i] = (float) (rd * level * 0.5);
                const double now = grid.at(f0 + i);
                while (nTrig > 0 && trigs[0] <= now) // S&H: a new sample of IN (or the white noise) at each TRIG
                {
                    held = in ? in[i] : (float) w;
                    std::move(trigs + 1, trigs + nTrig, trigs);
                    --nTrig;
                }
                cols[3][i] = held;
                const double v = colour == 1 ? pk : colour == 2 ? rd : w;
                out[i] = (float) (lowpass(v, p.b, i) * level * 0.5);
            }
            break;
        }
        case ToneKind::osc:
        {
            if (!oscReady || oscWave != p.wave) { osc[0].reset(p.wave); oscWave = p.wave; oscReady = true; }
            const double level = std::clamp(p.c, 0.0, 1.0);
            for (int i = 0; i < n; ++i)
            {
                const double cents = p.b + (pitchCents ? pitchCents[i] : 0.0);
                out[i] = (float) (osc[0].tick(std::clamp(p.a, 5.0, 8000.0) * std::exp2(cents / 1200), dt) * level * 0.35);
            }
            break;
        }
        case ToneKind::drone:
        {
            if (!oscReady || oscWave != p.wave) { for (auto& o : osc) o.reset(p.wave); oscWave = p.wave; oscReady = true; }
            const double midi = 36 + key + p.a + 12 * p.b;
            const double hz = 440.0 * std::exp2((midi - 69) / 12.0), det = std::clamp(p.c, 0.0, 50.0);
            const double f[3] = { hz * std::exp2(-det / 1200), hz, hz * std::exp2(det / 1200) };
            const double level = std::clamp(p.e, 0.0, 1.0);
            for (int i = 0; i < n; ++i)
            {
                const double s = (osc[0].tick(f[0], dt) + osc[1].tick(f[1], dt) + osc[2].tick(f[2], dt)) * (1.0 / 3);
                out[i] = (float) (lowpass(s, p.d, i) * level * 0.45);
            }
            break;
        }
    }
}
} // namespace phase
