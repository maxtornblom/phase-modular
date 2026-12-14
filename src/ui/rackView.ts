// Which rack the rack panel shows: the track rack or the master chain. UI state only, never saved in the patch.
import { useSyncExternalStore } from 'react';

export type RackView = 'main' | 'master';
let view: RackView = 'main';
const listeners = new Set<() => void>();

export const getRackView = (): RackView => view;
export const useRackView = (): RackView => useSyncExternalStore((l) => (listeners.add(l), () => listeners.delete(l)), getRackView);

export function setRackView(v: RackView) {
  if (v === view) return;
  view = v;
  listeners.forEach((l) => l());
}
