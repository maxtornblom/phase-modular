// Saved parts and racks: modules with their cables, kept by name (localStorage) and added to any rack later.
import { SPECS } from '../core/moduleSpecs';
import { newId } from '../core/patch';
import { cleanChannel, mixerWith } from '../core/channels';
import type { Cable, ChannelState, ModuleState } from '../core/types';
import { getRackView, rackOf } from './rackView';
import { store } from './store';

const KEY = 'phase.snippets.v1';
export interface Snippet {
  name: string;
  kind: 'part' | 'rack' | 'sound';
  modules: ModuleState[];
  cables: Cable[];
  /** what the mixer does to the parts among them, by module */
  channels?: Record<string, Partial<ChannelState>>;
}

const FIXED = ['output', 'masterin', 'masterout']; // every rack has its own; never copied

export function listSnippets(): Snippet[] {
  try {
    const raw = JSON.parse(localStorage.getItem(KEY) ?? '[]') as Snippet[];
    return Array.isArray(raw) ? raw.filter((s) => s && typeof s.name === 'string' && Array.isArray(s.modules)) : [];
  } catch {
    return [];
  }
}

function put(list: Snippet[]) {
  try {
    localStorage.setItem(KEY, JSON.stringify(list));
  } catch {
    /* storage unavailable */
  }
  return list;
}

/** The mixer channels of these modules, for a copy that is kept. */
function channelsOfModules(ids: ReadonlySet<string>): Pick<Snippet, 'channels'> {
  const mine = Object.entries(store.get().patch.mixer?.channels ?? {}).filter(([id]) => ids.has(id));
  return mine.length ? { channels: clone(Object.fromEntries(mine)) } : {};
}

const clone = <T,>(v: T): T => JSON.parse(JSON.stringify(v)) as T;

/** Store one module (with its sound and pattern) under `name`. */
export function savePart(id: string, name: string): Snippet[] {
  const m = store.get().patch.modules.find((x) => x.id === id);
  if (!m || FIXED.indexOf(m.type) >= 0) return listSnippets();
  const { rack: _r, ...mod } = m;
  const entry: Snippet = { name: name.trim() || m.type, kind: 'part', modules: [clone({ ...mod, locked: false })], cables: [], ...channelsOfModules(new Set([id])) };
  return put([entry, ...listSnippets().filter((s) => s.name !== entry.name)]);
}

/** Store every module of the rack on screen and the cables between them. */
export function saveRack(name: string): Snippet[] {
  const view = getRackView() === 'master' ? 'master' : getRackView();
  const mods = store.get().patch.modules.filter((m) => rackOf(m) === view && FIXED.indexOf(m.type) < 0);
  const ids = new Set(mods.map((m) => m.id));
  if (!mods.length) return listSnippets();
  const cables = store.get().patch.cables.filter((c) => ids.has(c.from.module) && ids.has(c.to.module));
  const entry: Snippet = { name: name.trim() || 'Rack', kind: 'rack', modules: mods.map((m) => { const { rack: _r, ...mod } = m; return clone(mod as ModuleState); }), cables: clone(cables), ...channelsOfModules(ids) };
  return put([entry, ...listSnippets().filter((s) => s.name !== entry.name)]);
}

/** Store the chosen modules (no output/master) and only the cables with both ends among them, as a "sound". */
export function saveSound(ids: string[], name: string): Snippet[] {
  const want = new Set(ids);
  const mods = store.get().patch.modules.filter((m) => want.has(m.id) && FIXED.indexOf(m.type) < 0);
  if (!mods.length) return listSnippets();
  const kept = new Set(mods.map((m) => m.id));
  const cables = store.get().patch.cables.filter((c) => kept.has(c.from.module) && kept.has(c.to.module));
  const entry: Snippet = { name: name.trim() || 'Sound', kind: 'sound', modules: mods.map((m) => { const { rack: _r, ...mod } = m; return clone({ ...mod, locked: false } as ModuleState); }), cables: clone(cables), ...channelsOfModules(kept) };
  return put([entry, ...listSnippets().filter((s) => s.name !== entry.name)]);
}

