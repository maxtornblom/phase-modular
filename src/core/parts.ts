// A Bass or Lead module can be more than one module: it plays its line into other sources over NOTE OUT, and a Mixer with
// PART on gathers their sound and its own. That mixer is the level of the whole part: its MASTER is what the Mixer view, the
// auto-mix, a muted section and a switched-off strip turn.
import type { Cable, ModuleState, Patch } from './types';

export const isDesk = (m: ModuleState | undefined): boolean => m?.type === 'mixer' && m.params.part === true;
export const canLead = (m: ModuleState): boolean => m.type === 'bass' || m.type === 'lead';

/** The part mixer a Bass or Lead plays into: over its own sound or over the modules its notes play. */
export function deskOf(p: Pick<Patch, 'modules' | 'cables'>, track: ModuleState): ModuleState | undefined {
  if (!canLead(track) || !p.modules.some(isDesk)) return undefined;
  const byId = new Map(p.modules.map((m) => [m.id, m]));
  const seen = new Set([track.id]);
  let ring = [track.id];
  while (ring.length) {
    const next: string[] = [];
    for (const c of p.cables) {
      if (!ring.includes(c.from.module) || seen.has(c.to.module)) continue;
      const m = byId.get(c.to.module);
      if (!m || m.type === 'output' || canLead(m)) continue;
      if (isDesk(m)) return m;
      seen.add(m.id);
      next.push(m.id);
    }
    ring = next;
  }
  return undefined;
}

/** The part mixers of a rack, each with the Bass and Lead modules that play into it. */
export function desks(p: Pick<Patch, 'modules' | 'cables'>): Map<string, string[]> {
  const out = new Map<string, string[]>();
  if (!p.modules.some(isDesk)) return out;
  for (const m of p.modules) {
    const d = canLead(m) ? deskOf(p, m) : undefined;
    if (d) out.set(d.id, [...(out.get(d.id) ?? []), m.id]);
  }
  return out;
}

/** The modules that make the sound of a part besides the Bass or Lead itself: everything between it and its mixer, the mixer, and what only
 *  modulates those. */
export function voiceOfPart(p: Pick<Patch, 'modules' | 'cables'>, track: ModuleState): Set<string> {
  const desk = deskOf(p, track);
  if (!desk) return new Set();
  const spread = (from: string, a: 'from' | 'to', b: 'from' | 'to') => {
    const seen = new Set([from]);
    const todo = [from];
    while (todo.length) {
      const at = todo.pop()!;
      for (const c of p.cables) if (c[a].module === at && !seen.has(c[b].module) && at !== (a === 'from' ? desk.id : track.id)) seen.add(c[b].module), todo.push(c[b].module);
    }
    return seen;
  };
  const down = spread(track.id, 'from', 'to');
  const up = spread(desk.id, 'to', 'from');
  const own = new Set([...down].filter((id) => up.has(id) && id !== track.id));
  own.add(desk.id);
  for (let grew = true; grew; ) {
    grew = false;
    for (const m of p.modules) {
      if (own.has(m.id) || m.id === track.id || (m.type !== 'lfo' && m.type !== 'adsr' && m.type !== 'euclid')) continue;
      const outs = p.cables.filter((c) => c.from.module === m.id);
      if (outs.length && outs.every((c) => own.has(c.to.module))) own.add(m.id), (grew = true);
    }
  }
  return own;
}

/** Every module that plays along with a Bass or Lead behind a part's mixer: no part of its own. */
export const alongside = (p: Pick<Patch, 'modules' | 'cables'>): Set<string> => new Set(p.modules.some(isDesk) ? p.modules.filter(canLead).flatMap((m) => [...voiceOfPart(p, m)]) : []);

/** Takes the extra modules of a part out again: the Bass or Lead goes straight to where its mixer went. */
export function dissolvePart<T extends Pick<Patch, 'modules' | 'cables'>>(p: T, track: ModuleState): T {
  const desk = deskOf(p, track);
  const own = voiceOfPart(p, track);
  if (!desk || p.modules.some((m) => own.has(m.id) && m.locked)) return p;
  const outs = p.cables.filter((c) => c.from.module === desk.id);
  const cables: Cable[] = p.cables.filter((c) => !own.has(c.from.module) && !own.has(c.to.module));
  for (const c of outs) if (!own.has(c.to.module)) cables.push({ ...c, from: { module: track.id, port: 'out' } });
  return { ...p, modules: p.modules.filter((m) => !own.has(m.id)), cables };
}
