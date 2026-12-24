// Entry point of the logic bundle that runs inside the Qt app's JavaScript engine (no DOM, no React): the patch
// store with undo/redo, every action, and the conversion to the engine's JSON. Bundled by scripts/bundle-logic.mjs.
import { CATEGORIES, styleColor } from '../core/catalog';
import { GENRES } from '../core/genres';
import { PARAM_HELP, PORT_HELP } from '../core/help';
import { estimateHeight } from '../core/patch';
import { deletePreset, listPresets, loadPreset, savePreset } from '../state/library';
import type { ModuleType, Patch } from '../core/types';
import { patchToMidi } from '../core/midi';
import { NOTE_NAMES, SCALES, degreeLabel } from '../core/theory';
import { EFFECT_TYPES, SOURCE_TYPES, SPECS } from '../core/moduleSpecs';
import { clipEnd, lanesOf, placeClip, splitAt } from '../core/arrangement';
import { isVariantModule } from '../engine-client/scenes';
import { automationValueAt } from '../core/automation';
import { deskOf } from '../core/parts';
import { songTotalBars, songTracks } from '../core/song';
import * as songActions from '../state/songActions';
import { parsePatch, serializePatch } from '../core/patch';
import { toEnginePatch } from '../engine-client/protocol';
import { VARIANT_TYPES } from '../engine-client/scenes';
import * as actions from '../state/actions';
import type { MixGains } from '../core/generate/mixdown';
import { exportStyles, importStyles, initStyles, removeCustomStyle, saveCustomStyle, setStyleHidden, styleList } from '../state/styles';
import { addNote, moveNote, removeNote, setNoteText } from '../state/notes';
import { addRackFileText, addSnippet, listSnippets, rackFileText, removeSnippet, saveRack, savePart, saveSound } from '../state/snippets';
import { getSettings, initSettings, resetSettings, setSettings } from '../state/settings';
import { store } from '../state/store';
import { getRackView } from '../state/rackView';
import { patchView } from './view';

/** Mixer strips: one per drum/bass/lead/pad part, in rack order, numbered like "Bass 2" when a type repeats. The fader level is not here (it is a knob value). */
function mixerTracks(p: ReturnType<typeof store.get>['patch']) {
  const racks = p.racks ?? [];
  const rackIndex = (m: { rack?: string }) => (m.rack ? 1 + racks.findIndex((r) => r.id === m.rack) : 0);
  const tracks = songTracks(p).filter((m) => (VARIANT_TYPES as readonly string[]).indexOf(m.type) >= 0).sort((a, b) => rackIndex(a) - rackIndex(b));
  const off = p.mixer?.off ?? [];
  const solo = p.mixer?.solo ?? [];
  const counts: Record<string, number> = {};
  tracks.forEach((t) => (counts[t.type] = (counts[t.type] ?? 0) + 1));
  const seen: Record<string, number> = {};
  return tracks.map((m) => {
    seen[m.type] = (seen[m.type] ?? 0) + 1;
    return {
      id: m.id,
      type: m.type,
      label: counts[m.type] > 1 ? `${SPECS[m.type].label} ${seen[m.type]}` : SPECS[m.type].label,
      color: SPECS[m.type].color,
      rack: racks.length ? (m.rack ? racks.find((r) => r.id === m.rack)?.name ?? '' : 'Rack 1') : '',
      off: off.indexOf(m.id) >= 0,
      solo: solo.indexOf(m.id) >= 0,
      hasPan: SPECS[m.type].params.some((d) => d.id === 'pan'),
      // a part of several modules: the fader turns the MASTER of its mixer (core/parts.ts)
      fader: { id: deskOf(p, m)?.id ?? m.id, param: deskOf(p, m) ? 'master' : 'level' },
      variants: (m.variants ?? []).map((v) => ({ id: v.id, name: v.name })),
    };
  });
}

