// Entry point of the logic bundle that runs inside the Qt app's JavaScript engine (no DOM, no React): the patch
// store with undo/redo, every action, and the conversion to the engine's JSON. Bundled by scripts/bundle-logic.mjs.
import { GENRES } from '../core/genres';
import { degreeLabel } from '../core/theory';
import { EFFECT_TYPES, SOURCE_TYPES, SPECS } from '../core/moduleSpecs';
import { parsePatch, serializePatch } from '../core/patch';
import { toEnginePatch } from '../engine-client/protocol';
import * as actions from '../state/actions';
import { initSettings } from '../state/settings';
import { store } from '../state/store';
import { getRackView } from '../ui/rackView';
import { patchView } from './view';

/** JSON of the current patch for the native side: engine fields, layout, values, patterns and the rack tabs. */
const snapshotJson = () => {
  const p = store.get().patch;
  const off = p.mixer?.off ?? [];
  const solo = p.mixer?.solo ?? [];
  const racks = [{ id: 'main', name: 'Rack 1' }, ...(p.racks ?? [])].map((r) => ({ ...r, off: off.indexOf(`rack:${r.id}`) >= 0, solo: solo.indexOf(`rack:${r.id}`) >= 0 }));
  return JSON.stringify({ ...patchView(p), rackView: getRackView(), racks, hasChain: p.modules.some((m) => m.type === 'masterin'), harmony: { labels: p.harmony.progression.map(degreeLabel), barsPerChord: p.harmony.barsPerChord, locked: p.harmony.locked } });
};

/** The patch as the .json file / autosave text, and loading such text again (one undo step). */
const serialize = () => serializePatch(store.get().patch);
const loadJson = (text: string) => actions.loadPatch(parsePatch(text));

// settings come from localStorage, which the Qt app provides (see EngineController::installStorage)
initSettings({ ephemeral: false });

const moduleList = (types: string[]) => types.map((t) => ({ type: t, label: SPECS[t as keyof typeof SPECS].label, color: SPECS[t as keyof typeof SPECS].color, width: SPECS[t as keyof typeof SPECS].width }));

(globalThis as unknown as { phase: unknown }).phase = {
  store,
  actions,
  toEnginePatch,
  snapshotJson,
  serialize,
  loadJson,
  genres: GENRES.map((g) => ({ id: g.id, label: g.label })),
  generators: moduleList(SOURCE_TYPES),
  effects: moduleList(EFFECT_TYPES),
};
