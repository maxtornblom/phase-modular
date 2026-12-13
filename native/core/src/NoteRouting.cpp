#include "NoteRouting.h"

#include "Graph.h"

namespace phase
{
void NoteRouter::emit(CompiledGraph& g, uint32_t fromHandle, const NoteEvent& ev, ModuleHost& host) noexcept
{
    if (noteDepth > kMaxDepth) return; // guard against note feedback loops
    CompiledModule* from = nullptr;
    for (CompiledModule& m : g.modules)
        if (m.handle == fromHandle)
        {
            from = &m;
            break;
        }
    if (!from || from->noteRoutes.empty()) return;
    ++noteDepth;
    for (const NoteRoute& r : from->noteRoutes)
    {
        CompiledModule& d = g.modules[(size_t) r.target];
        if (d.bass) d.bass->onNote(*d.bassParams, ev, host);
        else if (d.lead) d.lead->onNote(*d.leadParams, ev, host);
        else if (d.pad) d.pad->onNote(*d.padParams, g.harmony, ev, host);
        else if (d.drums) d.drums->onNote(*d.drumsParams, ev, host);
    }
    --noteDepth;
}
} // namespace phase
