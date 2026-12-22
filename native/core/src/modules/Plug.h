// Plug modules: self-contained sounds, effects and modulators that share one socket in the engine. A module here is a
// PlugState plus a row in the table of Plug.cpp (its knobs in order); its ports come from Semantics.cpp:
//   note / gate inputs  -> onEvent(port, ...), numbered in port order
//   mod inputs          -> io.cv[0..4], in port order (null = nothing patched)
//   `in`                -> io.l / io.r (processed in place), any other audio input -> io.side
//   `out` / `l` / `r`   -> io.l / io.r; every further output is a tap, numbered in port order
#pragma once

#include "NoteEvent.h"
#include "Tick.h"
#include "phase/PatchSnapshot.h"

#include <array>
#include <cstdint>
#include <memory>

namespace phase
{
constexpr int kPlugParams = 24, kPlugCv = 5, kPlugTaps = 4, kPlugBlock = 128;

struct PlugParamDef
{
    const char* id;
    double def;
    const char* options = nullptr; // a select's values, "a|b|c": the param is the index
};
struct PlugDef
{
    ModuleType type;
    bool modSource; // rendered with the LFOs: `out` is a modulation signal
    bool stereo;
    const PlugParamDef* params;
    int count;
};
/** The table row of a plug module, null for every other type. */
const PlugDef* plugDef(ModuleType t) noexcept;

struct PlugParams
{
    std::array<float, kPlugParams> v {};
    uint32_t patched = 0; // bit per note / gate input with a cable
};

struct PlugIo
{
    float* l = nullptr;
    float* r = nullptr; // null for a mono module
    const float* side = nullptr;
    std::array<const float*, kPlugCv> cv {};
    int n = 0;
    const TimeGrid* grid = nullptr;
    int64_t f0 = 0;
    double bpm = 120;
};

class PlugState
{
public:
    explicit PlugState(uint32_t h) : handle(h), rng(h * 2654435761u ^ 0x9e3779b9u) {}
    virtual ~PlugState() = default;
    virtual void process(const PlugParams& p, PlugIo& io) noexcept = 0;

    void onEvent(int port, const NoteEvent& ev) noexcept;
    void seed(uint32_t s) noexcept { rng = s ? s : 1; }
    /** Forget the events that have not sounded yet. */
    void stop() noexcept { nq = 0; onStop(); }
    const float* tap(int k) const noexcept { return taps[(size_t) (k < kPlugTaps ? k : 0)].data(); }

protected:
    struct Event { double time, midi, vel, dur; int port; };
    virtual void onStop() noexcept {}
    /** Takes the next event due by `t`. */
    bool due(double t, Event& e) noexcept;
    double unit() noexcept // 0..1
    {
        rng ^= rng << 13, rng ^= rng >> 17, rng ^= rng << 5;
        return rng / 4294967296.0;
    }
    double bi() noexcept { return unit() * 2 - 1; }

    uint32_t handle, rng;
    std::array<std::array<float, kPlugBlock>, kPlugTaps> taps {};

private:
    std::array<Event, 32> queue {};
    int nq = 0;
};

/** A new state for a plug module (message thread: it may allocate). */
std::shared_ptr<PlugState> makePlug(ModuleType t, uint32_t handle);
} // namespace phase
