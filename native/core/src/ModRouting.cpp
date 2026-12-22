#include "ModRouting.h"

#include "Graph.h"
#include "phase/Rng.h"
#include "phase/Semantics.h"

#include <algorithm>
#include <cstring>

namespace phase
{
namespace
{
/** The knob CV inputs: port ids per module type for cvA, cvB, cvC (nullptr = none). */
struct KnobCv { ModuleType type; const char* id[5]; };
constexpr KnobCv kKnobCv[] = {
    { ModuleType::fold, { "foldcv", nullptr, nullptr } },
    { ModuleType::distortion, { "drivecv", nullptr, nullptr } },
    { ModuleType::bitcrusher, { "ratecv", "bitscv", nullptr } },
    { ModuleType::delay, { "timecv", nullptr, nullptr } },
    { ModuleType::adsr, { "acv", "dcv", nullptr } },
    { ModuleType::lfo, { "ratein", nullptr, nullptr } },
    { ModuleType::perc4, { "fmcv", "deccv", "velcv" } },
    { ModuleType::fracture, { "denscv", "fdeccv", nullptr } },
    { ModuleType::kick, { "velin", nullptr, nullptr } },
    { ModuleType::hat, { "velin", nullptr, nullptr } },
    { ModuleType::hardkick, { "velin", nullptr, nullptr } },
    { ModuleType::deepkick, { "velin", nullptr, nullptr } },
    { ModuleType::asnare, { "velin", nullptr, nullptr } },
    { ModuleType::aclap, { "velin", nullptr, nullptr } },
    { ModuleType::metal, { "velin", nullptr, nullptr } },
    { ModuleType::fmdrum, { "velin", "fmcv", nullptr } },
    { ModuleType::lpg, { "lpgcv", nullptr, nullptr } },
    { ModuleType::multifold, { "mfcv", nullptr, nullptr } },
    { ModuleType::carve, { "cutin", "deccv", "drivecv" } },
    { ModuleType::dualfilter, { "modcv", nullptr, nullptr, nullptr } },
    { ModuleType::morphfilter, { "morphcv", "freqcv", nullptr, nullptr } },
    { ModuleType::morphxy, { "xcv", "ycv", "freqcv", nullptr } },
    { ModuleType::sieve, { "freqcv", "spacecv", "morphcv", nullptr } },
    { ModuleType::xmod, { "algocv", "timbcv", "lvl1cv", "lvl2cv" } },
    { ModuleType::quantizer, { "qcv", nullptr, nullptr, nullptr } },
    { ModuleType::twindrum, { "cva", "cvb", nullptr, nullptr } },
    { ModuleType::randmem, { "rmratecv", "rmbiascv", "rmsprcv", "rmstpcv", "rmmemcv" } },
};
} // namespace

namespace
{
/** Plug modules: their mod inputs are cvA, cvB ... in port order. Which one is this port (-1 = none)? */
int plugCv(ModuleType t, std::string_view portId) noexcept
{
    if (!plugDef(t)) return -1;
    const PortList l = modulePorts(t);
    for (int i = 0, k = 0; i < l.count; ++i)
        if (l.ports[i].type == SignalType::mod && l.ports[i].dir == PortDir::in)
        {
            if (portId == l.ports[i].id) return k;
            ++k;
        }
    return -1;
}
} // namespace

bool modPortOf(ModuleType target, std::string_view portId, ModPort& out) noexcept
{
    if (const int k = plugCv(target, portId); k >= 0 && k < kPlugCv)
    {
        out = (ModPort) ((int) ModPort::cvA + k);
        return true;
    }
    for (const KnobCv& k : kKnobCv)
        if (k.type == target)
            for (int i = 0; i < 5; ++i)
                if (k.id[i] && portId == k.id[i])
                {
                    out = (ModPort) ((int) ModPort::cvA + i);
                    return true;
                }
    if ((target == ModuleType::lowpass || target == ModuleType::highpass) && (portId == "cv2" || portId == "cv3")) // VCF CV 2 / CV 3: more cutoff
    {
        out = ModPort::cut;
        return true;
    }
    if (portId == "cut") out = ModPort::cut;
    else if (portId == "pitch") out = ModPort::pitch;
    else if (portId == "amp") out = ModPort::cv; // the VCA CV input (id amp: `cv` is the acid synth's pitch input)
    else if (portId == "pwm") out = ModPort::pwm;
    else if (portId == "amp2") out = ModPort::cv2;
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
                case ModuleType::rawvcf:
                case ModuleType::dualfilter:
                case ModuleType::drone: return 2400;
                default: return 0;
            }
        case ModPort::pitch: return target == ModuleType::lead || target == ModuleType::osc || target == ModuleType::vco ? 1200 : 0; // `pitch` GainNode (1200) -> pitchBus
        case ModPort::cv: return target == ModuleType::vca ? 1 : 0;    // gain units: an ADSR at depth 1 opens the VCA fully
        case ModPort::pwm: return target == ModuleType::vco ? 1 : 0;   // +-1 moves the pulse width +-0.45
        case ModPort::cv2: return target == ModuleType::vca ? 1 : 0;
        case ModPort::cvA:
        case ModPort::cvB:
        case ModPort::cvC:
        case ModPort::cvD:
        case ModPort::cvE:
        {
            if (plugDef(target)) return 1;
            for (const KnobCv& k : kKnobCv)
                if (k.type == target && k.id[(int) port - (int) ModPort::cvA]) return 1;
            return 0;
        }
    }
    return 0;
}

