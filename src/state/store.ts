// Minimal external store for the patch, consumed with useSyncExternalStore.
import { useSyncExternalStore } from 'react';
import { createEmptyPatch } from '../core/patch';
import type { Patch } from '../core/types';

export interface AppState {
  patch: Patch;
  selected: string | null;
  /** incremented to ask the workspace to fit all modules into view */
  fitTick: number;
}

type Listener = () => void;

class Store {
  private state: AppState = { patch: createEmptyPatch(), selected: null, fitTick: 0 };
  private listeners = new Set<Listener>();

  get = (): AppState => this.state;

  set(next: Partial<AppState>) {
    this.state = { ...this.state, ...next };
    this.listeners.forEach((l) => l());
  }

  updatePatch(fn: (p: Patch) => Patch) {
    this.set({ patch: fn(this.state.patch) });
  }

  subscribe = (l: Listener) => {
    this.listeners.add(l);
    return () => this.listeners.delete(l);
  };
}

export const store = new Store();

export function useStore<T>(sel: (s: AppState) => T): T {
  return useSyncExternalStore(store.subscribe, () => sel(store.get()));
}

export const usePatch = <T,>(sel: (p: Patch) => T): T => useStore((s) => sel(s.patch));
