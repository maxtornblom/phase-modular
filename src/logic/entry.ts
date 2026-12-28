// Entry point of the logic bundle that runs inside the Qt app's JavaScript engine (no DOM, no React): the patch
// store with undo/redo, every action, and the conversion to the engine's JSON. Bundled by scripts/bundle-logic.mjs.
import { charactersOf } from '../core/generate/characters';
import { CATEGORIES, styleColor } from '../core/catalog';
import { byLabel, GENRES, getGenre } from '../core/genres';
import { PARAM_HELP, PORT_HELP } from '../core/help';
import { TRY_THIS } from '../core/tryThis';
import { estimateHeight } from '../core/patch';
import { deletePreset, listPresets, loadPreset, savePreset } from '../state/library';
import type { ModuleType, Patch } from '../core/types';
import { patchToMidi } from '../core/midi';
import { NOTE_NAMES, SCALES, degreeLabel } from '../core/theory';
import { EFFECT_TYPES, SOURCE_TYPES, SPECS } from '../core/moduleSpecs';
import { automationValueAt } from '../core/automation';
import { REST, hasRest, soundingTracks } from '../core/audible';
import { rackName, stripsInUse } from '../core/channels';
import { songTotalBars } from '../core/song';
import * as songActions from '../state/songActions';
import { parsePatch, serializePatch } from '../core/patch';
import { toEnginePatch } from '../engine-client/protocol';
import { quietModules } from '../engine-client/quiet';
import * as actions from '../state/actions';
import type { MixGains } from '../core/generate/mixdown';
import { exportStyles, importStyles, initStyles, removeCustomStyle, saveCustomStyle, setStyleHidden, styleList } from '../state/styles';
import { addNote, moveNote, removeNote, setNoteText } from '../state/notes';
import { addRackFileText, addSnippet, listSnippets, rackFileText, removeSnippet, saveRack, savePart, saveSound } from '../state/snippets';
import { getSettings, initSettings, resetSettings, setSettings } from '../state/settings';
import { store } from '../state/store';
import { getRackView } from '../state/rackView';
import { arrangeView, arrangementApi } from './arrange';
import { mixerRacks, mixerTracks } from './mixer';
import { inOrder, trackNames } from './names';
import { patchView } from './view';

// The channel strips and sends used since this rack was loaded. They stay in the signal, neutral or not: a reset or an undo then glides
// there, and nothing is unplugged while it sounds.
const used = new Set<string>();
let shown = new Set<string>();
const stripsToKeep = (p: Patch): ReadonlySet<string> => {
  const ids = new Set(p.modules.map((m) => m.id));
  if (![...shown].some((id) => ids.has(id))) used.clear(); // another rack
  shown = ids;
  for (const id of stripsInUse(p)) used.add(id);
  return used;
};

/** JSON of the current patch for the native side: engine fields, layout, values, patterns and the rack tabs. `file`: for an export (of one
 *  part when there is a `soloId`), without the meters of live playback. */
const snapshot = (soloId?: string, file = !!soloId, layout = true) => {
  let p = store.get().patch;
  const strips = file ? undefined : { taps: true, keep: stripsToKeep(p) };
  if (soloId) p = { ...p, mixer: { ...p.mixer, off: [], solo: [soloId] } }; // export of one part: only it plays
  const off = p.mixer?.off ?? [];
  const solo = p.mixer?.solo ?? [];
  const racks = [{ id: 'main', name: rackName(p, 'main') }, ...(p.racks ?? [])].map((r) => ({ ...r, off: off.indexOf(`rack:${r.id}`) >= 0, solo: solo.indexOf(`rack:${r.id}`) >= 0 }));
  return { ...patchView(p, store.get().heldLanes, strips, layout), quiet: quietModules(p), rackView: getRackView(), racks, hasChain: p.modules.some((m) => m.type === 'masterin'), mixer: { tracks: mixerTracks(p), racks: mixerRacks(p) }, arrange: arrangeView(p), master: p.master, notes: (p.notes ?? []).filter((n) => (n.rack ?? 'main') === getRackView()), globals: { bpm: p.bpm, swing: p.swing, groove: p.groove, key: p.key, scale: p.scale, genre: p.genre }, harmony: { progression: p.harmony.progression, labels: p.harmony.progression.map(degreeLabel), barsPerChord: p.harmony.barsPerChord, locked: p.harmony.locked } };
};

const snapshotJson = (soloId?: string, file?: boolean) => JSON.stringify(snapshot(soloId, file));

/** The same for the running app, which asks after every step of a knob: the parts that did not change since the text `have` are only named
 *  in `same`. Most of the text is the drawing of the panels, which no knob touches: that is not even worked out again. */
