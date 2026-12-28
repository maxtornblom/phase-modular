// CompiledGraph: immutable result of compiling a PatchSnapshot on the message thread. The audio thread
// only reads the structure (and writes into its scratch buffers); persistent DSP state lives in
// DrumsState / BassState objects shared (via shared_ptr, touched only on the message thread) between graphs.
#pragma once

#include "modules/Bass.h"
#include "modules/Bitcrusher.h"
#include "modules/ExtraFx.h"
#include "modules/SynthDrum.h"
#include "modules/ModularCore.h"
#include "modules/Generators.h"
#include "modules/Sequencers.h"
#include "modules/Perc4.h"
#include "modules/Physical.h"
#include "modules/Shapers.h"
#include "modules/Filters2.h"
#include "modules/Sequencers2.h"
#include "modules/Sequencers3.h"
#include "modules/ToneGen.h"
#include "modules/Clock.h"
#include "modules/Compressor.h"
#include "modules/Distortion.h"
#include "modules/DrumSeq.h"
#include "modules/Drums.h"
#include "modules/Filter.h"
#include "ModRouting.h"
#include "ModuleScope.h"
#include "modules/Lead.h"
#include "modules/Lfo.h"
#include "modules/MasterBus.h"
#include "modules/Mixer.h"
#include "modules/Pad.h"
#include "modules/Pan.h"
#include "modules/Reverb.h"
#include "modules/Delay.h"
#include "modules/Chorus.h"
#include "modules/Flanger.h"
#include "modules/Width.h"
#include "modules/Plug.h"
#include "modules/Sequencer.h"
#include "modules/Strip.h"
#include "NoteRouting.h"
#include "phase/PatchSnapshot.h"

#include <memory>
#include <vector>

