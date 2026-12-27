// Minimal external store for the patch, consumed with useSyncExternalStore.
import { createEmptyPatch } from '../core/patch';
import { settleMixer } from '../core/channels';
import { settleOrder } from '../core/trackOrder';
import type { Patch } from '../core/types';
import { settleRackView } from './rackView';

export interface AppState {
  patch: Patch;
  selected: string | null;
  /** incremented to ask the workspace to fit all modules into view */
  fitTick: number;
  /** automation lanes whose knob is being dragged right now (transient: not saved, not undoable); left out of the engine patch */
  heldLanes: ReadonlySet<string>;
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
  private state: AppState = { patch: createEmptyPatch(), selected: null, fitTick: 0, heldLanes: new Set<string>() };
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

  /** A lane that is gone is held by nobody, or it would come back (undo) without being played. */
  private held(patch: Patch): Partial<AppState> {
    const now = this.state.heldLanes;
    if (!now.size) return {};
    const left = [...now].filter((id) => patch.song.automation?.some((l) => l.id === id));
    return left.length === now.size ? {} : { heldLanes: new Set(left) };
  }

  /** The rack on screen is one of the patch (and fits the window when it is another one now). */
  private shown(patch: Patch): Partial<AppState> {
    return settleRackView(patch) ? { fitTick: this.state.fitTick + 1 } : {};
  }

  updatePatch(fn: (p: Patch) => Patch, opts?: UpdateOpts) {
    const was = this.state.patch;
    let next = fn(was);
    if (next === was) return;
    if (next.modules !== was.modules || next.cables !== was.cables) next = settleOrder(settleMixer(next));
    this.record(opts);
    this.set({ patch: next, ...this.held(next), ...this.shown(next) });
  }

  /** Replace the whole patch (load, new, preset) as one undo step. */
  replacePatch(patch: Patch, extra: Partial<AppState> = {}) {
    this.record();
    this.set({ patch: settleMixer(patch), ...this.held(patch), ...this.shown(patch), ...extra });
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
    this.set({ patch: { ...patch, view }, ...this.held(patch), ...this.shown(patch), selected: sel && patch.modules.some((m) => m.id === sel) ? sel : null });
  }

  subscribe = (l: Listener) => {
    this.listeners.add(l);
    return () => this.listeners.delete(l);
  };
}

export const store = new Store();
