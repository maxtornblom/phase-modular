// Engine-neutral patch semantics; mirrors src/core/semantics.ts (+ the bits of core/song.ts and
// core/moduleSpecs.ts it depends on). Pure functions, real-time safe unless noted.
#pragma once

#include "PatchSnapshot.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace phase
{
// ---- pattern / groove --------------------------------------------------------------------------

/** Probability that a pattern step with importance w fires at the given density / randomness. */
inline bool stepFires(double w, double density, double randomness, double rnd) noexcept
{
    if (!(w > 0)) return false; // JS: `w <= 0` is false for NaN, but NaN then makes p NaN and the result false
    const double p = std::min(1.0, std::max(0.0, (w + density - 1) * 4));
    const double det = p >= 0.5 ? 1 : 0;
    return rnd < det + (p - det) * randomness;
}

struct Humanized
{
    double time;
    double vel;
};

/** Groove humanization. `rnd` is called twice, in this order: timing jitter first, velocity second. */
template <class Rnd>
inline Humanized humanize(double time, double vel, double groove, bool tight, Rnd&& rnd) noexcept
{
    const double jitter = (rnd() - 0.5) * groove * (tight ? 0.004 : 0.014);
    const double v = vel * (1 - groove * 0.35 * rnd());
    return { std::max(0.0, time + jitter), v };
}

/** MIDI note per drum lane, lane order kick, snare, clap, chh, ohh, perc. */
constexpr uint8_t kDrumMidi[kDrumLanes] = { 36, 38, 39, 42, 46, 37 };

/** Chord root (scale degree) at a master 16th-note step. */
inline int chordRootAt(const std::vector<int>& progression, int barsPerChord, int64_t globalStep) noexcept
{
    if (progression.empty()) return 0;
    const int64_t per = 16 * (int64_t) std::max(1, barsPerChord);
    const int64_t q = globalStep >= 0 ? globalStep / per : -((-globalStep + per - 1) / per);
    int64_t idx = q % (int64_t) progression.size(); // JS % keeps the sign; negative -> undefined -> 0
    if (idx < 0) return 0;
    return progression[(size_t) idx];
}

// ---- transport -----------------------------------------------------------------------------------

/** Seconds per 16th-note step. */
inline double stepDur(double bpm) noexcept { return 60 / bpm / 4; }

/** Swing delay (seconds): odd steps are pushed late by swing * 0.42 of a step. */
inline double swingOffset(int64_t globalStep, double swing, double dur) noexcept
{
    return (globalStep % 2 == 1) ? swing * 0.42 * dur : 0.0;
}

// ---- song ---------------------------------------------------------------------------------------

inline int songTotalBars(const SongSnapshot& s) noexcept
{
    int n = 0;
    for (const auto& p : s.parts) n += p.bars;
    return n;
}

inline bool songActive(const SongSnapshot& s, bool override_ = false) noexcept
{
    return (s.enabled || override_) && songTotalBars(s) > 0;
}

/** ((bar - origin) % total + total) % total; total must be > 0. */
inline int64_t wrapSongBar(int64_t bar, int64_t origin, int64_t total) noexcept
{
    return (((bar - origin) % total) + total) % total;
}

/** Song bar a master bar maps to, or -1 (TS: null) when song mode is off. */
inline int64_t songBarAt(const SongSnapshot& s, int64_t bar, int64_t origin = 0, bool override_ = false) noexcept
{
    if (!songActive(s, override_)) return -1;
    return wrapSongBar(bar, origin, songTotalBars(s));
}

/** Index of the part containing a song bar (wrapped), or -1 when there are no bars. */
inline int partIndexAtBar(const SongSnapshot& s, int64_t songBar) noexcept
{
    const int total = songTotalBars(s);
    if (total <= 0) return -1;
    const int64_t bar = wrapSongBar(songBar, 0, total);
    int64_t start = 0;
    for (size_t i = 0; i < s.parts.size(); ++i)
    {
        if (bar < start + s.parts[i].bars) return (int) i;
        start += s.parts[i].bars;
    }
    return -1;
}

/** Value of an automation lane at song step `step` (16ths): linear between points, held when the earlier point
 *  has `hold`; the first value before the first point, the last after the last. Points ascending by step. NaN when
 *  there are no points. Mirrors automationValueAt in src/core/automation.ts. */
inline double automationValueAt(const std::vector<AutoPointSnapshot>& pts, double step) noexcept
{
    if (pts.empty()) return std::nan("");
    if (step <= pts.front().step) return pts.front().v;
    if (step >= pts.back().step) return pts.back().v;
    // last point at or before `step` (binary search: lanes hold up to a few thousand points)
    size_t lo = 0, hi = pts.size() - 1;
    while (hi - lo > 1)
    {
        const size_t mid = (lo + hi) / 2;
        (pts[mid].step <= step ? lo : hi) = mid;
    }
    const AutoPointSnapshot& a = pts[lo];
    const AutoPointSnapshot& b = pts[hi];
    if (a.hold || !(b.step > a.step)) return a.v;
    return a.v + (b.v - a.v) * (step - a.step) / (b.step - a.step);
}

/** Knob params the engine will not automate: a lane on one is ignored. Reverb SIZE rebuilds the impulse response and
 *  its convolver (seconds of audio, debounced in ReverbState). Select / toggle params are never automated (TS keeps
 *  numeric knobs only). */
inline bool automatable(ModuleType type, std::string_view param) noexcept
{
    if (param.empty()) return false;
    if (type == ModuleType::reverb && param == "size") return false;
    if (param == "stereo") return false; // mono / stereo mode changes the graph (stereoOut, buffers)
    return true;
}

/** Gate gain (1 or 0) a track should have during a master bar. Message thread (string compare). */
inline int gateTargetAt(const SongSnapshot& s, std::string_view moduleId, int64_t bar, int64_t origin = 0, bool override_ = false)
{
    const int64_t sb = songBarAt(s, bar, origin, override_);
    if (sb < 0) return 1;
    const int pi = partIndexAtBar(s, sb);
    if (pi < 0) return 1;
    const auto& m = s.parts[(size_t) pi].muted;
    return std::find(m.begin(), m.end(), moduleId) != m.end() ? 0 : 1;
}

/** Module types whose output passes through a song mute gate (SONG_TRACK_TYPES). */
inline bool isSongTrackType(ModuleType t) noexcept
{
    return t == ModuleType::drums || t == ModuleType::bass || t == ModuleType::lead || t == ModuleType::pad;
}

// ---- ports (moduleSpecs.ts) ------------------------------------------------------------------------

enum class SignalType : uint8_t { audio, note, mod, clock, gate };
enum class PortDir : uint8_t { in, out };

struct PortDef
{
    const char* id;
    SignalType type;
    PortDir dir;
};

struct PortList
{
    const PortDef* ports;
    int count;
};

PortList modulePorts(ModuleType) noexcept;
const PortDef* portDef(ModuleType, std::string_view portId, PortDir) noexcept;

/** A cable is routable when both ports exist with the right directions and the same signal type. */
inline bool cableIsValid(ModuleType fromType, std::string_view fromPort, ModuleType toType, std::string_view toPort) noexcept
{
    const PortDef* o = portDef(fromType, fromPort, PortDir::out);
    const PortDef* i = portDef(toType, toPort, PortDir::in);
    return o && i && o->type == i->type;
}

/** Name used by src/core/types.ts ("output", "clock", ...); "unknown" for ModuleType::unknown. */
const char* moduleTypeName(ModuleType) noexcept;
ModuleType moduleTypeFromName(std::string_view) noexcept;

/** Activity id the engine emits once per bar in song mode (SONG_ACTIVITY_ID). */
constexpr const char* kSongActivityId = "__song";
} // namespace phase
