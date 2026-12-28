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
    const bool live = isLive(ev.time, host.now());
    ++noteDepth;
    for (const NoteRoute& r : from->noteRoutes)
    {
        if (r.srcPort != srcPort) continue;
        CompiledModule& d = g.modules[(size_t) r.target];
        if (d.type == ModuleType::acid)
        {
            // acid: events on `gate` play; events on `cv` play only while `gate` is unpatched (every event
            // carries its own pitch, so a sequencer's cv + gate pair plays each note once)
            if (d.bass && (r.dstPort == kNoteDstAcc || r.dstPort == kNoteDstTrig1)) d.bass->mark(ev, r.dstPort == kNoteDstTrig1);
            else if (d.bass && (r.dstPort == kNoteDstGate || (r.dstPort == kNoteDstCv && !d.gateCabled)))
            {
                if (d.marksCabled) d.bass->hold(ev);
                else d.bass->onNote(*d.bassParams, ev, host);
            }
        }
        else if (d.bass) d.bass->onNote(*d.bassParams, ev, host);
        else if (d.lead) d.lead->onNote(*d.leadParams, ev, host);
        else if (d.pad) d.pad->onNote(*d.padParams, g.harmony, ev, host);
        else if (d.drums) d.drums->onNote(*d.drumsParams, ev, host);
        else if (d.reso)
        {
            if (r.dstPort == kNoteDstStrike) d.reso->strike(ev.time, ev.vel), host.activity(d.handle, ev.time, -1);
            else d.reso->onNote(ev);
        }
        else if (d.fracture && r.dstPort == kNoteDstAcc) d.fracture->accent(ev.time);
        else if (d.fracture)
        {
            d.fracture->trigger(ev.time, ev.vel, live);
            host.activity(d.handle, ev.time, -1);
        }
        else if (d.perc4 && r.dstPort == kNoteDstVoct) d.perc4->in.onPitch(ev);
        else if (d.perc4)
        {
            d.perc4->trigger(r.dstPort - kNoteDstTrig1, ev, live);
            host.activity(d.handle, ev.time, -1);
        }
        else if (d.vco) d.vco->onNote(ev);
        else if (d.plug) d.plug->onEvent(r.dstPort, ev), host.activity(d.handle, ev.time, -1);
        else if (d.adsr) d.adsr->onGate(ev);
        else if (d.extra) d.extra->trigger(ev.time);                     // duck TRIG
        else if (d.tone) d.tone->trigger(ev.time);                       // noise TRIG (S&H)
        else if (d.lpg) d.lpg->trigger(ev.time, ev.vel);
        else if (d.xmod) d.xmod->onNote(ev);                             // XMOD V/OCT
        else if (d.quant && r.dstPort == kNoteDstTrig) d.quant->trigger(ev.time);
        else if (d.quant) d.quant->onNote(*d.quantParams, ev, host);
        else if (d.coin) d.coin->onTrig(d.coinParams->prob, ev, host);
        else if (d.twin)
        {
            d.twin->trigger(r.dstPort - kNoteDstTrig1, ev);
            host.activity(d.handle, ev.time, -1);
        }
        else if (d.hmod) d.hmod->onNote(*d.hmodParams, r.dstPort - kNoteDstTrig1, ev, host); // HARMONY IN 1..4
        else if (d.multiseq) d.multiseq->onNote(*d.multiseqParams, g.harmony, r.dstPort - kNoteDstTrig1, ev, host); // TRANS / CHORD
        else if (d.carve) d.carve->trigger(ev.time, ev.dur);
        else if (d.lfo) d.lfo->reset(*d.lfoParams, g.bpm, ev.time, host.now()); // LFO RESET: the wave restarts
        else if (d.acidseq && r.dstPort == kNoteDstKey) d.acidseq->onKey(ev);
        else if (d.chordarp && r.dstPort == kNoteDstKey) d.chordarp->onKey(ev);
        else if (d.sdrum && r.dstPort == kNoteDstVoct) d.sdrum->in.onPitch(ev);
        else if (d.sdrum && r.dstPort == kNoteDstAcc) d.sdrum->accent(ev.time);
        else if (d.sdrum && r.dstPort == kNoteDstChoke) d.sdrum->choke(ev.time, live);
        else if (d.sdrum)
        {
            d.sdrum->trigger(*d.sdrumParams, ev.time, ev.vel, live);
            host.activity(d.handle, ev.time, -1);
        }
        else if (d.voice && r.dstPort == kNoteDstVoct) d.voice->in.onPitch(ev);
        else if (d.voice && r.dstPort == kNoteDstAcc) d.voice->in.onAccent(ev.time);
        else if (d.voice && r.dstPort == kNoteDstChoke) d.voice->choke(ev.time, live);
        else if (d.voice)
        {
            d.voice->trigger(*d.voiceParams, d.voiceLane, ev.time, ev.vel, host);
            host.activity(d.handle, ev.time, -1);
        }
    }
    --noteDepth;
}
} // namespace phase
