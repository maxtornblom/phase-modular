#include "Sequencer.h"

#include "phase/Semantics.h"
#include "phase/Theory.h"

#include <algorithm>
#include <cmath>

namespace phase
{
void SequencerState::onClock(const SequencerParams& p, const Harmony& h, const Tick& tick, double groove,
                             ModuleHost& host) noexcept
{
    const int len = rt.length();
    if (!len) return;
    const int64_t idx = tick.index < 0 ? 0 : tick.index;
    if (resetPending)
    {
        resetPending = false;
        stepBase = idx;
    }
    const int s = (int) ((((idx - stepBase) % len) + len) % len);
    if (s == 0) rt.evolve(p.evolve, p.pattern, rng);
    const Step st = rt.step(s);
    if (!stepFires(st.w, p.density, p.prob, rng.next())) return;
    double midi;
    if (p.drums)
        midi = kDrumMidi[((st.deg % 6) + 6) % 6]; // DRUM_MIDI[DRUM_LANES[...]]
    else
    {
        const int root = chordRootAt(h.progression, h.barsPerChord, tick.globalStep);
        const int r = root > 4 ? root - scaleLength(*h.scale) : root;
        midi = degreeToMidi(h.key, *h.scale, r + st.deg, p.octave + st.oct);
    }
    const Humanized hz = humanize(tick.time, st.acc ? 1 : 0.7, groove, false, [this] { return rng.next(); });
    const NoteEvent ev { hz.time, midi, hz.vel, st.len * tick.dur * p.gate, st.slide, st.acc };
    host.note(handle, ev.time, (uint8_t) std::clamp(std::round(midi), 0.0, 127.0), (float) ev.vel, (float) ev.dur);
    host.emitNote(handle, ev);         // `nout`
    host.emitNotePort(handle, 1, ev);  // `cv`
    host.emitNotePort(handle, 2, ev);  // `gate`
    host.activity(handle, ev.time, (float) s);
}
} // namespace phase
