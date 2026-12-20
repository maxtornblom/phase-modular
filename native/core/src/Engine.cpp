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
        case ModuleType::mixer: return NodeKind::mixer;
        case ModuleType::acid: return NodeKind::bass; // BassState / BassParams, played from `gate` / `cv`
        case ModuleType::width: return NodeKind::width;
        case ModuleType::hardkick:
        case ModuleType::deepkick:
        case ModuleType::asnare:
        case ModuleType::aclap:
        case ModuleType::metal:
        case ModuleType::fmdrum: return NodeKind::synthdrum;
        default: return NodeKind::silent;
    }
}

/** Index of an out port among a module's ports (Semantics.cpp PortDef order), or -1. */
int portIndex(ModuleType t, std::string_view id)
{
    const PortList l = modulePorts(t);
    for (int i = 0; i < l.count; ++i)
        if (id == l.ports[i].id) return i;
    return -1;
}

/** NoteRoute::srcPort of a note / gate out port: sequencer nout 0, cv 1, gate 2; drumseq bd..pc 0..5; else 0. */
uint8_t noteSrcPort(ModuleType t, std::string_view port)
{
    if (t == ModuleType::sequencer) return port == "cv" ? 1 : port == "gate" ? 2 : 0;
    if (t == ModuleType::drumseq) return (uint8_t) std::clamp(portIndex(t, port) - 2, 0, kDrumLanes - 1);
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
bool isPanSource(NodeKind k) noexcept
{
    return k == NodeKind::drums || k == NodeKind::drumvoice || k == NodeKind::bass || k == NodeKind::lead
           || k == NodeKind::pad || k == NodeKind::tone || k == NodeKind::synthdrum;
}

constexpr const char* kMixerPan[kMixerInputs] = { "pan1", "pan2", "pan3", "pan4", "pan5", "pan6" };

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
        std::shared_ptr<SynthDrumState> sdrum;
        // Reverb convolvers per IR channel (kReverbMono: the mono downmix; kReverbL / kReverbR: the stereo mode's IR0 / IR1).
        std::vector<std::shared_ptr<dsp::ConvolverState>> reverbConvs[3]; // every convolver the audio thread may still hold
        std::string reverbKey[3];                                         // IR key of reverbConvs[c].back()
        double reverbSize[3] {}, reverbRate[3] {};                        // ... and its (clamped) size / sample rate
        int curveMode = 0; // distortion curve cache key (with curveDrive)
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

    CompiledGraph* compile(const PatchSnapshot& s)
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
                if (cm.kind == NodeKind::synthdrum) lv.sdrum = std::make_shared<SynthDrumState>(cm.handle);
            }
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
                p->octave = 1; // onNote plays the incoming pitch unshifted
                p->sub = 0;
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
                    FilterParams { hp, num(ms, "cutoff", hp ? 200.0 : 4000.0), num(ms, "res", hp ? 1.0 : 2.0) });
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
                if (!(p->drive == lv.curveDrive) || p->mode != lv.curveMode || !lv.curve)
                {
                    lv.curveDrive = p->drive;
                    lv.curveMode = p->mode;
                    lv.curve = std::make_shared<const std::vector<float>>(dsp::shaperCurve(p->drive, p->mode));
                }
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
                        break;
                    case ModuleType::eq:
                        p->kind = ExtraKind::eq;
                        p->a = num(ms, "low", 0);
                        p->b = num(ms, "mid", 0);
                        p->c = num(ms, "freq", 1000);
                        p->d = num(ms, "high", 0);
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
                    BitcrusherParams { num(ms, "bits", 8), num(ms, "rate", 4), num(ms, "mix", 0.5) });
                cm.bitcrusher = lv.bitcrusher;
            }
            else if (cm.kind == NodeKind::compressor)
            {
                cm.compressorParams = std::make_unique<CompressorParams>(CompressorParams {
                    num(ms, "threshold", -18), num(ms, "ratio", 4), num(ms, "attack", 0.01), num(ms, "release", 0.2),
                    num(ms, "makeup", 4) });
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
                static constexpr const char* kLevel[kMixerInputs] = { "level1", "level2", "level3", "level4", "level5", "level6" };
                for (int k = 0; k < kMixerInputs; ++k) p->level[k] = num(ms, kLevel[k], 0.8);
                p->master = num(ms, "master", 0.8);
                for (int k = 0; k < kMixerInputs; ++k)
                {
                    p->pan[k] = panClamp(num(ms, kMixerPan[k], 0));
                    if (p->pan[k] != 0) lv.panned = true;
                }
                if (panHint.count(ms.id)) lv.panned = true;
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
            if (cm.kind == NodeKind::mixer && lv.panned) cm.stereoOut = true;
            g->modules.push_back(std::move(cm));
        }
        // forget modules that left the patch (their state lives on in graphs that still reference it)
        for (auto it = live.begin(); it != live.end();)
            it = index.count(it->first) ? std::next(it) : live.erase(it);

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
                                    || b.kind == NodeKind::pad || b.seq || b.drumseq;
                if (a.kind == NodeKind::clock && target && out >= 0 && out < kClockOuts)
                {
                    a.clockTargets.push_back(ClockTarget { ib->second, (uint8_t) out, toReset });
                    a.clockOutMask |= 1u << out;
                }
            }
            else if (st == SignalType::note || st == SignalType::gate)
            {
                // TS bass/lead/pad.onClock return early while their `note` input is cabled: they play the
                // notes routed to them instead (NoteRouting). Drums keep self-sequencing with `trig` cabled.
                const bool acid = b.type == ModuleType::acid;
                const uint8_t dst = acid && c.to.port == "gate" ? kNoteDstGate : acid && c.to.port == "cv" ? kNoteDstCv : kNoteDstNote;
                a.noteRoutes.push_back(NoteRoute { ib->second, noteSrcPort(a.type, c.from.port), dst });
                if (b.kind == NodeKind::bass && c.to.port == "note") b.bassParams->noteConnected = true;
                if (b.kind == NodeKind::lead && c.to.port == "note") b.leadParams->noteConnected = true;
                if (b.kind == NodeKind::pad && c.to.port == "note") b.padParams->noteConnected = true;
                if (acid) b.bassParams->noteConnected = true;
                if (acid && dst == kNoteDstGate) b.gateCabled = true;
            }
            else if (st == SignalType::audio)
            {
                auto& in = b.audioInputs;
                if (std::find(in.begin(), in.end(), ia->second) == in.end()) in.push_back(ia->second);
                if (b.kind == NodeKind::mixer)
                {
                    const int k = portIndex(b.type, c.to.port); // in1..in6 = ports 0..5
                    if (k >= 0 && k < kMixerInputs) b.mixInputs.emplace_back(ia->second, k);
                }
            }
            else if (st == SignalType::mod)
                addModCable(b, ia->second, c.to.port);
        }

        // audio order (Kahn); nodes on cycles are left out and stay silent
        const size_t n = g->modules.size();
        std::vector<int> indeg(n, 0);
        std::vector<std::vector<int>> outs(n);
        for (size_t b = 0; b < n; ++b)
            for (int a : g->modules[b].audioInputs)
            {
                outs[(size_t) a].push_back((int) b);
                ++indeg[b];
            }
        std::vector<int> queue;
        for (size_t i = 0; i < n; ++i)
            if (indeg[i] == 0) queue.push_back((int) i);
        for (size_t q = 0; q < queue.size(); ++q)
        {
            const int i = queue[q];
            if (g->modules[(size_t) i].kind != NodeKind::clock && g->modules[(size_t) i].kind != NodeKind::lfo)
                g->audioOrder.push_back(i);
            for (int o : outs[(size_t) i])
                if (--indeg[(size_t) o] == 0) queue.push_back(o);
        }

        for (size_t i = 0; i < n; ++i)
        {
            if (g->modules[i].track) g->tracks.push_back((int) i);
            if (g->modules[i].lfo) g->lfos.push_back((int) i);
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
                case NodeKind::tone: m.stereoOut = m.pan != nullptr; break;
                case NodeKind::mixer:
                    m.mixStereoMask = mask;
                    m.stereoOut = m.stereoOut || mask != 0; // (stereoOut already set when panned)
                    break;
                case NodeKind::output:
                case NodeKind::bypass: m.stereoOut = anyStereo; break;
                case NodeKind::silent: m.stereoOut = false; break;
                case NodeKind::width: m.stereoOut = true; break;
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
        std::unique_ptr<CompiledGraph> root(compile(s));
        if (s.scenes.empty()) return root.release();
        constexpr size_t kMaxScenes = 512;
        PatchSnapshot variant = s;
        variant.scenes.clear();
        for (size_t i = 0; i < s.scenes.size() && i < kMaxScenes; ++i)
        {
            variant.modules = s.modules;
            for (const ModuleSnapshot& over : s.scenes[i].modules)
                for (ModuleSnapshot& m : variant.modules)
                    if (m.id == over.id && m.type == over.type) m = over;
            root->scenes.emplace_back(compile(variant));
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
        currentRoot = g;
        if (old) retire.push(old);
        // Song switched on mid-playback: part 1 starts on the next bar that has not been scheduled yet.
        if (transport.playing && !(old && old->songActive()) && g->songActive())
            songOrigin = (transport.globalStep + 15) / 16;
        // Enter the scene the song is in at the last scheduled step (a knob turn must not snap a variation back).
        curScene = transport.playing && lastStep >= 0 ? g->sceneAtStep(lastStep, songOrigin) : 0;
        current = curScene > 0 ? g->sceneTable[(size_t) curScene] : g;
        const double now = timeOf(frame);
        modAdopt(*g, now, engineSeed);
        masterBus.adopt(g->master, now);
        for (CompiledModule& m : current->modules)
        {
            if (m.seq)
            {
                m.seq->adopt(*m.seqParams);
                if (!m.seq->seen)
                {
                    m.seq->seen = true;
                    seedTrack(m);
                }
            }
            if (m.drumseq)
            {
                m.drumseq->adopt(*m.drumseqParams);
                if (!m.drumseq->seen)
                {
                    m.drumseq->seen = true;
                    seedTrack(m);
                }
            }
            if (m.voice && !m.voice->seen)
            {
                m.voice->seen = true;
                seedTrack(m);
            }
            if (m.delay) m.delay->adopt(*m.delayParams, g->bpm, now); // apply() + onGlobal() (BPM change)
            if (m.chorus) m.chorus->adopt(*m.chorusParams, now);
            if (m.flanger) m.flanger->adopt(*m.flangerParams, now);
            if (m.filter) m.filter->adopt(*m.filterParams, now);
            if (m.distortion) m.distortion->adopt(*m.distortionParams, now);
            if (m.bitcrusher) m.bitcrusher->adopt(*m.bitcrusherParams, now);
            if (m.compressor) m.compressor->adopt(*m.compressorParams, now);
            if (m.reverb) m.reverb->adopt(*m.reverbParams, now);
            if (m.width) m.width->adopt(*m.widthParams, now);
            if (!m.track) continue;
            if (m.drums) m.drums->adopt(*m.drumsParams);
            if (m.bass) m.bass->adopt(*m.bassParams, now);
            if (m.lead) m.lead->adopt(*m.leadParams, now);
            if (m.pad) m.pad->adopt(*m.padParams, now);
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
            masterGain = g->masterVolume * g->masterVolume;
        }
        if (pendingPlay) doPlay(timeOf(frame));
    }

    /** Song reached a step in another scene: the track modules take that scene's params (a live knob edit). */
    void switchScene(int scene, double t) noexcept
    {
        CompiledGraph* to = currentRoot->sceneTable[(size_t) scene];
        current = to;
        curScene = scene;
        for (CompiledModule& m : to->modules)
        {
            if (!m.track) continue;
            if (m.drums) m.drums->adopt(*m.drumsParams);
            if (m.bass) m.bass->adopt(*m.bassParams, t);
            if (m.lead) m.lead->adopt(*m.leadParams, t);
            if (m.pad) m.pad->adopt(*m.padParams, t);
        }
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
        if (const int sc = currentRoot->sceneAtStep(from, songOrigin); sc != curScene) switchScene(sc, now);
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
            }
        modStart(*current, now + kPlayLead); // LfoModule.onStart: phase 0 on the downbeat
        transport.start(now + kPlayLead);
        transport.globalStep = from;
    }

    void doStop(double now) noexcept
    {
        pendingPlay = false;
        resumeStep = std::max<int64_t>(lastStep, 0);
        transport.stop();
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
            }
        lastBar = -1;
        pendingCount = 0;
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
        stepAt(g, time, dur);
        chunkNow = chunkStart;
    }

    void stepAt(int64_t g, double time, double dur) noexcept
    {
        lastStep = g;
        if (const int want = currentRoot->sceneAtStep(g, songOrigin); want != curScene) switchScene(want, std::max(chunkNow, time - kGateLead));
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
        auto clockTo = [&](const ClockTarget& ct, const Tick& t) {
            CompiledModule& d = G.modules[(size_t) ct.idx];
            if (ct.toReset)
            {
                if (d.drumseq) d.drumseq->onReset(t);
                else if (d.seq) d.seq->onReset(t);
            }
            else if (d.drums) d.drums->onClock(*d.drumsParams, t, G.groove, *this);
            else if (d.bass) d.bass->onClock(*d.bassParams, G.harmony, t, G.groove, *this);
            else if (d.lead) d.lead->onClock(*d.leadParams, G.harmony, t, G.groove, *this);
            else if (d.pad) d.pad->onClock(*d.padParams, G.harmony, t, G.bpm, *this);
            else if (d.seq) d.seq->onClock(*d.seqParams, G.harmony, t, G.groove, *this);
            else if (d.drumseq) d.drumseq->onClock(*d.drumseqParams, t, G.groove, *this);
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
        }
        flushNotes(frame + n, callStart, notes);

        std::memset(mixL, 0, sizeof(float) * (size_t) n);
        std::memset(mixR, 0, sizeof(float) * (size_t) n);
        if (current)
        {
            CompiledGraph& G = *current;
            modRenderSources(G, n, grid, frame);
            float cut[kChunk], pitch[kChunk];
            for (int idx : G.audioOrder)
            {
                CompiledModule& m = G.modules[(size_t) idx];
                switch (m.kind)
                {
                    case NodeKind::drums: m.drums->render(*m.drumsParams, m.buf, n, grid, frame); break;
                    case NodeKind::drumvoice: m.voice->render(*m.voiceParams, m.buf, n, grid, frame); break;
                    case NodeKind::synthdrum: m.sdrum->render(*m.sdrumParams, m.buf, n, grid, frame); break;
                    case NodeKind::mixer:
                        if (!m.stereoOut)
                        {
                            m.mixer->clear(n);
                            for (const auto& [src, k] : m.mixInputs)
                            {
                                const float* in = G.modules[(size_t) src].buf;
                                float* bus = m.mixer->bus(k);
                                for (int i = 0; i < n; ++i) bus[i] += in[i];
                            }
                            m.mixer->process(*m.mixerParams, m.buf, n, grid);
                            break;
                        }
                        m.mixer->clearStereo(n);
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
                        m.mixer->processStereo(*m.mixerParams, m.buf, m.bufR, n, grid, m.mixStereoMask);
                        break;
                    case NodeKind::bass: m.bass->render(*m.bassParams, m.buf, n, grid, frame, modSum(G, m, ModPort::cut, cut, n)); break;
                    case NodeKind::lead: m.lead->render(*m.leadParams, m.buf, n, grid, frame, modSum(G, m, ModPort::cut, cut, n),
                                                       modSum(G, m, ModPort::pitch, pitch, n));
                        break;
                    case NodeKind::pad: m.pad->render(*m.padParams, m.buf, n, grid, frame, modSum(G, m, ModPort::cut, cut, n)); break;
                    case NodeKind::delay:
                        if (m.stereoOut && !m.carried)
                        {
                            sumInputsStereo(G, m, n);
                            m.delay->renderStereo(m.buf, m.bufR, n, grid, frame, m.stereoIn);
                            break;
                        }
                        sumInputs(G, m, n);
                        m.delay->render(m.buf, m.buf, n, grid, frame); // in place: each sample is read before it is written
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
                        m.distortion->process(*m.distortionParams, m.buf, n, grid, frame);
                        break;
                    case NodeKind::bitcrusher:
                        sumInputs(G, m, n);
                        m.bitcrusher->process(m.buf, n, grid, frame);
                        break;
                    case NodeKind::compressor:
                        if (m.stereoOut && !m.carried)
                        {
                            sumInputsStereo(G, m, n);
                            m.compressor->processStereo(m.buf, m.bufR, n, grid, frame);
                            break;
                        }
                        sumInputs(G, m, n);
                        m.compressor->process(m.buf, n, grid, frame);
                        break;
                    case NodeKind::tone:
                        m.tone->render(*m.toneParams, m.buf, n, grid, frame, G.harmony.key, modSum(G, m, ModPort::cut, cut, n), modSum(G, m, ModPort::pitch, pitch, n));
                        break;
                    case NodeKind::extra:
                        if (m.stereoOut && !m.carried) // tremolo in stereo mode: auto-pan
                        {
                            sumInputsStereo(G, m, n);
                            m.extra->autoPan(*m.extraParams, m.buf, m.bufR, n, grid, frame);
                            break;
                        }
                        sumInputs(G, m, n);
                        m.extra->process(*m.extraParams, m.buf, n, grid, frame, G.bpm, tStart.load(std::memory_order_relaxed));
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
                // a panned source: split its mono render into L / R (the DSP classes stay mono)
                if (m.pan && m.stereoOut) m.pan->apply(m.panPos, m.buf, m.bufR, n, grid);
            }
        }

        // 6 dB of headroom before the master chain: generated racks sum well above 0 dBFS, and without it the limiter
        // flattened every hit (about -10 LUFS at 8.5 dB crest; with it about -14 LUFS at 10.6 dB, like reference demos)
        if (!gMasterBypass.load(std::memory_order_relaxed))
        {
            const float hr = gMasterHeadroom.load(std::memory_order_relaxed);
            for (int i = 0; i < n; ++i) { mixL[i] *= hr; mixR[i] *= hr; }
            masterBus.processStereo(mixL, mixR, n, grid, frame);
        }
        const double k = std::exp(-dt / kMasterTc);
        const double mTarget = current ? current->masterVolume * current->masterVolume : masterGain;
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
                          + (m.voice ? m.voice->activeVoices() : 0) + (m.sdrum ? m.sdrum->activeVoices() : 0);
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
        }
    };
    clearVoices(I.current); // states only in the pending graph are new and have no voices
    if (I.padIR && I.padIRsr != sampleRate) // the pad space IR depends on the sample rate (allocates: message thread)
    {
        const auto ir = I.padSpaceIR(sampleRate);
        for (auto& [id, lv] : I.live)
            if (lv.pad) lv.pad->setSpaceIR(ir);
    }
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
        const int n = std::min(kChunk, numFrames - off);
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
} // namespace phase