const PIECES = ['layout', 'rackCables', 'patterns', 'arrange', 'mixer', 'quiet', 'notes'] as const;
let sent: { rev: number; drawn: string; cables: unknown; text: Partial<Record<(typeof PIECES)[number], string>> } = { rev: 0, drawn: '', cables: null, text: {} };
const liveJson = (have: number) => {
  const p = store.get().patch;
  const drawn = p.modules.map((m) => [m.id, m.type, m.x, m.y, m.rack ?? '', m.locked].join()).join(';');
  const known = have > 0 && have === sent.rev;
  const still = known && drawn === sent.drawn;
  const view: Record<string, unknown> = snapshot(undefined, false, !still);
  const same: string[] = [];
  const text: typeof sent.text = {};
  for (const key of PIECES) {
    const kept = (key === 'layout' && still) || (key === 'rackCables' && known && p.cables === sent.cables);
    text[key] = kept ? sent.text[key] : JSON.stringify(view[key]);
    if (known && text[key] === sent.text[key]) same.push(key);
  }
  for (const key of PIECES) delete view[key];
  sent = { rev: sent.rev + 1, drawn, cables: p.cables, text };
  const rest = JSON.stringify({ ...view, rev: sent.rev, same });
  return rest.slice(0, -1) + PIECES.filter((k) => same.indexOf(k) < 0 && text[k] !== undefined).map((k) => `,"${k}":${text[k]}`).join('') + '}';
};

/** The engine's view of the rack a Random press with this seed would give (see actions.auditionKey). */
const auditionJson = (seed: number, genre?: string, gains?: MixGains) => JSON.stringify(patchView(actions.auditionPatch(seed, genre, gains)));
/** The same rack, and how to hear its roles one by one (the auto-mix). */
const auditionStemsJson = (seed: number, genre?: string) => {
  const { patch, stems } = actions.auditionStems(seed, genre);
  return JSON.stringify({ ...patchView(patch), stems });
};

/** What the Export dialog needs: bars of the song, the parts (stems), and a name for the files. */
const exportInfo = () => {
  const p = store.get().patch;
  const parts = inOrder(p, soundingTracks(p));
  const names = trackNames(p, parts);
  const tracks = parts.map((t) => ({ id: t.id, label: names.get(t.id)! }));
  if (hasRest(p)) tracks.push({ id: REST, label: 'Rest' }); // what belongs to no part, or the files would not add up to the mix
  return { songBars: songTotalBars(p.song), tracks, genre: p.genre, bpm: p.bpm, racks: [{ id: 'main', name: rackName(p, 'main') }, ...(p.racks ?? [])].map((r) => ({ id: 'rack:' + r.id, label: r.name })) };
};
const midiBytes = (bars: number) => {
  const bytes = patchToMidi(store.get().patch, bars);
  const out: number[] = [];
  for (let i = 0; i < bytes.length; i++) out.push(bytes[i]);
  return out;
};

/** The patch as the .json file / autosave text, and loading such text again (one undo step). */
const serialize = () => serializePatch(store.get().patch);
const loadJson = (text: string) => actions.loadPatch(parsePatch(text));

// settings come from localStorage, which the Qt app provides (see EngineController::installStorage)
initSettings({ ephemeral: false });
initStyles();

/** Welcome screen: recent racks (the saved presets) and one demo per genre, each with a tiny box drawing of the rack. */
type Thumb = { w: number; h: number; boxes: { x: number; y: number; w: number; h: number; dark: boolean; hero: boolean; knobs: number }[]; cables: [number, number, number, number, string][] };
type Card = { name: string; sub: string; thumb: Thumb; patch: Patch };
let welcomeCards: Record<string, Card[]> = { recent: [], demos: [] };
const CABLES = ['#e2447f', '#ff8f2e', '#ddb92f', '#62c04a', '#35c9ab', '#3a9fe0', '#a076f0'];
const thumbOf = (patch: Patch): Thumb => {
  const ms = patch.modules.filter((m) => m.rack !== 'master' && (m.rack ?? 'main') === 'main');
  const x0 = Math.min(...ms.map((m) => m.x), Infinity);
  const y0 = Math.min(...ms.map((m) => m.y), Infinity);
  const boxes = ms.map((m) => ({ x: m.x - x0, y: m.y - y0, w: SPECS[m.type].width, h: estimateHeight(m.type), dark: m.type === 'acid' || m.type === 'acidseq', hero: ['clock', 'lfo', 'reverb', 'vco', 'lowpass', 'fold'].includes(m.type), knobs: SPECS[m.type].params.filter((d) => d.kind === 'knob').length }));
  const at = new Map(ms.map((m, i) => [m.id, boxes[i]]));
  const cables = patch.cables.flatMap((c, i): Thumb['cables'] => {
    const [a, b] = [at.get(c.from.module), at.get(c.to.module)];
    return a && b ? [[a.x + a.w * 0.7, a.y + a.h * 0.85, b.x + b.w * 0.3, b.y + b.h * 0.85, CABLES[i % CABLES.length]]] : [];
  });
  return { w: Math.max(1, ...boxes.map((b) => b.x + b.w)), h: Math.max(1, ...boxes.map((b) => b.y + b.h)), boxes, cables };
};
const card = (name: string, patch: Patch): Card => {
  const label = GENRES.find((g) => g.id === patch.genre)?.label ?? patch.genre;
  const about = [patch.bpm + ' BPM', patch.modules.length + ' modules'];
  if (label !== name) about.push(label);
  return { name, sub: about.join(' · '), thumb: thumbOf(patch), patch };
};
const welcomeList = () => {
  const recent: Card[] = [];
  for (const e of listPresets()) {
    try {
      recent.push(card(e.name, loadPreset(e)));
    } catch {
      /* unreadable preset */
    }
  }
  welcomeCards = { recent, demos: byLabel(GENRES).map((g) => card(g.label, actions.factoryPatch(g.id))) };
  const strip = (c: Card) => ({ name: c.name, sub: c.sub, thumb: c.thumb });
  return { recent: recent.map(strip), demos: welcomeCards.demos.map(strip) };
};
const welcomeLoad = (tab: string, index: number) => {
  const c = welcomeCards[tab]?.[index];
  if (c) actions.loadPatch(c.patch);
};
const welcomeAtStartup = () => {
  try {
    return localStorage.getItem('phase.welcome') !== 'off';
  } catch {
    return true;
  }
};
const setWelcomeAtStartup = (on: boolean) => {
  try {
    localStorage.setItem('phase.welcome', on ? 'on' : 'off');
  } catch {
    /* ignore */
  }
};

