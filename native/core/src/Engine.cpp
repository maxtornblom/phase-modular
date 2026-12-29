// phase::Engine — real implementation (replaces the day-0 stub).
//
// Threads:
//  message thread: setSnapshot (compiles a CompiledGraph), play/stop/level/seed (control SPSC),
//                  drainActivity, handleToId, moduleMeters, collectGarbage.
//  audio thread:   process(): adopt the newest graph, apply controls, then for each 128-frame chunk
//                  schedule steps up to chunkEnd + 20 ms and render sample-accurately.
//  any thread:     transport() (seqlock), meters(), droppedActivity() (atomics).
#include "phase/Engine.h"

#include "Denormals.h"
#include "Graph.h"
#include "phase/Rng.h"
#include "phase/Semantics.h"
#include "phase/SpscRing.h"
#include "phase/Transport.h"
#include "modules/SpaceIR.h"
#include "phase/dsp/WaveShaper.h"

#include <algorithm>
#include <array>
#include <map>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <unordered_map>
#include <unordered_set>

namespace phase
{
namespace
{
constexpr double kScheduleLead = 0.020; // steps with time < chunkEnd + lead are scheduled
constexpr double kPlayLead = 0.08;      // play() starts the transport this far ahead (as AudioEngine.play)
constexpr double kGateLead = 0.012;
constexpr double kGateTc = 0.002;
constexpr double kMasterTc = 0.03;      // MasterBus glideTo(…, 0.03)
constexpr float kMasterHeadroom = 0.5f; // -6 dB on the summed mix before the master chain
constexpr uint32_t kSongHandle = 1;
constexpr int kMeterWindow = 2048;
constexpr int kMaxPendingNotes = 1024;

// JS Number(v) for a ParamValue.
double toNumber(const ParamValue& v)
{
    if (const double* d = std::get_if<double>(&v)) return *d;
    if (const bool* b = std::get_if<bool>(&v)) return *b ? 1 : 0;
    const std::string& s = std::get<std::string>(v);
    size_t a = 0, e = s.size();
    while (a < e && std::isspace((unsigned char) s[a])) ++a;
    while (e > a && std::isspace((unsigned char) s[e - 1])) --e;
    if (a == e) return 0;
    const std::string t = s.substr(a, e - a);
    char* end = nullptr;
    const double r = std::strtod(t.c_str(), &end);
    return end == t.c_str() + t.size() ? r : std::nan("");
}

// JS !!v for a ParamValue.
bool truthy(const ParamValue& v)
{
    if (const double* d = std::get_if<double>(&v)) return *d != 0 && !std::isnan(*d);
    if (const bool* b = std::get_if<bool>(&v)) return *b;
    return !std::get<std::string>(v).empty();
}

const ParamValue* findParam(const ModuleSnapshot& m, std::string_view key)
{
    for (const auto& [k, v] : m.params)
        if (k == key) return &v;
    return nullptr;
}

double num(const ModuleSnapshot& m, std::string_view key, double def)
{
    const ParamValue* p = findParam(m, key);
    if (!p) return def; // the store always fills defaults (defaultParams); missing keys fall back to them
    const double v = toNumber(*p);
    return std::isfinite(v) ? v : def;
}

/** A toggle (false when missing or not a bool). */
bool flag(const ModuleSnapshot& m, std::string_view key)
{
    const ParamValue* p = findParam(m, key);
    return p && std::holds_alternative<bool>(*p) && std::get<bool>(*p);
}

bool samePattern(const DrumPattern& a, const DrumPattern& b)
{
    if (a.length != b.length) return false;
    for (int l = 0; l < kDrumLanes; ++l)
        for (int s = 0; s < a.length; ++s)
            if (a.lanes[(size_t) l].w[(size_t) s] != b.lanes[(size_t) l].w[(size_t) s]
                || a.lanes[(size_t) l].v[(size_t) s] != b.lanes[(size_t) l].v[(size_t) s])
                return false;
    return true;
}

std::string str(const ModuleSnapshot& m, std::string_view key, const char* def)
{
    const ParamValue* p = findParam(m, key);
    if (!p) return def;
    if (const std::string* sv = std::get_if<std::string>(p)) return *sv;
    if (const bool* b = std::get_if<bool>(p)) return *b ? "true" : "false";
    return ""; // String(number): never a wave name
}

/** oscType (src/engine/synth/util.ts): saw/sawtooth, square, triangle, sine; anything else is sawtooth. */
dsp::Osc::Wave oscType(const std::string& name)
{
    if (name == "square") return dsp::Osc::Wave::square;
    if (name == "triangle") return dsp::Osc::Wave::triangle;
    if (name == "sine") return dsp::Osc::Wave::sine;
    return dsp::Osc::Wave::saw;
}

double sanitizeBpm(double bpm) { return std::isfinite(bpm) && bpm > 0 ? std::clamp(bpm, 1.0, 1000.0) : 128.0; }
double finiteOr(double v, double def) { return std::isfinite(v) ? v : def; }

NodeKind kindOf(ModuleType t)
{
    switch (t)
    {
        case ModuleType::output: return NodeKind::output;
        case ModuleType::clock: return NodeKind::clock;
        case ModuleType::drums: return NodeKind::drums;
        case ModuleType::bass: return NodeKind::bass;
        case ModuleType::lead: return NodeKind::lead;
        case ModuleType::pad: return NodeKind::pad;
        case ModuleType::lfo: return NodeKind::lfo;
        case ModuleType::delay: return NodeKind::delay;
        case ModuleType::chorus: return NodeKind::chorus;
        case ModuleType::flanger: return NodeKind::flanger;
        case ModuleType::lowpass:
        case ModuleType::highpass: return NodeKind::filter;
        case ModuleType::distortion: return NodeKind::distortion;
        case ModuleType::bitcrusher: return NodeKind::bitcrusher;
        case ModuleType::compressor: return NodeKind::compressor;
        case ModuleType::reverb: return NodeKind::reverb;
        case ModuleType::noise:
        case ModuleType::osc:
        case ModuleType::drone: return NodeKind::tone;
        case ModuleType::fold:
        case ModuleType::eq:
        case ModuleType::duck:
        case ModuleType::tremolo:
        case ModuleType::ringmod:
        case ModuleType::transient: return NodeKind::extra;
        case ModuleType::drumseq: return NodeKind::drumseq;
        case ModuleType::kick:
        case ModuleType::snare:
        case ModuleType::clap:
        case ModuleType::hat:
        case ModuleType::perc: return NodeKind::drumvoice;
        case ModuleType::mixer: case ModuleType::mix8: case ModuleType::mix16: case ModuleType::stereomix: return NodeKind::mixer;
        case ModuleType::acid: return NodeKind::bass; // BassState / BassParams, played from `gate` / `cv`
        case ModuleType::width: return NodeKind::width;
        case ModuleType::strip: return NodeKind::strip;
        case ModuleType::hardkick:
        case ModuleType::deepkick:
        case ModuleType::asnare:
        case ModuleType::aclap:
        case ModuleType::metal:
        case ModuleType::fmdrum: return NodeKind::synthdrum;
        case ModuleType::vco: return NodeKind::vco;
        case ModuleType::vca: return NodeKind::vca;
        case ModuleType::adsr: return NodeKind::adsr;
        case ModuleType::euclid: return NodeKind::euclid;
        case ModuleType::random: return NodeKind::randgen;
        case ModuleType::acidseq: return NodeKind::acidseq;
        case ModuleType::chordarp: return NodeKind::chordarp;
        case ModuleType::chanceseq: return NodeKind::chanceseq;
        case ModuleType::perc4: return NodeKind::perc4;
        case ModuleType::resonator: return NodeKind::resonator;
        case ModuleType::fracture: return NodeKind::fracture;
        case ModuleType::rawvcf: return NodeKind::rawvcf;
        case ModuleType::lpg: return NodeKind::lpg;
        case ModuleType::multifold: return NodeKind::multifold;
        case ModuleType::carve: return NodeKind::carve;
        case ModuleType::dualfilter: return NodeKind::dualfilter;
        case ModuleType::morphfilter: return NodeKind::morphfilter;
        case ModuleType::morphxy: return NodeKind::morphxy;
        case ModuleType::sieve: return NodeKind::sieve;
        case ModuleType::xmod: return NodeKind::xmod;
        case ModuleType::stepseq:
        case ModuleType::seq16: return NodeKind::stepseq;
        case ModuleType::sliderseq: return NodeKind::sliderseq;
        case ModuleType::metroseq: return NodeKind::metroseq;
        case ModuleType::quantizer: return NodeKind::quantizer;
        case ModuleType::coin: return NodeKind::coin;
        case ModuleType::twindrum: return NodeKind::twindrum;
        case ModuleType::randmem: return NodeKind::randmem;
        case ModuleType::harmony: return NodeKind::harmony;
        case ModuleType::multiseq: return NodeKind::multiseq;
        default: break;
    }
    if (const PlugDef* d = plugDef(t)) return d->modSource ? NodeKind::plugmod : NodeKind::plug;
    return NodeKind::silent;
}

/** Index of an out port among a module's ports (Semantics.cpp PortDef order), or -1. */
int portIndex(ModuleType t, std::string_view id)
{
    const PortList l = modulePorts(t);
    for (int i = 0; i < l.count; ++i)
        if (id == l.ports[i].id) return i;
    return -1;
}

/** Number of a plug module's event input (PlugState::onEvent): its note, gate and clock inputs in port order. */
uint8_t plugEventPort(ModuleType t, std::string_view port)
{
    const PortList l = modulePorts(t);
    uint8_t k = 0;
    for (int i = 0; i < l.count && port != l.ports[i].id; ++i)
        if (l.ports[i].dir == PortDir::in && (l.ports[i].type == SignalType::note || l.ports[i].type == SignalType::gate || l.ports[i].type == SignalType::clock)) ++k;
    return k;
}

/** NoteRoute::srcPort of a note / gate out port: sequencer nout 0, cv 1, gate 2; drumseq bd..pc 0..5; a plug module: its note / gate outputs in
 *  port order; else 0. */
uint8_t noteSrcPort(ModuleType t, std::string_view port)
{
    if (t == ModuleType::sequencer) return port == "cv" ? 1 : port == "gate" ? 2 : 0;
    if (t == ModuleType::drumseq) return port == "acc" ? (uint8_t) kDrumLanes : (uint8_t) std::clamp(portIndex(t, port) - 2, 0, kDrumLanes - 1);
    if (t == ModuleType::euclid) return port == "inv" ? 1 : port == "acc" ? 2 : 0;
    if (t == ModuleType::random) return port == "gate" ? 1 : 0;
    if (t == ModuleType::acidseq || t == ModuleType::chordarp || t == ModuleType::chanceseq || t == ModuleType::stepseq || t == ModuleType::seq16
        || t == ModuleType::sliderseq || t == ModuleType::metroseq)
        return (uint8_t) std::max(0, portIndex(t, port) - 2); // (after clk, rst)
    if (t == ModuleType::quantizer) return port == "change" ? 1 : 0;
    if (t == ModuleType::randmem) return (uint8_t) std::max(0, portIndex(t, port) - 7); // t1..t3 = 0..2, x1..x3 = 3..5 (after the 7 inputs)
    if (t == ModuleType::harmony) return (uint8_t) std::max(0, portIndex(t, port) - 6); // hbass 0, hchg 1, hout1..4 2..5, hroot..h7th 6..9 (after the 6 inputs)
    if (t == ModuleType::coin) return port == "b" ? 1 : 0;
    if (t == ModuleType::multiseq) return (uint8_t) std::max(0, portIndex(t, port) - 4); // m?cv / m?gate 0..7, m?acc 8..11 (after the 4 inputs)
    if (plugDef(t))
    {
        const PortList l = modulePorts(t);
        uint8_t k = 0;
        for (int i = 0; i < l.count && port != l.ports[i].id; ++i)
            if (l.ports[i].dir == PortDir::out && (l.ports[i].type == SignalType::note || l.ports[i].type == SignalType::gate)) ++k;
        return k;
    }
    return 0;
}

struct Control
{
    enum Type : uint8_t { play, stop, level, seed } type = play;
    double value = 0;
    uint64_t seedValue = 0;
};

/** An effect's `in`: the sum of its audio inputs, written into its own buffer (processed in place). Effects are
 *  mono (stereo part 1): a stereo input is folded to 0.5 * (L + R). Without a stereo input this is the mono sum. */
void sumInputs(const CompiledGraph& g, CompiledModule& m, int n) noexcept
{
    std::memset(m.buf, 0, sizeof(float) * (size_t) n);
    if (!m.foldIn)
    {
        for (int in : m.audioInputs)
        {
            const float* src = g.modules[(size_t) in].buf;
            for (int i = 0; i < n; ++i) m.buf[i] += src[i];
        }
        return;
    }
    for (int in : m.audioInputs)
    {
        const CompiledModule& sm = g.modules[(size_t) in];
        const float* l = sm.buf;
        if (!sm.stereoOut)
            for (int i = 0; i < n; ++i) m.buf[i] += l[i];
        else
        {
            const float* r = sm.bufR;
            for (int i = 0; i < n; ++i) m.buf[i] += 0.5f * (l[i] + r[i]);
        }
    }
}

/** Stereo sum of a module's audio inputs into buf (L) / bufR (R): a mono input feeds both sides. */
void sumInputsStereo(const CompiledGraph& g, CompiledModule& m, int n) noexcept
{
    std::memset(m.buf, 0, sizeof(float) * (size_t) n);
    std::memset(m.bufR, 0, sizeof(float) * (size_t) n);
    for (int in : m.audioInputs)
    {
        const CompiledModule& sm = g.modules[(size_t) in];
        const float* l = sm.buf;
        const float* r = sm.outR();
        for (int i = 0; i < n; ++i) m.buf[i] += l[i];
        for (int i = 0; i < n; ++i) m.bufR[i] += r[i];
    }
}

/** Source kinds that take a `pan` knob (applied after the module renders its mono signal). */
constexpr int kTapL = 8, kTapR = 9; // extraAudioOut: the L / R outs of a stereo-capable module

/** Index of an extra output (one with a tap node), or -1 for OUT and other ports. LFO wave outs are mod taps. */
int extraAudioOut(ModuleType t, const std::string& port) noexcept
{
    if (t == ModuleType::perc4 && port.size() == 2 && port[0] == 'o' && port[1] >= '1' && port[1] <= '4') return port[1] - '1';
    if (port == "l" || port == "r") return portDef(t, port, PortDir::out) ? (port == "l" ? kTapL : kTapR) : -1;
    if (t == ModuleType::lowpass && (port == "bp" || port == "hp")) return port == "bp" ? 0 : 1;
    if (t == ModuleType::noise && (port == "white" || port == "pink" || port == "red" || port == "sh")) return port == "white" ? 0 : port == "pink" ? 1 : port == "red" ? 2 : 3;
    if ((t == ModuleType::ringmod && port == "rect") || (t == ModuleType::duck && port == "env") || (t == ModuleType::compressor && port == "gr")
        || (t == ModuleType::random && port == "smth"))
        return 0;
    if (t == ModuleType::multifold && (port == "outb" || port == "outc")) return port == "outb" ? 0 : 1;
    if (t == ModuleType::carve && port == "env") return 0;
    if ((t == ModuleType::dualfilter && port == "lfo") || (t == ModuleType::xmod && port == "aux") || (t == ModuleType::stepseq && port == "vel")) return 0;
    if (t == ModuleType::twindrum && (port == "outb" || port == "moda" || port == "modb")) return port == "outb" ? 0 : port == "moda" ? 1 : 2;
    if (t == ModuleType::randmem && (port == "xm1" || port == "xm2" || port == "xm3" || port == "ry")) return port == "ry" ? 3 : port[2] - '1';
    if (t == ModuleType::multiseq && port.size() == 5 && port.compare(2, 3, "vel") == 0) return port[1] - 'a'; // mavel..mdvel
    if (t == ModuleType::drumseq && port.size() == 3 && port[2] == 'v')
    {
        static constexpr const char* kLanes[kDrumLanes] = { "bd", "sd", "cp", "ch", "oh", "pc" };
        for (int k = 0; k < kDrumLanes; ++k)
            if (port.compare(0, 2, kLanes[k]) == 0) return k;
    }
    if (plugDef(t)) // every audio or mod output after OUT, L and R, in port order
    {
        const PortList l = modulePorts(t);
        for (int i = 0, k = 0; i < l.count; ++i)
        {
            const std::string_view id = l.ports[i].id;
            if (l.ports[i].dir != PortDir::out || id == "out" || id == "l" || id == "r") continue;
            if (l.ports[i].type == SignalType::note || l.ports[i].type == SignalType::gate) continue;
            if (id == port) return k;
            ++k;
        }
        return -1;
    }
    if (t == ModuleType::vco || t == ModuleType::lfo)
    {
        if (port == "sin") return 0;
        if (port == "tri") return 1;
        if (port == "saw") return 2;
        if (port == "sqr") return 3;
        if (port == "subout") return 4;
    }
    return -1;
}

bool isPanSource(NodeKind k) noexcept
{
    return k == NodeKind::drums || k == NodeKind::drumvoice || k == NodeKind::bass || k == NodeKind::lead
           || k == NodeKind::pad || k == NodeKind::tone || k == NodeKind::synthdrum || k == NodeKind::vco || k == NodeKind::perc4;
}

constexpr const char* kMixerPan[kMixerInputs] = { "pan1", "pan2", "pan3", "pan4", "pan5", "pan6", "pan7", "pan8", "pan9", "pan10", "pan11", "pan12", "pan13", "pan14", "pan15", "pan16" };

/** Sources that sound without a note or a gate. They rest while the transport is stopped (tails still ring out). */
bool isFreeRunning(ModuleType t) noexcept
{
    switch (t)
    {
        case ModuleType::noise:
        case ModuleType::osc:
        case ModuleType::drone:
        case ModuleType::vco:
        case ModuleType::swarm:
        case ModuleType::waveshelf:
        case ModuleType::choir:
        case ModuleType::weather:
        case ModuleType::gargle:
        case ModuleType::foldpair:
        case ModuleType::howl: return true;
        default: return false;
    }
}
constexpr double kRestIn = 0.01, kRestOut = 0.04; // seconds the free-running sources take to come in at play and go at stop

/** A gate a plug module made while rendering, on its way to the cables (see collectGates). */
struct HeldGate
{
    int64_t frame;
    uint32_t handle; // (not an index: it outlives graph swaps and scenes)
    uint8_t port;
    double midi, vel, dur;
};
constexpr int kMaxHeldGates = 1024;

struct PendingNote
{
    int64_t frame;
    NoteOut note;
};
} // namespace

namespace
{
std::atomic<bool> gMasterBypass { false };
std::atomic<float> gMasterHeadroom { kMasterHeadroom };
}

struct Engine::Impl final : ModuleHost
{
    // ---------------- message thread ----------------
    struct Live
    {
        uint32_t handle = 0;
        ModuleType type = ModuleType::unknown;
        std::shared_ptr<ModuleScope> scope;
        std::shared_ptr<DrumsState> drums;
        std::shared_ptr<BassState> bass;
        std::shared_ptr<LeadState> lead;
        std::shared_ptr<PadState> pad;
        std::shared_ptr<SequencerState> seq;
        std::shared_ptr<LfoState> lfo;
        std::shared_ptr<DelayState> delay;
        std::shared_ptr<ChorusState> chorus;
        std::shared_ptr<FlangerState> flanger;
        std::shared_ptr<FilterState> filter;
        std::shared_ptr<DistortionState> distortion;
        std::shared_ptr<BitcrusherState> bitcrusher;
        std::shared_ptr<CompressorState> compressor;
        std::shared_ptr<ReverbState> reverb;
        std::shared_ptr<ExtraFxState> extra;
        std::shared_ptr<ToneGenState> tone;
        std::shared_ptr<DrumSeqState> drumseq;
        std::shared_ptr<MixerState> mixer;
        std::shared_ptr<WidthState> width;
        std::shared_ptr<StripState> strip;
        std::shared_ptr<SynthDrumState> sdrum;
        std::shared_ptr<VcoState> vco;
        std::shared_ptr<AdsrState> adsr;
        std::shared_ptr<EuclidState> euclid;
        std::shared_ptr<RandomState> rand;
        std::shared_ptr<AcidSeqState> acidseq;
        std::shared_ptr<ChordArpState> chordarp;
        std::shared_ptr<ChanceSeqState> chance;
        std::shared_ptr<Perc4State> perc4;
        std::shared_ptr<ResonatorState> reso;
        std::shared_ptr<FractureState> fracture;
        std::shared_ptr<RawVcfState> rawvcf;
        std::shared_ptr<LpgState> lpg;
        std::shared_ptr<MultiFoldState> multifold;
        std::shared_ptr<CarveState> carve;
        std::shared_ptr<DualFilterState> dual;
        std::shared_ptr<MorphFilterState> morph;
        std::shared_ptr<MorphXYState> xy;
        std::shared_ptr<SieveState> sieve;
        std::shared_ptr<XModState> xmod;
        std::shared_ptr<StepSeqState> step;
        std::shared_ptr<SliderSeqState> slider;
        std::shared_ptr<MetroSeqState> metro;
        std::shared_ptr<QuantizerState> quant;
        std::shared_ptr<CoinState> coin;
        std::shared_ptr<TwinDrumState> twin;
        std::shared_ptr<RandMemState> randmem;
        std::shared_ptr<HarmonyModState> hmod;
        std::shared_ptr<MultiSeqState> multiseq;
        std::shared_ptr<PlugState> plug;
        // Reverb convolvers per IR channel (kReverbMono: the mono downmix; kReverbL / kReverbR: the stereo mode's IR0 / IR1).
        std::vector<std::shared_ptr<dsp::ConvolverState>> reverbConvs[3]; // every convolver the audio thread may still hold
        std::string reverbKey[3];                                         // IR key of reverbConvs[c].back()
        double reverbSize[3] {}, reverbRate[3] {};                        // ... and its (clamped) size / sample rate
        std::array<double, 7> curveKey { -1, -1, -1, -1, -1, -1, -1 }; // distortion: drive, mode, bias, shape, split, upper, lower
        double curveAgc = 1;
        // Pattern revisions are content-based: the same pattern always gets the same revision, so compiling scene
        // graphs (or switching back to an earlier pattern) never makes a module restart its runtime pattern.
        struct SeenNotes { bool has; StepPattern pat; uint32_t rev; };
        struct SeenDrums { bool has; DrumPattern pat; uint32_t rev; };
        std::vector<SeenNotes> seenNotes;
        std::vector<SeenDrums> seenDrums;
        uint32_t patternRev = 0;
        static constexpr size_t kSeenMax = 32;
        uint32_t noteRev(bool has, const StepPattern& pat)
        {
            for (const SeenNotes& e : seenNotes)
                if (e.has == has && (!has || e.pat == pat)) return e.rev;
            if (seenNotes.size() >= kSeenMax) seenNotes.erase(seenNotes.begin());
            seenNotes.push_back({ has, pat, ++patternRev });
            return patternRev;
        }
        uint32_t drumRev(bool has, const DrumPattern& pat)
        {
            for (const SeenDrums& e : seenDrums)
                if (e.has == has && (!has || samePattern(e.pat, pat))) return e.rev;
            if (seenDrums.size() >= kSeenMax) seenDrums.erase(seenDrums.begin());
            seenDrums.push_back({ has, pat, ++patternRev });
            return patternRev;
        }
        double curveDrive = std::nan("");
        std::shared_ptr<const std::vector<float>> curve;
        // Stereo: once panned (pan / pan1..6 != 0 in any graph), the module stays stereo while it lives, so
        // turning the knob back to 0 glides home instead of stepping to the mono path.
        bool panned = false;
        std::shared_ptr<PanState> panState;
    };
    std::unordered_map<std::string, uint32_t> idToHandle;
    std::unordered_map<uint32_t, std::string> handleNames;
    std::unordered_map<std::string, Live> live;
    std::unordered_set<std::string> panHint; // ids panned in the root or any scene of the set being compiled
    uint32_t nextHandle = 2;
    std::shared_ptr<const dsp::ConvolverIR> padIR; // pad `space` impulse at padIRsr (shared by all pads)
    double padIRsr = 0;
    const std::shared_ptr<const dsp::ConvolverIR>& padSpaceIR(double rate)
    {
        if (!padIR || padIRsr != rate)
        {
            padIR = makePadSpaceIR(rate);
            padIRsr = rate;
        }
        return padIR;
    }

