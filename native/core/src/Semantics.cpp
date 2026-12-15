#include "phase/Semantics.h"

namespace phase
{
namespace
{
using S = SignalType;
using D = PortDir;
constexpr PortDef clkIn { "clk", S::clock, D::in };
constexpr PortDef noteIn { "note", S::note, D::in };
constexpr PortDef noteOut { "nout", S::note, D::out };
constexpr PortDef audioIn { "in", S::audio, D::in };
constexpr PortDef audioOut { "out", S::audio, D::out };
constexpr PortDef cutMod { "cut", S::mod, D::in };

constexpr PortDef pOutput[] = { audioIn };
constexpr PortDef pClock[] = { { "out", S::clock, D::out } };
constexpr PortDef pDrums[] = { clkIn, { "trig", S::note, D::in }, audioOut };
constexpr PortDef pBass[] = { clkIn, noteIn, cutMod, audioOut, noteOut };
constexpr PortDef pLead[] = { clkIn, noteIn, cutMod, { "pitch", S::mod, D::in }, audioOut, noteOut };
constexpr PortDef pPad[] = { clkIn, noteIn, cutMod, audioOut };
constexpr PortDef pSeq[] = { clkIn, noteOut };
constexpr PortDef pLfo[] = { { "out", S::mod, D::out } };
constexpr PortDef pFx[] = { audioIn, audioOut };
constexpr PortDef pFilter[] = { audioIn, cutMod, audioOut };
constexpr PortDef pTone[] = { cutMod, audioOut };                         // noise, drone
constexpr PortDef pOsc[] = { { "pitch", S::mod, D::in }, audioOut };

template <size_t N>
constexpr PortList L(const PortDef (&a)[N]) { return { a, (int) N }; }

constexpr const char* kNames[] = { "output", "clock", "drums", "bass", "lead", "pad", "sequencer", "lfo",
                                   "reverb", "delay", "distortion", "lowpass", "highpass", "compressor",
                                   "bitcrusher", "chorus", "flanger", "fold", "eq", "duck", "tremolo", "ringmod", "transient", "noise", "osc", "drone" };
} // namespace

PortList modulePorts(ModuleType t) noexcept
{
    switch (t)
    {
        case ModuleType::output: return L(pOutput);
        case ModuleType::clock: return L(pClock);
        case ModuleType::drums: return L(pDrums);
        case ModuleType::bass: return L(pBass);
        case ModuleType::lead: return L(pLead);
        case ModuleType::pad: return L(pPad);
        case ModuleType::sequencer: return L(pSeq);
        case ModuleType::lfo: return L(pLfo);
        case ModuleType::lowpass:
        case ModuleType::highpass: return L(pFilter);
        case ModuleType::noise:
        case ModuleType::drone: return L(pTone);
        case ModuleType::osc: return L(pOsc);
        case ModuleType::reverb:
        case ModuleType::delay:
        case ModuleType::distortion:
        case ModuleType::compressor:
        case ModuleType::bitcrusher:
        case ModuleType::chorus:
        case ModuleType::flanger:
        case ModuleType::fold:
        case ModuleType::eq:
        case ModuleType::duck:
        case ModuleType::tremolo:
        case ModuleType::ringmod:
        case ModuleType::transient: return L(pFx);
        case ModuleType::unknown: break;
    }
    return { nullptr, 0 };
}

const PortDef* portDef(ModuleType t, std::string_view id, PortDir dir) noexcept
{
    const PortList l = modulePorts(t);
    for (int i = 0; i < l.count; ++i)
        if (l.ports[i].dir == dir && id == l.ports[i].id) return &l.ports[i];
    return nullptr;
}

const char* moduleTypeName(ModuleType t) noexcept
{
    const auto i = (size_t) t;
    return i < sizeof(kNames) / sizeof(kNames[0]) ? kNames[i] : "unknown";
}

ModuleType moduleTypeFromName(std::string_view n) noexcept
{
    for (size_t i = 0; i < sizeof(kNames) / sizeof(kNames[0]); ++i)
        if (n == kNames[i]) return (ModuleType) i;
    return ModuleType::unknown;
}
} // namespace phase