namespace phase
{
enum class NodeKind : uint8_t
{
    output,  // sums its audio input into the master bus
    clock,
    drums,
    bass,
    lead,
    pad,
    lfo,     // mod source: rendered before the audio nodes (modRenderSources)
    delay,   // time-based effects: audio in -> out (modules/Delay.h, Chorus.h, Flanger.h)
    chorus,
    flanger,
    filter,  // lowpass / highpass
    distortion,
    bitcrusher,
    compressor,
    reverb,
    tone,    // noise / osc / drone: free-running sources (modules/ToneGen.h)
    extra,   // fold / eq / duck / tremolo (modules/ExtraFx.h)
    drumseq,   // drum sequencer: gate events only, no audio (modules/DrumSeq.h)
    drumvoice, // kick / snare / clap / hat / perc: one drum lane of a DrumsState, played from `trig`
    synthdrum, // hardkick / deepkick / asnare / aclap / metal / fmdrum: own voice pool (modules/SynthDrum.h), played from `trig`
    vco,       // oscillator played from V/OCT notes (modules/ModularCore.h)
    vca,       // audio in -> out, level x CV
    adsr,      // envelope mod source (rendered with the LFOs), opened by gates
    euclid,    // clocked gate generators: no audio (modules/Generators.h)
    randgen,
    acidseq,   // pattern sequencers: no audio (modules/Sequencers.h)
    chordarp,
    chanceseq,
    resonator, // modal resonator: audio in (+ strikes on TRIG) -> out (modules/Physical.h)
    fracture,  // particle percussion, always stereo out
    rawvcf, lpg, multifold, carve, // filters & shapers (modules/Shapers.h): audio in -> out
    dualfilter, morphfilter, morphxy, sieve, xmod, // modules/Filters2.h (morphxy / sieve: always stereo out)
    stepseq, sliderseq, metroseq, // clocked note sources (modules/Sequencers2.h; seq16 is a stepseq)
    quantizer, coin,               // note / gate processors
    twindrum,                      // two drum / envelope / LFO channels
    randmem,                       // random gates + voltages: no audio, mod taps (modules/Sequencers3.h)
    harmony,                       // chord progression + melody harmoniser: note outs only (modules/Sequencers3.h)
    multiseq,                      // four-track note sequencer: note outs, velocity mod taps (modules/Sequencers3.h)
    perc4,     // four FM percussion voices: OUT is the mix, OUT 1-4 taps (modules/Perc4.h)
    tap,       // a module's extra audio output (VCO SIN / TRI / SAW / SQR): filled from its owner, read like any module
    mixer,     // in1..in6 -> out (modules/Mixer.h)
    width,     // stereo width: mid / side (modules/Width.h), always stereo out
    strip,     // channel strip and meter of the app's Mixer (modules/Strip.h): mono until it is panned or fed stereo
    plug,    // a plug module (modules/Plug.h): sources and effects
    plugmod, // ... and the ones that make modulation (rendered with the LFOs)
    bypass,  // unsupported effect with audio in/out: passes its input through (phase 1)
    silent,  // unsupported source / other: produces silence
};

/** One clock cable: target module index, clock output id (ClockOut) and whether it feeds the target's `rst`. */
struct ClockTarget
{
    int idx = -1;
    uint8_t out = kClockOut;
    bool toReset = false;
    uint8_t input = 0; // which clock input of the target: 0 = CLK (T CLK), 1 = the second one (RANDMEM X CLK); a plug module: its event input (plugEventPort)
};

struct CompiledModule
{
    uint32_t handle = 0;
    ModuleType type = ModuleType::unknown;
    NodeKind kind = NodeKind::silent;
    std::shared_ptr<ModuleScope> scope; // modules whose display shows their sound
    ClockParams clock;
    std::unique_ptr<DrumsParams> drumsParams;
    std::shared_ptr<DrumsState> drums;
    std::unique_ptr<BassParams> bassParams;
    std::shared_ptr<BassState> bass;
    std::unique_ptr<LeadParams> leadParams;
    std::shared_ptr<LeadState> lead;
    std::unique_ptr<PadParams> padParams;
    std::shared_ptr<PadState> pad;
    std::unique_ptr<SequencerParams> seqParams; // NodeKind::silent (no audio); identified by `seq`
    std::shared_ptr<SequencerState> seq;
    std::vector<NoteRoute> noteRoutes; // this module's `nout` cables (cable order, duplicates kept)
    std::unique_ptr<LfoParams> lfoParams;
    std::shared_ptr<LfoState> lfo;
    std::unique_ptr<DelayParams> delayParams;
    std::shared_ptr<DelayState> delay;
    std::unique_ptr<ChorusParams> chorusParams;
    std::shared_ptr<ChorusState> chorus;
    std::unique_ptr<FlangerParams> flangerParams;
    std::shared_ptr<FlangerState> flanger;
    std::unique_ptr<FilterParams> filterParams;
    std::shared_ptr<FilterState> filter;
    std::unique_ptr<DistortionParams> distortionParams;
    std::shared_ptr<DistortionState> distortion;
    std::unique_ptr<BitcrusherParams> bitcrusherParams;
    std::shared_ptr<BitcrusherState> bitcrusher;
    std::unique_ptr<CompressorParams> compressorParams;
    std::shared_ptr<CompressorState> compressor;
    std::unique_ptr<ToneParams> toneParams;
    std::shared_ptr<ToneGenState> tone;
    std::unique_ptr<ExtraParams> extraParams;
    std::shared_ptr<ExtraFxState> extra;
    std::unique_ptr<ReverbParams> reverbParams;
    std::shared_ptr<ReverbState> reverb;
    std::unique_ptr<WidthParams> widthParams;
    std::shared_ptr<WidthState> width;
    ModInputs mod;                 // mod cables into this module's mod inputs (ModRouting.h)
    TrackState* track = nullptr;   // song-gated state (drums / bass), owned by the shared_ptr above
    std::vector<ClockTarget> clockTargets; // modules fed by this clock's outputs (cable order, duplicates kept)
    uint32_t clockOutMask = 0;             // bit per ClockOut with at least one target
    std::unique_ptr<DrumSeqParams> drumseqParams; // NodeKind::drumseq
    std::shared_ptr<DrumSeqState> drumseq;
    std::unique_ptr<DrumsParams> voiceParams;     // NodeKind::drumvoice: a DrumsState playing only voiceLane
    std::shared_ptr<DrumsState> voice;
    int voiceLane = 0;
    std::unique_ptr<SynthDrumParams> sdrumParams; // NodeKind::synthdrum
    std::shared_ptr<SynthDrumState> sdrum;
    std::unique_ptr<VcoParams> vcoParams;         // NodeKind::vco
    std::shared_ptr<VcoState> vco;
    std::unique_ptr<AdsrParams> adsrParams;       // NodeKind::adsr
    std::shared_ptr<AdsrState> adsr;
    std::unique_ptr<VcaParams> vcaParams;         // NodeKind::vca
    std::unique_ptr<EuclidParams> euclidParams;   // NodeKind::euclid
    std::shared_ptr<EuclidState> euclid;
    std::unique_ptr<RandomParams> randomParams;   // NodeKind::randgen
    std::shared_ptr<RandomState> rand;
    std::unique_ptr<AcidSeqParams> acidseqParams; // NodeKind::acidseq
    std::shared_ptr<AcidSeqState> acidseq;
    std::unique_ptr<ChordArpParams> chordarpParams; // NodeKind::chordarp
    std::shared_ptr<ChordArpState> chordarp;
    std::unique_ptr<ChanceSeqParams> chanceParams; // NodeKind::chanceseq
    std::shared_ptr<ChanceSeqState> chance;
    std::unique_ptr<Perc4Params> perc4Params;     // NodeKind::perc4
    std::shared_ptr<Perc4State> perc4;
    std::unique_ptr<ResonatorParams> resoParams;  // NodeKind::resonator
    std::shared_ptr<ResonatorState> reso;
    std::unique_ptr<FractureParams> fractureParams; // NodeKind::fracture
    std::shared_ptr<FractureState> fracture;
    std::unique_ptr<RawVcfParams> rawvcfParams;
    std::shared_ptr<RawVcfState> rawvcf;
    std::unique_ptr<LpgParams> lpgParams;
    std::shared_ptr<LpgState> lpg;
    std::unique_ptr<MultiFoldParams> multifoldParams;
    std::shared_ptr<MultiFoldState> multifold;
    std::unique_ptr<CarveParams> carveParams;
    std::shared_ptr<CarveState> carve;
    std::unique_ptr<DualFilterParams> dualParams;
    std::shared_ptr<DualFilterState> dual;
    std::unique_ptr<MorphFilterParams> morphParams;
    std::shared_ptr<MorphFilterState> morph;
    std::unique_ptr<MorphXYParams> xyParams;
    std::shared_ptr<MorphXYState> xy;
    std::unique_ptr<SieveParams> sieveParams;
    std::shared_ptr<SieveState> sieve;
    std::unique_ptr<XModParams> xmodParams;
    std::shared_ptr<XModState> xmod;
    std::unique_ptr<StepSeqParams> stepParams;
    std::shared_ptr<StepSeqState> step;
    std::unique_ptr<SliderSeqParams> sliderParams;
    std::shared_ptr<SliderSeqState> slider;
    std::unique_ptr<MetroSeqParams> metroParams;
    std::shared_ptr<MetroSeqState> metro;
    std::unique_ptr<QuantizerParams> quantParams;
    std::shared_ptr<QuantizerState> quant;
    std::unique_ptr<CoinParams> coinParams;
    std::shared_ptr<CoinState> coin;
    std::unique_ptr<TwinDrumParams> twinParams;
    std::shared_ptr<TwinDrumState> twin;
    std::unique_ptr<RandMemParams> randmemParams;
    std::shared_ptr<RandMemState> randmem;
    std::unique_ptr<HarmonyModParams> hmodParams;
    std::shared_ptr<HarmonyModState> hmod;
    std::unique_ptr<MultiSeqParams> multiseqParams; // NodeKind::multiseq
    std::shared_ptr<MultiSeqState> multiseq;
    std::unique_ptr<PlugParams> plugParams;       // NodeKind::plug / plugmod
    std::shared_ptr<PlugState> plug;
    std::vector<int> sideInputs;                  // a second audio input (ringmod Y, duck SC), summed apart from audioInputs
    int tapOwner = -1;                            // NodeKind::tap: module index of the owner and which of its extra outputs
    uint8_t tapPort = 0;
    std::unique_ptr<MixerParams> mixerParams;     // NodeKind::mixer
    std::shared_ptr<MixerState> mixer;
    std::vector<std::pair<int, int>> mixInputs;   // (source module, input port 0..5) per mixer cable (cable order, duplicates kept)
    std::unique_ptr<StripParams> stripParams;     // NodeKind::strip
    std::shared_ptr<StripState> strip;
    bool marksCabled = false;                     // acid: a cable feeds `acc` or `slide` (its notes wait for them, BassState::hold)
    bool gateCabled = false;                      // acid: a cable feeds `gate` (`cv` events then do not play, NoteRouting.cpp)
    std::vector<int> audioInputs;  // module indices whose `out` is cabled to this module's `in` (deduped)
    float* buf = nullptr;          // mono output buffer (kChunk) in CompiledGraph::buffers; the L channel when stereoOut
    // Stereo (part 1). A cable carries mono or stereo implicitly: a module is stereoOut when it is a panned source
    // (pan != 0 now or earlier: PanState), a mixer with pan or a stereo input, or an output / bypass with a stereo
    // input. Mono effects fold a stereo input to 0.5 * (L + R) (foldIn); see stereoMode below.
    // A mono module's R is its L (outR()).
    float* bufR = nullptr;         // R output buffer (kChunk), only when stereoOut
    bool stereoOut = false;
    bool foldIn = false;           // effect with a stereo input: sumInputs folds it to mono
    uint32_t mixStereoMask = 0;    // mixer: bit k = input port k has a stereo source
    std::shared_ptr<PanState> pan; // panned source (sticky while the module lives); null = never panned
    double panPos = 0;             // pan param (-1..1)
    // a mono effect fed by one panned chain (a panned lead through a bitcrusher): it runs mono on the folded input and
    // is then panned like that chain, so a pan survives mono effects. `pan` then points at carryPan, its own smoothing.
    bool carried = false;
    std::shared_ptr<PanState> carryPan;
    // Stereo (part 2): reverb / delay / chorus / flanger / tremolo / compressor with `stereo` = 'stereo' are
    // stereoOut and render their stereo path (sumInputsStereo, then renderStereo & co.); width is always stereoOut.
    // In mono mode (the default) they and the other effects stay mono and fold a stereo input (foldIn).
    bool stereoMode = false;
    bool stereoIn = false;         // effect: at least one audio input is stereo

