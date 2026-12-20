// Note-cable routing (Engine.ts emitNote / routeCables noteRoutes). Routes are compiled per graph in
// cable order (duplicates kept); delivery is synchronous and depth-first at schedule time, so a note
// reaches its targets within the same process chunk, in graph order, against the same `now`.
#pragma once

#include "modules/NoteEvent.h"

#include <cstdint>
#include <vector>

namespace phase
{
struct CompiledGraph;
struct ModuleHost;

/** Destination port of a note / gate cable. */
enum NoteDst : uint8_t
{
    kNoteDstNote = 0, // `note` (bass / lead / pad) or `trig` (drums, drum voices)
    kNoteDstCv = 1,   // acid `cv`
    kNoteDstGate = 2, // acid `gate`
    kNoteDstTrig1 = 10, // perc4 `trig1`..`trig4` = 10..13
    kNoteDstStrike = 3, // resonator `trig` (its `note` input is kNoteDstNote)
    kNoteDstKey = 4,    // acid seq / chord arp `key`
    kNoteDstVoct = 5,   // drum voices / perc4 `voct`
    kNoteDstAcc = 6,    // drum voices / fracture `acc`
    kNoteDstChoke = 7,  // drum voices `choke`
    kNoteDstTrig = 8,   // quantizer `trig`
};

/**
 * One note / gate cable: the target module index in CompiledGraph::modules, the source out port id (0 = `nout`;
 * sequencer 1 = `cv`, 2 = `gate`; drumseq 0..5 = lanes `bd`..`pc`) and the destination port (NoteDst).
 */
struct NoteRoute
{
    int target = -1;
    uint8_t srcPort = 0;
    uint8_t dstPort = kNoteDstNote;
};

class NoteRouter
{
public:
    /** Engine.ts guard against note feedback loops: emits nested deeper than this are dropped. */
    static constexpr int kMaxDepth = 6;

    /** emitNote(from, 'nout', ev) for the module with this handle (no-op without routes). */
    void emit(CompiledGraph& g, uint32_t fromHandle, const NoteEvent& ev, ModuleHost& host) noexcept
    {
        emit(g, fromHandle, 0, ev, host);
    }
    /** As above for the source out port `srcPort` (NoteRoute::srcPort): only routes from that port fire. */
    void emit(CompiledGraph& g, uint32_t fromHandle, uint8_t srcPort, const NoteEvent& ev, ModuleHost& host) noexcept;
    int depth() const noexcept { return noteDepth; }

private:
    int noteDepth = 0;
};
} // namespace phase
