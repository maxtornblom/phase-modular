// The Mixer view: one strip per part, one for the rest, and one per rack. Only what a strip looks like: its knobs are in `values`, or the
// strips would be rebuilt while one of them is dragged.
import { REST, hasRest, soundingTracks } from '../core/audible';
import { STRIP, faderOf, rackIds, rackName } from '../core/channels';
import { SPECS } from '../core/moduleSpecs';
import type { ModuleType, Patch } from '../core/types';
import { inOrder, trackNames } from './names';

export { faderOf };

/** The parts, named and ordered as in names.ts. The level is not here, only the knob that sets it. */
export function mixerTracks(p: Patch) {
  const racks = p.racks ?? [];
  const tracks = inOrder(p, soundingTracks(p));
  const names = trackNames(p, tracks);
  const off = p.mixer?.off ?? [];
  const solo = p.mixer?.solo ?? [];
  const strips = tracks.map((m) => {
    return {
      id: m.id,
      type: m.type as ModuleType | 'rest',
      label: names.get(m.id)!,
      color: SPECS[m.type].color,
      rack: racks.length ? rackName(p, m.rack ?? 'main') : '',
      rackId: m.rack ?? 'main',
      off: off.indexOf(m.id) >= 0,
      solo: solo.indexOf(m.id) >= 0,
      locked: m.locked,
      hasPan: SPECS[m.type].params.some((d) => d.id === 'pan'),
      // a part of several modules: the fader turns the MASTER of its mixer (core/parts.ts); without a level of its own, the gain of its strip
      fader: faderOf(p, m) ?? { id: STRIP + m.id, param: 'gain' },
      variants: (m.variants ?? []).map((v) => ({ id: v.id, name: v.name })),
    };
  });
  // what belongs to no part, of all racks
  if (hasRest(p)) strips.push({ id: REST, type: REST, label: 'Rest', color: '#9aa3ad', rack: '', rackId: '', off: off.indexOf(REST) >= 0, solo: solo.indexOf(REST) >= 0, locked: false, hasPan: false, fader: { id: STRIP + REST, param: 'gain' }, variants: [] });
  return strips;
}

/** The racks, when there is more than one. */
export function mixerRacks(p: Patch) {
  if (!p.racks?.length) return [];
  return rackIds(p).map((r) => {
    const id = `rack:${r}`;
    return { id, label: rackName(p, r), off: (p.mixer?.off ?? []).indexOf(id) >= 0, solo: (p.mixer?.solo ?? []).indexOf(id) >= 0 };
  });
}
