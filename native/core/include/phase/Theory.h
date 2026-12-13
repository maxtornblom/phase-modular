// Music theory helpers: mirror of src/core/theory.ts (scales, degrees, MIDI). Real-time safe once a
// scale has been resolved to a Scale (resolve on the message thread; lookups by name compare strings).
#pragma once

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string_view>

namespace phase
{
struct Scale
{
    const char* id;
    int n;
    int steps[7];
};

// Same order and contents as SCALES in src/core/theory.ts.
inline constexpr Scale kScales[] = {
    { "minor", 7, { 0, 2, 3, 5, 7, 8, 10 } },        { "dorian", 7, { 0, 2, 3, 5, 7, 9, 10 } },
    { "phrygian", 7, { 0, 1, 3, 5, 7, 8, 10 } },     { "harmonicMinor", 7, { 0, 2, 3, 5, 7, 8, 11 } },
    { "major", 7, { 0, 2, 4, 5, 7, 9, 11 } },        { "mixolydian", 7, { 0, 2, 4, 5, 7, 9, 10 } },
    { "lydian", 7, { 0, 2, 4, 6, 7, 9, 11 } },       { "minorPent", 5, { 0, 3, 5, 7, 10 } },
    { "majorPent", 5, { 0, 2, 4, 7, 9 } },           { "locrian", 7, { 0, 1, 3, 5, 6, 8, 10 } },
    { "blues", 6, { 0, 3, 5, 6, 7, 10 } },
};

/** SCALES[scale] ?? SCALES.minor */
inline const Scale& scaleById(std::string_view id) noexcept
{
    for (const Scale& s : kScales)
        if (id == s.id) return s;
    return kScales[0];
}

inline int scaleLength(const Scale& s) noexcept { return s.n; }

inline int64_t floorDiv(int64_t a, int64_t b) noexcept
{
    const int64_t q = a / b;
    return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q;
}

/** Semitone offset (from key root) of a scale degree. Degrees may be negative or exceed the scale. */
inline int degreeToSemis(const Scale& s, int degree) noexcept
{
    const int oct = (int) floorDiv(degree, s.n);
    const int idx = ((degree % s.n) + s.n) % s.n;
    return s.steps[idx] + 12 * oct;
}

/** MIDI note for a scale degree. octave uses the C4 = 60 convention (octave 4 -> base 60). */
inline double degreeToMidi(int key, const Scale& s, int degree, double octave) noexcept
{
    return 12 * (octave + 1) + key + degreeToSemis(s, degree);
}

/** Nearest scale degree for a MIDI note relative to the octave base. */
inline int midiToDegree(int key, const Scale& s, int midi, int octave) noexcept
{
    const int rel = midi - (12 * (octave + 1) + key);
    const int oct = (int) floorDiv(rel, 12);
    const int pc = ((rel % 12) + 12) % 12;
    int best = 0, bestDist = 99;
    for (int i = 0; i < s.n; ++i)
    {
        const int d = std::abs(s.steps[i] - pc);
        if (d < bestDist)
        {
            bestDist = d;
            best = i;
        }
    }
    return best + oct * s.n;
}

inline double midiToHz(double m) noexcept { return 440 * std::pow(2.0, (m - 69) / 12); }
} // namespace phase
