// Plain-struct mirror of EnginePatch (src/engine-client/protocol.ts). Built on the message thread only.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace phase
{
// Same order as ModuleType in src/core/types.ts.
enum class ModuleType : uint8_t
{
    output, clock, drums, bass, lead, pad, sequencer, lfo,
    reverb, delay, distortion, lowpass, highpass, compressor, bitcrusher, chorus, flanger,
    fold, eq, duck, tremolo, ringmod, transient,
    noise, osc, drone,
    drumseq, kick, snare, clap, hat, perc, mixer, acid, // modular workflow (separate drum voices, mixer, 303)
    width, // stereo width (mid / side)
    hardkick, deepkick, asnare, aclap, metal, fmdrum, // synth drum voices (modules/SynthDrum.h)
    vco, vca, adsr, // modular building blocks (modules/ModularCore.h)
    euclid, random, // clocked gate / note generators (modules/Generators.h)
    acidseq, chordarp, chanceseq, // pattern sequencers (modules/Sequencers.h)
    perc4, // four-voice FM percussion (modules/Perc4.h)
    resonator, fracture, // modal resonator, particle percussion (modules/Physical.h)
    rawvcf, lpg, multifold, carve, // filters & shapers (modules/Shapers.h)
    dualfilter, morphfilter, morphxy, sieve, xmod, // more filters & shapers (modules/Filters2.h)
    stepseq, seq16, sliderseq, metroseq, quantizer, coin, twindrum, // more sequencers, TWINDRUM (modules/Sequencers2.h)
    randmem, // random gates + voltages with memory (modules/Sequencers3.h)
    harmony, // chord progression + melody harmoniser (modules/Sequencers3.h)
    multiseq, // four-track note sequencer (modules/Sequencers3.h)
    swarm, waveshelf, choir, weather, hertz, ceiling, fourheads, graincloud, risefall, roamer, // plug modules (modules/Plug.h)
    funnel, gaterule, fourhills, stagepath, gargle, foldpair, voiceprint, stairwell, frost, bigair,
    howl, chimebox, pitchdust, warmwash, roundtape, threemoons, binder, cloudlab, stumble, sendsteps,
    mix8, mix16, stereomix, // bigger mixers (modules/Mixer.h)
    oneknob, robottalk, // plug modules
    strip, // a channel strip of the app's Mixer (modules/Strip.h); no module of the rack, so not in types.ts
    unknown
};

using ParamValue = std::variant<double, std::string, bool>;

constexpr int kMaxSteps = 128; // (four lines of two bars in a MULTISEQ; the others go up to 64)

struct Step
{
    float w = 0;
    int deg = 0;
    int oct = 0;
    int len = 1;
    bool acc = false;
    bool slide = false;
    bool tie = false; // MULTISEQ: continues the previous note, no new gate
    int rat = 1;      // MULTISEQ: ratchet, hits in the step (1..4)
    bool operator==(const Step&) const = default;
};

struct NotePattern
{
    int length = 16;
    std::vector<Step> steps;
    bool operator==(const NotePattern&) const = default;
};

// Lane order: kick, snare, clap, chh, ohh, perc (DRUM_LANES in src/core/types.ts).
enum class DrumLane : uint8_t { kick, snare, clap, chh, ohh, perc };
constexpr int kDrumLanes = 6;

struct DrumLanePattern
{
    std::array<float, kMaxSteps> w {};
    std::array<float, kMaxSteps> v {};
    bool operator==(const DrumLanePattern&) const = default;
};

struct DrumPattern
{
    int length = 16;
    std::array<DrumLanePattern, kDrumLanes> lanes {};
    bool operator==(const DrumPattern&) const = default;
};

struct ModuleSnapshot
{
    std::string id;
    ModuleType type = ModuleType::unknown;
    std::vector<std::pair<std::string, ParamValue>> params;
    std::variant<std::monostate, NotePattern, DrumPattern> pattern;
    bool operator==(const ModuleSnapshot&) const = default;
};

struct PortRef
{
    std::string module;
    std::string port;
    bool operator==(const PortRef&) const = default;
};

struct CableSnapshot
{
    std::string id;
    PortRef from;
    PortRef to;
    bool operator==(const CableSnapshot&) const = default;
};

struct MasterSnapshot
{
    double volume = 0.8, lowcut = 25, highcut = 18000, drive = 0.1, glue = 0.4;
};

// A scene is the rack with some track modules (drums / bass / lead / pad) swapped for variants. Scene 0 is the
// patch itself; PatchSnapshot::scenes[i] is scene i + 1 and lists only the modules that differ (matched by id).
struct SceneSnapshot
{
    std::vector<ModuleSnapshot> modules;
};

// From `step` (16th notes since the part start) the part plays `scene`: glides are runs of scenes with
// interpolated knob values.
struct SceneRamp
{
    int step = 0;
    int scene = 0;
};

struct SongPartSnapshot
{
    std::string id;
    std::string name;
    int bars = 8;
    std::vector<std::string> muted;
    int scene = 0;                // scene the part starts in
    std::vector<SceneRamp> ramp;  // ascending by step
};

// Knob automation (EnginePatch.song.automation): a module param's value over the song. `step` is in 16ths from the
// song start (part 1 bar 0), `v` in param units. Linear between points, a step when the earlier point holds; the
// first value before the first point, the last after the last one (automationValueAt in Semantics.h).
struct AutoPointSnapshot
{
    double step = 0;
    double v = 0;
    bool hold = false;
    bool operator==(const AutoPointSnapshot&) const = default;
};

struct AutoLaneSnapshot
{
    std::string module;
    std::string param;
    std::vector<AutoPointSnapshot> points; // ascending by step
    bool operator==(const AutoLaneSnapshot&) const = default;
};

struct SongSnapshot
{
    bool enabled = false;
    std::vector<SongPartSnapshot> parts;
    std::vector<AutoLaneSnapshot> automation; // empty = none
};

struct PatchSnapshot
{
    double bpm = 128, swing = 0, groove = 0;
    int key = 9;
    std::string scale = "minor";
    std::vector<int> progression { 0 };
    int barsPerChord = 2;
    MasterSnapshot master;
    SongSnapshot song;
    std::vector<SceneSnapshot> scenes; // see SceneSnapshot
    std::vector<ModuleSnapshot> modules;
    std::vector<CableSnapshot> cables;
};
} // namespace phase
