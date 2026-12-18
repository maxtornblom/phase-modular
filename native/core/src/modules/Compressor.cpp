#include "Compressor.h"

#include <algorithm>
#include <cmath>

namespace phase
{
void CompressorState::adopt(const CompressorParams& p, double now) noexcept
{
    if (applied && p == last) return; // TS update(): params unchanged -> no apply
    applied = true;
    last = p;
    // k-rate: the curve starts at the quantum containing `now` (the compressor's quantum phase; 0 before it ran)
    const int elapsed = (dsp::DynamicsCompressor::kQuantum - comp.framesToQuantumEnd()) % dsp::DynamicsCompressor::kQuantum;
    const double at = sr > 0 ? now - elapsed / sr : now;
    dsp::AutomatedParam* const kRate[] = { &threshold, &ratio, &attack, &release };
    const double values[] = { p.threshold, p.ratio, p.attack, p.release };
    for (int i = 0; i < 4; ++i)
    {
        if (!std::isfinite(values[i])) return; // setTargetAtTime throws: the rest of apply() never runs
        kRate[i]->setTargetAtTime(values[i], at, 0.02);
    }
    const double g = std::pow(10.0, p.makeup / 20);
    if (!std::isfinite(g)) return;
    makeup.cancelScheduledValues(now);
    makeup.setTargetAtTime(g, now, 0.015);
}

void CompressorState::process(float* buf, int count, const TimeGrid& grid, int64_t f0) noexcept
{
    if (sr != grid.sr)
    {
        sr = grid.sr;
        comp.setSampleRate(sr);
    }
    auto T = [&](int i) { return grid.at(f0 + i); };
    float mb[kChunk];
    makeup.renderAt(mb, count, T, grid.invSr);
    for (int done = 0; done < count;)
    {
        if (comp.framesToQuantumEnd() == dsp::DynamicsCompressor::kQuantum)
        {
            const double t = T(done);
            quantum = { (float) threshold.foldValueAt(t), kKnee, (float) ratio.foldValueAt(t), (float) attack.foldValueAt(t),
                        (float) release.foldValueAt(t) };
        }
        const int n = std::min(count - done, comp.framesToQuantumEnd());
        comp.process(buf + done, buf + done, n, quantum);
        done += n;
    }
    for (int i = 0; i < count; ++i) buf[i] *= mb[i];
    reductionDb.store(comp.reduction(), std::memory_order_relaxed);
}

void CompressorState::processStereo(float* l, float* r, int count, const TimeGrid& grid, int64_t f0) noexcept
{
    if (sr != grid.sr)
    {
        sr = grid.sr;
        comp.setSampleRate(sr);
    }
    auto T = [&](int i) { return grid.at(f0 + i); };
    float mb[kChunk];
    makeup.renderAt(mb, count, T, grid.invSr);
    for (int done = 0; done < count;)
    {
        if (comp.framesToQuantumEnd() == dsp::DynamicsCompressor::kQuantum)
        {
            const double t = T(done);
            quantum = { (float) threshold.foldValueAt(t), kKnee, (float) ratio.foldValueAt(t), (float) attack.foldValueAt(t),
                        (float) release.foldValueAt(t) };
        }
        const int n = std::min(count - done, comp.framesToQuantumEnd());
        comp.processStereo(l + done, r + done, l + done, r + done, n, quantum);
        done += n;
    }
    for (int i = 0; i < count; ++i) l[i] *= mb[i];
    for (int i = 0; i < count; ++i) r[i] *= mb[i];
    reductionDb.store(comp.reduction(), std::memory_order_relaxed);
}
} // namespace phase