    const float* outR() const noexcept { return stereoOut ? bufR : buf; }
};

// Every per-module params bundle of CompiledModule (keep in sync when adding a module type): what an automation
// frame carries (swapParams).
#define PHASE_MODULE_PARAMS(X)                                                                                         \
    X(drumsParams) X(bassParams) X(leadParams) X(padParams) X(seqParams) X(lfoParams) X(delayParams) X(chorusParams)  \
    X(flangerParams) X(filterParams) X(distortionParams) X(bitcrusherParams) X(compressorParams) X(toneParams)         \
    X(extraParams) X(reverbParams) X(widthParams) X(drumseqParams) X(voiceParams) X(sdrumParams) X(vcoParams)          \
    X(adsrParams) X(vcaParams) X(euclidParams) X(randomParams) X(acidseqParams) X(chordarpParams) X(chanceParams)      \
    X(perc4Params) X(resoParams) X(fractureParams) X(rawvcfParams) X(lpgParams) X(multifoldParams) X(carveParams)      \
    X(dualParams) X(morphParams) X(xyParams) X(sieveParams) X(xmodParams) X(stepParams) X(sliderParams)                \
    X(metroParams) X(quantParams) X(coinParams) X(twinParams) X(randmemParams) X(hmodParams) X(multiseqParams)      \
    X(mixerParams) X(plugParams) X(stripParams)

/** Exchange the knob-derived parts of two modules (params bundles, clock params, pan position): pointer and value
 *  swaps only, real-time safe. Applying an automation frame swaps it in; swapping again restores the base. */
inline void swapParams(CompiledModule& a, CompiledModule& b) noexcept
{
#define PHASE_SWAP_PARAMS(f) a.f.swap(b.f);
    PHASE_MODULE_PARAMS(PHASE_SWAP_PARAMS)
#undef PHASE_SWAP_PARAMS
    std::swap(a.clock, b.clock);
    std::swap(a.panPos, b.panPos);
}

/** Knob automation of one module over the song: `slot[k]` (song steps k * stride .. (k + 1) * stride - 1) plays
 *  frames[slot[k]], a module compiled from the snapshot with the automated params at the curve value of step
 *  k * stride. Identical frames are shared (one bundle per distinct value tuple). Only the params parts of a frame
 *  are used (swapParams). Shared by the scene graphs of a set whose module is not a scene variant. */
struct AutoFrames
{
    int stride = 1;
    std::vector<uint16_t> slot;
    std::vector<std::unique_ptr<CompiledModule>> frames;
};

struct AutoTrack
{
    int module = -1;                   // index into CompiledGraph::modules
    std::shared_ptr<AutoFrames> f;
    bool late = false;                 // read only while rendering (Engine: readsLate): swapped on the very sample, not when the step is planned
    int lent = -1;                     // audio thread: frame whose params are swapped into the module (-1 = base)
};

struct CompiledSongPart
{
    int bars = 0;
    std::vector<uint32_t> muted; // module handles
    int scene = 0;
    std::vector<std::pair<int, int>> ramp; // (step in part, scene), ascending
};

/** The song turning the master's knobs (lanes on `strip:master`): as AutoFrames, but whole settings of the master. */
struct MasterFrames
{
    struct Frame
    {
        double volume = 0.8;
        MasterParams params;
    };
    int stride = 1;
    std::vector<uint16_t> slot;
    std::vector<Frame> frames;
};

struct CompiledGraph
{
    double bpm = 128, swing = 0, groove = 0;
    double masterVolume = 0.8;
    MasterParams master;
    std::unique_ptr<const MasterFrames> masterFrames; // the root graph's only (null: nothing turns the master)
    Harmony harmony;
    bool songEnabled = false;
    int songTotal = 0;
    std::vector<CompiledSongPart> parts;
    // Scene graphs share this graph's modules' persistent state; only track-module params differ. The root graph
    // (scene 0) owns them; every graph in the set carries the same table (index = scene).
    std::vector<std::unique_ptr<CompiledGraph>> scenes;
    std::vector<CompiledGraph*> sceneTable;
    std::vector<CompiledModule> modules; // snapshot order (= onStep order)
    std::vector<int> audioOrder;         // topological order of audio-producing nodes (cycles excluded)
    std::vector<int> tracks;             // song-gated modules (drums, bass): CompiledModule::track is set
    std::vector<int> lfos;               // mod sources (CompiledModule::lfo is set)
    std::vector<int> envs;               // ... and the ADSRs (CompiledModule::adsr is set)
    std::vector<int> plugMods;           // ... and the plug modules that make modulation
    std::vector<int> modTaps;            // tap nodes of LFO wave outs (filled in modRenderSources)
    std::vector<int> randmems;           // RANDMEM modules (CV latched, taps rendered in modRenderSources)
    std::vector<int> selfClocked;        // RANDMEMs without a T CLK cable (ticked off the master 16th grid at their RATE) and HARMONYs without CLK (every 16th)
    std::vector<float> buffers;
    // Knob automation (song mode, while playing): AutoTrack::lent is the one audio-thread-mutable part, like buffers.
    std::vector<AutoTrack> automation;