void addModCable(CompiledModule& target, int srcIndex, std::string_view portId)
{
    ModPort port;
    if (!modPortOf(target.type, portId, port) || modScale(target.type, port) == 0) return;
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
    float a[kChunk], b[kChunk];
    for (int i : g.lfos) // (RATE in: another source's buffer, this chunk's when it rendered first, else the last one)
    {
        CompiledModule& m = g.modules[(size_t) i];
        m.lfo->render(m.buf, count, grid, f0, modSum(g, m, ModPort::cvA, a, count));
    }
    for (int i : g.envs)
    {
        CompiledModule& m = g.modules[(size_t) i];
        m.adsr->render(*m.adsrParams, m.buf, count, grid, f0, modSum(g, m, ModPort::cvA, a, count), modSum(g, m, ModPort::cvB, b, count));
    }
    for (int i : g.randmems) // RANDMEM: latch the knob CVs (read at the next tick), render XM1..XM3 / RY
    {
        CompiledModule& m = g.modules[(size_t) i];
        for (int k = 0; k < RandMemState::kCv; ++k) m.randmem->latchCv(k, modSum(g, m, (ModPort) ((int) ModPort::cvA + k), a, count), count);
        m.randmem->render(count, grid, f0);
    }
    for (int i : g.plugMods)
    {
        CompiledModule& m = g.modules[(size_t) i];
        plugRender(g, m, count, grid, f0);
    }
    for (int i : g.modTaps) // LFO SIN / TRI / SAW / SQR, RANDOM SMTH, DRUMSEQ BD VEL .. PC VEL, RANDMEM XM / RY
    {
        CompiledModule& t = g.modules[(size_t) i];
        const CompiledModule& o = g.modules[(size_t) t.tapOwner];
        if (o.lfo) std::memcpy(t.buf, o.lfo->wave(t.tapPort), sizeof(float) * (size_t) count);
        else if (o.rand) o.rand->renderSmooth(t.buf, count, grid, f0);
        else if (o.drumseq) o.drumseq->renderVel(t.tapPort, t.buf, count, grid, f0);
        else if (o.step) o.step->renderVel(t.buf, count, grid, f0);
        else if (o.multiseq) o.multiseq->renderVel(t.tapPort, t.buf, count, grid, f0);
        else if (o.plug) std::memcpy(t.buf, o.plug->tap(t.tapPort), sizeof(float) * (size_t) count);
        else if (o.randmem) std::memcpy(t.buf, o.randmem->tap(t.tapPort), sizeof(float) * (size_t) count);
    }
}

void plugRender(CompiledGraph& g, CompiledModule& m, int count, const TimeGrid& grid, int64_t f0, const float* side) noexcept
{
    float cv[kPlugCv][kChunk];
    PlugIo io;
    io.l = m.buf, io.r = m.stereoOut ? m.bufR : nullptr, io.side = side, io.wired = !m.audioInputs.empty();
    io.n = count, io.grid = &grid, io.f0 = f0, io.bpm = g.bpm;
    for (int k = 0; k < kPlugCv; ++k) io.cv[(size_t) k] = modSum(g, m, (ModPort) ((int) ModPort::cvA + k), cv[k], count);
    m.plug->clearGates();
    m.plug->process(*m.plugParams, io);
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
