// Which rack the rack panel shows: 'main' (the first rack), 'master' (the master chain) or an extra rack's id.
// UI state only, never saved in the patch.
import type { Patch } from '../core/types';

export type RackView = string;
let view: RackView = 'main';

export const getRackView = (): RackView => view;

export function setRackView(v: RackView) {
  view = v;
}

/** The rack on screen may have gone (undo, another project): what would be put into it then is in no rack at all, and lost with the next
 *  save. The first rack is shown instead. True when that was so. */
export function settleRackView(p: Pick<Patch, 'racks' | 'modules'>): boolean {
  if (view === 'main' || (view === 'master' ? p.modules.some((m) => m.type === 'masterin') : p.racks?.some((r) => r.id === view))) return false;
  view = 'main';
  return true;
}

/** The rack a module lives in, as a view id. */
export const rackOf = (m: { rack?: string }): RackView => m.rack ?? 'main';
