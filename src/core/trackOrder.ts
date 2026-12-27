// The order the parts stand in: the same in Arrange, in the Mixer and for exported files. Without an order of the user's own it is
// rack by rack, and in each the drums first, then bass, lead and chords.
import { songRole, songTracks } from './song';
import { alongside } from './parts';
import type { ModuleState, ModuleType, Patch } from './types';

const ORDER: Partial<Record<ModuleType, number>> = { drums: 0, drumseq: 0, euclid: 1, bass: 2, acidseq: 2, lead: 3, multiseq: 3, chordarp: 4, pad: 4 };

/** The parts with a lane in Arrange: all but a Euclid that only sets the modulation inside a Bass or Lead back to its start. */
export function arrangeTracks(p: Patch): ModuleState[] {
  const tracks = songTracks(p);
  const along = tracks.some((m) => m.type === 'euclid') ? alongside(p) : undefined;
  if (!along?.size) return tracks;
  const resets = (m: ModuleState) => m.type === 'euclid' && along.has(m.id) && p.cables.every((c) => c.from.module !== m.id || c.to.port === 'rst');
  return tracks.filter((m) => !resets(m));
}

/** The usual order. Names are numbered in it ("Bass 2"), so that a part keeps its name wherever it is moved to. */
export function usualOrder(p: Pick<Patch, 'racks' | 'modules'>, tracks: readonly ModuleState[]): ModuleState[] {
  const at = new Map(p.modules.map((m, i) => [m, i])); // (of two alike the one that came first, however `tracks` stand)
  const racks = (p.racks ?? []).map((r) => r.id);
  const key = (m: ModuleState) => (m.rack ? 1 + racks.indexOf(m.rack) : 0) * 10 + (ORDER[m.type] ?? 5);
  return [...tracks].sort((a, b) => key(a) - key(b) || at.get(a)! - at.get(b)!);
}

/** The user's own order when there is one. A part it does not know comes after the one it usually follows. */
export function inOrder(p: Pick<Patch, 'racks' | 'modules' | 'trackOrder'>, tracks: readonly ModuleState[]): ModuleState[] {
  const usual = usualOrder(p, tracks);
  if (!p.trackOrder?.length) return usual;
  const byId = new Map(tracks.map((m) => [m.id, m]));
  const out = p.trackOrder.flatMap((id) => byId.get(id) ?? []);
  const known = new Set(out);
  usual.forEach((m, i) => {
    if (!known.has(m)) out.splice(i ? out.indexOf(usual[i - 1]) + 1 : 0, 0, m);
  });
  return out;
}

/** After parts came or went: everybody's place is written down, so that nobody moves when a neighbour goes later. */
export function settleOrder(p: Patch): Patch {
  if (!p.trackOrder) return p;
  const ids = inOrder(p, arrangeTracks(p)).map((m) => m.id);
  if (ids.length === p.trackOrder.length && ids.every((id, i) => id === p.trackOrder![i])) return p;
  const { trackOrder: _old, ...rest } = p;
  return ids.length ? { ...rest, trackOrder: ids } : rest;
}

/** An order as it is kept: each part once, only those that are there; none at all when nothing is left. */
export function cleanOrder(raw: unknown, ids: ReadonlySet<string>): { trackOrder?: string[] } {
  if (!Array.isArray(raw)) return {};
  const trackOrder = [...new Set(raw)].filter((id): id is string => typeof id === 'string' && ids.has(id));
  return trackOrder.length ? { trackOrder } : {};
}

/** The order after parts were replaced: a new part takes the place of the old one of its type, or of its role. */
export function orderAfter(order: string[] | undefined, before: readonly ModuleState[], after: readonly ModuleState[]): { trackOrder?: string[] } {
  if (!order) return {};
  const had = new Set(before.map((m) => m.id));
  const fresh = after.filter((m) => !had.has(m.id));
  const ids = new Set(after.map((m) => m.id));
  const gone = order.flatMap((id) => (ids.has(id) ? [] : before.find((m) => m.id === id) ?? []));
  const heir = new Map<string, string>();
  const same: ((a: ModuleState, b: ModuleState) => boolean)[] = [(a, b) => a.type === b.type, (a, b) => songRole(a.type) === songRole(b.type)];
  for (const fits of same)
    for (const m of gone) {
      if (heir.has(m.id)) continue;
      const at = fresh.findIndex((f) => f.rack === m.rack && fits(m, f));
      if (at >= 0) heir.set(m.id, fresh.splice(at, 1)[0].id);
    }
  return cleanOrder(order.map((id) => heir.get(id) ?? id), ids);
}