    bool songActive() const noexcept { return songEnabled && songTotal > 0; }

    /** Song step (16ths from part 1 bar 0, wrapped) of global step `step`, or -1 when there is no song. */
    int64_t songStepAt(int64_t step, int64_t origin) const noexcept
    {
        if (!songActive()) return -1;
        const int64_t total = (int64_t) songTotal * 16;
        return (((step - origin * 16) % total) + total) % total;
    }

    int64_t songBarAt(int64_t bar, int64_t origin) const noexcept
    {
        if (!songActive()) return -1;
        return (((bar - origin) % songTotal) + songTotal) % songTotal;
    }
    const CompiledSongPart* partAt(int64_t songBar) const noexcept
    {
        if (songTotal <= 0 || songBar < 0) return nullptr;
        int64_t start = 0;
        for (const auto& p : parts)
        {
            if (songBar < start + p.bars) return &p;
            start += p.bars;
        }
        return nullptr;
    }
    /** Scene the song is in at global 16th step `step` (0 when there is no song or no scenes). */
    int sceneAtStep(int64_t step, int64_t origin) const noexcept
    {
        if (!songActive() || sceneTable.size() < 2) return 0;
        const int64_t total = (int64_t) songTotal * 16;
        const int64_t ss = (((step - origin * 16) % total) + total) % total;
        int64_t start = 0;
        for (const auto& p : parts)
        {
            if (ss < start + (int64_t) p.bars * 16)
            {
                int scene = p.scene;
                for (const auto& [at, sc] : p.ramp)
                    if (ss - start >= at) scene = sc;
                return scene < (int) sceneTable.size() ? scene : 0;
            }
            start += (int64_t) p.bars * 16;
        }
        return 0;
    }
    static bool isMuted(const CompiledSongPart* p, uint32_t handle) noexcept
    {
        if (!p) return false;
        for (uint32_t h : p->muted)
            if (h == handle) return true;
        return false;
    }
    int gateTarget(uint32_t handle, int64_t bar, int64_t origin) const noexcept
    {
        const int64_t sb = songBarAt(bar, origin);
        if (sb < 0) return 1;
        return isMuted(partAt(sb), handle) ? 0 : 1;
    }
};
} // namespace phase