    // Reverb impulse responses (makeImpulse(size, 0.5), cached per size at 0.1 s steps like the TS irCache).
    static constexpr int kReverbMono = 0, kReverbL = 1, kReverbR = 2;
    static void reverbIRKey(char (&key)[64], double size, double rate, int ch)
    {
        static constexpr const char* kSuffix[3] = { "", ":L", ":R" };
        std::snprintf(key, sizeof key, "%.1f:%g%s", size, rate, kSuffix[ch]);
    }
    static std::shared_ptr<const dsp::ConvolverIR> reverbIR(double rate, double size, int ch)
    {
        return makeSpaceIR(rate, size, 0.5, 0x5EB3u, ch - 1); // channel -1 = mono downmix, 0 / 1 = IR0 / IR1
    }
    std::unordered_map<std::string, std::shared_ptr<const dsp::ConvolverIR>> reverbIRs;
    std::shared_ptr<dsp::ConvolverState> reverbConv(Live& lv, double size, double rate, int ch = kReverbMono)
    {
        auto& convs = lv.reverbConvs[ch];
        if (!std::isfinite(size)) return convs.empty() ? nullptr : convs.back();
        size = std::clamp(size, 0.01, 30.0); // bound the IR memory; the knob range is 0.3-10 s
        char key[64];
        reverbIRKey(key, size, rate, ch);
        if (!convs.empty() && lv.reverbKey[ch] == key) return convs.back();
        auto& ir = reverbIRs[key];
        if (!ir)
        {
            if (reverbIRs.size() > 24)
            {
                reverbIRs.clear();
                ir = nullptr;
            }
            ir = reverbIR(rate, size, ch);
        }
        // drop convolvers nobody but this list references (none is in use by a graph or the audio thread)
        std::erase_if(convs, [](const auto& c) { return c.use_count() == 1; });
        auto conv = std::make_shared<dsp::ConvolverState>();
        conv->setIR(ir);
        convs.push_back(conv);
        lv.reverbKey[ch] = key;
        lv.reverbSize[ch] = size;
        lv.reverbRate[ch] = rate;
        return conv;
    }

    std::shared_ptr<const std::vector<float>> masterCurve; // shaperCurve(drive * 0.5, soft) of masterCurveDrive
    double masterCurveDrive = 0;

    // ---------------- shared ----------------
    std::atomic<CompiledGraph*> pending { nullptr };
    SpscRing<CompiledGraph*, 64> retire;
    SpscRing<Control, 256> controls;
    SpscRing<ActivityOut, 4096> activityRing;
    std::atomic<uint64_t> dropped { 0 };
    std::atomic<uint64_t> droppedNotes { 0 };

    std::atomic<int> voiceCount { 0 }; // active drum/bass/lead/pad voices of the current graph (published per process())
    std::atomic<uint64_t> tSeq { 0 };
    std::atomic<bool> tPlaying { false };
    std::atomic<int64_t> tStep { 0 }, tBar { 0 }, tSongBar { -1 };
    std::atomic<double> tStart { 0 }, tNextBar { 0 }, tNow { 0 };
    std::atomic<float> mRms { 0 }, mPeak { 0 };
    std::atomic<float> mRmsL { 0 }, mRmsR { 0 }, mPeakL { 0 }, mPeakR { 0 };

    // ---------------- audio thread ----------------
    CompiledGraph* current = nullptr;     // the scene graph being played (the root or one of its scenes)
    CompiledGraph* currentRoot = nullptr; // owner of `current`'s whole scene set
    int curScene = 0;
    int64_t lastStep = -1; // last global 16th step handed to stepAt()
    int64_t resumeStep = 0; // step a resumed play() continues from (where the last stop left off)
    Transport transport;
    int64_t lastBar = -1;
    int64_t songOrigin = 0;
    TimeGrid grid;
    double sr = 48000;
    int64_t frame = 0;
    double chunkNow = 0;
    uint64_t engineSeed = 0;
    bool masterInit = false;
    bool pendingPlay = false; // play() arrived before the first graph
    double masterGain = 1, monitorGain = 1, monitorTarget = 1;
    NoteRouter router;
    PendingNote pendingNotes[kMaxPendingNotes];
    int pendingCount = 0;
    HeldGate heldGates[kMaxHeldGates]; // in time order
    int heldCount = 0;
    float freeGain = 0; // level of the free-running sources: 1 while playing
    float freeRamp[kChunk];
    double meterSumSqL = 0, meterSumSqR = 0;
    float meterPeakL = 0, meterPeakR = 0;
    int meterCount = 0;
    float mixL[kChunk] {}, mixR[kChunk] {};
    MasterBusState masterBus;
    std::vector<float> preMono; // pre-monitor mono mix of the last process() call (sized by prepare())

    Impl()
    {
        std::random_device rd;
        engineSeed = ((uint64_t) rd() << 32) ^ rd();
    }

    ~Impl()
    {
        delete currentRoot;
        delete pending.exchange(nullptr);
        CompiledGraph* g = nullptr;
        while (retire.pop(g)) delete g;
    }

    double timeOf(int64_t f) const noexcept { return grid.at(f); }
    /** First frame whose time is >= t (where a Web Audio event at t takes effect). */
    int64_t frameOf(double t) const noexcept
    {
        int64_t f = grid.frameBase + (int64_t) std::ceil((t - grid.timeBase) * sr - 1e-6);
        while (grid.at(f) < t) ++f;
        while (grid.at(f - 1) >= t) --f;
        return f;
    }

