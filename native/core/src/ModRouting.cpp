#include "ModRouting.h"

#include "Graph.h"
#include "phase/Rng.h"

#include <algorithm>
#include <cstring>

namespace phase
{
bool modPortOf(std::string_view portId, ModPort& out) noexcept
{
    if (portId == "cut") out = ModPort::cut;
    else if (portId == "pitch") out = ModPort::pitch;
    else return false;
    return true;
}

double modScale(ModuleType target, ModPort port) noexcept
{
    switch (port)
    {
        case ModPort::cut: // `cut` GainNode (2400) -> filter.detune
            switch (target)
            {
                case ModuleType::bass:
                case ModuleType::acid:
                case ModuleType::lead:
                case ModuleType::pad:
                case ModuleType::lowpass:
                case ModuleType::highpass:
                case ModuleType::noise:
                case ModuleType::drone: return 2400;
                default: return 0;
            }
        case ModPort::pitch: return target == ModuleType::lead || target == ModuleType::osc ? 1200 : 0; // `pitch` GainNode (1200) -> pitchBus
    }
    return 0;
}

void addModCable(CompiledModule& target, int srcIndex, std::string_view portId)
{
    ModPort port;
    if (!modPortOf(portId, port) || modScale(target.type, port) == 0) return;
    auto& s = target.mod.src[(size_t) port];
    if (std::find(s.begin(), s.end(), srcIndex) == s.end()) s.push_back(srcIndex);
}

void modAdopt(CompiledGraph& g, double now, uint64_t engineSeed) noexcept
{
    for (int i : g.lfos)
    {
        CompiledModule& m = g.modules[(size_t) i];
        if (!m.lfo->seen)
        {
            m.lfo->seen = true;
            m.lfo->seed(mixSeed(engineSeed, m.handle));
        }
        m.lfo->adopt(*m.lfoParams, g.bpm, now);
    }
}

void modReseed(CompiledGraph& g, uint64_t engineSeed) noexcept
{
    for (int i : g.lfos) g.modules[(size_t) i].lfo->seed(mixSeed(engineSeed, g.modules[(size_t) i].handle));
}

void modStart(CompiledGraph& g, double at) noexcept
{
    for (int i : g.lfos) g.modules[(size_t) i].lfo->start(*g.modules[(size_t) i].lfoParams, g.bpm, at);
}

void modStep(CompiledGraph& g, const Tick& tick, ModuleHost& host) noexcept
{
    for (int i : g.lfos) g.modules[(size_t) i].lfo->onStep(*g.modules[(size_t) i].lfoParams, tick, host);
}

void modRenderSources(CompiledGraph& g, int count, const TimeGrid& grid, int64_t f0) noexcept
{
    for (int i : g.lfos) g.modules[(size_t) i].lfo->render(g.modules[(size_t) i].buf, count, grid, f0);
}

const float* modSum(const CompiledGraph& g, const CompiledModule& m, ModPort port, float* scratch, int count) noexcept
{
    const auto& s = m.mod.src[(size_t) port];
    if (s.empty()) return nullptr;
    // the input GainNode: sum of its connections, times its gain
    std::memset(scratch, 0, sizeof(float) * (size_t) count);
    for (int k : s)
    {
        const float* b = g.modules[(size_t) k].buf;
        for (int i = 0; i < count; ++i) scratch[i] += b[i];
    }
    const float gain = (float) modScale(m.type, port);
    for (int i = 0; i < count; ++i) scratch[i] *= gain;
    return scratch;
}
} // namespace phase