/** Arrange: the tracks (numbered like the mixer's), their clips, the sections, the loop region and the on/off of arrangement playback. */
function arrangeView(p: ReturnType<typeof store.get>['patch']) {
  const tracks = songTracks(p);
  const counts: Record<string, number> = {};
  tracks.forEach((t) => (counts[t.type] = (counts[t.type] ?? 0) + 1));
  const seen: Record<string, number> = {};
  const ids = tracks.map((t) => t.id);
  return {
    enabled: p.song.enabled,
    total: songTotalBars(p.song),
    bpm: p.bpm,
    loop: p.song.loop ?? null,
    parts: p.song.parts.map((x) => ({ id: x.id, name: x.name, bars: x.bars })),
    lanes: lanesOf(p.song, ids),
    automation: (p.song.automation ?? []).flatMap((l) => {
      const m = p.modules.find((x) => x.id === l.module);
      const d = m && SPECS[m.type].params.find((x) => x.id === l.param);
      if (!m || !d) return [];
      const same = p.modules.filter((x) => x.type === m.type);
      return [{ id: l.id, module: l.module, param: l.param, label: SPECS[m.type].label + (same.length > 1 ? ' ' + (same.indexOf(m) + 1) : '') + ' · ' + d.label.toUpperCase(), color: SPECS[m.type].color, min: d.min ?? 0, max: d.max ?? 1, exp: d.curve === 'exp', collapsed: !!l.collapsed, points: l.points.map((q) => ({ bar: q.bar, v: q.v, hold: !!q.hold })) }];
    }),
    tracks: tracks.map((t) => {
      seen[t.type] = (seen[t.type] ?? 0) + 1;
      return {
        id: t.id,
        label: counts[t.type] > 1 ? `${SPECS[t.type].label} ${seen[t.type]}` : SPECS[t.type].label,
        color: SPECS[t.type].color,
        canVary: isVariantModule(t),
        solo: (p.mixer?.solo ?? []).indexOf(t.id) >= 0,
        off: (p.mixer?.off ?? []).indexOf(t.id) >= 0,
        variants: (t.variants ?? []).map((v) => ({ id: v.id, name: v.name })),
      };
    }),
  };
}

/** JSON of the current patch for the native side: engine fields, layout, values, patterns and the rack tabs. */
const snapshotJson = (soloId?: string) => {
  let p = store.get().patch;
  if (soloId) p = { ...p, mixer: { off: [], solo: [soloId] } }; // export of one part: only it plays
  const off = p.mixer?.off ?? [];
  const solo = p.mixer?.solo ?? [];
  const racks = [{ id: 'main', name: 'Rack 1' }, ...(p.racks ?? [])].map((r) => ({ ...r, off: off.indexOf(`rack:${r.id}`) >= 0, solo: solo.indexOf(`rack:${r.id}`) >= 0 }));
  return JSON.stringify({ ...patchView(p, store.get().heldLanes), rackView: getRackView(), racks, hasChain: p.modules.some((m) => m.type === 'masterin'), mixer: { tracks: mixerTracks(p) }, arrange: arrangeView(p), master: p.master, notes: (p.notes ?? []).filter((n) => (n.rack ?? 'main') === getRackView()), globals: { bpm: p.bpm, swing: p.swing, groove: p.groove, key: p.key, scale: p.scale, genre: p.genre }, harmony: { progression: p.harmony.progression, labels: p.harmony.progression.map(degreeLabel), barsPerChord: p.harmony.barsPerChord, locked: p.harmony.locked } });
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
  const tracks = songTracks(p);
  return { songBars: songTotalBars(p.song), tracks: tracks.map((t) => ({ id: t.id, label: SPECS[t.type].label })), genre: p.genre, bpm: p.bpm, racks: [{ id: 'main', name: 'Rack 1' }, ...(p.racks ?? [])].map((r) => ({ id: 'rack:' + r.id, label: r.name })) };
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
  welcomeCards = { recent, demos: GENRES.map((g) => card(g.label, actions.factoryPatch(g.id))) };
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

const moduleList = (types: string[]) => types.map((t) => ({ type: t, label: SPECS[t as keyof typeof SPECS].label, short: SPECS[t as keyof typeof SPECS].short, color: SPECS[t as keyof typeof SPECS].color, width: SPECS[t as keyof typeof SPECS].width }));

(globalThis as unknown as { phase: unknown }).phase = {
  store,
  actions,
  song: songActions,
  arrangement: { placeClip, splitAt, clipEnd },
  toEnginePatch: (p: Patch) => toEnginePatch(p, store.get().heldLanes),
  automationValueAt,
  snapshotJson,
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
  genres: () => GENRES.map((g) => ({ id: g.id, label: g.label, color: styleColor(g.id) })),
  generators: moduleList(SOURCE_TYPES),
  effects: moduleList(EFFECT_TYPES),
  categories: CATEGORIES.map((c) => ({ id: c.id, label: c.label, icon: c.icon, list: moduleList(c.types).map((m) => ({ ...m, effect: EFFECT_TYPES.includes(m.type as ModuleType) })) })),
};
