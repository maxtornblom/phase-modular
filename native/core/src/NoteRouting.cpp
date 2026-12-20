#include "NoteRouting.h"

#include "Graph.h"

namespace phase
{
void NoteRouter::emit(CompiledGraph& g, uint32_t fromHandle, uint8_t srcPort, const NoteEvent& ev, ModuleHost& host) noexcept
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
        if (r.srcPort != srcPort) continue;
        CompiledModule& d = g.modules[(size_t) r.target];
        if (d.type == ModuleType::acid)
        {
            // acid: events on `gate` play; events on `cv` play only while `gate` is unpatched (every event
            // carries its own pitch, so a sequencer's cv + gate pair plays each note once)
            if (d.bass && (r.dstPort == kNoteDstGate || (r.dstPort == kNoteDstCv && !d.gateCabled)))
                d.bass->onNote(*d.bassParams, ev, host);
        }
        else if (d.bass) d.bass->onNote(*d.bassParams, ev, host);
        else if (d.lead) d.lead->onNote(*d.leadParams, ev, host);
        else if (d.pad) d.pad->onNote(*d.padParams, g.harmony, ev, host);
        else if (d.drums) d.drums->onNote(*d.drumsParams, ev, host);
        else if (d.sdrum)
        {
            d.sdrum->trigger(*d.sdrumParams, ev.time, ev.vel);
            host.activity(d.handle, ev.time, -1);
        }
        else if (d.voice)
        {
            d.voice->trigger(*d.voiceParams, d.voiceLane, ev.time, ev.vel, host);
            host.activity(d.handle, ev.time, -1);
        }
    }
    --noteDepth;
}
} // namespace phase
