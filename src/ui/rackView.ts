// Which rack the rack panel shows: 'main' (the first rack), 'master' (the master chain) or an extra rack's id.
// UI state only, never saved in the patch.
import { useSyncExternalStore } from 'react';

export type RackView = string;
let view: RackView = 'main';
const listeners = new Set<() => void>();

export const getRackView = (): RackView => view;
export const useRackView = (): RackView => useSyncExternalStore((l) => (listeners.add(l), () => listeners.delete(l)), getRackView);

export function setRackView(v: RackView) {
  if (v === view) return;
  view = v;
  listeners.forEach((l) => l());
}

/** Drag type of a part button (dropped on a rack tab to roll that part there). */
export const PART_DND = 'application/x-phase-part';

/** The rack a module lives in, as a view id. */
export const rackOf = (m: { rack?: string }): RackView => m.rack ?? 'main';
