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

/** One `nout` -> `note` / `trig` cable: the target module index in CompiledGraph::modules. */
struct NoteRoute
{
    int target = -1;
};

class NoteRouter
{
public:
    /** Engine.ts guard against note feedback loops: emits nested deeper than this are dropped. */
    static constexpr int kMaxDepth = 6;

    /** emitNote(from, 'nout', ev) for the module with this handle (no-op without routes). */
    void emit(CompiledGraph& g, uint32_t fromHandle, const NoteEvent& ev, ModuleHost& host) noexcept;
    int depth() const noexcept { return noteDepth; }

private:
    int noteDepth = 0;
};
} // namespace phase