    // ModuleHost
    void activity(uint32_t handle, double time, float value) noexcept override
    {
        if (!activityRing.push(ActivityOut { handle, time, value })) dropped.fetch_add(1, std::memory_order_relaxed);
    }
    void note(uint32_t handle, double time, uint8_t midi, float vel, float durationSec) noexcept override
    {
        if (pendingCount >= kMaxPendingNotes)
        {
            droppedNotes.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        pendingNotes[pendingCount++] = PendingNote { frameOf(time), NoteOut { handle, 0, midi, vel, durationSec } };
    }
    void emitNote(uint32_t handle, const NoteEvent& ev) noexcept override
    {
        if (current) router.emit(*current, handle, ev, *this);
    }
    void emitNotePort(uint32_t handle, uint8_t srcPort, const NoteEvent& ev) noexcept override
    {
        if (current) router.emit(*current, handle, srcPort, ev, *this);
    }
    double sampleRate() const noexcept override { return sr; }
    double now() const noexcept override { return chunkNow; }

    // ---------------- compile (message thread) ----------------
    uint32_t handleFor(const std::string& id)
    {
        auto it = idToHandle.find(id);
        if (it != idToHandle.end()) return it->second;
        const uint32_t h = nextHandle++;
        idToHandle.emplace(id, h);
        handleNames.emplace(h, id);
        return h;
    }

    /** Per-module params of `ms` into `cm` (handle / type / kind already set; `lv` = its Live, whose caches it reads
     *  and updates). Touches nothing outside `cm` / `lv` (reverbConv may add to the shared IR cache): automation
     *  frames call it on a scratch copy of the Live. */
    void compileModule(const ModuleSnapshot& ms, Live& lv, CompiledModule& cm)
    {
        // Stereo mode (`stereo` select, 'mono' by default and omitted from files): see CompiledModule::stereoMode.
        if (cm.kind == NodeKind::reverb || cm.kind == NodeKind::delay || cm.kind == NodeKind::chorus || cm.kind == NodeKind::flanger
            || cm.kind == NodeKind::compressor || ms.type == ModuleType::tremolo)
            cm.stereoMode = str(ms, "stereo", "mono") == "stereo";
        if (cm.kind == NodeKind::clock)
        {
            const ParamValue* rate = findParam(ms, "rate");
            cm.clock.rate = rate ? toNumber(*rate) : 1.0;
            const ParamValue* run = findParam(ms, "run");
            cm.clock.run = run ? truthy(*run) : true;
            const double every = num(ms, "resetEvery", 0); // select "0" | "1" | "2" | "4" | "8" | "16" | "32"
            cm.clock.resetEvery = every >= 1 && every <= 1e6 ? (int64_t) every : 0;
        }
        else if (cm.kind == NodeKind::drums)
        {
            auto p = std::make_unique<DrumsParams>();
            p->density = num(ms, "density", 0.6);
            p->prob = num(ms, "prob", 0.2);
            p->variation = num(ms, "variation", 0.3);
            p->level = num(ms, "level", 0.85);
            static constexpr const char* kLevelParam[kDrumLanes] = { "kickLevel", "snareLevel", "clapLevel",
                                                                      "hatLevel", "ohhLevel", "percLevel" };
            for (int l = 0; l < kDrumLanes; ++l) p->laneLevel[l] = num(ms, kLevelParam[l], p->laneLevel[l]);
            p->kickTune = num(ms, "kickTune", 50);
            p->kickDecay = num(ms, "kickDecay", 0.45);
            p->kickDrive = num(ms, "kickDrive", 0.2);
            p->snareTone = num(ms, "snareTone", 0.5);
            p->hatDecay = num(ms, "hatDecay", 0.3);
            p->hatTone = num(ms, "hatTone", 0.5);
            p->percTune = num(ms, "percTune", 0.5);
            if (const DrumPattern* dp = std::get_if<DrumPattern>(&ms.pattern); dp && dp->length > 0)
            {
                p->hasPattern = true;
                p->pattern = *dp;
                p->pattern.length = std::min(dp->length, kMaxSteps);
            }
            p->patternRev = lv.drumRev(p->hasPattern, p->pattern);
            if (!(p->kickDrive == lv.curveDrive) || !lv.curve)
            {
                lv.curveDrive = p->kickDrive;
                lv.curve = std::make_shared<const std::vector<float>>(dsp::shaperCurve(p->kickDrive * 0.6, 0));
            }
            p->kickCurve = lv.curve;
            cm.drumsParams = std::move(p);
            cm.drums = lv.drums;
            cm.track = cm.drums.get();
        }
        else if (ms.type == ModuleType::acid) // 303-style mono voice: BassState without sub, played from gate / cv
        {
            auto p = std::make_unique<BassParams>();
            p->wave = oscType(str(ms, "wave", "saw"));
            p->octave = 1 + num(ms, "tune", 0) / 12; // onNote plays the incoming pitch shifted by TUNE (semitones)
            p->sub = num(ms, "sub", 0);              // SUB LVL (none by default)
            p->accent = num(ms, "accent", 0.5);
            p->accDec = num(ms, "accdec", 0);
            p->vcaDec = num(ms, "vcadec", 0);
            p->tracking = num(ms, "tracking", 0);
            p->filterFm = num(ms, "filterfm", 1);
            { // SWEEP / ACC SWP: slow, normal, fast
                auto speed = [&](const char* k) { const std::string v = str(ms, k, "normal"); return v == "slow" ? 2.0 : v == "fast" ? 0.5 : 1.0; };
                p->sweep = speed("fsweep");
                p->accSweep = speed("accsweep");
            }
            p->muffler = std::clamp((int) num(ms, "muffler", 0), 0, 2);
            p->softAtk = flag(ms, "softatk");
            p->cutoff = num(ms, "cutoff", 500);
            p->res = num(ms, "res", 8);
            p->envAmt = num(ms, "envAmt", 0.6);
            p->decay = num(ms, "decay", 0.25);
            p->drive = num(ms, "drive", 0.4);
            p->glide = num(ms, "glide", 0.06);
            p->level = num(ms, "level", 0.75);
            p->patternRev = lv.noteRev(false, p->pattern);
            if (!(p->drive == lv.curveDrive) || !lv.curve)
            {
                lv.curveDrive = p->drive;
                lv.curve = std::make_shared<const std::vector<float>>(dsp::shaperCurve(p->drive, 0));
            }
            p->curve = lv.curve;
            cm.bassParams = std::move(p);
            cm.bass = lv.bass;
            cm.track = cm.bass.get(); // adopt / seed / stop / song gate like the bass
        }
        else if (cm.kind == NodeKind::bass)
        {
            auto p = std::make_unique<BassParams>();
            p->wave = oscType(str(ms, "wave", "saw"));
            p->density = num(ms, "density", 0.6);
            p->prob = num(ms, "prob", 0.15);
            p->variation = num(ms, "variation", 0.2);
            p->octave = num(ms, "octave", 1);
            p->sub = num(ms, "sub", 0.4);
            p->cutoff = num(ms, "cutoff", 600);
            p->res = num(ms, "res", 4);
            p->envAmt = num(ms, "envAmt", 0.5);
            p->decay = num(ms, "decay", 0.2);
            p->drive = num(ms, "drive", 0.3);
            p->glide = num(ms, "glide", 0.04);
            p->level = num(ms, "level", 0.8);
            const NotePattern* np = std::get_if<NotePattern>(&ms.pattern);
            if (np && np->length > 0) p->pattern = StepPattern::from(*np);
            const bool has = p->pattern.length > 0;
            p->patternRev = lv.noteRev(has, p->pattern);
            if (!(p->drive == lv.curveDrive) || !lv.curve)
            {
                lv.curveDrive = p->drive;
                lv.curve = std::make_shared<const std::vector<float>>(dsp::shaperCurve(p->drive, 0));
            }
            p->curve = lv.curve;
            cm.bassParams = std::move(p);
            cm.bass = lv.bass;
            cm.track = cm.bass.get();
        }
        else if (cm.kind == NodeKind::lead)
        {
            auto p = std::make_unique<LeadParams>();
            const std::string mode = str(ms, "mode", "melody");
            p->mode = mode == "arp" ? LeadParams::Mode::arp : mode == "stab" ? LeadParams::Mode::stab : LeadParams::Mode::melody;
            const std::string dir = str(ms, "arpDir", "up");
            p->arpDir = dir == "down" ? LeadParams::ArpDir::down
                        : dir == "updown" ? LeadParams::ArpDir::updown
                        : dir == "random" ? LeadParams::ArpDir::random
                                          : LeadParams::ArpDir::up;
            p->wave = oscType(str(ms, "wave", "saw"));
            const std::string w2 = str(ms, "wave2", "square");
            p->hasWave2 = w2 != "none";
            p->wave2 = oscType(w2);
            p->density = num(ms, "density", 0.5);
            p->prob = num(ms, "prob", 0.2);
            p->variation = num(ms, "variation", 0.25);
            p->octave = num(ms, "octave", 4);
            p->detune = num(ms, "detune", 8);
            p->attack = num(ms, "attack", 0.005);
            p->decay = num(ms, "decay", 0.25);
            p->sustain = num(ms, "sustain", 0.4);
            p->release = num(ms, "release", 0.2);
            p->cutoff = num(ms, "cutoff", 2400);
            p->res = num(ms, "res", 3);
            p->envAmt = num(ms, "envAmt", 0.4);
            p->modRate = num(ms, "modRate", 4);
            p->modDepth = num(ms, "modDepth", 0.1);
            p->modPitch = str(ms, "modDest", "cutoff") == "pitch";
            p->fmAmt = num(ms, "fmAmt", 0);
            p->fmRatio = num(ms, "fmRatio", 2);
            p->level = num(ms, "level", 0.55);
            const NotePattern* np = std::get_if<NotePattern>(&ms.pattern);
            if (np && np->length > 0) p->pattern = StepPattern::from(*np);
            const bool has = p->pattern.length > 0;
            p->patternRev = lv.noteRev(has, p->pattern);
            cm.leadParams = std::move(p);
            cm.lead = lv.lead;
            cm.track = cm.lead.get();
        }
        else if (cm.kind == NodeKind::pad)
        {
            auto p = std::make_unique<PadParams>();
            const std::string mv = str(ms, "movement", "sustain");
            p->movement = mv == "pulse" ? PadParams::Movement::pulse
                          : mv == "stab" ? PadParams::Movement::stab
                          : mv == "swell" ? PadParams::Movement::swell
                                          : PadParams::Movement::sustain;
            const std::string vc = str(ms, "voicing", "seventh");
            p->size = vc == "triad" ? 3 : vc == "ninth" ? 5 : 4; // SIZES[voicing] ?? 4
            p->wave = oscType(str(ms, "wave", "saw"));
            p->octave = num(ms, "octave", 3);
            p->detune = num(ms, "detune", 12);
            p->attack = num(ms, "attack", 0.8);
            p->release = num(ms, "release", 1.5);
            p->cutoff = num(ms, "cutoff", 1400);
            p->res = num(ms, "res", 1);
            p->chorus = num(ms, "chorus", 0.5);
            p->space = num(ms, "space", 0.5);
            p->level = num(ms, "level", 0.45);
            cm.padParams = std::move(p);
            cm.pad = lv.pad;
            cm.track = cm.pad.get();
        }
        else if (ms.type == ModuleType::sequencer)
        {
            auto p = std::make_unique<SequencerParams>();
            p->drums = str(ms, "mode", "melodic") == "drums";
            p->density = num(ms, "density", 0.55);
            p->prob = num(ms, "prob", 0.25);
            p->evolve = num(ms, "evolve", 0.3);
            p->octave = num(ms, "octave", 3);
            p->gate = num(ms, "gate", 0.6);
            const NotePattern* np = std::get_if<NotePattern>(&ms.pattern);
            if (np && np->length > 0) p->pattern = StepPattern::from(*np);
            const bool has = p->pattern.length > 0;
            p->patternRev = lv.noteRev(has, p->pattern);
            cm.seqParams = std::move(p);
            cm.seq = lv.seq;
        }
        else if (cm.kind == NodeKind::lfo)
        {
            auto p = std::make_unique<LfoParams>();
            p->shape = LfoParams::shapeOf(str(ms, "shape", "sine").c_str());
            const ParamValue* rate = findParam(ms, "rate");
            p->rate = rate ? toNumber(*rate) : 4.0; // Number(rate): NaN for a bogus string
            p->depth = num(ms, "depth", 0.4);
            cm.lfoParams = std::move(p);
            cm.lfo = lv.lfo;
        }
        else if (cm.kind == NodeKind::delay)
        {
            auto p = std::make_unique<DelayParams>();
            const ParamValue* time = findParam(ms, "time");
            p->time = time ? toNumber(*time) : 0.75; // Number(time): NaN for a bogus string
            p->feedback = num(ms, "feedback", 0.45);
            p->tone = num(ms, "tone", 3500);
            const ParamValue* ping = findParam(ms, "pingpong");
            p->pingpong = ping ? truthy(*ping) : true;
            p->mix = num(ms, "mix", 0.3);
            p->drive = num(ms, "tapedrive", 0);
            p->wow = num(ms, "wow", 0);
            cm.delayParams = std::move(p);
            cm.delay = lv.delay;
        }
        else if (cm.kind == NodeKind::chorus)
        {
            auto p = std::make_unique<ChorusParams>();
            p->rate = num(ms, "rate", 0.8);
            p->depth = num(ms, "depth", 0.5);
            p->mix = num(ms, "mix", 0.5);
            cm.chorusParams = std::move(p);
            cm.chorus = lv.chorus;
        }
        else if (cm.kind == NodeKind::flanger)
        {
            auto p = std::make_unique<FlangerParams>();
            p->rate = num(ms, "rate", 0.3);
            p->depth = num(ms, "depth", 0.5);
            p->feedback = num(ms, "feedback", 0.6);
            p->mix = num(ms, "mix", 0.5);
            cm.flangerParams = std::move(p);
            cm.flanger = lv.flanger;
        }
        else if (cm.kind == NodeKind::filter) // moduleSpecs defaults: lowpass 4000 / 2, highpass 200 / 1
        {
            const bool hp = ms.type == ModuleType::highpass;
            cm.filterParams = std::make_unique<FilterParams>(
                FilterParams { hp, num(ms, "cutoff", hp ? 200.0 : 4000.0), num(ms, "res", hp ? 1.0 : 2.0), false, num(ms, "cvamt", 1) });
            cm.filter = lv.filter;
        }
        else if (cm.kind == NodeKind::distortion)
        {
            auto p = std::make_unique<DistortionParams>();
            p->mode = DistortionParams::modeOf(str(ms, "mode", "soft"));
            p->drive = num(ms, "drive", 0.4);
            p->tone = num(ms, "tone", 5000);
            p->mix = num(ms, "mix", 0.7);
            p->level = num(ms, "level", 0.7);
            p->bias = num(ms, "bias", 0);
            p->shape = num(ms, "dshape", 0);
            p->split = flag(ms, "split");
            p->upper = num(ms, "upper", 1);
            p->lower = num(ms, "lower", 1);
            p->bits = num(ms, "bits", 16);
            { // SR fully right (48 kHz) is off
                const double srk = num(ms, "srate", 48000);
                p->srHz = srk >= 48000 ? 0 : std::max(100.0, srk);
            }
            p->rez = num(ms, "rez", 1);
            p->drop = num(ms, "drop", 0);
            p->agc = flag(ms, "agc");
            const std::array<double, 7> key { p->drive, (double) p->mode, p->bias, p->shape, p->split ? 1.0 : 0.0, p->upper, p->lower };
            if (key != lv.curveKey || !lv.curve)
            {
                lv.curveKey = key;
                lv.curveDrive = p->drive;
                lv.curve = std::make_shared<const std::vector<float>>(DistortionParams::distCurve(*p));
                lv.curveAgc = DistortionParams::agcOf(*lv.curve);
            }
            p->agcGain = lv.curveAgc;
            p->curve = lv.curve;
            cm.distortionParams = std::move(p);
            cm.distortion = lv.distortion;
        }
        else if (cm.kind == NodeKind::tone)
        {
            auto p = std::make_unique<ToneParams>();
            switch (ms.type)
            {
                case ModuleType::noise:
                {
                    p->kind = ToneKind::noise;
                    const std::string colour = str(ms, "colour", "white");
                    p->a = colour == "pink" ? 1 : colour == "brown" ? 2 : 0;
                    p->b = num(ms, "tone", 12000);
                    p->c = num(ms, "level", 0.5);
                    break;
                }
                case ModuleType::osc:
                    p->kind = ToneKind::osc;
                    p->wave = oscType(str(ms, "wave", "sine"));
                    p->a = num(ms, "freq", 110);
                    p->b = num(ms, "fine", 0);
                    p->c = num(ms, "level", 0.5);
                    break;
                default:
                {
                    p->kind = ToneKind::drone;
                    p->wave = oscType(str(ms, "wave", "saw"));
                    const std::string iv = str(ms, "interval", "root");
                    p->a = iv == "fifth" ? 7 : iv == "octave" ? 12 : iv == "third" ? 3 : 0;
                    p->b = num(ms, "octave", 0);
                    p->c = num(ms, "detune", 8);
                    p->d = num(ms, "cutoff", 900);
                    p->e = num(ms, "level", 0.5);
                    break;
                }
            }
            cm.toneParams = std::move(p);
            cm.tone = lv.tone;
        }
        else if (cm.kind == NodeKind::extra)
        {
            auto p = std::make_unique<ExtraParams>();
            switch (ms.type)
            {
                case ModuleType::fold:
                    p->kind = ExtraKind::fold;
                    p->a = num(ms, "drive", 3);
                    p->b = num(ms, "mix", 0.7);
                    p->c = num(ms, "symm", 0);
                    p->d = flag(ms, "analog") ? 1 : 0;
                    break;
                case ModuleType::eq:
                    p->kind = ExtraKind::eq;
                    p->a = num(ms, "low", 0);
                    p->b = num(ms, "mid", 0);
                    p->c = num(ms, "freq", 1000);
                    p->d = num(ms, "high", 0);
                    { // LOW CUT fully left and HIGH CUT fully right are off
                        const double lc = num(ms, "lowcut", 20), hc = num(ms, "highcut", 20000);
                        p->lowCut = lc <= 20 ? 0 : lc;
                        p->highCut = hc >= 20000 ? 0 : hc;
                    }
                    p->midQ = num(ms, "q", 0.9);
                    p->lowHz = num(ms, "lowfreq", 140);
                    p->highHz = num(ms, "highfreq", 6500);
                    break;
                case ModuleType::duck:
                {
                    p->kind = ExtraKind::duck;
                    p->a = num(ms, "depth", 0.8);
                    p->b = num(ms, "release", 0.25);
                    const ParamValue* every = findParam(ms, "every");
                    const double ev = every ? toNumber(*every) : 1.0;
                    p->c = std::isfinite(ev) ? ev : 1.0;
                    p->d = num(ms, "shape", 0.5);
                    p->thresh = num(ms, "thresh", -20);
                    break;
                }
                case ModuleType::ringmod:
                    p->kind = ExtraKind::ringmod;
                    p->a = num(ms, "freq", 200);
                    p->b = num(ms, "mix", 0.5);
                    break;
                case ModuleType::transient:
                    p->kind = ExtraKind::transient;
                    p->a = num(ms, "attack", 0.5);
                    p->b = num(ms, "sustain", 0);
                    p->speed = num(ms, "speed", 0.06);
                    p->outDb = num(ms, "outdb", 0);
                    break;
                default:
                    p->kind = ExtraKind::tremolo;
                    p->a = num(ms, "rate", 5);
                    p->b = num(ms, "depth", 0.5);
                    break;
            }
            cm.extraParams = std::move(p);
            cm.extra = lv.extra;
        }
        else if (cm.kind == NodeKind::bitcrusher)
        {
            cm.bitcrusherParams = std::make_unique<BitcrusherParams>(
                BitcrusherParams { num(ms, "bits", 8), num(ms, "rate", 4), num(ms, "mix", 0.5),
                                   num(ms, "ratehz", 48000) >= 48000 ? 0 : std::max(100.0, num(ms, "ratehz", 48000)), num(ms, "cdrive", 0), num(ms, "cvamt", 1) });
            cm.bitcrusher = lv.bitcrusher;
        }
        else if (cm.kind == NodeKind::compressor)
        {
            cm.compressorParams = std::make_unique<CompressorParams>(CompressorParams {
                num(ms, "threshold", -18), num(ms, "ratio", 4), num(ms, "attack", 0.01), num(ms, "release", 0.2),
                num(ms, "makeup", 4), num(ms, "knee", 6), num(ms, "cmix", 1) });
            cm.compressor = lv.compressor;
        }
        else if (cm.kind == NodeKind::reverb)
        {
            auto p = std::make_unique<ReverbParams>();
            p->size = num(ms, "size", 3);
            p->damp = num(ms, "damp", 0.4);
            p->predelay = num(ms, "predelay", 0.02);
            p->mix = num(ms, "mix", 0.35);
            if (cm.stereoMode)
            {
                p->conv = reverbConv(lv, p->size, sr, kReverbL);
                p->convR = reverbConv(lv, p->size, sr, kReverbR);
            }
            else p->conv = reverbConv(lv, p->size, sr);
            cm.reverbParams = std::move(p);
            cm.reverb = lv.reverb;
        }
        else if (cm.kind == NodeKind::width)
        {
            cm.widthParams = std::make_unique<WidthParams>(
                WidthParams { num(ms, "width", 1), num(ms, "bassHz", 120), num(ms, "haas", 0) });
            cm.width = lv.width;
        }
        else if (cm.kind == NodeKind::strip)
        {
            auto p = std::make_unique<StripParams>();
            const auto in = [&](const char* key, double def, double lo, double hi) { return std::clamp(finiteOr(num(ms, key, def), def), lo, hi); };
            p->gain = in("gain", 1, 0, 8), p->pan = panClamp(num(ms, "pan", 0));
            p->lowcut = in("lowcut", StripParams::kNoCut, StripParams::kNoCut, 2000);
            p->low = in("low", 0, -24, 24), p->mid = in("mid", 0, -24, 24), p->high = in("high", 0, -24, 24);
            p->midfreq = in("midfreq", 1000, 40, 16000), p->comp = in("comp", 0, 0, 1), p->sens = in("sens", 1, 0.01, 100);
            p->fade = flag(ms, "fade");
            if (p->pan != 0 || panHint.count(ms.id)) lv.panned = true;
            cm.stripParams = std::move(p);
            cm.strip = lv.strip;
        }
        else if (cm.kind == NodeKind::vco)
        {
            auto p = std::make_unique<VcoParams>();
            const std::string w = str(ms, "wave", "saw");
            p->wave = w == "sine" ? VcoParams::Wave::sine : w == "triangle" ? VcoParams::Wave::triangle : w == "square" ? VcoParams::Wave::square : VcoParams::Wave::saw;
            p->coarse = num(ms, "coarse", 0);
            p->fine = num(ms, "fine", 0);
            p->pw = num(ms, "pw", 0.5);
            p->glide = num(ms, "glide", 0);
            p->level = num(ms, "level", 0.6);
            p->fm = num(ms, "fm", 1);
            p->age = num(ms, "age", 0);
            p->linFm = flag(ms, "linfm");
            cm.vcoParams = std::move(p);
            cm.vco = lv.vco;
        }
        else if (cm.kind == NodeKind::adsr)
        {
            cm.adsrParams = std::make_unique<AdsrParams>(AdsrParams { num(ms, "attack", 0.01), num(ms, "decay", 0.2), num(ms, "sustain", 0.6), num(ms, "release", 0.3), num(ms, "depth", 1), flag(ms, "long") });
            cm.adsr = lv.adsr;
        }
        else if (cm.kind == NodeKind::euclid)
        {
            cm.euclidParams = std::make_unique<EuclidParams>(EuclidParams { (int) std::lround(num(ms, "steps", 8)), (int) std::lround(num(ms, "pulses", 3)),
                                                                            (int) std::lround(num(ms, "rotate", 0)), num(ms, "prob", 1) });
            cm.euclid = lv.euclid;
        }
        else if (cm.kind == NodeKind::randgen)
        {
            const ParamValue* q = findParam(ms, "quant");
            cm.randomParams = std::make_unique<RandomParams>(RandomParams { num(ms, "change", 0.2), num(ms, "range", 0.5), num(ms, "gatePct", 0.7),
                                                                            num(ms, "octave", 3), (int) std::lround(num(ms, "length", 16)),
                                                                            !(q && std::holds_alternative<bool>(*q) && !std::get<bool>(*q)) });
            cm.rand = lv.rand;
        }
        else if (cm.kind == NodeKind::acidseq)
        {
            auto p = std::make_unique<AcidSeqParams>();
            p->length = (int) std::lround(num(ms, "length", 16));
            p->transpose = (int) std::lround(num(ms, "transpose", 0));
            p->octave = num(ms, "octave", 2);
            if (const NotePattern* np = std::get_if<NotePattern>(&ms.pattern))
            {
                p->count = (int) std::min<size_t>(np->steps.size(), kMaxSteps);
                for (int i = 0; i < p->count; ++i) p->steps[i] = np->steps[(size_t) i];
            }
            cm.acidseqParams = std::move(p);
            cm.acidseq = lv.acidseq;
        }
        else if (cm.kind == NodeKind::chordarp)
        {
            auto p = std::make_unique<ChordArpParams>();
            const std::string ty = str(ms, "chordType", "triad");
            p->type = ty == "seventh" ? ChordArpParams::Type::seventh : ty == "ninth" ? ChordArpParams::Type::ninth : ty == "sus" ? ChordArpParams::Type::sus
                      : ty == "power" ? ChordArpParams::Type::power : ChordArpParams::Type::triad;
            p->arpLen = (int) std::lround(num(ms, "arpLen", 8));
            p->every = (int) std::lround(num(ms, "every", 1));
            p->oct = (int) std::lround(num(ms, "oct", 0));
            p->gate = num(ms, "gate", 0.5);
            if (const DrumPattern* dp = std::get_if<DrumPattern>(&ms.pattern)) p->grid = *dp, p->hasGrid = true;
            cm.chordarpParams = std::move(p);
            cm.chordarp = lv.chordarp;
        }
        else if (cm.kind == NodeKind::chanceseq)
        {
            auto p = std::make_unique<ChanceSeqParams>();
            p->loop = num(ms, "loop", 0.5);
            p->length = (int) std::lround(num(ms, "length", 8));
            p->tbias = num(ms, "tbias", 0.5);
            p->spread = num(ms, "xspread", 0.5);
            p->xbias = num(ms, "xbias", 0.5);
            p->jitter = num(ms, "jitter", 0);
            const std::string sc = str(ms, "chanceScale", "patch");
            p->scale = sc == "patch" ? -1 : sc == "chromatic" ? -2 : -1;
            for (int i = 0; i < (int) std::size(kScales); ++i)
                if (sc == kScales[i].id) p->scale = i;
            cm.chanceParams = std::move(p);
            cm.chance = lv.chance;
        }
        else if (cm.kind == NodeKind::randmem)
        {
            auto p = std::make_unique<RandMemParams>();
            auto pick = [&](const char* id, std::initializer_list<const char*> opts, int def) {
                const std::string v = str(ms, id, "");
                int i = 0;
                for (const char* o : opts)
                {
                    if (v == o) return i;
                    ++i;
                }
                return def;
            };
            p->rate = pick("rmrate", { "s16", "s8", "s4", "s2", "bar" }, 1);
            p->tbias = num(ms, "tbias", 0.5);
            p->jitter = num(ms, "jitter", 0);
            p->tmode = (uint8_t) pick("tmode", { "coin", "cluster", "drums", "indep", "divider", "three", "markov" }, 0);
            p->trange = (uint8_t) pick("trange", { "quarter", "same", "x4" }, 1);
            p->memory = num(ms, "memory", 0.35);
            p->length = (int) std::lround(num(ms, "length", 8));
            p->spread = num(ms, "xspread", 0.5);
            p->xbias = num(ms, "xbias", 0.5);
            p->steps = num(ms, "rsteps", 1);
            p->xrange = (uint8_t) pick("xrange", { "2v", "5v", "pm5" }, 0);
            p->scale = pick("rscale", { "patch", "major", "minor", "pent", "pelog", "raga1", "raga2" }, 0) - 1; // -1 = the patch scale
            p->xmode = (uint8_t) pick("xmode", { "same", "mid", "tilt" }, 0);
            p->gwidth = num(ms, "gwidth", 0.5);
            cm.randmemParams = std::move(p);
            cm.randmem = lv.randmem;
        }
        else if (cm.kind == NodeKind::harmony)
        {
            auto p = std::make_unique<HarmonyModParams>();
            const std::string kv = str(ms, "hkey", "patch");
            p->key = kv == "patch" ? -1 : std::clamp((int) std::lround(num(ms, "hkey", 0)), 0, 11);
            const std::string sv = str(ms, "hscale", "patch");
            static constexpr std::pair<const char*, const char*> kHScales[] = { { "minor", "minor" }, { "phrygian", "phrygian" }, { "dorian", "dorian" }, { "major", "major" }, { "harmmin", "harmonicMinor" } };
            for (const auto& [id, scaleId] : kHScales)
                if (sv == id)
                    for (int i = 0; i < (int) std::size(kScales); ++i)
                        if (std::string_view(kScales[i].id) == scaleId) p->scale = i;
            p->bars = std::clamp((int) std::lround(num(ms, "hbars", 2)), 1, 8);
            p->len = std::clamp((int) std::lround(num(ms, "hlen", 4)), 1, 8);
            p->push = std::clamp((int) std::lround(num(ms, "hpush", 0)), 0, 4);
            static constexpr int kHDef[8] = { 0, 5, 2, 6, 0, 5, 2, 6 };
            for (int i = 0; i < 8; ++i) p->deg[i] = std::clamp((int) std::lround(num(ms, "hd" + std::to_string(i + 1), kHDef[i])), 0, 6);
            const std::string cv = str(ms, "hcolor", "seventh");
            p->color = cv == "triad" ? 1 : cv == "ninth" ? 2 : cv == "sus4" ? 3 : cv == "add2" ? 4 : cv == "eleventh" ? 5 : 0;
            const ParamValue* lp = findParam(ms, "hlead");
            p->lead = !lp || truthy(*lp);
            const std::string bv = str(ms, "hbassin", "off");
            p->bassIn = bv.size() == 1 && bv[0] >= '1' && bv[0] <= '4' ? bv[0] - '1' : -1;
            cm.hmodParams = std::move(p);
            cm.hmod = lv.hmod;
        }
        else if (cm.kind == NodeKind::multiseq)
        {
            auto p = std::make_unique<MultiSeqParams>();
            auto whole = [&](const std::string& id, int def, int lo, int hi) { return std::clamp((int) std::lround(num(ms, id, def)), lo, hi); };
            auto pick = [&](const std::string& id, std::initializer_list<const char*> opts) { // index of the option, 0 when absent
                const std::string v = str(ms, id, "");
                int i = 0;
                for (const char* o : opts)
                {
                    if (v == o) return i;
                    ++i;
                }
                return 0;
            };
            p->mroot = whole("mroot", 0, -6, 6);
            const std::string sv = str(ms, "mscale", "patch");
            for (int i = 0; i < (int) std::size(kScales); ++i)
                if (sv == kScales[i].id) p->scale = i;
            for (int k = 0; k < MultiSeqParams::kTracks; ++k)
            {
                MultiSeqTrack& t = p->track[k];
                const std::string x { (char) ('a' + k), '_' };
                t.mode = (uint8_t) pick(x + "mode", { "notes", "arp", "follow" });
                t.src = (uint8_t) pick(x + "src", { "chord", "a", "b", "c", "d" });
                t.type = (uint8_t) pick(x + "type", { "triad", "seventh", "ninth", "sus", "power" });
                t.div = whole(x + "div", 1, 1, 128);
                t.len = whole(x + "len", 16, 1, MultiSeqParams::kSteps);
                t.oct = whole(x + "oct", 0, -2, 2);
                t.ahead = whole(x + "ahead", 0, 0, 4);
                t.seed = whole(x + "seed", 0, 0, 99);
                t.gateLen = std::clamp(num(ms, x + "gatelen", 0.5), 0.05, 1.0);
                t.chance = std::clamp(num(ms, x + "chance", 1), 0.0, 1.0);
                t.swing = std::clamp(num(ms, x + "swing", 0), 0.0, 1.0);
                t.human = std::clamp(num(ms, x + "human", 0), 0.0, 1.0);
                t.evolve = std::clamp(num(ms, x + "evolve", 0), 0.0, 1.0);
            }
            if (const NotePattern* np = std::get_if<NotePattern>(&ms.pattern))
            {
                p->setSteps(np->steps.data(), (int) std::min<size_t>(np->steps.size(), kMaxSteps));
            }
            cm.multiseqParams = std::move(p);
            cm.multiseq = lv.multiseq;
        }
        else if (cm.kind == NodeKind::resonator)
        {
            cm.resoParams = std::make_unique<ResonatorParams>(ResonatorParams { num(ms, "freq", 220), num(ms, "structure", 0.3), num(ms, "decay", 1.5), num(ms, "bright", 0.5), num(ms, "level", 0.6) });
            cm.reso = lv.reso;
        }
        else if (cm.kind == NodeKind::fracture)
        {
            const std::string sf = str(ms, "surface", "clicks");
            static constexpr const char* kSurf[8] = { "clicks", "sticks", "pingpong", "claps", "snaps", "metal", "wood", "glass" };
            int si = 0;
            for (int i = 0; i < 8; ++i)
                if (sf == kSurf[i]) si = i;
            auto fp = std::make_unique<FractureParams>();
            fp->surface = si;
            fp->tail = std::clamp((int) num(ms, "tail", 0), 0, 2);
            fp->punch = std::clamp((int) num(ms, "fpunch", 0), 0, 2);
            fp->spread = num(ms, "fspread", 0.5);
            fp->decay = num(ms, "decay", 0.5);
            fp->freq = num(ms, "freq", 1500);
            fp->density = num(ms, "density", 0.5);
            fp->level = num(ms, "level", 0.6);
            fp->inf = flag(ms, "inf");
            fp->reverb = num(ms, "reverb", 0);
            cm.fractureParams = std::move(fp);
            cm.fracture = lv.fracture;
        }
        else if (cm.kind == NodeKind::rawvcf)
        {
            cm.rawvcfParams = std::make_unique<RawVcfParams>(RawVcfParams { num(ms, "freq", 1000), num(ms, "res", 0.3), num(ms, "drive", 0.2), num(ms, "cvamt", 1),
                                                                            str(ms, "mode", "lp") == "bp", flag(ms, "analog") });
            cm.rawvcf = lv.rawvcf;
        }
        else if (cm.kind == NodeKind::lpg)
        {
            const std::string md = str(ms, "mode", "both");
            cm.lpgParams = std::make_unique<LpgParams>(LpgParams { num(ms, "resp", 0.4), num(ms, "offset", 0), md == "vca" ? 0 : md == "lp" ? 1 : 2, flag(ms, "analog") });
            cm.lpg = lv.lpg;
        }
        else if (cm.kind == NodeKind::multifold)
        {
            cm.multifoldParams = std::make_unique<MultiFoldParams>(MultiFoldParams { num(ms, "folda", 2), num(ms, "foldb", 2), num(ms, "symm", 0), num(ms, "cvamt", 1), flag(ms, "analog") });
            cm.multifold = lv.multifold;
        }
        else if (cm.kind == NodeKind::plug || cm.kind == NodeKind::plugmod)
        {
            const PlugDef& d = *plugDef(ms.type);
            auto pp = std::make_unique<PlugParams>();
            for (int i = 0; i < d.count; ++i)
            {
                const PlugParamDef& k = d.params[i];
                double v = k.def;
                if (k.options) // a select: the index of its value
                {
                    const std::string is = str(ms, k.id, "");
                    std::string_view rest = k.options;
                    for (int n = 0; !rest.empty(); ++n)
                    {
                        const size_t cut = rest.find('|');
                        if (rest.substr(0, cut) == is) v = n;
                        rest = cut == std::string_view::npos ? std::string_view {} : rest.substr(cut + 1);
                    }
                }
                else if (const ParamValue* q = findParam(ms, k.id); q && std::holds_alternative<bool>(*q)) v = std::get<bool>(*q) ? 1 : 0;
                else v = num(ms, k.id, k.def);
                pp->v[(size_t) i] = (float) v;
            }
            if (ms.type == ModuleType::robottalk)
                if (const std::string said = str(ms, "sounds", ""); !said.empty())
                    if (SpokenText t = readSpeech(said); t.words > 0) pp->text = std::make_shared<const SpokenText>(t);
            cm.plugParams = std::move(pp);
            cm.plug = lv.plug;
        }
        else if (cm.kind == NodeKind::carve)
        {
            auto cp = std::make_unique<CarveParams>();
            cp->attack = num(ms, "attack", 0.005);
            cp->hold = num(ms, "hold", 0);
            cp->decay = num(ms, "decay", 0.3);
            cp->thresh = num(ms, "thresh", 0);
            cp->cutoff = num(ms, "cutoff", 800);
            cp->res = num(ms, "res", 0.3);
            cp->envAmt = num(ms, "envAmt", 4);
            cp->levelDb = num(ms, "leveldb", 0);
            cp->drive = num(ms, "drive", 0);
            cp->vca = num(ms, "vca", 1);
            const std::string f = str(ms, "filter", "lp");
            cp->filter = f == "bp" ? 1 : f == "hp" ? 2 : 0;
            cp->gate = flag(ms, "gate");
            cm.carveParams = std::move(cp);
            cm.carve = lv.carve;
        }
        else if (cm.kind == NodeKind::dualfilter)
        {
            auto shapeOf = [&](const char* k) { const std::string v = str(ms, k, "lp"); return v == "bp" ? 1 : v == "hp" ? 2 : v == "notch" ? 3 : 0; };
            static constexpr const char* kWaves[7] = { "sine", "tri", "sawup", "sawdown", "square", "sh", "env" };
            const std::string w = str(ms, "wave", "sine");
            int wi = 0;
            for (int i = 0; i < 7; ++i)
                if (w == kWaves[i]) wi = i;
            auto dp = std::make_unique<DualFilterParams>();
            dp->freq1 = num(ms, "freq1", 800), dp->res1 = num(ms, "res1", 0.3), dp->freq2 = num(ms, "freq2", 2400), dp->res2 = num(ms, "res2", 0.3);
            dp->mod = num(ms, "mod", 0), dp->rate = num(ms, "rate", 1), dp->drive = num(ms, "drive", 0), dp->mix = num(ms, "mix", 1);
            dp->shape1 = shapeOf("shape1"), dp->shape2 = shapeOf("shape2"), dp->wave = wi;
            dp->par = flag(ms, "par"), dp->pole1 = flag(ms, "pole1"), dp->pole2 = flag(ms, "pole2"), dp->link = flag(ms, "link"), dp->sync = flag(ms, "sync");
            dp->analog = flag(ms, "analog");
            cm.dualParams = std::move(dp);
            cm.dual = lv.dual;
        }
        else if (cm.kind == NodeKind::morphfilter)
        {
            static constexpr const char* kFrames[8] = { "au", "io", "phaser", "comb", "sweep", "talkbox", "metal", "dub" };
            const std::string f = str(ms, "frame", "au");
            int fi = 0;
            for (int i = 0; i < 8; ++i)
                if (f == kFrames[i]) fi = i;
            cm.morphParams = std::make_unique<MorphFilterParams>(MorphFilterParams { num(ms, "morph", 0), num(ms, "mfreq", 0), num(ms, "emph", 0.5),
                                                                                      num(ms, "drive", 0), num(ms, "mix", 1), fi });
            cm.morph = lv.morph;
        }
        else if (cm.kind == NodeKind::morphxy)
        {
            cm.xyParams = std::make_unique<MorphXYParams>(MorphXYParams { num(ms, "x", 0.5), num(ms, "y", 0.5), num(ms, "xyfreq", 0), num(ms, "emph", 0.5),
                                                                           num(ms, "drive", 0), num(ms, "spread", 0), num(ms, "mix", 1), num(ms, "xamt", 1),
                                                                           num(ms, "yamt", 1), std::clamp((int) num(ms, "set", 0), 0, 7) });
            cm.xy = lv.xy;
        }
        else if (cm.kind == NodeKind::sieve)
        {
            const std::string md = str(ms, "mode", "notch");
            cm.sieveParams = std::make_unique<SieveParams>(SieveParams { num(ms, "freq", 400), num(ms, "spacing", 0.5), num(ms, "smorph", 0), num(ms, "swidth", 0.3),
                                                                          num(ms, "depth", 1), num(ms, "fdbk", 0), num(ms, "mix", 1), num(ms, "rate", 0.2),
                                                                          num(ms, "ssweep", 0), num(ms, "spread", 0), (int) num(ms, "count", 6),
                                                                          md == "peak" ? 1 : md == "phaser" ? 2 : 0 });
            cm.sieve = lv.sieve;
        }
        else if (cm.kind == NodeKind::stepseq)
        {
            auto p = std::make_unique<StepSeqParams>();
            p->simple = ms.type == ModuleType::seq16;
            p->length = (int) std::lround(num(ms, "length", 16));
            p->gateLen = num(ms, "gatelen", 0.5), p->human = num(ms, "human", 0), p->chance = num(ms, "chance", 1);
            p->swing = num(ms, "sswing", 0), p->nudge = num(ms, "nudge", 0), p->push = num(ms, "push", 0), p->octave = num(ms, "octave", 3);
            if (const NotePattern* np = std::get_if<NotePattern>(&ms.pattern))
            {
                p->count = (int) std::min<size_t>(np->steps.size(), kMaxSteps);
                for (int i = 0; i < p->count; ++i) p->steps[i] = np->steps[(size_t) i];
            }
            cm.stepParams = std::move(p);
            cm.step = lv.step;
        }
        else if (cm.kind == NodeKind::sliderseq)
        {
            auto p = std::make_unique<SliderSeqParams>();
            for (int i = 0; i < 8; ++i)
            {
                p->slider[i] = num(ms, "s" + std::to_string(i + 1), p->slider[i]);
                const ParamValue* g = findParam(ms, "g" + std::to_string(i + 1));
                p->gate[i] = g ? truthy(*g) : true;
            }
            p->oct = (int) num(ms, "range", 1), p->length = (int) std::lround(num(ms, "length", 8)), p->octave = num(ms, "octave", 3);
            const std::string o = str(ms, "order", "fwd");
            p->order = o == "rnd" ? 1 : o == "pen" ? 2 : 0;
            cm.sliderParams = std::move(p);
            cm.slider = lv.slider;
        }
        else if (cm.kind == NodeKind::metroseq)
        {
            auto p = std::make_unique<MetroSeqParams>();
            for (int i = 0; i < 8; ++i)
            {
                const std::string k = std::to_string(i + 1);
                p->pitch[i] = num(ms, "p" + k, 0);
                p->pulses[i] = (int) std::lround(num(ms, "pl" + k, 1));
                const std::string md = str(ms, "md" + k, "hold");
                p->mode[i] = md == "repeat" ? 1 : md == "single" ? 2 : md == "rest" ? 3 : 0;
                p->slide[i] = flag(ms, "sl" + k), p->skip[i] = flag(ms, "sk" + k);
            }
            p->stages = (int) std::lround(num(ms, "stages", 8)), p->gateLen = num(ms, "gatelen", 0.5), p->octave = num(ms, "octave", 3);
            cm.metroParams = std::move(p);
            cm.metro = lv.metro;
        }
        else if (cm.kind == NodeKind::quantizer)
        {
            static constexpr const char* kScl[9] = { "chromatic", "major", "minor", "dorian", "phrygian", "minpent", "majpent", "harmmin", "blues" };
            const std::string sc = str(ms, "qscale", "chromatic");
            int si = 0;
            for (int i = 0; i < 9; ++i)
                if (sc == kScl[i]) si = i;
            cm.quantParams = std::make_unique<QuantizerParams>(QuantizerParams { si, (int) std::lround(num(ms, "root", 0)), (int) std::lround(num(ms, "oct", 0)), false });
            cm.quant = lv.quant;
        }
        else if (cm.kind == NodeKind::coin)
        {
            cm.coinParams = std::make_unique<CoinParams>(CoinParams { num(ms, "prob", 0.5) });
            cm.coin = lv.coin;
        }
        else if (cm.kind == NodeKind::twindrum)
        {
            static constexpr const char* kModes[6] = { "bd", "sd", "hh", "fm", "env", "lfo" };
            auto p = std::make_unique<TwinDrumParams>();
            for (int c = 0; c < 2; ++c)
            {
                const std::string ch = c ? "b" : "a";
                const std::string md = str(ms, "mode" + ch, c ? "sd" : "bd");
                for (int i = 0; i < 6; ++i)
                    if (md == kModes[i]) p->mode[c] = i;
                for (int k = 0; k < 4; ++k) p->k[c][k] = num(ms, ch + std::to_string(k + 1), p->k[c][k]);
            }
            cm.twinParams = std::move(p);
            cm.twin = lv.twin;
        }
        else if (cm.kind == NodeKind::xmod)
        {
            cm.xmodParams = std::make_unique<XModParams>(XModParams { num(ms, "algo", 0), num(ms, "timbre", 0.5), num(ms, "lvl1", 0.5), num(ms, "lvl2", 0.5),
                                                                       num(ms, "freq", 220), std::clamp((int) num(ms, "osc", 0), 0, 3) });
            cm.xmod = lv.xmod;
        }
        else if (cm.kind == NodeKind::perc4)
        {
            cm.perc4Params = std::make_unique<Perc4Params>(Perc4Params { num(ms, "tune", 120), num(ms, "pspread", 0.5), num(ms, "fm", 0.4), num(ms, "fdbk", 0.2),
                                                                         num(ms, "bend", -0.3), num(ms, "decay", 0.4), num(ms, "noise", 0.2), num(ms, "level", 0.7),
                                                                         (int) std::lround(num(ms, "vari", 0)) });
            cm.perc4 = lv.perc4;
        }
        else if (cm.kind == NodeKind::vca)
            cm.vcaParams = std::make_unique<VcaParams>(VcaParams { num(ms, "level", 1), flag(ms, "exp") });
        else if (cm.kind == NodeKind::synthdrum)
        {
            auto p = std::make_unique<SynthDrumParams>();
            p->level = num(ms, "level", 0.8);
            switch (ms.type)
            {
                case ModuleType::hardkick:
                    *p = { SynthDrumKind::hardkick, MetalMode::closed, num(ms, "pitch", 48), num(ms, "punch", 0.6), num(ms, "ptime", 0.03), num(ms, "decay", 0.6),
                           num(ms, "dist", 0.6), num(ms, "tailAt", 0.02), num(ms, "tailTone", 900), num(ms, "clip", 0.3), num(ms, "level", 0.85) };
                    break;
                case ModuleType::deepkick:
                    *p = { SynthDrumKind::deepkick, MetalMode::closed, num(ms, "tune", 44), num(ms, "sweep", 0.5), num(ms, "pdecay", 0.06), num(ms, "decay", 0.8),
                           num(ms, "click", 0.3), num(ms, "drive", 0.15), 0, 0, num(ms, "level", 0.9) };
                    break;
                case ModuleType::asnare:
                    *p = { SynthDrumKind::asnare, MetalMode::closed, num(ms, "tune", 190), num(ms, "decay", 0.22), num(ms, "snappy", 0.6), num(ms, "tone", 0.5),
                           num(ms, "drop", 0.3), 0, 0, 0, num(ms, "level", 0.6) };
                    break;
                case ModuleType::aclap:
                    *p = { SynthDrumKind::aclap, MetalMode::closed, num(ms, "tone", 0.5), num(ms, "decay", 0.25), num(ms, "spread", 0.5), num(ms, "body", 0.6),
                           0, 0, 0, 0, num(ms, "level", 0.55) };
                    break;
                case ModuleType::metal:
                {
                    const std::string mode = str(ms, "metalMode", "closed");
                    const MetalMode mm = mode == "open" ? MetalMode::open : mode == "ride" ? MetalMode::ride : mode == "crash" ? MetalMode::crash : MetalMode::closed;
                    *p = { SynthDrumKind::metal, mm, num(ms, "tune", 0.5), num(ms, "decay", 0.4), num(ms, "tone", 0.6), num(ms, "grit", 0.3), 0, 0, 0, 0, num(ms, "level", 0.45) };
                    break;
                }
                default:
                    *p = { SynthDrumKind::fmdrum, MetalMode::closed, num(ms, "pitch", 120), num(ms, "fm", 0.4), num(ms, "modRatio", 1.4), num(ms, "decay", 0.35),
                           num(ms, "snap", 0.4), num(ms, "drive", 0.1), 0, 0, num(ms, "level", 0.5) };
                    break;
            }
            cm.sdrumParams = std::move(p);
            cm.sdrum = lv.sdrum;
        }
        else if (cm.kind == NodeKind::drumseq)
        {
            auto p = std::make_unique<DrumSeqParams>();
            p->density = num(ms, "density", 0.6);
            p->prob = num(ms, "prob", 0.2);
            p->variation = num(ms, "variation", 0.3);
            if (const DrumPattern* dp = std::get_if<DrumPattern>(&ms.pattern); dp && dp->length > 0)
            {
                p->hasPattern = true;
                p->pattern = *dp;
                p->pattern.length = std::min(dp->length, kMaxSteps);
            }
            p->patternRev = lv.drumRev(p->hasPattern, p->pattern);
            cm.drumseqParams = std::move(p);
            cm.drumseq = lv.drumseq;
        }
        else if (cm.kind == NodeKind::drumvoice)
        {
            // One lane of a DrumsState; the module's knobs map onto the drum machine's per-lane params.
            auto p = std::make_unique<DrumsParams>();
            p->level = 1;
            int lane = kPerc;
            switch (ms.type)
            {
                case ModuleType::kick:
                    lane = kKick;
                    p->kickTune = num(ms, "tune", 50);
                    p->kickDecay = num(ms, "decay", 0.45);
                    p->kickDrive = num(ms, "drive", 0.2);
                    p->kickSweep = 1 + 10 * num(ms, "sweep", 0.5);
                    p->kickPTime = num(ms, "ptime", 0.11);
                    p->kickClick = 0.7 * num(ms, "click", 0.5);
                    { // TONE: 150 Hz .. 25 kHz low-pass, fully right = off
                        const double tone = num(ms, "ktone", 1);
                        p->kickToneHz = tone >= 0.999 ? 0 : 150 * std::pow(2.0, tone * 7.4);
                    }
                    break;
                case ModuleType::snare:
                    lane = kSnare;
                    p->snareTone = num(ms, "tone", 0.5);
                    break;
                case ModuleType::clap: lane = kClap; break;
                case ModuleType::hat:
                    lane = str(ms, "mode", "closed") == "open" ? kOhh : kChh;
                    p->hatDecay = num(ms, "decay", 0.3);
                    p->hatTone = num(ms, "tone", 0.5);
                    p->hatTune = num(ms, "tune", 1);
                    p->hatNoise = num(ms, "noise", 0.5);
                    break;
                default:
                    lane = kPerc;
                    p->percTune = num(ms, "tune", 0.5);
                    break;
            }
            p->laneLevel[lane] = num(ms, "level", p->laneLevel[lane]);
            if (lane == kKick)
            {
                if (!(p->kickDrive == lv.curveDrive) || !lv.curve)
                {
                    lv.curveDrive = p->kickDrive;
                    lv.curve = std::make_shared<const std::vector<float>>(dsp::shaperCurve(p->kickDrive * 0.6, 0));
                }
                p->kickCurve = lv.curve;
            }
            cm.voiceParams = std::move(p);
            cm.voice = lv.drums;
            cm.voiceLane = lane;
        }
        else if (cm.kind == NodeKind::mixer)
        {
            auto p = std::make_unique<MixerParams>();
            static constexpr const char* kLevel[kMixerInputs] = { "level1", "level2", "level3", "level4", "level5", "level6", "level7", "level8", "level9", "level10", "level11", "level12", "level13", "level14", "level15", "level16" };
            p->pairs = cm.type == ModuleType::stereomix;
            p->used = cm.type == ModuleType::mix16 ? 16 : cm.type == ModuleType::mix8 || p->pairs ? 8 : 6;
            for (int k = 0; k < p->used; ++k) p->level[k] = num(ms, kLevel[p->pairs ? k / 2 : k], 0.8);
            p->master = num(ms, "master", 0.8);
            for (int k = 0; k < p->used; ++k)
            {
                p->pan[k] = panClamp(num(ms, kMixerPan[p->pairs ? k / 2 : k], 0));
                if (p->pan[k] != 0) lv.panned = true;
            }
            if (panHint.count(ms.id) || p->pairs) lv.panned = true; // (Stereo Mix has two sides whatever is in it)
            cm.mixerParams = std::move(p);
            cm.mixer = lv.mixer;
        }
        if (isPanSource(cm.kind))
        {
            cm.panPos = panClamp(num(ms, "pan", 0));
            if (cm.panPos != 0 || panHint.count(ms.id)) lv.panned = true;
            if (lv.panned)
            {
                if (!lv.panState) lv.panState = std::make_shared<PanState>();
                cm.pan = lv.panState;
            }
        }
        else if (cm.kind != NodeKind::mixer && cm.kind != NodeKind::output && cm.kind != NodeKind::bypass)
        {   // an effect may carry a pan through (decided once the inputs are known, below); its smoothing lives here
            if (!lv.panState) lv.panState = std::make_shared<PanState>();
            cm.carryPan = lv.panState;
        }
        // the mixer has no PanState (its pan gains live in MixerState); `panned` marks it stereo below
        if ((cm.kind == NodeKind::mixer || cm.kind == NodeKind::strip) && lv.panned) cm.stereoOut = true;
    }

    // ---------------- knob automation (message thread) ----------------
    static constexpr int64_t kAutoMaxSlots = 16384; // per module: coarser slots (2, 4, ... 16ths) beyond this
    static constexpr size_t kAutoMaxFrames = 1024;  // distinct frames per module: coarser slots beyond this
    static constexpr size_t kAutoMaxSetFrames = 8192; // ... and per scene set, scene variants included (1.7 KB module + its bundle, up to 3.3 KB for drums: <= ~40 MB)
    static constexpr double kAutoCurveQuantum = 0.005; // params that rebuild a shaper curve snap to this grid

    /** Params whose value builds an 8 KB waveshaper curve per distinct value: quantized so a long ramp shares curves. */
    static bool curveParam(const CompiledModule& m, std::string_view key) noexcept
    {
        if (m.kind == NodeKind::drums) return key == "kickDrive";
        if (m.kind == NodeKind::bass) return key == "drive"; // bass and acid
        if (m.kind == NodeKind::distortion) return key == "drive" || key == "bias" || key == "dshape" || key == "upper" || key == "lower";
        if (m.kind == NodeKind::drumvoice) return m.type == ModuleType::kick && key == "drive";
        return false;
    }

    /** Params state the cable pass writes onto a compiled module (and pattern revisions): a frame compiled from the
     *  snapshot alone must carry the base's. Keep in sync with the cable loop in compile(). */
    static void copyCableFlags(const CompiledModule& base, CompiledModule& f) noexcept
    {
        if (base.plugParams && f.plugParams) f.plugParams->patched = base.plugParams->patched;
        if (base.filterParams && f.filterParams) f.filterParams->bands = base.filterParams->bands;
        if (base.randmemParams && f.randmemParams)
        {
            f.randmemParams->tclkPatched = base.randmemParams->tclkPatched;
            f.randmemParams->xclkPatched = base.randmemParams->xclkPatched;
        }
        if (base.hmodParams && f.hmodParams) f.hmodParams->clkPatched = base.hmodParams->clkPatched;
        if (base.multiseqParams && f.multiseqParams)
        {
            f.multiseqParams->transPatched = base.multiseqParams->transPatched;
            f.multiseqParams->chordPatched = base.multiseqParams->chordPatched;
        }
        if (base.quantParams && f.quantParams) f.quantParams->trigCabled = base.quantParams->trigCabled;
        if (base.extraParams && f.extraParams) f.extraParams->duckEvents = base.extraParams->duckEvents;
        if (base.bassParams && f.bassParams)
        {
            f.bassParams->noteConnected = base.bassParams->noteConnected;
            f.bassParams->patternRev = base.bassParams->patternRev;
        }
        if (base.leadParams && f.leadParams)
        {
            f.leadParams->noteConnected = base.leadParams->noteConnected;
            f.leadParams->patternRev = base.leadParams->patternRev;
        }
        if (base.padParams && f.padParams) f.padParams->noteConnected = base.padParams->noteConnected;
        if (base.vcoParams && f.vcoParams) f.vcoParams->noteConnected = base.vcoParams->noteConnected;
        if (base.drumsParams && f.drumsParams) f.drumsParams->patternRev = base.drumsParams->patternRev;
        if (base.seqParams && f.seqParams) f.seqParams->patternRev = base.seqParams->patternRev;
        if (base.drumseqParams && f.drumseqParams) f.drumseqParams->patternRev = base.drumseqParams->patternRev;
    }

    // stats of the last compileSet (tests / perf)
    size_t autoFrameCount = 0, autoSlotCount = 0, autoSharedTracks = 0, autoKeptTracks = 0;

    /** Frames kept from one compileSet to the next: a turned knob compiles its own module again, not hundreds of frames of all the others.
     *  Only the pointer is taken over. The audio thread puts the base params back (restoreAutomation) before it leaves a graph for the next,
     *  so what it lends out of shared frames is always whole; the message thread never looks into them. */
    struct KeptFrames
    {
        ModuleSnapshot module;
        std::vector<AutoLaneSnapshot> lanes;
        uint32_t handle = 0, patternRev = 0;
        bool panned = false;
        size_t cap = 0;
        std::shared_ptr<AutoFrames> f;
    };
    std::vector<KeptFrames> keptFrames, nextFrames; // of the last set / of the one being compiled
    // what every frame may depend on besides its module: another value drops them all
    struct { std::vector<CableSnapshot> cables; std::vector<std::pair<std::string, ModuleType>> modules; double sr = 0, bpm = 0; int64_t total = 0; } keptFor;
    bool keepFrames = true; // (off in the test that compares)

    /** Modules whose knobs are read while they render and nowhere else. (The others take them when a step is planned, for its notes.) */
    static bool readsLate(NodeKind k) noexcept
    {
        switch (k)
        {
            case NodeKind::strip: case NodeKind::plug: case NodeKind::mixer: case NodeKind::vca: case NodeKind::tone: case NodeKind::vco: case NodeKind::extra:
            case NodeKind::rawvcf: case NodeKind::lpg: case NodeKind::multifold: case NodeKind::carve: case NodeKind::dualfilter: case NodeKind::morphfilter:
            case NodeKind::morphxy: case NodeKind::sieve: case NodeKind::xmod: case NodeKind::resonator: return true;
            default: return false;
        }
    }

    static uint32_t patternRevOf(const CompiledModule& m) noexcept
    {
        if (m.bassParams) return m.bassParams->patternRev;
        if (m.leadParams) return m.leadParams->patternRev;
        if (m.drumsParams) return m.drumsParams->patternRev;
        if (m.seqParams) return m.seqParams->patternRev;
        if (m.drumseqParams) return m.drumseqParams->patternRev;
        return 0;
    }

    /**
     * Automation frames of graph `g` (compiled from `s`; `snaps[i]` = snapshot of module i). Runs after the cable pass
     * so frames can take the base's cable flags. `share` (scene graphs): the root graph, whose frames a module that is
     * not one of `variantIds` reuses. Builds every frame on a scratch copy of the module's Live (caches untouched).
     */
    void buildAutomation(CompiledGraph& g, const PatchSnapshot& s, const std::unordered_map<std::string, int>& index,
                         const std::vector<const ModuleSnapshot*>& snaps, const CompiledGraph* share,
                         const std::unordered_set<std::string>* variantIds)
    {
        if (!g.songActive() || s.song.automation.empty()) return;
        // lanes per module (first lane per param wins), in lane order
        std::vector<std::pair<int, std::vector<const AutoLaneSnapshot*>>> groups;
        for (const AutoLaneSnapshot& lane : s.song.automation)
        {
            if (lane.points.empty()) continue;
            const auto it = index.find(lane.module);
            if (it == index.end()) continue;
            const CompiledModule& m = g.modules[(size_t) it->second];
            if (!automatable(m.type, lane.param) || m.kind == NodeKind::silent) continue;
            // numeric knobs only: a select / toggle stored as a string / bool would read a number as its default
            if (const ParamValue* pv = findParam(*snaps[(size_t) it->second], lane.param); pv && !std::holds_alternative<double>(*pv)) continue;
            if (std::any_of(lane.points.begin(), lane.points.end(), [](const AutoPointSnapshot& p) { return !std::isfinite(p.step) || !std::isfinite(p.v); }))
                continue;
            auto gi = std::find_if(groups.begin(), groups.end(), [&](const auto& e) { return e.first == it->second; });
            if (gi == groups.end())
            {
                groups.emplace_back(it->second, std::vector<const AutoLaneSnapshot*> {});
                gi = std::prev(groups.end());
            }
            if (std::none_of(gi->second.begin(), gi->second.end(), [&](const AutoLaneSnapshot* l) { return l->param == lane.param; }))
                gi->second.push_back(&lane);
        }
        const int64_t total = (int64_t) g.songTotal * 16;
        for (auto& [idx, lanes] : groups)
        {
            CompiledModule& base = g.modules[(size_t) idx];
            const ModuleSnapshot& ms = *snaps[(size_t) idx];
            AutoTrack t;
            t.module = idx;
            t.late = readsLate(base.kind);
            if (share && variantIds && !variantIds->count(ms.id))
            {
                for (const AutoTrack& o : share->automation)
                    if (o.module == idx && share->modules[(size_t) o.module].handle == base.handle) t.f = o.f;
                if (t.f)
                {
                    ++autoSharedTracks;
                    g.automation.push_back(std::move(t));
                    continue;
                }
            }
            // value tuple per slot; coarser slots until the distinct tuples fit kAutoMaxFrames
            const size_t L = lanes.size();
            std::vector<char> quant(L);
            for (size_t j = 0; j < L; ++j) quant[j] = curveParam(base, lanes[j]->param);
            // frames left in the set's budget (scene variants build their own): coarser slots when short
            if (autoFrameCount >= kAutoMaxSetFrames) continue;
            const size_t cap = std::min(kAutoMaxFrames, kAutoMaxSetFrames - autoFrameCount);
            KeptFrames kept;
            kept.module = ms;
            for (const AutoLaneSnapshot* l : lanes) kept.lanes.push_back(*l);
            kept.handle = base.handle;
            kept.patternRev = patternRevOf(base);
            kept.panned = live[ms.id].panned;
            kept.cap = cap;
            const bool keep = keepFrames && base.kind != NodeKind::reverb; // (a reverb's frames hold rooms from a cache of their own)
            if (keep)
            {
                const auto same = [&](const KeptFrames& k) {
                    return k.handle == kept.handle && k.patternRev == kept.patternRev && k.panned == kept.panned && k.cap == cap && k.module == kept.module && k.lanes == kept.lanes;
                };
                const auto old = std::find_if(keptFrames.begin(), keptFrames.end(), same);
                if (old != keptFrames.end())
                {
                    t.f = kept.f = old->f;
                    nextFrames.push_back(std::move(kept));
                    autoFrameCount += t.f->frames.size();
                    autoSlotCount += t.f->slot.size();
                    ++autoKeptTracks;
                    g.automation.push_back(std::move(t));
                    continue;
                }
            }
            int stride = 1;
            while (total / stride > kAutoMaxSlots) stride *= 2;
            std::map<std::vector<double>, uint16_t> distinct;
            std::vector<uint16_t> slot;
            for (;;)
            {
                const int64_t nSlots = (total + stride - 1) / stride;
                distinct.clear();
                slot.assign((size_t) nSlots, 0);
                std::vector<double> key(L);
                bool fits = true;
                for (int64_t k = 0; k < nSlots && fits; ++k)
                {
                    for (size_t j = 0; j < L; ++j)
                    {
                        double v = automationValueAt(lanes[j]->points, (double) (k * stride));
                        if (quant[j]) v = std::round(v / kAutoCurveQuantum) * kAutoCurveQuantum;
                        key[j] = v;
                    }
                    auto [it, fresh] = distinct.try_emplace(key, (uint16_t) distinct.size());
                    slot[(size_t) k] = it->second;
                    fits = distinct.size() <= cap;
                }
                if (fits || stride >= total) break; // (a single slot always fits)
                stride *= 2;
            }
            // compile each distinct tuple: the snapshot with the lane params overwritten, on a scratch Live
            Live scratch = live[ms.id];
            ModuleSnapshot work = ms;
            std::vector<size_t> at(L);
            for (size_t j = 0; j < L; ++j)
            {
                auto pi = std::find_if(work.params.begin(), work.params.end(), [&](const auto& p) { return p.first == lanes[j]->param; });
                if (pi == work.params.end())
                {
                    work.params.emplace_back(lanes[j]->param, ParamValue { 0.0 });
                    pi = std::prev(work.params.end());
                }
                at[j] = (size_t) (pi - work.params.begin());
            }
            auto f = std::make_shared<AutoFrames>();
            f->stride = stride;
            f->slot = std::move(slot);
            f->frames.resize(distinct.size());
            for (const auto& [key, id] : distinct)
            {
                for (size_t j = 0; j < L; ++j) work.params[at[j]].second = key[j];
                auto fm = std::make_unique<CompiledModule>();
                fm->handle = base.handle;
                fm->type = base.type;
                fm->kind = base.kind;
                compileModule(work, scratch, *fm);
                copyCableFlags(base, *fm);
                f->frames[id] = std::move(fm);
            }
            autoFrameCount += f->frames.size();
            autoSlotCount += f->slot.size();
            t.f = std::move(f);
            if (keep)
            {
                kept.f = t.f;
                nextFrames.push_back(std::move(kept));
            }
            g.automation.push_back(std::move(t));
        }
    }

    std::map<int, std::shared_ptr<const std::vector<float>>> masterCurves; // of an automated DRIVE, by its step of kAutoCurveQuantum (at most 201)

    /** The master's settings along the song. */
    void buildMasterFrames(CompiledGraph& g, const PatchSnapshot& s)
    {
        if (!g.songActive()) return;
        const char* const names[] = { "volume", "lowcut", "highcut", "drive", "glue" };
        const double lo[] = { 0, 10, 1000, 0, 0 }, hi[] = { 1, 400, 20000, 1, 1 };
        const AutoLaneSnapshot* lanes[5] = {};
        bool any = false;
        for (const AutoLaneSnapshot& l : s.song.automation)
            if (l.module == "strip:master" && !l.points.empty()
                && std::all_of(l.points.begin(), l.points.end(), [](const AutoPointSnapshot& p) { return std::isfinite(p.step) && std::isfinite(p.v); }))
                for (int k = 0; k < 5; ++k)
                    if (l.param == names[k] && !lanes[k]) lanes[k] = &l, any = true;
        if (!any) return;
        const double base[] = { g.masterVolume, g.master.lowcut, g.master.highcut, g.master.drive, g.master.glue };
        auto f = std::make_unique<MasterFrames>();
        const int64_t total = (int64_t) g.songTotal * 16;
        while (total / f->stride > kAutoMaxSlots) f->stride *= 2;
        std::map<std::array<double, 5>, uint16_t> distinct;
        for (int64_t step = 0; step < total; step += f->stride)
        {
            std::array<double, 5> v;
            for (size_t k = 0; k < 5; ++k) v[k] = lanes[k] ? std::clamp(automationValueAt(lanes[k]->points, (double) step), lo[k], hi[k]) : base[k];
            const int drive = (int) std::lround(v[3] / kAutoCurveQuantum);
            if (lanes[3]) v[3] = drive * kAutoCurveQuantum;
            const auto [it, fresh] = distinct.try_emplace(v, (uint16_t) f->frames.size());
            f->slot.push_back(it->second);
            if (!fresh) continue;
            MasterFrames::Frame m;
            m.volume = v[0];
            m.params.lowcut = v[1], m.params.highcut = v[2], m.params.drive = v[3], m.params.glue = v[4];
            m.params.curve = g.master.curve;
            if (lanes[3])
            {
                auto& c = masterCurves[drive];
                if (!c) c = std::make_shared<const std::vector<float>>(dsp::shaperCurve(v[3] * 0.5, 0));
                m.params.curve = c;
            }
            f->frames.push_back(std::move(m));
        }
        g.masterFrames = std::move(f);
    }

    CompiledGraph* compile(const PatchSnapshot& s, const CompiledGraph* share = nullptr,
                           const std::unordered_set<std::string>* variantIds = nullptr)
    {
        auto g = std::make_unique<CompiledGraph>();
        g->bpm = sanitizeBpm(s.bpm);
        g->swing = finiteOr(s.swing, 0);
        g->groove = finiteOr(s.groove, 0);
        g->masterVolume = finiteOr(s.master.volume, 0.8);
        g->master.lowcut = finiteOr(s.master.lowcut, 25);
        g->master.highcut = finiteOr(s.master.highcut, 18000);
        g->master.drive = finiteOr(s.master.drive, 0.1);
        g->master.glue = finiteOr(s.master.glue, 0.4);
        if (!masterCurve || masterCurveDrive != g->master.drive)
        {
            masterCurve = std::make_shared<const std::vector<float>>(dsp::shaperCurve(g->master.drive * 0.5, 0));
            masterCurveDrive = g->master.drive;
        }
        g->master.curve = masterCurve;
        g->harmony.key = s.key;
        g->harmony.scale = &scaleById(s.scale);
        g->harmony.progression = s.progression;
        g->harmony.barsPerChord = s.barsPerChord;

        std::unordered_map<std::string, int> index;
        std::vector<const ModuleSnapshot*> snaps; // snapshot of module i (taps: none)
        snaps.reserve(s.modules.size());
        g->modules.reserve(s.modules.size());
        for (const ModuleSnapshot& ms : s.modules)
        {
            if (index.count(ms.id)) continue; // duplicate id: first wins
            index.emplace(ms.id, (int) g->modules.size());
            CompiledModule cm;
            cm.handle = handleFor(ms.id);
            cm.type = ms.type;
            cm.kind = kindOf(ms.type);
            Live& lv = live[ms.id];
            if (lv.handle == 0 || lv.type != ms.type)
            {
                lv = Live {};
                lv.handle = cm.handle;
                lv.type = ms.type;
                if (const double sec = ModuleScope::columnSeconds(ms.type); sec > 0)
                {
                    lv.scope = std::make_shared<ModuleScope>(sec);
                    lv.scope->setRate(sr);
                }
                if (ms.type == ModuleType::drums || cm.kind == NodeKind::drumvoice) lv.drums = std::make_shared<DrumsState>(cm.handle);
                if (ms.type == ModuleType::bass || ms.type == ModuleType::acid) lv.bass = std::make_shared<BassState>(cm.handle);
                if (cm.kind == NodeKind::drumseq) lv.drumseq = std::make_shared<DrumSeqState>(cm.handle);
                if (cm.kind == NodeKind::mixer) lv.mixer = std::make_shared<MixerState>(cm.handle);
                if (ms.type == ModuleType::lead) lv.lead = std::make_shared<LeadState>(cm.handle);
                if (ms.type == ModuleType::pad)
                {
                    lv.pad = std::make_shared<PadState>(cm.handle);
                    lv.pad->setSpaceIR(padSpaceIR(sr));
                }
                if (ms.type == ModuleType::sequencer) lv.seq = std::make_shared<SequencerState>(cm.handle);
                if (ms.type == ModuleType::lfo) lv.lfo = std::make_shared<LfoState>(cm.handle);
                if (ms.type == ModuleType::delay) lv.delay = std::make_shared<DelayState>(cm.handle);
                if (ms.type == ModuleType::chorus) lv.chorus = std::make_shared<ChorusState>(cm.handle);
                if (ms.type == ModuleType::flanger) lv.flanger = std::make_shared<FlangerState>(cm.handle);
                if (cm.kind == NodeKind::filter) lv.filter = std::make_shared<FilterState>(cm.handle);
                if (cm.kind == NodeKind::distortion) lv.distortion = std::make_shared<DistortionState>(cm.handle);
                if (cm.kind == NodeKind::bitcrusher) lv.bitcrusher = std::make_shared<BitcrusherState>(cm.handle);
                if (cm.kind == NodeKind::compressor) lv.compressor = std::make_shared<CompressorState>(cm.handle);
                if (cm.kind == NodeKind::reverb) lv.reverb = std::make_shared<ReverbState>(cm.handle);
                if (cm.kind == NodeKind::extra) lv.extra = std::make_shared<ExtraFxState>(cm.handle);
                if (cm.kind == NodeKind::tone) lv.tone = std::make_shared<ToneGenState>(cm.handle);
                if (cm.kind == NodeKind::width) lv.width = std::make_shared<WidthState>(cm.handle);
                if (cm.kind == NodeKind::strip) lv.strip = std::make_shared<StripState>(cm.handle);
                if (cm.kind == NodeKind::synthdrum) lv.sdrum = std::make_shared<SynthDrumState>(cm.handle);
                if (cm.kind == NodeKind::vco) lv.vco = std::make_shared<VcoState>(cm.handle);
                if (cm.kind == NodeKind::adsr) lv.adsr = std::make_shared<AdsrState>(cm.handle);
                if (cm.kind == NodeKind::euclid) lv.euclid = std::make_shared<EuclidState>(cm.handle);
                if (cm.kind == NodeKind::randgen) lv.rand = std::make_shared<RandomState>(cm.handle);
                if (cm.kind == NodeKind::acidseq) lv.acidseq = std::make_shared<AcidSeqState>(cm.handle);
                if (cm.kind == NodeKind::chordarp) lv.chordarp = std::make_shared<ChordArpState>(cm.handle);
                if (cm.kind == NodeKind::chanceseq) lv.chance = std::make_shared<ChanceSeqState>(cm.handle);
                if (cm.kind == NodeKind::perc4) lv.perc4 = std::make_shared<Perc4State>(cm.handle);
                if (cm.kind == NodeKind::resonator) lv.reso = std::make_shared<ResonatorState>(cm.handle);
                if (cm.kind == NodeKind::fracture) lv.fracture = std::make_shared<FractureState>(cm.handle);
                if (cm.kind == NodeKind::rawvcf) lv.rawvcf = std::make_shared<RawVcfState>(cm.handle);
                if (cm.kind == NodeKind::lpg) lv.lpg = std::make_shared<LpgState>(cm.handle);
                if (cm.kind == NodeKind::multifold) lv.multifold = std::make_shared<MultiFoldState>(cm.handle);
                if (cm.kind == NodeKind::carve) lv.carve = std::make_shared<CarveState>(cm.handle);
                if (cm.kind == NodeKind::dualfilter) lv.dual = std::make_shared<DualFilterState>(cm.handle);
                if (cm.kind == NodeKind::morphfilter) lv.morph = std::make_shared<MorphFilterState>(cm.handle);
                if (cm.kind == NodeKind::morphxy) lv.xy = std::make_shared<MorphXYState>(cm.handle);
                if (cm.kind == NodeKind::sieve) lv.sieve = std::make_shared<SieveState>(cm.handle);
                if (cm.kind == NodeKind::xmod) lv.xmod = std::make_shared<XModState>(cm.handle);
                if (cm.kind == NodeKind::stepseq) lv.step = std::make_shared<StepSeqState>(cm.handle);
                if (cm.kind == NodeKind::sliderseq) lv.slider = std::make_shared<SliderSeqState>(cm.handle);
                if (cm.kind == NodeKind::metroseq) lv.metro = std::make_shared<MetroSeqState>(cm.handle);
                if (cm.kind == NodeKind::quantizer) lv.quant = std::make_shared<QuantizerState>(cm.handle);
                if (cm.kind == NodeKind::coin) lv.coin = std::make_shared<CoinState>(cm.handle);
                if (cm.kind == NodeKind::twindrum) lv.twin = std::make_shared<TwinDrumState>(cm.handle);
                if (cm.kind == NodeKind::randmem) lv.randmem = std::make_shared<RandMemState>(cm.handle);
                if (cm.kind == NodeKind::harmony) lv.hmod = std::make_shared<HarmonyModState>(cm.handle);
                if (cm.kind == NodeKind::multiseq) lv.multiseq = std::make_shared<MultiSeqState>(cm.handle);
                if (cm.kind == NodeKind::plug || cm.kind == NodeKind::plugmod) lv.plug = makePlug(ms.type, cm.handle);
            }
            cm.scope = lv.scope;
            compileModule(ms, lv, cm);
            g->modules.push_back(std::move(cm));
            snaps.push_back(&ms);
        }
        // forget modules that left the patch (their state lives on in graphs that still reference it)
        for (auto it = live.begin(); it != live.end();)
            it = index.count(it->first) ? std::next(it) : live.erase(it);

        // extra audio outputs: one tap node per (module, port) that a cable uses, fed by its owner when it renders
        std::map<std::string, int> taps; // "module id \n port" -> tap index
        for (const CableSnapshot& c : s.cables)
        {
            auto ia = index.find(c.from.module);
            if (ia == index.end()) continue;
            const int k = extraAudioOut(g->modules[(size_t) ia->second].type, c.from.port);
            const std::string key = c.from.module + "\n" + c.from.port;
            if (k < 0 || taps.count(key)) continue;
            CompiledModule t;
            t.kind = NodeKind::tap;
            t.type = ModuleType::unknown;
            t.tapOwner = ia->second;
            t.tapPort = (uint8_t) k;
            CompiledModule& owner = g->modules[(size_t) ia->second];
            if (owner.kind == NodeKind::lfo || owner.rand || owner.drumseq || owner.step || owner.randmem || owner.multiseq || owner.kind == NodeKind::plugmod) g->modTaps.push_back((int) g->modules.size()); // filled with the mod sources
            else t.audioInputs = { ia->second }; // (orders the tap after its owner)
            if (owner.filterParams) owner.filterParams->bands = true; // VCF BP / HP: the band-pass and high-pass run beside
            taps[key] = (int) g->modules.size();
            g->modules.push_back(std::move(t));
        }
        // cables
        for (const CableSnapshot& c : s.cables)
        {
            auto ia = index.find(c.from.module), ib = index.find(c.to.module);
            if (ia == index.end() || ib == index.end()) continue;
            CompiledModule& a = g->modules[(size_t) ia->second];
            CompiledModule& b = g->modules[(size_t) ib->second];
            if (!cableIsValid(a.type, c.from.port, b.type, c.to.port)) continue;
            const SignalType st = portDef(a.type, c.from.port, PortDir::out)->type;
            if (st == SignalType::clock)
            {
                // ClockOut = index of the clock's out port; a cable into `rst` resets, anything else clocks.
                const int out = portIndex(a.type, c.from.port);
                const bool toReset = c.to.port == "rst";
                const bool target = b.kind == NodeKind::drums || b.kind == NodeKind::bass || b.kind == NodeKind::lead
                                    || b.kind == NodeKind::pad || b.seq || b.drumseq || b.euclid || b.rand || b.acidseq || b.chordarp || b.chance
                                    || b.step || b.slider || b.metro || b.randmem || b.hmod || b.multiseq || b.plug;
                if (a.kind == NodeKind::clock && target && out >= 0 && out < kClockOuts)
                {
                    const uint8_t input = b.plug ? plugEventPort(b.type, c.to.port) : c.to.port == "xclk" ? 1 : 0;
                    a.clockTargets.push_back(ClockTarget { ib->second, (uint8_t) out, toReset, input });
                    a.clockOutMask |= 1u << out;
                    if (b.plug) b.plugParams->patched |= 1u << input;
                    if (b.randmem) (input ? b.randmemParams->xclkPatched : b.randmemParams->tclkPatched) = true;
                    if (b.hmod && !toReset) b.hmodParams->clkPatched = true;
                }
            }
            else if (st == SignalType::note || st == SignalType::gate)
            {
                // TS bass/lead/pad.onClock return early while their `note` input is cabled: they play the
                // notes routed to them instead (NoteRouting). Drums keep self-sequencing with `trig` cabled.
                const bool acid = b.type == ModuleType::acid;
                uint8_t dst = acid && c.to.port == "gate" ? kNoteDstGate : acid && c.to.port == "cv" ? kNoteDstCv : kNoteDstNote;
                if (b.type == ModuleType::resonator && c.to.port == "trig") dst = kNoteDstStrike;
                if (b.type == ModuleType::perc4 && c.to.port.size() == 5 && c.to.port.rfind("trig", 0) == 0) dst = (uint8_t) (kNoteDstTrig1 + (c.to.port[4] - '1'));
                if (c.to.port == "key") dst = kNoteDstKey;                                   // acid seq / chord arp KEY
                if (c.to.port == "voct" && b.kind != NodeKind::vco) dst = kNoteDstVoct;     // drum voices / perc4 V/OCT
                if (c.to.port == "acc") dst = kNoteDstAcc;                                   // drum voices / fracture / acid ACC
                if (acid && c.to.port == "slide") dst = kNoteDstTrig1;
                if (acid && (c.to.port == "acc" || c.to.port == "slide")) b.marksCabled = true;
                if (c.to.port == "choke") dst = kNoteDstChoke;
                if (b.type == ModuleType::quantizer && c.to.port == "trig") dst = kNoteDstTrig, b.quantParams->trigCabled = true;
                if (b.type == ModuleType::harmony && c.to.port.size() == 4 && c.to.port.rfind("hin", 0) == 0) dst = (uint8_t) (kNoteDstTrig1 + (c.to.port[3] - '1')); // IN 1..4
                if (b.type == ModuleType::twindrum) dst = (uint8_t) (kNoteDstTrig1 + (c.to.port == "trigb" ? 1 : 0));
                if (b.type == ModuleType::duck && b.extraParams) b.extraParams->duckEvents = true; // duck TRIG: a dip per trigger
                if (b.type == ModuleType::multiseq) // TRANS 0, CHORD 1
                {
                    const bool chord = c.to.port == "chord";
                    dst = (uint8_t) (kNoteDstTrig1 + (chord ? 1 : 0));
                    (chord ? b.multiseqParams->chordPatched : b.multiseqParams->transPatched) = true;
                }
                if (b.plug) dst = plugEventPort(b.type, c.to.port), b.plugParams->patched |= 1u << dst;
                a.noteRoutes.push_back(NoteRoute { ib->second, noteSrcPort(a.type, c.from.port), dst });
                if (b.kind == NodeKind::bass && c.to.port == "note") b.bassParams->noteConnected = true;
                if (b.kind == NodeKind::lead && c.to.port == "note") b.leadParams->noteConnected = true;
                if (b.kind == NodeKind::pad && c.to.port == "note") b.padParams->noteConnected = true;
                if (b.kind == NodeKind::vco && c.to.port == "note") b.vcoParams->noteConnected = true;
                if (acid) b.bassParams->noteConnected = true;
                if (acid && dst == kNoteDstGate) b.gateCabled = true;
            }
            else if (st == SignalType::audio)
            {
                const auto tk = taps.find(c.from.module + "\n" + c.from.port);
                const int src = tk == taps.end() ? ia->second : tk->second; // an extra output plays from its tap
                if ((b.type == ModuleType::ringmod && c.to.port == "y") || ((b.type == ModuleType::duck || b.type == ModuleType::compressor) && c.to.port == "sc") || (b.type == ModuleType::noise && c.to.port == "in")
                    || (b.type == ModuleType::multifold && c.to.port == "in2") || ((b.type == ModuleType::morphxy || b.type == ModuleType::sieve) && c.to.port == "inr")
                    || (b.type == ModuleType::xmod && c.to.port == "mod") || (b.plug && c.to.port != "in"))
                { // a second audio input (ringmod Y, duck SC): summed on its own
                    if (std::find(b.sideInputs.begin(), b.sideInputs.end(), src) == b.sideInputs.end()) b.sideInputs.push_back(src);
                    if (b.type == ModuleType::duck && b.extraParams) b.extraParams->duckEvents = true;
                    continue;
                }
                auto& in = b.audioInputs;
                if (std::find(in.begin(), in.end(), src) == in.end()) in.push_back(src);
                if (b.kind == NodeKind::mixer)
                {
                    const int k = portIndex(b.type, c.to.port); // in1..in6 = ports 0..5
                    if (k >= 0 && k < kMixerInputs) b.mixInputs.emplace_back(src, k);
                }
            }
            else if (st == SignalType::mod)
            {
                const auto tk = taps.find(c.from.module + "\n" + c.from.port);
                addModCable(b, tk == taps.end() ? ia->second : tk->second, c.to.port);
            }
        }

        // audio order (Kahn); nodes on cycles are left out and stay silent
        const size_t n = g->modules.size();
        std::vector<int> indeg(n, 0);
        std::vector<std::vector<int>> outs(n);
        for (size_t b = 0; b < n; ++b)
        {
            for (int a : g->modules[b].audioInputs)
            {
                outs[(size_t) a].push_back((int) b);
                ++indeg[b];
            }
            for (int a : g->modules[b].sideInputs)
            {
                outs[(size_t) a].push_back((int) b);
                ++indeg[b];
            }
        }
        std::vector<int> queue;
        for (size_t i = 0; i < n; ++i)
            if (indeg[i] == 0) queue.push_back((int) i);
        for (size_t q = 0; q < queue.size(); ++q)
        {
            const int i = queue[q];
            if (g->modules[(size_t) i].kind != NodeKind::clock && g->modules[(size_t) i].kind != NodeKind::lfo && g->modules[(size_t) i].kind != NodeKind::adsr && g->modules[(size_t) i].kind != NodeKind::plugmod)
                g->audioOrder.push_back(i);
            for (int o : outs[(size_t) i])
                if (--indeg[(size_t) o] == 0) queue.push_back(o);
        }

        for (size_t i = 0; i < n; ++i)
        {
            if (g->modules[i].track) g->tracks.push_back((int) i);
            if (g->modules[i].lfo) g->lfos.push_back((int) i);
            if (g->modules[i].adsr) g->envs.push_back((int) i);
            if (g->modules[i].kind == NodeKind::plugmod) g->plugMods.push_back((int) i);
            if (g->modules[i].randmem)
            {
                g->randmems.push_back((int) i);
                if (!g->modules[i].randmemParams->tclkPatched) g->selfClocked.push_back((int) i);
            }
            if (g->modules[i].hmod && !g->modules[i].hmodParams->clkPatched) g->selfClocked.push_back((int) i);
        }

        // stereo propagation in audio order (sources before their consumers)
        size_t nStereo = 0;
        for (int idx : g->audioOrder)
        {
            CompiledModule& m = g->modules[(size_t) idx];
            bool anyStereo = false;
            uint32_t mask = 0;
            if (m.kind == NodeKind::mixer)
                for (const auto& [src, k] : m.mixInputs)
                    if (g->modules[(size_t) src].stereoOut) mask |= 1u << k;
            for (int in : m.audioInputs) anyStereo |= g->modules[(size_t) in].stereoOut;
            switch (m.kind)
            {
                case NodeKind::drums:
                case NodeKind::drumvoice:
                case NodeKind::bass:
                case NodeKind::lead:
                case NodeKind::pad:
                case NodeKind::synthdrum:
                case NodeKind::vco:
                case NodeKind::perc4:
                case NodeKind::tone: m.stereoOut = m.pan != nullptr; break;
                case NodeKind::mixer:
                    m.mixStereoMask = mask;
                    m.stereoOut = m.stereoOut || mask != 0; // (stereoOut already set when panned)
                    break;
                case NodeKind::output:
                case NodeKind::bypass: m.stereoOut = anyStereo; break;
                case NodeKind::silent: m.stereoOut = false; break;
                case NodeKind::width: m.stereoOut = true; break;
                case NodeKind::strip:
                {   // a strip tells the effects behind it where its sound is, as a panned source does, or they would centre it
                    const CompiledModule* src = m.audioInputs.size() == 1 ? &g->modules[(size_t) m.audioInputs[0]] : nullptr;
                    m.carried = src && src->pan && src->stereoOut;
                    if (m.carried || m.stereoOut) m.pan = m.carryPan;
                    m.panPos = panClamp(m.stripParams->pan + (m.carried ? src->panPos : 0));
                    m.stereoIn = anyStereo;
                    m.stereoOut = m.stereoOut || anyStereo; // (already set when panned)
                    break;
                }
                case NodeKind::tap: m.stereoOut = false; break;
                case NodeKind::plug:
                    m.stereoOut = plugDef(m.type)->stereo;
                    m.foldIn = anyStereo && !m.stereoOut;
                    break;
                case NodeKind::fracture: m.stereoOut = true; break; // (mono: the owner's pan applies to its OUT only)
                case NodeKind::morphxy:
                case NodeKind::sieve: // always stereo out; a stereo input is folded into IN L
                    m.stereoOut = true;
                    m.foldIn = anyStereo;
                    break;
                default: // effects: stereo in stereo mode, else mono (a stereo input is folded)
                    m.stereoIn = anyStereo;
                    m.stereoOut = m.stereoMode;
                    m.foldIn = anyStereo && !m.stereoMode;
                    m.carried = false;
                    if (!m.stereoMode && m.carryPan && m.audioInputs.size() == 1)
                    {
                        const CompiledModule& src = g->modules[(size_t) m.audioInputs[0]];
                        if (src.pan && src.stereoOut)   // a panned source, or an effect that already carries one
                        {
                            m.carried = true;
                            m.stereoOut = true;
                            m.pan = m.carryPan;
                            m.panPos = src.panPos;
                        }
                    }
                    break;
            }
        }
        for (const CompiledModule& m : g->modules) nStereo += m.stereoOut ? 1 : 0;
        {
            std::vector<char> rendered(n, 0);
            for (int idx : g->audioOrder) rendered[(size_t) idx] = 1;
            for (size_t i = 0; i < n; ++i)
                if (g->modules[i].stereoOut && !rendered[i])
                {
                    g->modules[i].stereoOut = false; // on a cycle (or a clock / lfo): never rendered, a silent mono buffer
                    --nStereo;
                }
        }

        g->buffers.assign((n + nStereo) * kChunk, 0.0f);
        size_t rNext = n;
        for (size_t i = 0; i < n; ++i)
        {
            g->modules[i].buf = g->buffers.data() + i * kChunk;
            if (g->modules[i].stereoOut) g->modules[i].bufR = g->buffers.data() + (rNext++) * kChunk;
        }

        // song
        g->songEnabled = s.song.enabled;
        for (const SongPartSnapshot& sp : s.song.parts)
        {
            CompiledSongPart cp;
            cp.bars = std::max(0, sp.bars);
            cp.scene = std::max(0, sp.scene);
            for (const SceneRamp& r : sp.ramp) cp.ramp.emplace_back(std::max(0, r.step), std::max(0, r.scene));
            for (const std::string& id : sp.muted)
            {
                auto it = idToHandle.find(id);
                if (it != idToHandle.end()) cp.muted.push_back(it->second);
            }
            g->songTotal += cp.bars;
            g->parts.push_back(std::move(cp));
        }
        buildAutomation(*g, s, index, snaps, share, variantIds);
        return g.release();
    }

    /** Compile the patch (scene 0) and every scene it lists; the root owns the whole set. */
    CompiledGraph* compileSet(const PatchSnapshot& s)
    {
        // A module panned in any scene is stereo in every graph of the set (switching scenes then glides the pan).
        panHint.clear();
        auto hint = [&](const ModuleSnapshot& m) {
            if (num(m, "pan", 0) != 0) panHint.insert(m.id);
            for (const char* k : kMixerPan)
                if (num(m, k, 0) != 0) panHint.insert(m.id);
        };
        for (const ModuleSnapshot& m : s.modules) hint(m);
        for (const auto& sc : s.scenes)
            for (const ModuleSnapshot& m : sc.modules) hint(m);
        // ... and one whose pan is automated away from the centre (song mode only: lanes play nowhere else)
        if (songActive(s.song))
            for (const AutoLaneSnapshot& lane : s.song.automation)
            {
                const bool pan = lane.param == "pan"
                                 || std::any_of(std::begin(kMixerPan), std::end(kMixerPan), [&](const char* k) { return lane.param == k; });
                if (pan && std::any_of(lane.points.begin(), lane.points.end(), [](const AutoPointSnapshot& p) { return panClamp(p.v) != 0; }))
                    panHint.insert(lane.module);
            }
        autoFrameCount = autoSlotCount = autoSharedTracks = autoKeptTracks = 0;
        int64_t total = 0;
        for (const SongPartSnapshot& part : s.song.parts) total += part.bars;
        // (what is at the other end of a cable counts too: frames carry what their module knows of its cables)
        std::vector<std::pair<std::string, ModuleType>> there;
        for (const ModuleSnapshot& m : s.modules) there.emplace_back(m.id, m.type);
        if (keptFor.sr != sr || keptFor.bpm != s.bpm || keptFor.total != total || !(keptFor.cables == s.cables) || keptFor.modules != there)
        {
            keptFrames.clear();
            keptFor.cables = s.cables;
            keptFor.modules = std::move(there);
            keptFor.sr = sr;
            keptFor.bpm = s.bpm;
            keptFor.total = total;
        }
        nextFrames.clear();
        struct Keep // the frames of this set are the ones the next can take over, however this one ends
        {
            Impl& i;
            ~Keep() { i.keptFrames.swap(i.nextFrames); i.nextFrames.clear(); }
        } keepAfter { *this };
        std::unique_ptr<CompiledGraph> root(compile(s));
        buildMasterFrames(*root, s);
        if (s.scenes.empty()) return root.release();
        constexpr size_t kMaxScenes = 512;
        PatchSnapshot variant = s;
        variant.scenes.clear();
        for (size_t i = 0; i < s.scenes.size() && i < kMaxScenes; ++i)
        {
            variant.modules = s.modules;
            std::unordered_set<std::string> variantIds; // modules this scene swaps (their automation frames are its own)
            for (const ModuleSnapshot& over : s.scenes[i].modules)
                for (ModuleSnapshot& m : variant.modules)
                    if (m.id == over.id && m.type == over.type) m = over, variantIds.insert(m.id);
            root->scenes.emplace_back(compile(variant, root.get(), &variantIds));
        }
        root->sceneTable.push_back(root.get());
        for (auto& sc : root->scenes) root->sceneTable.push_back(sc.get());
        for (auto& sc : root->scenes) sc->sceneTable = root->sceneTable;
        return root.release();
    }

    void collect()
    {
        CompiledGraph* g = nullptr;
        while (retire.pop(g)) delete g;
    }

    // ---------------- audio thread ----------------
    void adoptGraph() noexcept
    {
        if (retire.full()) return; // message thread hasn't collected yet; keep the current graph
        CompiledGraph* g = pending.exchange(nullptr, std::memory_order_acq_rel);
        if (!g) return;
        CompiledGraph* old = currentRoot;
        if (current) restoreAutomation(*current); // the retired set gets its base params back (hygiene)
        currentRoot = g;
        // Song switched on mid-playback: part 1 starts on the next bar that has not been scheduled yet.
        if (transport.playing && !(old && old->songActive()) && g->songActive())
            songOrigin = (transport.globalStep + 15) / 16;
        // Enter the scene the song is in at the last scheduled step (a knob turn must not snap a variation back).
        curScene = transport.playing && lastStep >= 0 ? g->sceneAtStep(lastStep, songOrigin) : 0;
        current = curScene > 0 ? g->sceneTable[(size_t) curScene] : g;
        // ... and its automation at that step (adopted below), so a knob turn mid-song does not play a 16th at base
        if (transport.playing && lastStep >= 0) lendAutomation(*current, lastStep, false), lendAutomation(*current, lateStep, true);
        const double now = timeOf(frame);
        modAdopt(*g, now, engineSeed);
        masterLent = masterFrameAt(transport.playing && lastStep >= 0 ? lateStep : kAutoBase);
        masterBus.adopt(masterNow(), now);
        for (CompiledModule& m : current->modules)
        {
            adoptParams(m, g->bpm, now);
            if (m.seq)
            {
                if (!m.seq->seen)
                {
                    m.seq->seen = true;
                    seedTrack(m);
                }
            }
            if (m.drumseq)
            {
                if (!m.drumseq->seen)
                {
                    m.drumseq->seen = true;
                    seedTrack(m);
                }
            }
            if (m.euclid && !m.euclid->seen)
            {
                m.euclid->seen = true;
                seedTrack(m);
            }
            if (m.chance && !m.chance->seen)
            {
                m.chance->seen = true;
                seedTrack(m);
            }
            if (m.rand && !m.rand->seen)
            {
                m.rand->seen = true;
                seedTrack(m);
            }
            if (m.step && !m.step->seen) m.step->seen = true, m.step->seed(mixSeed(engineSeed, m.handle));
            if (m.slider && !m.slider->seen) m.slider->seen = true, m.slider->seed(mixSeed(engineSeed, m.handle));
            if (m.coin && !m.coin->seen) m.coin->seen = true, m.coin->seed(mixSeed(engineSeed, m.handle));
            if (m.randmem && !m.randmem->seen) m.randmem->seen = true, m.randmem->seed(mixSeed(engineSeed, m.handle));
            if (m.multiseq && !m.multiseq->seen) m.multiseq->seen = true, m.multiseq->seed(mixSeed(engineSeed, m.handle));
            if (m.voice && !m.voice->seen)
            {
                m.voice->seen = true;
                seedTrack(m);
            }
            if (!m.track) continue;
            TrackState& st = *m.track;
            if (!st.seen)
            {
                st.seen = true;
                seedTrack(m);
                const int target = transport.playing && lastBar >= 0 ? g->gateTarget(st.handle, lastBar, songOrigin) : 1;
                st.gate.reset(target);
                st.gateTarget = target;
            }
        }
        if (!masterInit)
        {
            masterInit = true;
            masterGain = masterVolumeNow() * masterVolumeNow();
        }
        if (old) retire.push(old); // last: from here on the message thread may delete it, and nothing above may hold the only copy of its curve
        if (pendingPlay) doPlay(timeOf(frame));
    }

    /** Song reached a step in another scene: the track modules take that scene's params (a live knob edit). */
    void switchScene(int scene, double t, int64_t step) noexcept
    {
        CompiledGraph* to = currentRoot->sceneTable[(size_t) scene];
        restoreAutomation(*current);
        current = to;
        curScene = scene;
        if (transport.playing) lendAutomation(*to, step, false), lendAutomation(*to, lateStep, true); // before the adopt: no glide to base and back
        for (CompiledModule& m : to->modules) adoptParams(m, to->bpm, t);
    }

    /** A module's knob params took new values (graph swap, scene, automation frame): the states that glide or cache
     *  them adopt them at `t`. The rest read their params bundle when they render. First-sight seeding: adoptGraph. */
    static void adoptParams(CompiledModule& m, double bpm, double t) noexcept
    {
        if (m.seq) m.seq->adopt(*m.seqParams);
        if (m.drumseq) m.drumseq->adopt(*m.drumseqParams);
        if (m.lfo) m.lfo->adopt(*m.lfoParams, bpm, t);
        if (m.delay) m.delay->adopt(*m.delayParams, bpm, t); // apply() + onGlobal() (BPM change)
        if (m.chorus) m.chorus->adopt(*m.chorusParams, t);
        if (m.flanger) m.flanger->adopt(*m.flangerParams, t);
        if (m.filter) m.filter->adopt(*m.filterParams, t);
        if (m.distortion) m.distortion->adopt(*m.distortionParams, t);
        if (m.bitcrusher) m.bitcrusher->adopt(*m.bitcrusherParams, t);
        if (m.compressor) m.compressor->adopt(*m.compressorParams, t);
        if (m.reverb) m.reverb->adopt(*m.reverbParams, t);
        if (m.width) m.width->adopt(*m.widthParams, t);
        if (!m.track) return;
        if (m.drums) m.drums->adopt(*m.drumsParams);
        if (m.bass) m.bass->adopt(*m.bassParams, t);
        if (m.lead) m.lead->adopt(*m.leadParams, t);
        if (m.pad) m.pad->adopt(*m.padParams, t);
    }

    /** Effects carrying a panned source's pan (compile: m.panPos = source's, after compileModule) re-derive it: a
     *  frame of a carried effect has its own (unset) panPos, and an automated source pan moves the carried one. */
    static void refreshCarriedPans(CompiledGraph& g) noexcept
    {
        for (int idx : g.audioOrder)
        {
            CompiledModule& m = g.modules[(size_t) idx];
            if (m.carried && !m.audioInputs.empty()) m.panPos = panClamp(g.modules[(size_t) m.audioInputs[0]].panPos + (m.strip ? m.stripParams->pan : 0));
            else if (m.strip) m.panPos = panClamp(m.stripParams->pan);
        }
    }

    static constexpr int64_t kAutoBase = INT64_MIN; // lendAutomation: every module at its base params

    /** Swap the frames for global step `step` into g's automated modules (base when the song is off or step is
     *  kAutoBase). Returns whether any module changed; with `adoptAt` >= 0 the changed ones adopt their params at that
     *  time. Pointer swaps only. */
    bool lendAutomation(CompiledGraph& g, int64_t step, bool late, double adoptAt = -1) noexcept
    {
        if (g.automation.empty()) return false;
        const int64_t ss = step == kAutoBase ? -1 : g.songStepAt(step, songOrigin);
        bool any = false;
        for (AutoTrack& t : g.automation)
        {
            if (t.late != late) continue;
            const AutoFrames& f = *t.f;
            int want = -1;
            if (ss >= 0)
            {
                const auto k = (size_t) (ss / f.stride);
                if (k < f.slot.size()) want = f.slot[k];
            }
            if (want == t.lent) continue;
            CompiledModule& m = g.modules[(size_t) t.module];
            if (t.lent >= 0) swapParams(m, *f.frames[(size_t) t.lent]); // base back
            if (want >= 0) swapParams(m, *f.frames[(size_t) want]);
            t.lent = want;
            any = true;
            if (adoptAt >= 0) adoptParams(m, g.bpm, adoptAt);
        }
        if (any) refreshCarriedPans(g); // a frame's own panPos is 0 on a carried effect: re-derive from the source
        return any;
    }

    // ---- the master's knobs, turned by the song (MasterFrames of the root graph; all scenes share the master) ----
    int masterLent = -1; // the frame that plays (-1: the knobs as they stand)
    int masterFrameAt(int64_t step) const noexcept
    {
        const MasterFrames* f = currentRoot ? currentRoot->masterFrames.get() : nullptr;
        const int64_t ss = !f || step == kAutoBase ? -1 : currentRoot->songStepAt(step, songOrigin);
        if (ss < 0) return -1;
        const auto k = (size_t) (ss / f->stride);
        return k < f->slot.size() ? f->slot[k] : -1;
    }
    const MasterParams& masterNow() const noexcept { return masterLent >= 0 ? currentRoot->masterFrames->frames[(size_t) masterLent].params : currentRoot->master; }
    double masterVolumeNow() const noexcept { return masterLent >= 0 ? currentRoot->masterFrames->frames[(size_t) masterLent].volume : currentRoot->masterVolume; }
    // The step whose late automation (readsLate, the master) plays, and the one that follows at lateAt: a chunk ends there (framesToTurn).
    int64_t lateStep = kAutoBase, lateNext = kAutoBase;
    bool lateWaits = false;
    double lateAt = 0;
    void turnLate(int64_t step, double at) noexcept
    {
        lateStep = step, lateWaits = false;
        if (current) lendAutomation(*current, step, true, at);
        if (const int want = masterFrameAt(step); want != masterLent)
        {
            masterLent = want;
            masterBus.adopt(masterNow(), at);
        }
    }
    void turnLateAt(int64_t step, double at) noexcept
    {
        if (lateWaits) turnLate(lateNext, timeOf(frame)); // (steps closer together than the lead: none is left out)
        lateNext = step, lateAt = at, lateWaits = true;
    }
    /** How far the next chunk may go: up to the sample where the song turns something. Does the turn when that is now. */
    int framesToTurn(int n) noexcept
    {
        if (!lateWaits) return n;
        if (timeOf(frame) >= lateAt)
        {
            turnLate(lateNext, timeOf(frame));
            return n;
        }
        for (int i = 1; i < n; ++i)
            if (timeOf(frame + i) >= lateAt) return i;
        return n;
    }

    /** Put the base params back into g's automated modules (stop, leaving a scene graph, graph swap). No adopt. */
    void restoreAutomation(CompiledGraph& g) noexcept
    {
        bool any = false;
        for (AutoTrack& t : g.automation)
        {
            if (t.lent < 0) continue;
            swapParams(g.modules[(size_t) t.module], *t.f->frames[(size_t) t.lent]);
            t.lent = -1;
            any = true;
        }
        if (any) refreshCarriedPans(g); // a frame's own panPos is 0 on a carried effect: re-derive from the source
    }

    void seedTrack(CompiledModule& m) noexcept
    {
        if (m.drums) m.drums->seed(mixSeed(engineSeed, m.handle));
        if (m.bass) m.bass->seed(mixSeed(engineSeed, m.handle));
        if (m.lead) m.lead->seed(mixSeed(engineSeed, m.handle));
        if (m.pad) m.pad->seed(mixSeed(engineSeed, m.handle));
        if (m.seq) m.seq->seed(mixSeed(engineSeed, m.handle));
        if (m.drumseq) m.drumseq->seed(mixSeed(engineSeed, m.handle));
        if (m.voice) m.voice->seed(mixSeed(engineSeed, m.handle));
        if (m.sdrum) m.sdrum->seed(mixSeed(engineSeed, m.handle));
        if (m.euclid) m.euclid->seed(mixSeed(engineSeed, m.handle));
        if (m.rand) m.rand->seed(mixSeed(engineSeed, m.handle));
        if (m.step) m.step->seed(mixSeed(engineSeed, m.handle));
        if (m.slider) m.slider->seed(mixSeed(engineSeed, m.handle));
        if (m.coin) m.coin->seed(mixSeed(engineSeed, m.handle));
        if (m.chance) m.chance->seed(mixSeed(engineSeed, m.handle));
        if (m.randmem) m.randmem->seed(mixSeed(engineSeed, m.handle));
        if (m.multiseq) m.multiseq->seed(mixSeed(engineSeed, m.handle));
        if (m.perc4) m.perc4->seed(mixSeed(engineSeed, m.handle));
        if (m.fracture) m.fracture->seed(mixSeed(engineSeed, m.handle));
        if (m.dual) m.dual->seed(mixSeed(engineSeed, m.handle));
        if (m.plug) m.plug->seed(mixSeed(engineSeed, m.handle));
    }

    void doPlay(double now, bool resume = false) noexcept
    {
        if (transport.playing) return;
        if (!current)
        {
            // nothing to schedule yet: start once the first graph lands (otherwise every missed step
            // would fire in one burst when it does)
            pendingPlay = true;
            return;
        }
        pendingPlay = false;
        const int64_t from = resume ? resumeStep : 0;
        if (!resume) songOrigin = 0;
        lastBar = -1;
        lastStep = from - 1;
        if (const int sc = currentRoot->sceneAtStep(from, songOrigin); sc != curScene) switchScene(sc, now, from);
        lendAutomation(*current, from, false, now);
        turnLate(from, now);
        if (frame == 0) masterGain = masterVolumeNow() * masterVolumeNow(); // (nothing was heard yet: no glide from the knob)
        for (int ti : current->tracks)
            {
                TrackState& st = *current->modules[(size_t) ti].track;
                st.gateTarget = current->gateTarget(st.handle, from / 16, songOrigin);
                st.gate.cancelAndHoldAtTime(now);
                st.gate.setTargetAtTime(st.gateTarget, now, 0.01);
                if (!resume)
                    if (PadState* pad = current->modules[(size_t) ti].pad.get()) pad->onStart();
            }
        if (!resume)
            for (CompiledModule& m : current->modules)
            {
                if (m.seq) m.seq->onStart();
                if (m.drumseq) m.drumseq->onStart();
                if (m.euclid) m.euclid->onStart();
                if (m.rand) m.rand->onStart();
                if (m.acidseq) m.acidseq->onStart();
                if (m.chordarp) m.chordarp->onStart();
                if (m.chance) m.chance->onStart();
                if (m.step) m.step->onStart();
                if (m.slider) m.slider->onStart();
                if (m.metro) m.metro->onStart();
                if (m.randmem) m.randmem->onStart();
                if (m.hmod) m.hmod->onStart();
                if (m.multiseq) m.multiseq->onStart();
                if (m.plug) m.plug->start(now + kPlayLead);
            }
        heldCount = 0;
        modStart(*current, now + kPlayLead); // LfoModule.onStart: phase 0 on the downbeat
        if (frame == 0) freeGain = 1; // (played before anything was rendered, as an export is: no fade in)
        transport.start(now + kPlayLead);
        transport.globalStep = from;
    }

    void doStop(double now) noexcept
    {
        pendingPlay = false;
        resumeStep = std::max<int64_t>(lastStep, 0);
        transport.stop();
        if (current) lendAutomation(*current, kAutoBase, false, now), turnLate(kAutoBase, now); // stopped: the automated knobs go back to their base values
        if (current)
            for (int ti : current->tracks)
            {
                CompiledModule& m = current->modules[(size_t) ti];
                if (m.drums) m.drums->stopVoices(now);
                if (m.bass) m.bass->stopVoices(now);
                if (m.lead) m.lead->stopVoices(now);
                if (m.pad) m.pad->stopVoices(now);
                m.track->gate.cancelAndHoldAtTime(now);
            }
        if (current)
            for (CompiledModule& m : current->modules)
            {
                if (m.voice) m.voice->stopVoices(now);
                if (m.sdrum) m.sdrum->stopVoices(now);
                if (m.adsr) m.adsr->stop(now);
                if (m.perc4) m.perc4->stop(now);
                if (m.reso) m.reso->stop();
                if (m.fracture) m.fracture->stop();
                if (m.lpg) m.lpg->stop();
                if (m.carve) m.carve->stop();
                if (m.twin) m.twin->stop();
                if (m.randmem) m.randmem->stop();
                if (m.multiseq) m.multiseq->stop();
                if (m.plug) m.plug->stop();
            }
        lastBar = -1;
        pendingCount = 0;
        heldCount = 0;
    }

    void drainControls() noexcept
    {
        Control c;
        const double now = timeOf(frame);
        while (controls.pop(c))
        {
            switch (c.type)
            {
                case Control::play: doPlay(now, c.value != 0); break;
                case Control::stop: doStop(now); break;
                case Control::level: monitorTarget = c.value * c.value; break; // MasterBus.setMonitor: v*v
                case Control::seed:
                    engineSeed = c.seedValue;
                    if (current)
                    {
                        for (CompiledModule& m : current->modules) seedTrack(m);
                        modReseed(*current, engineSeed);
                    }
                    break;
            }
        }
    }

    void onBar(int64_t bar, double barTime) noexcept
    {
        CompiledGraph& G = *current;
        const int64_t sb = G.songBarAt(bar, songOrigin);
        const CompiledSongPart* part = sb < 0 ? nullptr : G.partAt(sb);
        for (int ti : G.tracks)
        {
            TrackState& st = *G.modules[(size_t) ti].track;
            const int target = CompiledGraph::isMuted(part, st.handle) ? 0 : 1;
            if (target == st.gateTarget) continue;
            st.gateTarget = target;
            st.gate.setTargetAtTime(target, std::max(chunkNow, barTime - kGateLead), kGateTc);
        }
        if (sb >= 0) activity(kSongHandle, barTime, (float) sb);
    }

    void step(int64_t g, double time, double dur) noexcept
    {
        // Canonical "now" for this step: the instant the step enters the scheduling horizon (its unswung
        // time - lead, which lies inside the current chunk). Unlike the chunk start it does not depend on
        // block size, so events clamped to "now" (e.g. a routed note releasing a slide that ended in the
        // past) render identically for any block size.
        const double chunkStart = chunkNow;
        chunkNow = std::max(chunkStart, transport.nextTime - kScheduleLead);
        deliverGates(chunkNow - 1e-9); // (a gate at this very instant comes after the step: at a chunk's end it is not here yet)
        stepAt(g, time, dur);
        chunkNow = chunkStart;
    }

    void stepAt(int64_t g, double time, double dur) noexcept
    {
        lastStep = g;
        if (const int want = currentRoot->sceneAtStep(g, songOrigin); want != curScene) switchScene(want, std::max(chunkNow, time - kGateLead), g);
        lendAutomation(*current, g, false, std::max(chunkNow, time - kGateLead));
        turnLateAt(g, time - kGateLead);
        CompiledGraph& G = *current;
        const int64_t bar = g >= 0 ? g / 16 : -((-g + 15) / 16);
        if (bar != lastBar)
        {
            lastBar = bar;
            // transport.nextTime is still this step's unswung time; walk back to the bar line
            const double barTime = transport.nextTime - (double) (g - bar * 16) * dur;
            onBar(bar, barTime);
        }
        const Tick tick { g, g, time, dur };
        // song mode: a muted note sequencer (drumseq, acid seq, euclid, chord arp) sends nothing; the voices it plays ring out
        const int64_t songBar = G.songBarAt(g / 16, songOrigin);
        const CompiledSongPart* songPart = songBar < 0 ? nullptr : G.partAt(songBar);
        auto clockTo = [&](const ClockTarget& ct, const Tick& t) {
            CompiledModule& d = G.modules[(size_t) ct.idx];
            if (!ct.toReset && songPart && (d.drumseq || d.acidseq || d.euclid || d.chordarp || d.randmem || d.hmod || d.multiseq) && CompiledGraph::isMuted(songPart, d.handle))
            {
                if (d.multiseq) d.multiseq->mute();
                return;
            }
            if (d.plug) // every pulse, on whichever clock input: an event as long as the way to the next pulse
            {
                d.plug->onEvent(ct.input, NoteEvent { t.time, 60, 1, clockPulseGap(ct.out, t, tick, transport.nextTime, G.swing), false, false });
                activity(d.handle, t.time, -1);
            }
            else if (ct.toReset)
            {
                if (d.drumseq) d.drumseq->onReset(t);
                else if (d.seq) d.seq->onReset(t);
                else if (d.euclid) d.euclid->onReset(t);
                else if (d.rand) d.rand->onReset(t);
                else if (d.acidseq) d.acidseq->onReset(t);
                else if (d.chordarp) d.chordarp->onReset(t);
                else if (d.chance) d.chance->onReset(t);
                else if (d.step) d.step->onReset(t);
                else if (d.slider) d.slider->onReset(t);
                else if (d.metro) d.metro->onReset(t);
                else if (d.hmod) d.hmod->onReset(t);
                else if (d.multiseq) d.multiseq->onReset(t);
            }
            else if (d.drums) d.drums->onClock(*d.drumsParams, t, G.groove, *this);
            else if (d.bass) d.bass->onClock(*d.bassParams, G.harmony, t, G.groove, *this);
            else if (d.lead) d.lead->onClock(*d.leadParams, G.harmony, t, G.groove, *this);
            else if (d.pad) d.pad->onClock(*d.padParams, G.harmony, t, G.bpm, *this);
            else if (d.seq) d.seq->onClock(*d.seqParams, G.harmony, t, G.groove, *this);
            else if (d.drumseq) d.drumseq->onClock(*d.drumseqParams, t, G.groove, *this);
            else if (d.euclid) d.euclid->onClock(*d.euclidParams, t, *this);
            else if (d.rand) d.rand->onClock(*d.randomParams, G.harmony, t, *this);
            else if (d.acidseq) d.acidseq->onClock(*d.acidseqParams, G.harmony, t, *this);
            else if (d.chordarp) d.chordarp->onClock(*d.chordarpParams, G.harmony, t, *this);
            else if (d.chance) d.chance->onClock(*d.chanceParams, G.harmony, t, *this);
            else if (d.step) d.step->onClock(*d.stepParams, G.harmony, t, *this);
            else if (d.slider) d.slider->onClock(*d.sliderParams, G.harmony, t, *this);
            else if (d.metro) d.metro->onClock(*d.metroParams, G.harmony, t, *this);
            else if (d.hmod) d.hmod->onClock(*d.hmodParams, G.harmony, t, *this);
            else if (d.multiseq) d.multiseq->onClock(*d.multiseqParams, G.harmony, t, *this);
            else if (d.randmem)
            {
                if (ct.input == 1) d.randmem->onXClock(*d.randmemParams, G.harmony, t, *this);
                else d.randmem->onClock(*d.randmemParams, G.harmony, t, *this);
            }
        };
        for (CompiledModule& m : G.modules)
        {
            if (m.kind != NodeKind::clock) continue;
            // `rst` first, so a reset and a clock tick on the same step play step 0
            Tick rt {};
            if ((m.clockOutMask & (1u << kClockRst)) && clockResetAt(m.clock, tick, rt))
                for (const ClockTarget& ct : m.clockTargets)
                    if (ct.out == kClockRst) clockTo(ct, rt);
            clockOnStep(
                m.clock, tick,
                [&](const Tick& t) {
                    for (const ClockTarget& ct : m.clockTargets)
                        if (ct.out == kClockOut) clockTo(ct, t);
                },
                [&](double at, double v) { activity(m.handle, at, (float) v); });
            if (const uint32_t mask = m.clockOutMask & ~((1u << kClockOut) | (1u << kClockRst)))
                clockOnStepOuts(m.clock, tick, transport.nextTime, mask, [&](uint8_t out, const Tick& t) {
                    for (const ClockTarget& ct : m.clockTargets)
                        if (ct.out == out) clockTo(ct, t);
                });
        }
        // RANDMEM with T CLK unpatched: its own RATE off the master 16th grid; HARMONY with CLK unpatched: every master 16th
        for (int i : G.selfClocked)
        {
            CompiledModule& d = G.modules[(size_t) i];
            if (d.hmod)
            {
                if (g >= 0 && !(songPart && CompiledGraph::isMuted(songPart, d.handle))) d.hmod->onClock(*d.hmodParams, G.harmony, Tick { g, g, time, dur }, *this);
                continue;
            }
            const int every = d.randmem->selfSteps(*d.randmemParams);
            if (g < 0 || g % every != 0 || (songPart && CompiledGraph::isMuted(songPart, d.handle))) continue;
            d.randmem->onClock(*d.randmemParams, G.harmony, Tick { g / every, g, time, dur * every }, *this);
        }
        modStep(G, tick, *this);
    }

    void flushNotes(int64_t chunkEnd, int64_t callStart, NoteBlock& notes) noexcept
    {
        int k = 0;
        for (int i = 0; i < pendingCount; ++i)
        {
            PendingNote& p = pendingNotes[i];
            if (p.frame < chunkEnd)
            {
                if (notes.data && notes.count < notes.capacity)
                {
                    NoteOut n = p.note;
                    n.sampleOffset = (int32_t) std::max<int64_t>(0, p.frame - callStart);
                    notes.data[notes.count++] = n;
                }
                else
                    droppedNotes.fetch_add(1, std::memory_order_relaxed);
            }
            else
                pendingNotes[k++] = p;
        }
        pendingCount = k;
    }

    /** Takes the gates the plug modules made in this chunk. They were made while rendering, too late for modules that
     *  have rendered already, so each is held for kChunk samples: whatever the block size, it is here before its time. */
    void collectGates(CompiledGraph& G) noexcept
    {
        for (CompiledModule& m : G.modules)
        {
            if (!m.plug) continue;
            for (int i = 0; transport.playing && i < m.plug->gateCount(); ++i)
            {
                const PlugState::GateOut& o = m.plug->gates()[i];
                if (heldCount < kMaxHeldGates) queueInsert(heldGates, heldCount, { o.frame + kChunk, m.handle, (uint8_t) o.port, o.midi, o.vel, o.dur }, &HeldGate::frame);
                else droppedNotes.fetch_add(1, std::memory_order_relaxed);
            }
            m.plug->clearGates(); // (a module that a new graph leaves out does not render again)
        }
    }

    /** Sends the held gates due by `until`, each at its own "now". */
    void deliverGates(double until) noexcept
    {
        const double was = chunkNow;
        int k = 0;
        for (; k < heldCount && timeOf(heldGates[k].frame) <= until; ++k)
        {
            const HeldGate& h = heldGates[k];
            chunkNow = timeOf(h.frame);
            router.emit(*current, h.handle, h.port, NoteEvent { chunkNow, h.midi, h.vel, h.dur, false, false }, *this);
        }
        chunkNow = was;
        if (k == 0) return;
        std::move(heldGates + k, heldGates + heldCount, heldGates);
        heldCount -= k;
    }

    void renderChunk(float* const* out, int numCh, int offset, int n, int64_t callStart, NoteBlock& notes) noexcept
    {
        const double dt = 1.0 / sr;
        const double t0 = timeOf(frame);
        chunkNow = t0;
        if (current && transport.playing)
        {
            const double horizon = timeOf(frame + n) + kScheduleLead;
            const CompiledGraph* G = current;
            transport.schedule(
                horizon, [G] { return G->bpm; }, [G] { return G->swing; },
                [this](int64_t g, double time, double dur) { step(g, time, dur); });
            deliverGates(timeOf(frame + n) - 0.5 * dt); // the rest of this chunk, before anything renders
        }
        if (current)
            for (CompiledModule& m : current->modules)
                if (m.marksCabled && m.bass) m.bass->playHeld(*m.bassParams, timeOf(frame + n) - 0.5 * dt, *this);
        flushNotes(frame + n, callStart, notes);

        std::memset(mixL, 0, sizeof(float) * (size_t) n);
        std::memset(mixR, 0, sizeof(float) * (size_t) n);
        if (current)
        {
            CompiledGraph& G = *current;
            modRenderSources(G, n, grid, frame);
            for (CompiledModule& m : G.modules)
                if (m.scope && (m.adsr || m.lfo || m.kind == NodeKind::plugmod)) m.scope->feed(m.plug && m.plug->shown() ? m.plug->shown() : m.buf, nullptr, n);
            float cut[kChunk], pitch[kChunk], side[kChunk];
            const bool resting = !transport.playing || freeGain < 1;
            if (resting)
            {
                const float step = (float) (transport.playing ? 1 / (kRestIn * sr) : -1 / (kRestOut * sr));
                for (int i = 0; i < n; ++i) freeRamp[i] = freeGain = std::clamp(freeGain + step, 0.0f, 1.0f);
            }
            for (int idx : G.audioOrder)
            {
                CompiledModule& m = G.modules[(size_t) idx];
                switch (m.kind)
                {
                    case NodeKind::drums: m.drums->render(*m.drumsParams, m.buf, n, grid, frame); break;
                    case NodeKind::drumvoice:
                    {
                        const float* vel = modSum(G, m, ModPort::cvA, cut, n); // VEL: read at the next triggers
                        m.voice->in.velCv = vel ? vel[0] : -1.0f;
                        m.voice->render(*m.voiceParams, m.buf, n, grid, frame);
                        break;
                    }
                    case NodeKind::synthdrum:
                    {
                        const float* vel = modSum(G, m, ModPort::cvA, cut, n);
                        m.sdrum->in.velCv = vel ? vel[0] : -1.0f;
                        if (const float* fm = modSum(G, m, ModPort::cvB, pitch, n)) // FMDRUM FM CV: on top of FM, for this chunk
                        {
                            SynthDrumParams p = *m.sdrumParams;
                            p.b += fm[0];
                            m.sdrum->render(p, m.buf, n, grid, frame);
                        }
                        else
                            m.sdrum->render(*m.sdrumParams, m.buf, n, grid, frame);
                        break;
                    }
                    case NodeKind::perc4:
                    {
                        const float* vel = modSum(G, m, ModPort::cvC, side, n);
                        m.perc4->in.velCv = vel ? vel[0] : -1.0f;
                        m.perc4->render(*m.perc4Params, m.buf, n, grid, frame, modSum(G, m, ModPort::cvA, cut, n), modSum(G, m, ModPort::cvB, pitch, n));
                        break;
                    }
                    case NodeKind::fracture:
                        m.fracture->render(*m.fractureParams, m.buf, m.bufR, n, grid, frame, modSum(G, m, ModPort::cvA, cut, n), modSum(G, m, ModPort::cvB, pitch, n));
                        break;
                    case NodeKind::resonator:
                        sumInputs(G, m, n);
                        m.reso->process(*m.resoParams, m.buf, n, grid, frame);
                        break;
                    case NodeKind::rawvcf:
                        sumInputs(G, m, n);
                        m.rawvcf->process(*m.rawvcfParams, m.buf, n, grid, modSum(G, m, ModPort::cut, cut, n));
                        break;
                    case NodeKind::lpg:
                        sumInputs(G, m, n);
                        m.lpg->process(*m.lpgParams, m.buf, n, grid, frame, modSum(G, m, ModPort::cvA, cut, n));
                        break;
                    case NodeKind::multifold:
                        sumInputs(G, m, n);
                        if (!m.sideInputs.empty()) // IN 2
                        {
                            std::memset(side, 0, sizeof(float) * (size_t) n);
                            for (int s : m.sideInputs)
                                for (int i = 0; i < n; ++i) side[i] += G.modules[(size_t) s].buf[i];
                        }
                        m.multifold->process(*m.multifoldParams, m.buf, n, grid, m.sideInputs.empty() ? nullptr : side, modSum(G, m, ModPort::cvA, cut, n));
                        break;
                    case NodeKind::quantizer:
                    {
                        const float* cv = modSum(G, m, ModPort::cvA, cut, n);
                        m.quant->render(*m.quantParams, cv, n, grid, frame, *this);
                        if (m.scope) m.scope->feed(m.quant->melody(cv != nullptr, n, grid, frame), nullptr, n);
                        break;
                    }
                    case NodeKind::twindrum:
                        m.twin->render(*m.twinParams, m.buf, n, grid, frame, modSum(G, m, ModPort::cvA, cut, n), modSum(G, m, ModPort::cvB, pitch, n));
                        break;
                    case NodeKind::dualfilter:
                        sumInputs(G, m, n);
                        m.dual->process(*m.dualParams, m.buf, n, grid, frame, G.bpm, modSum(G, m, ModPort::cut, cut, n), modSum(G, m, ModPort::cvA, pitch, n));
                        break;
                    case NodeKind::morphfilter:
                        sumInputs(G, m, n);
                        m.morph->process(*m.morphParams, m.buf, n, grid, modSum(G, m, ModPort::cvA, cut, n), modSum(G, m, ModPort::cvB, pitch, n));
                        break;
                    case NodeKind::morphxy:
                    case NodeKind::sieve:
                    case NodeKind::xmod:
                    {
                        sumInputs(G, m, n);
                        const bool hasSide = !m.sideInputs.empty(); // IN R / MOD
                        if (hasSide)
                        {
                            std::memset(side, 0, sizeof(float) * (size_t) n);
                            for (int s : m.sideInputs)
                                for (int i = 0; i < n; ++i) side[i] += G.modules[(size_t) s].buf[i];
                        }
                        float cvC[kChunk], cvD[kChunk];
                        const float* a = modSum(G, m, ModPort::cvA, cut, n);
                        const float* b = modSum(G, m, ModPort::cvB, pitch, n);
                        const float* c = modSum(G, m, ModPort::cvC, cvC, n);
                        if (m.kind == NodeKind::morphxy) m.xy->process(*m.xyParams, m.buf, m.bufR, hasSide ? side : nullptr, n, grid, a, b, c);
                        else if (m.kind == NodeKind::sieve) m.sieve->process(*m.sieveParams, m.buf, m.bufR, hasSide ? side : nullptr, n, grid, frame, a, b, c);
                        else m.xmod->process(*m.xmodParams, m.buf, hasSide ? side : nullptr, n, grid, frame, a, b, c, modSum(G, m, ModPort::cvD, cvD, n));
                        break;
                    }
                    case NodeKind::plug:
                    {
                        if (m.stereoOut) sumInputsStereo(G, m, n);
                        else sumInputs(G, m, n);
                        if (!m.sideInputs.empty())
                        {
                            std::memset(side, 0, sizeof(float) * (size_t) n);
                            for (int s : m.sideInputs)
                                for (int i = 0; i < n; ++i) side[i] += G.modules[(size_t) s].buf[i];
                        }
                        plugRender(G, m, n, grid, frame, m.sideInputs.empty() ? nullptr : side);
                        break;
                    }
                    case NodeKind::carve:
                        sumInputs(G, m, n);
                        m.carve->process(*m.carveParams, m.buf, n, grid, frame, modSum(G, m, ModPort::cvA, cut, n), modSum(G, m, ModPort::cvB, pitch, n),
                                         modSum(G, m, ModPort::cvC, side, n));
                        break;
                    case NodeKind::vco: // audio on SYNC (summed into buf) resets the wave
                        if (!m.audioInputs.empty()) sumInputs(G, m, n);
                        m.vco->render(*m.vcoParams, m.buf, n, grid, frame, modSum(G, m, ModPort::pitch, pitch, n), modSum(G, m, ModPort::pwm, cut, n),
                                      m.audioInputs.empty() ? nullptr : m.buf);
                        break;
                    case NodeKind::tap:
                    {
                        const CompiledModule& o = G.modules[(size_t) m.tapOwner];
                        if (o.lfo || o.rand || o.drumseq || o.step || o.randmem || o.multiseq || o.kind == NodeKind::plugmod) break; // a mod tap: filled by modRenderSources
                        if (m.tapPort == kTapL || m.tapPort == kTapR)
                            std::memcpy(m.buf, m.tapPort == kTapR && o.stereoOut ? o.bufR : o.buf, sizeof(float) * (size_t) n);
                        else if (o.filter) std::memcpy(m.buf, o.filter->band(m.tapPort), sizeof(float) * (size_t) n);
                        else if (o.tone) std::memcpy(m.buf, o.tone->colour(m.tapPort), sizeof(float) * (size_t) n);
                        else if (o.extra) std::memcpy(m.buf, o.extra->tap(), sizeof(float) * (size_t) n);
                        else if (o.multifold) std::memcpy(m.buf, o.multifold->out(m.tapPort), sizeof(float) * (size_t) n);
                        else if (o.carve) std::memcpy(m.buf, o.carve->env(), sizeof(float) * (size_t) n);
                        else if (o.dual) std::memcpy(m.buf, o.dual->lfo(), sizeof(float) * (size_t) n);
                        else if (o.plug) std::memcpy(m.buf, o.plug->tap(m.tapPort), sizeof(float) * (size_t) n);
                        else if (o.xmod) std::memcpy(m.buf, o.xmod->aux(), sizeof(float) * (size_t) n);
                        else if (o.twin) std::memcpy(m.buf, m.tapPort == 0 ? o.twin->outB() : o.twin->mod(m.tapPort - 1), sizeof(float) * (size_t) n);
                        else if (o.compressor) // GR: gain reduction as a mod signal, 0..1 = 0..24 dB
                        {
                            const float gr = std::clamp(std::fabs(o.compressor->reduction()) / 24.0f, 0.0f, 1.0f);
                            std::fill(m.buf, m.buf + n, gr);
                        }
                        else if (o.vco) std::memcpy(m.buf, o.vco->wave(m.tapPort), sizeof(float) * (size_t) n);
                        else if (o.perc4) std::memcpy(m.buf, o.perc4->voice(m.tapPort), sizeof(float) * (size_t) n);
                        else std::memset(m.buf, 0, sizeof(float) * (size_t) n);
                        break;
                    }
                    case NodeKind::vca:
                        sumInputs(G, m, n);
                        vcaProcess(*m.vcaParams, m.buf, n, modSum(G, m, ModPort::cv, cut, n), modSum(G, m, ModPort::cv2, pitch, n));
                        break;
                    case NodeKind::mixer:
                    {
                        if (!m.stereoOut)
                        {
                            m.mixer->clear(n, m.mixerParams->used);
                            for (const auto& [src, k] : m.mixInputs)
                            {
                                const float* in = G.modules[(size_t) src].buf;
                                float* bus = m.mixer->bus(k);
                                for (int i = 0; i < n; ++i) bus[i] += in[i];
                            }
                            m.mixer->process(*m.mixerParams, m.buf, n, grid);
                            break;
                        }
                        uint32_t patched = 0;
                        for (const auto& [src, k] : m.mixInputs) patched |= 1u << k;
                        m.mixer->clearStereo(n, m.mixerParams->used);
                        for (const auto& [src, k] : m.mixInputs)
                        {
                            const CompiledModule& sm = G.modules[(size_t) src];
                            float* bus = m.mixer->bus(k);
                            for (int i = 0; i < n; ++i) bus[i] += sm.buf[i];
                            if (m.mixStereoMask & (1u << k))
                            {
                                const float* r = sm.outR();
                                float* busR = m.mixer->busR(k);
                                for (int i = 0; i < n; ++i) busR[i] += r[i];
                            }
                        }
                        m.mixer->processStereo(*m.mixerParams, m.buf, m.bufR, n, grid, m.mixStereoMask, patched);
                        break;
                    }
                    case NodeKind::bass: m.bass->render(*m.bassParams, m.buf, n, grid, frame, modSum(G, m, ModPort::cut, cut, n)); break;
                    case NodeKind::lead: m.lead->render(*m.leadParams, m.buf, n, grid, frame, modSum(G, m, ModPort::cut, cut, n),
                                                       modSum(G, m, ModPort::pitch, pitch, n));
                        break;
                    case NodeKind::pad: m.pad->render(*m.padParams, m.buf, n, grid, frame, modSum(G, m, ModPort::cut, cut, n)); break;
                    case NodeKind::delay:
                        if (m.stereoOut && !m.carried)
                        {
                            sumInputsStereo(G, m, n);
                            m.delay->renderStereo(m.buf, m.bufR, n, grid, frame, m.stereoIn, modSum(G, m, ModPort::cvA, cut, n));
                            break;
                        }
                        sumInputs(G, m, n);
                        m.delay->render(m.buf, m.buf, n, grid, frame, modSum(G, m, ModPort::cvA, cut, n)); // in place: each sample is read before it is written
                        break;
                    case NodeKind::chorus:
                        if (m.stereoOut && !m.carried)
                        {
                            sumInputsStereo(G, m, n);
                            m.chorus->renderStereo(m.buf, m.bufR, n, grid, frame);
                            break;
                        }
                        sumInputs(G, m, n);
                        m.chorus->render(m.buf, m.buf, n, grid, frame);
                        break;
                    case NodeKind::flanger:
                        if (m.stereoOut && !m.carried)
                        {
                            sumInputsStereo(G, m, n);
                            m.flanger->renderStereo(m.buf, m.bufR, n, grid, frame);
                            break;
                        }
                        sumInputs(G, m, n);
                        m.flanger->render(m.buf, m.buf, n, grid, frame);
                        break;
                    case NodeKind::filter:
                        sumInputs(G, m, n);
                        m.filter->process(*m.filterParams, m.buf, n, grid, frame, modSum(G, m, ModPort::cut, cut, n));
                        break;
                    case NodeKind::distortion:
                        sumInputs(G, m, n);
                        m.distortion->process(*m.distortionParams, m.buf, n, grid, frame, modSum(G, m, ModPort::cvA, cut, n));
                        break;
                    case NodeKind::bitcrusher:
                        sumInputs(G, m, n);
                        m.bitcrusher->process(m.buf, n, grid, frame, modSum(G, m, ModPort::cvA, cut, n), modSum(G, m, ModPort::cvB, pitch, n));
                        break;
                    case NodeKind::compressor:
                    {
                        const float* key = nullptr;
                        if (!m.sideInputs.empty()) // SC: this decides how far it turns down
                        {
                            std::memset(side, 0, sizeof(float) * (size_t) n);
                            for (int s : m.sideInputs)
                            {
                                const float* in = G.modules[(size_t) s].buf;
                                for (int i = 0; i < n; ++i) side[i] += in[i];
                            }
                            key = side;
                        }
                        if (m.stereoOut && !m.carried)
                        {
                            sumInputsStereo(G, m, n);
                            m.compressor->processStereo(m.buf, m.bufR, n, grid, frame, key);
                            break;
                        }
                        sumInputs(G, m, n);
                        m.compressor->process(m.buf, n, grid, frame, key);
                        break;
                    }
                    case NodeKind::tone:
                        if (!m.sideInputs.empty()) // noise IN: the S&H source
                        {
                            std::memset(side, 0, sizeof(float) * (size_t) n);
                            for (int s : m.sideInputs)
                                for (int i = 0; i < n; ++i) side[i] += G.modules[(size_t) s].buf[i];
                        }
                        m.tone->render(*m.toneParams, m.buf, n, grid, frame, G.harmony.key, modSum(G, m, ModPort::cut, cut, n), modSum(G, m, ModPort::pitch, pitch, n),
                                       m.sideInputs.empty() ? nullptr : side);
                        break;
                    case NodeKind::extra:
                        if (m.stereoOut && !m.carried) // tremolo in stereo mode: auto-pan
                        {
                            sumInputsStereo(G, m, n);
                            m.extra->autoPan(*m.extraParams, m.buf, m.bufR, n, grid, frame);
                            break;
                        }
                        sumInputs(G, m, n);
                        if (!m.sideInputs.empty()) // ringmod Y, duck SC
                        {
                            std::memset(side, 0, sizeof(float) * (size_t) n);
                            for (int s : m.sideInputs)
                                for (int i = 0; i < n; ++i) side[i] += G.modules[(size_t) s].buf[i];
                        }
                        m.extra->process(*m.extraParams, m.buf, n, grid, frame, G.bpm, tStart.load(std::memory_order_relaxed),
                                         m.sideInputs.empty() ? nullptr : side, modSum(G, m, ModPort::cvA, cut, n));
                        break;
                    case NodeKind::reverb:
                        if (m.stereoOut && !m.carried)
                        {
                            sumInputsStereo(G, m, n);
                            m.reverb->renderStereo(m.buf, m.bufR, n, grid, frame);
                            break;
                        }
                        sumInputs(G, m, n);
                        m.reverb->render(m.buf, m.buf, n, grid, frame);
                        break;
                    case NodeKind::width:
                        sumInputsStereo(G, m, n);
                        m.width->process(m.buf, m.bufR, n, grid, frame);
                        break;
                    case NodeKind::strip:
                        if (m.stereoOut) sumInputsStereo(G, m, n);
                        else sumInputs(G, m, n);
                        m.strip->process(*m.stripParams, m.buf, m.stereoOut ? m.bufR : nullptr, m.stereoIn, n, grid, frame);
                        break;
                    case NodeKind::bypass:
                    case NodeKind::output:
                        if (m.stereoOut) sumInputsStereo(G, m, n);
                        else
                        {
                            std::memset(m.buf, 0, sizeof(float) * (size_t) n);
                            for (int in : m.audioInputs)
                            {
                                const float* src = G.modules[(size_t) in].buf;
                                for (int i = 0; i < n; ++i) m.buf[i] += src[i];
                            }
                        }
                        if (m.kind == NodeKind::output)
                        {
                            const float* r = m.outR();
                            for (int i = 0; i < n; ++i) mixL[i] += m.buf[i];
                            for (int i = 0; i < n; ++i) mixR[i] += r[i];
                        }
                        break;
                    default: std::memset(m.buf, 0, sizeof(float) * (size_t) n); break;
                }
                if (resting) // (L / R taps copy a buffer that has had its turn)
                {
                    const bool tap = m.kind == NodeKind::tap;
                    if (isFreeRunning(tap ? G.modules[(size_t) m.tapOwner].type : m.type) && !(tap && (m.tapPort == kTapL || m.tapPort == kTapR)))
                    {
                        for (int i = 0; i < n; ++i) m.buf[i] *= freeRamp[i];
                        if (m.stereoOut) for (int i = 0; i < n; ++i) m.bufR[i] *= freeRamp[i];
                    }
                }
                if (m.scope && m.type == ModuleType::duck) { if (m.extra) m.scope->feed(m.extra->tap(), nullptr, n); } // (how deep the dip is)
                else if (m.scope && !m.adsr && !m.quant) m.scope->feed(m.buf, m.stereoOut && !m.pan && m.type != ModuleType::tremolo ? m.bufR : nullptr, n); // (auto-pan: left and right together would stand still)
                // a panned source: split its mono render into L / R (the DSP classes stay mono)
                if (m.pan && m.stereoOut && !m.strip) m.pan->apply(m.panPos, m.buf, m.bufR, n, grid);
            }
            collectGates(G);
        }

        // 6 dB of headroom before the master chain: generated racks sum well above 0 dBFS, and without it the limiter
        // flattened every hit (about -10 LUFS at 8.5 dB crest; with it about -14 LUFS at 10.6 dB, like reference demos)
        if (!gMasterBypass.load(std::memory_order_relaxed))
        {
            const float hr = gMasterHeadroom.load(std::memory_order_relaxed);
            for (int i = 0; i < n; ++i) { mixL[i] *= hr; mixR[i] *= hr; }
        }
        if (!gMasterBypass.load(std::memory_order_relaxed)) masterBus.processStereo(mixL, mixR, n, grid, frame);
        const double k = std::exp(-dt / kMasterTc);
        const double mTarget = current ? masterVolumeNow() * masterVolumeNow() : masterGain;
        for (int i = 0; i < n; ++i)
        {
            masterGain = mTarget + (masterGain - mTarget) * k;
            monitorGain = monitorTarget + (monitorGain - monitorTarget) * k;
            const float preL = (float) (mixL[i] * masterGain); // export / analyser tap point (pre-monitor)
            const float preR = (float) (mixR[i] * masterGain);
            if ((size_t) (offset + i) < preMono.size()) preMono[(size_t) (offset + i)] = 0.5f * (preL + preR); // == preL for a mono patch
            meterSumSqL += (double) preL * preL;
            meterSumSqR += (double) preR * preR;
            meterPeakL = std::max(meterPeakL, std::fabs(preL));
            meterPeakR = std::max(meterPeakR, std::fabs(preR));
            if (++meterCount >= kMeterWindow)
            {
                const float rl = (float) std::sqrt(meterSumSqL / meterCount), rr = (float) std::sqrt(meterSumSqR / meterCount);
                mRmsL.store(rl, std::memory_order_relaxed);
                mRmsR.store(rr, std::memory_order_relaxed);
                mPeakL.store(meterPeakL, std::memory_order_relaxed);
                mPeakR.store(meterPeakR, std::memory_order_relaxed);
                mRms.store(std::max(rl, rr), std::memory_order_relaxed);
                mPeak.store(std::max(meterPeakL, meterPeakR), std::memory_order_relaxed);
                meterSumSqL = meterSumSqR = 0;
                meterPeakL = meterPeakR = 0;
                meterCount = 0;
            }
            float yL = (float) (preL * monitorGain);
            float yR = (float) (preR * monitorGain);
            if (!(std::fabs(yL) <= 1.0f)) yL = yL > 0 ? 1.0f : (yL < 0 ? -1.0f : 0.0f); // safety clip, NaN -> 0
            if (!(std::fabs(yR) <= 1.0f)) yR = yR > 0 ? 1.0f : (yR < 0 ? -1.0f : 0.0f);
            if (numCh == 1)
            {
                if (out[0]) out[0][offset + i] = 0.5f * (yL + yR);
            }
            else
                for (int c = 0; c < numCh; ++c)
                    if (out[c]) out[c][offset + i] = c == 0 ? yL : c == 1 ? yR : 0.0f;
        }
        frame += n;
    }

    void publishTransport() noexcept
    {
        int voices = 0;
        if (current)
            for (const CompiledModule& m : current->modules)
                voices += (m.drums ? m.drums->activeVoices() : 0) + (m.bass ? m.bass->activeVoices() : 0)
                          + (m.lead ? m.lead->activeVoices() : 0) + (m.pad ? m.pad->activeVoices() : 0)
                          + (m.voice ? m.voice->activeVoices() : 0) + (m.sdrum ? m.sdrum->activeVoices() : 0) + (m.perc4 ? m.perc4->activeVoices() : 0);
        voiceCount.store(voices, std::memory_order_relaxed);
        const uint64_t s = tSeq.load(std::memory_order_relaxed);
        tSeq.store(s + 1, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);
        const int64_t g = transport.globalStep;
        const int64_t bar = g / 16;
        tPlaying.store(transport.playing, std::memory_order_relaxed);
        tStep.store(g, std::memory_order_relaxed);
        tBar.store(bar, std::memory_order_relaxed);
        tSongBar.store(current ? current->songBarAt(bar, songOrigin) : -1, std::memory_order_relaxed);
        tStart.store(transport.startTime, std::memory_order_relaxed);
        tNextBar.store(transport.nextBarTime(current ? current->bpm : 128.0), std::memory_order_relaxed);
        tNow.store(timeOf(frame), std::memory_order_relaxed);
        tSeq.store(s + 2, std::memory_order_release);
    }
};

Engine::Engine() : impl(new Impl) {}
Engine::~Engine() { delete impl; }

// Must not run concurrently with process() (JUCE: audioDeviceAboutToStart is not concurrent with callbacks).
void Engine::prepare(double sampleRate, int maxBlock)
{
    Impl& I = *impl;
    I.preMono.assign((size_t) std::max(maxBlock, 0), 0.0f);
    if (!(sampleRate > 0) || !std::isfinite(sampleRate)) sampleRate = 48000;
    // keep engine time continuous across device restarts; voices are cleared (their filters depend on sr)
    I.grid.timeBase = I.timeOf(I.frame);
    I.grid.frameBase = I.frame;
    I.grid.sr = sampleRate;
    I.grid.invSr = 1.0 / sampleRate;
    I.sr = sampleRate;
    I.pendingCount = 0;
    auto clearVoices = [](CompiledGraph* g) {
        if (!g) return;
        for (CompiledModule& m : g->modules)
        {
            if (m.drums) m.drums->stopVoices(-1e300);
            if (m.bass) m.bass->stopVoices(-1e300);
            if (m.lead) m.lead->stopVoices(-1e300);
            if (m.pad) m.pad->stopVoices(-1e300);
            if (m.voice) m.voice->stopVoices(-1e300);
            if (m.sdrum) m.sdrum->stopVoices(-1.0);
            if (m.adsr) m.adsr->stop(-1.0);
            if (m.perc4) m.perc4->stop(-1.0);
        }
    };
    clearVoices(I.current); // states only in the pending graph are new and have no voices
    if (I.padIR && I.padIRsr != sampleRate) // the pad space IR depends on the sample rate (allocates: message thread)
    {
        const auto ir = I.padSpaceIR(sampleRate);
        for (auto& [id, lv] : I.live)
            if (lv.pad) lv.pad->setSpaceIR(ir);
    }
    for (auto& [id, lv] : I.live)
        if (lv.scope) lv.scope->setRate(sampleRate);
    I.reverbIRs.clear(); // reverb IRs depend on the sample rate too; re-set every convolver (not concurrent with process())
    for (auto& [id, lv] : I.live)
        for (int ch = 0; ch < 3; ++ch)
            if (!lv.reverbConvs[ch].empty() && lv.reverbRate[ch] != sampleRate)
            {
                const auto ir = Impl::reverbIR(sampleRate, lv.reverbSize[ch], ch);
                for (auto& c : lv.reverbConvs[ch]) c->setIR(ir);
                lv.reverbRate[ch] = sampleRate;
                char key[64];
                Impl::reverbIRKey(key, lv.reverbSize[ch], sampleRate, ch);
                lv.reverbKey[ch] = key;
            }
}

void Engine::setMasterBypassForTests(bool bypass) { gMasterBypass.store(bypass); }
void Engine::setMasterHeadroomForTests(float gain) { gMasterHeadroom.store(gain < 0 ? kMasterHeadroom : gain); }

const float* Engine::preMonitor() const noexcept { return impl->preMono.data(); }

float Engine::masterReduction() const { return impl->masterBus.reduction(); }

void Engine::setSnapshot(const PatchSnapshot& s)
{
    impl->collect();
    CompiledGraph* g = impl->compileSet(s);
    delete impl->pending.exchange(g, std::memory_order_acq_rel); // never seen by the audio thread
}

void Engine::play(bool resume) { impl->controls.push(Control { Control::play, resume ? 1.0 : 0.0, 0 }); }
void Engine::stop() { impl->controls.push(Control { Control::stop, 0, 0 }); }
void Engine::setOutputLevel(float v)
{
    if (!std::isfinite(v)) return;
    impl->controls.push(Control { Control::level, std::clamp((double) v, 0.0, 1.0), 0 });
}
void Engine::seed(uint64_t s) { impl->controls.push(Control { Control::seed, 0, s }); }

void Engine::process(float* const* out, int numCh, int numFrames, NoteBlock& notes) noexcept
{
    Impl& I = *impl;
    DenormalGuard guard;
    notes.count = 0;
    I.adoptGraph();
    I.drainControls();
    const int64_t callStart = I.frame;
    for (int off = 0; off < numFrames;)
    {
        const int n = I.framesToTurn(std::min(kChunk, numFrames - off));
        I.renderChunk(out, numCh, off, n, callStart, notes);
        off += n;
    }
    // notes in time order (insertion sort; blocks hold a handful)
    for (int i = 1; i < notes.count; ++i)
    {
        NoteOut x = notes.data[i];
        int j = i - 1;
        while (j >= 0 && notes.data[j].sampleOffset > x.sampleOffset)
        {
            notes.data[j + 1] = notes.data[j];
            --j;
        }
        notes.data[j + 1] = x;
    }
    I.publishTransport();
}

bool Engine::popActivity(ActivityOut& a) { return impl->activityRing.pop(a); }

uint32_t Engine::handleOf(const std::string& id) const
{
    if (id == kSongActivityId) return kSongHandle;
    auto it = impl->idToHandle.find(id);
    return it == impl->idToHandle.end() ? 0 : it->second;
}

bool Engine::handleToId(uint32_t handle, std::string& id) const
{
    if (handle == kSongHandle)
    {
        id = kSongActivityId;
        return true;
    }
    auto it = impl->handleNames.find(handle);
    if (it == impl->handleNames.end()) return false;
    id = it->second;
    return true;
}

void Engine::moduleMeters(std::vector<std::pair<std::string, float>>& out) const
{
    out.clear();
    for (const auto& [id, lv] : impl->live)
        if (lv.compressor) out.emplace_back(id, lv.compressor->reduction());
}

uint64_t Engine::moduleScope(const std::string& id, size_t want, std::vector<std::pair<float, float>>& out) const
{
    out.clear();
    const auto it = impl->live.find(id);
    if (it == impl->live.end() || !it->second.scope) return 0;
    const ModuleScope& s = *it->second.scope;
    const uint64_t head = s.written();
    const uint64_t n = std::min<uint64_t>({ want, head, ModuleScope::kColumns - 32 }); // (32: what may be written over while this reads)
    out.resize((size_t) n);
    for (uint64_t i = 0; i < n; ++i) s.column(head - n + i, out[(size_t) i].first, out[(size_t) i].second);
    return head;
}

void Engine::stripPeaks(std::vector<StripPeak>& out)
{
    out.clear();
    for (const auto& [id, lv] : impl->live)
    {
        if (!lv.strip) continue;
        StripPeak p { &id, 0, 0 };
        lv.strip->takePeaks(p.l, p.r);
        out.push_back(p);
    }
}

TransportView Engine::transport() const
{
    const Impl& I = *impl;
    TransportView t;
    for (;;)
    {
        const uint64_t s0 = I.tSeq.load(std::memory_order_acquire);
        if (s0 & 1) continue;
        t.playing = I.tPlaying.load(std::memory_order_relaxed);
        t.step = I.tStep.load(std::memory_order_relaxed);
        t.bar = I.tBar.load(std::memory_order_relaxed);
        t.songBar = I.tSongBar.load(std::memory_order_relaxed);
        t.startTime = I.tStart.load(std::memory_order_relaxed);
        t.nextBarTime = I.tNextBar.load(std::memory_order_relaxed);
        t.now = I.tNow.load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (I.tSeq.load(std::memory_order_relaxed) == s0) return t;
    }
}

MeterView Engine::meters() const
{
    const Impl& I = *impl;
    MeterView v;
    v.masterRms = I.mRms.load(std::memory_order_relaxed);
    v.masterPeak = I.mPeak.load(std::memory_order_relaxed);
    v.rmsL = I.mRmsL.load(std::memory_order_relaxed);
    v.rmsR = I.mRmsR.load(std::memory_order_relaxed);
    v.peakL = I.mPeakL.load(std::memory_order_relaxed);
    v.peakR = I.mPeakR.load(std::memory_order_relaxed);
    return v;
}
int Engine::activeVoices() const { return impl->voiceCount.load(std::memory_order_relaxed); }
uint64_t Engine::droppedActivity() const { return impl->dropped.load(std::memory_order_relaxed); }
void Engine::collectGarbage() { impl->collect(); }
void Engine::keepAutomationFramesForTests(bool on) { impl->keepFrames = on; }

Engine::AutomationStats Engine::automationStats() const
{
    return AutomationStats { impl->autoFrameCount, impl->autoSlotCount, impl->autoSharedTracks };
}
} // namespace phase