export function removeSnippet(name: string): Snippet[] {
  return put(listSnippets().filter((s) => s.name !== name));
}

/** Add a saved part or rack to the rack on screen, its top left corner at (x, y): fresh ids, one undo step. A saved clock is dropped when the rack has one (its cables go to that clock). */
export function addSnippet(name: string, x: number, y: number) {
  const s = listSnippets().find((e) => e.name === name);
  if (s) placeSnippet(s, x, y);
}

function placeSnippet(s: Snippet, x: number, y: number) {
  const rack = getRackView();
  const p = store.get().patch;
  const existingClock = p.modules.find((m) => m.type === 'clock' && rackOf(m) === rack);
  const x0 = Math.min(...s.modules.map((m) => m.x));
  const y0 = Math.min(...s.modules.map((m) => m.y));
  const map = new Map<string, string>();
  const modules: ModuleState[] = [];
  for (const m of clone(s.modules)) {
    if (m.type === 'clock' && existingClock) {
      map.set(m.id, existingClock.id);
      continue;
    }
    const id = newId(m.type);
    map.set(m.id, id);
    modules.push({ ...m, id, x: Math.round(x + m.x - x0), y: Math.round(y + m.y - y0), ...(rack !== 'main' ? { rack } : {}) });
  }
  const cables: Cable[] = s.cables.map((c) => ({ id: newId('c'), from: { module: map.get(c.from.module) ?? c.from.module, port: c.from.port }, to: { module: map.get(c.to.module) ?? c.to.module, port: c.to.port } }));
  // a lone part gets clocked from the rack's clock, like a module added from the list
  if (s.kind === 'part' && existingClock && modules[0] && modules[0].type !== 'clock' && SPECS[modules[0].type].ports.some((pt) => pt.id === 'clk' && pt.dir === 'in')) {
    cables.push({ id: newId('c'), from: { module: existingClock.id, port: 'out' }, to: { module: modules[0].id, port: 'clk' } });
  }
  const strips = Object.entries(typeof s.channels === 'object' && s.channels !== null ? s.channels : {}).flatMap(([id, c]) => (map.has(id) && Object.keys(cleanChannel(c)).length ? [[map.get(id)!, cleanChannel(c)]] : []));
  store.updatePatch((cur) => ({
    ...cur,
    modules: [...cur.modules, ...modules],
    cables: [...cur.cables, ...cables],
    ...(strips.length ? { mixer: mixerWith(cur.mixer, { channels: { ...cur.mixer?.channels, ...Object.fromEntries(strips) } }) } : {}),
  }));
}

/** The rack on screen as the text of a rack file (modules and cables, no output). Null when there is nothing to save. */
export function rackFileText(): string | null {
  const view = getRackView();
  const mods = store.get().patch.modules.filter((m) => rackOf(m) === view && FIXED.indexOf(m.type) < 0);
  if (!mods.length) return null;
  const ids = new Set(mods.map((m) => m.id));
  const strip = (m: ModuleState) => {
    const { rack: _r, ...mod } = m;
    return clone(mod as ModuleState);
  };
  const file = { phaseRack: 1, modules: mods.map(strip), cables: clone(store.get().patch.cables.filter((c) => ids.has(c.from.module) && ids.has(c.to.module))), ...channelsOfModules(ids) };
  return JSON.stringify(file, null, 1);
}

/** Add the rack of a rack file to the rack on screen (one undo step). Returns how many modules came in; throws on a file that is not a rack. */
export function addRackFileText(text: string, x: number, y: number): number {
  const raw = JSON.parse(text) as { phaseRack?: number; modules?: ModuleState[]; cables?: Cable[]; channels?: Snippet['channels'] };
  if (raw.phaseRack !== 1 || !Array.isArray(raw.modules) || !raw.modules.length) throw new Error('not a PHASE rack file');
  placeSnippet({ name: 'file', kind: 'rack', modules: raw.modules, cables: Array.isArray(raw.cables) ? raw.cables : [], channels: raw.channels }, x, y);
  return raw.modules.length;
}
