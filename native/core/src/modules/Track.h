// Shared pieces of song-track modules (drums, bass, ...): the engine callback interface and the
// per-track song mute gate (Engine.ts inserts one after every SONG_TRACK_TYPES module).
#pragma once

#include "NoteEvent.h"
#include "phase/dsp/Automation.h"

#include <cstdint>

namespace phase
{
/** Callbacks into the engine (audio thread). */
struct ModuleHost
{
    virtual void activity(uint32_t handle, double time, float value) noexcept = 0;
    virtual void note(uint32_t handle, double time, uint8_t midi, float vel, float durationSec) noexcept = 0;
    virtual double sampleRate() const noexcept = 0;
    /** Engine time at the start of the chunk being scheduled (Web Audio ctx.currentTime). */
    virtual double now() const noexcept = 0;
    /** emitNote(id, 'nout', ev): deliver to the modules cabled to this module's note out (NoteRouting). */
    virtual void emitNote(uint32_t, const NoteEvent&) noexcept {}
    /** emitNote for a specific note / gate out port (NoteRoute::srcPort); port 0 is `nout` (emitNote). */
    virtual void emitNotePort(uint32_t handle, uint8_t srcPort, const NoteEvent& ev) noexcept
    {
        if (srcPort == 0) emitNote(handle, ev);
    }

protected:
    ~ModuleHost() = default;
};

/** Persistent per-track state owned by the engine's bar logic (audio thread). */
struct TrackState
{
    explicit TrackState(uint32_t handle_) : handle(handle_) {}
    const uint32_t handle;
    dsp::AutomatedParam gate { 1 };
    int gateTarget = 1;
    bool seen = false; // set once the audio thread has adopted this state
};
} // namespace phase
