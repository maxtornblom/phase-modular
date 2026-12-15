// Entry point of the logic bundle that runs inside the Qt app's JavaScript engine (no DOM, no React): the patch
// store with undo/redo, every action, and the conversion to the engine's JSON. Bundled by scripts/bundle-logic.mjs.
import { toEnginePatch } from '../engine-client/protocol';
import * as actions from '../state/actions';
import { GENRES } from '../core/genres';
import { store } from '../state/store';
import { patchView } from './view';

/** JSON of the current patch for the native side (engine fields + layout). */
const snapshotJson = () => JSON.stringify(patchView(store.get().patch));

(globalThis as unknown as { phase: unknown }).phase = { store, actions, toEnginePatch, snapshotJson, genres: GENRES.map((g) => ({ id: g.id, label: g.label })) };
