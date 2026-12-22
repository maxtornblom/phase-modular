// Modulation-cable routing (port of the Web Audio mod-cable semantics of Engine.routeCables).
//
// In TS a mod cable is `src.connect(dst)` from a mod output (LfoModule.out, a GainNode carrying
// source * depth) into a target's mod input, which is a GainNode wired into an a-rate AudioParam:
//   cut   (bass, lead, pad, lowpass, highpass): GainNode gain 2400 -> BiquadFilterNode.detune
//         => computedFrequency = frequency * 2^(2400 * sum / 1200): +-2 octaves at full LFO depth
//   pitch (lead): GainNode gain 1200 -> pitchBus -> every oscillator's detune (+-1 octave at full depth)
// An AudioParam's value is intrinsic (automation timeline) + the sum of its connected inputs, at audio
// rate in the same render quantum, so targets add the modulation per sample after automation. A GainNode
// input sums all its connections; Web Audio connect() is idempotent, so a duplicate (src, dst) cable is
// one connection. Targets get the summed, scaled signal (cents) via modSum(); nullptr = nothing patched,
// in which case they must run their unmodulated code path unchanged.
// Effects ported later (lowpass/highpass `cut`, ...) only need a ModPort + scale entry and a modSum() call.
#pragma once

#include "modules/Tick.h"
#include "phase/PatchSnapshot.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace phase
{
struct CompiledGraph;
struct CompiledModule;
struct ModuleHost;

// cv: VCA level, pwm: VCO pulse width, cv2: VCA CV 2 (multiplies CV); cvA..cvE: a module's own knob CV inputs (raw
// mod units, the module decides what they move: knobCv() names them per type)
enum class ModPort : uint8_t { cut, pitch, cv, pwm, cv2, cvA, cvB, cvC, cvD, cvE };
constexpr int kModPorts = 10;

/** Mod input port of `target` by id (false for ids that are not mod inputs of it). */
bool modPortOf(ModuleType target, std::string_view portId, ModPort& out) noexcept;
/** Gain of the target's input GainNode (cents per unit of mod signal); 0 = the target has no such input. */
double modScale(ModuleType target, ModPort port) noexcept;

/** Per-target mod inputs: module indices of the sources cabled into each port (deduped, cable order). */
struct ModInputs
{
    std::vector<int> src[kModPorts];
    bool any() const noexcept
    {
        for (const auto& s : src)
            if (!s.empty()) return true;
        return false;
    }
};

/** Compile: record a mod cable from module index `srcIndex` into `target`'s input `portId`. */
void addModCable(CompiledModule& target, int srcIndex, std::string_view portId);

// --- audio thread (Engine glue; the mod sources are the LFOs and the ADSRs) ---
/** Adopt every LFO of a newly published graph (first sight: seed from engineSeed / handle). */
void modAdopt(CompiledGraph& g, double now, uint64_t engineSeed) noexcept;
void modReseed(CompiledGraph& g, uint64_t engineSeed) noexcept;
/** Transport start at `at` (EngineModule.onStart). */
void modStart(CompiledGraph& g, double at) noexcept;
/** Master step (EngineModule.onStep). */
void modStep(CompiledGraph& g, const Tick& tick, ModuleHost& host) noexcept;
/** Render every mod source into its module buffer; call before any target renders this chunk. */
void modRenderSources(CompiledGraph& g, int count, const TimeGrid& grid, int64_t f0) noexcept;
/**
 * Summed modulation of `m`'s `port` in the target param's unit (cents), or nullptr when nothing is patched.
 * `scratch` must hold kChunk floats.
 */
/** Renders a plug module into its buffers; an effect's input is already in them. */
void plugRender(CompiledGraph& g, CompiledModule& m, int count, const TimeGrid& grid, int64_t f0, const float* side = nullptr) noexcept;
const float* modSum(const CompiledGraph& g, const CompiledModule& m, ModPort port, float* scratch, int count) noexcept;
} // namespace phase
