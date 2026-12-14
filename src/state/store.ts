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

export interface UpdateOpts {
  /** Updates with the same key within COALESCE_MS share one undo step (knob drags, module moves). */
  coalesce?: string;
  /** false: change is not undoable (view pan/zoom). */
  history?: boolean;
}

const COALESCE_MS = 700;
const HISTORY_LIMIT = 100;

class Store {
  private state: AppState = { patch: createEmptyPatch(), selected: null, fitTick: 0 };
  private listeners = new Set<Listener>();

  get = (): AppState => this.state;

  set(next: Partial<AppState>) {
    this.state = { ...this.state, ...next };
    this.listeners.forEach((l) => l());
  }

  private past: Patch[] = [];
  private future: Patch[] = [];
  private lastKey: string | null = null;
  private lastAt = 0;

  private record(opts?: UpdateOpts) {
    if (opts?.history === false) return;
    const now = Date.now();
    const merge = opts?.coalesce !== undefined && opts.coalesce === this.lastKey && now - this.lastAt < COALESCE_MS;
    this.lastKey = opts?.coalesce ?? null;
    this.lastAt = now;
    this.future = [];
    if (merge) return;
    this.past.push(this.state.patch);
    if (this.past.length > HISTORY_LIMIT) this.past.shift();
  }

  updatePatch(fn: (p: Patch) => Patch, opts?: UpdateOpts) {
    const next = fn(this.state.patch);
    if (next === this.state.patch) return;
    this.record(opts);
    this.set({ patch: next });
  }

  /** Replace the whole patch (load, new, preset) as one undo step. */
  replacePatch(patch: Patch, extra: Partial<AppState> = {}) {
    this.record();
    this.set({ patch, ...extra });
  }

  canUndo = () => this.past.length > 0;
  canRedo = () => this.future.length > 0;

  undo() {
    const prev = this.past.pop();
    if (!prev) return;
    this.future.push(this.state.patch);
    this.lastKey = null;
    this.restore(prev);
  }

  redo() {
    const next = this.future.pop();
    if (!next) return;
    this.past.push(this.state.patch);
    this.lastKey = null;
    this.restore(next);
  }

  /** Keep the current view (pan/zoom) and drop a selection that no longer exists. */
  private restore(patch: Patch) {
    const view = this.state.patch.view;
    const sel = this.state.selected;
    this.set({ patch: { ...patch, view }, selected: sel && patch.modules.some((m) => m.id === sel) ? sel : null });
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

export const useCanUndo = () => useSyncExternalStore(store.subscribe, () => store.canUndo());
export const useCanRedo = () => useSyncExternalStore(store.subscribe, () => store.canRedo());

export const usePatch = <T,>(sel: (p: Patch) => T): T => useStore((s) => sel(s.patch));
