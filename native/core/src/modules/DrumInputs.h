// The CV / gate inputs a drum voice module shares (native only): V/OCT (a note retunes the next hits), VEL (a mod
// input that sets the hit level, read when the hit is triggered), ACC (a gate: hits at the same time play stronger)
// and CHOKE (handled by the voice itself). Audio thread only; nothing allocates.
#pragma once

#include "NoteEvent.h"

#include <algorithm>
#include <cmath>

namespace phase
{
struct DrumInputs
{
    static constexpr int kQueue = 8;
    struct Pitch { double time, semis; };
    Pitch pitches[kQueue] {};
    int nPitch = 0;
    double semis = 0, semisFrom = -1e300; // the tuning in force and the time of its note
    double accents[kQueue] {};
    int nAcc = 0;
    float velCv = -1; // the VEL input's value at the last render (-1: unpatched)

    /** V/OCT: from `ev.time` on, hits play ev.midi - 60 semitones from their tune (C4 = as tuned). */
    void onPitch(const NoteEvent& ev) noexcept
    {
        if (ev.time < semisFrom) return; // (a hit scheduled ahead has read a later one already)
        if (nPitch == kQueue) std::move(pitches + 1, pitches + kQueue, pitches), --nPitch;
        queueInsert(pitches, nPitch, { ev.time, ev.midi - 60 }, &Pitch::time);
    }
    /** ACC: a hit within 20 ms of `t` is accented. */
    void onAccent(double t) noexcept
    {
        if (nAcc == kQueue) std::move(accents + 1, accents + kQueue, accents), --nAcc;
        accents[nAcc++] = t;
    }
    /** The pitch factor for a hit at `t` (1 = as tuned). */
    double pitchAt(double t) noexcept
    {
        while (nPitch > 0 && pitches[0].time <= t + 0.0005)
        {
            semis = pitches[0].semis, semisFrom = pitches[0].time;
            std::move(pitches + 1, pitches + nPitch, pitches);
            --nPitch;
        }
        return semis == 0 ? 1.0 : std::exp2(std::clamp(semis, -48.0, 48.0) / 12);
    }
    /** The velocity of a hit at `t`: times VEL (when patched), x 1.3 when accented. */
    double velAt(double t, double vel, bool* accented = nullptr) noexcept
    {
        if (velCv >= 0) vel *= std::clamp((double) velCv, 0.0, 1.0);
        bool acc = false;
        int k = 0;
        for (int i = 0; i < nAcc; ++i)
        {
            if (std::fabs(accents[i] - t) < 0.02) acc = true; // (20 ms: the trigger may be humanized)
            if (accents[i] >= t - 0.05) accents[k++] = accents[i]; // (old accents go)
        }
        nAcc = k;
        if (accented) *accented = acc;
        return acc ? vel * 1.3 : vel;
    }
};
} // namespace phase