/** "My presets": racks stored under a name (localStorage); the genre presets are the factory machines. */
const presets = {
  list: () => listPresets().map((e) => e.name),
  save: (name: string) => {
    savePreset(name.trim() || 'Patch ' + (listPresets().length + 1), store.get().patch);
    return presets.list();
  },
  remove: (name: string) => {
    deletePreset(name);
    return presets.list();
  },
  load: (name: string) => {
    const e = listPresets().filter((x) => x.name === name)[0];
    if (e) actions.loadPatch(loadPreset(e));
  },
};

/** What the module list tells about a module beside its picture. */
function aboutModule(type: ModuleType) {
  const jacks = (dir: 'in' | 'out') => SPECS[type].ports.filter((p) => p.dir === dir).map((p) => p.label);
  return { about: SPECS[type].description, tryThis: TRY_THIS[type], ins: jacks('in'), outs: jacks('out') };
}
const moduleList = (types: string[]) => types.map((t) => ({ type: t, label: SPECS[t as keyof typeof SPECS].label, short: SPECS[t as keyof typeof SPECS].short, color: SPECS[t as keyof typeof SPECS].color, width: SPECS[t as keyof typeof SPECS].width }));

(globalThis as unknown as { phase: unknown }).phase = {
  store,
  actions,
  song: songActions,
  arrangement: arrangementApi,
  toEnginePatch: (p: Patch) => toEnginePatch(p, store.get().heldLanes),
  automationValueAt,
  snapshotJson,
  liveJson,
  auditionJson,
  auditionStemsJson,
  widths: Object.fromEntries(Object.entries(SPECS).map(([t, s]) => [t, s.width])),
  notes: { add: addNote, setText: setNoteText, move: moveNote, remove: removeNote },
  snippets: { list: () => listSnippets().map((s) => ({ name: s.name, kind: s.kind })), savePart: (id: string, name: string) => (savePart(id, name), undefined), saveRack: (name: string) => (saveRack(name), undefined), saveSound: (ids: string[], name: string) => (saveSound(ids, name), undefined), remove: (name: string) => (removeSnippet(name), undefined), add: addSnippet, rackFileText, addRackFileText },
  styles: { list: styleList, setHidden: setStyleHidden, save: saveCustomStyle, remove: removeCustomStyle, exportText: exportStyles, importText: importStyles },
  presets,
  help: { params: PARAM_HELP, ports: PORT_HELP },
  welcome: { list: welcomeList, load: welcomeLoad, atStartup: welcomeAtStartup, setAtStartup: setWelcomeAtStartup },
  settings: { get: getSettings, set: setSettings, reset: resetSettings },
  exportInfo,
  midiBytes,
  serialize,
  loadJson,
  noteNames: NOTE_NAMES,
  scales: Object.entries(SCALES).map(([id, s]) => ({ id, label: s.label })),
  /** The kinds a style comes in ([] = just one): what the setting `kinds` can say for it. */
  kinds: (genre: string) => charactersOf(getGenre(genre)).map((c) => ({ id: c.id, label: c.id === 'half' ? 'Half-time' : c.id[0].toUpperCase() + c.id.slice(1) })),
  genres: () => byLabel(GENRES).map((g) => ({ id: g.id, label: g.label, color: styleColor(g.id) })),
  generators: moduleList(SOURCE_TYPES),
  effects: moduleList(EFFECT_TYPES),
  categories: CATEGORIES.map((c) => ({ id: c.id, label: c.label, icon: c.icon, list: moduleList(c.types).map((m) => ({ ...m, ...aboutModule(m.type as ModuleType), effect: EFFECT_TYPES.includes(m.type as ModuleType) })) })),
};
