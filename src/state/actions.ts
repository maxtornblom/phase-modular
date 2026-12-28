// All patch mutations. Pure functions of the current state; the engine follows via subscription.
import { generateProgression } from '../core/generate/melodic';
import { finish, settle } from '../core/generate/finish';
import { randomParams, randomizeModule as freshModule, regeneratePattern } from '../core/generate/params';
import { addVoice, airOf, rhythmsOf, soloVoice, voiceOf, type VoicePart } from '../core/generate/voices';
import { applyMix, balance, mixStems, trim, type MixGains, type StemLevel } from '../core/generate/mixdown';
import { characterBeside, characterOf, charactersFor, charactersOf, hasCharacters, type Turn } from '../core/generate/characters';
import { addPartSetup, buildSetup, factoryPreset, rerollPart, tonalOf } from '../core/generate/setup';
import { keepBody } from '../core/generate/sounds';
import { GENRES, getGenre } from '../core/genres';
import { SPECS, portDef } from '../core/moduleSpecs';
import { clearBelow, freeSpot, overlapping, snap, tidy } from '../core/layout';
import { REST, restOf } from '../core/audible';
import { FX, STRIP, copyChannels, keepChannels, mixerWith, rackIds, rackName, withChannel } from '../core/channels';
import { cableKey, createEmptyPatch, createModule, newId } from '../core/patch';
import { canLead, deskOf, dissolvePart } from '../core/parts';
import { Rng } from '../core/rng';
import { orderAfter } from '../core/trackOrder';
import { pruneSong, remapSongIds } from '../core/song';
import type { DrumLane, MasterState, ModuleState, ModuleType, ParamValue, Patch, PortRef, Rack, Song, Variant, ViewState } from '../core/types';
import { getRackView, rackOf, setRackView, type RackView } from './rackView';
import { getSettings } from './settings';
import { store, type UpdateOpts } from './store';

/** Params whose change requires a new pattern (structure changes). */
const STRUCTURAL: Partial<Record<ModuleType, string[]>> = {
  drums: ['style'],
  drumseq: ['style'],
  bass: ['style'],
  lead: ['mode'],
  sequencer: ['length', 'mode', 'range', 'rhythm', 'pulses'],
};

const mapModule = (id: string, fn: (m: ModuleState, p: Patch) => ModuleState, opts?: UpdateOpts) =>
  store.updatePatch((p) => ({ ...p, modules: p.modules.map((m) => (m.id === id ? fn(m, p) : m)) }), opts);

export function setGlobal(part: Partial<Pick<Patch, 'bpm' | 'swing' | 'groove' | 'key' | 'scale' | 'genre'>>) {
  store.updatePatch((p) => ({ ...p, ...part }));
}

export function setMaster(part: Partial<MasterState>) {
  store.updatePatch((p) => ({ ...p, master: { ...p.master, ...part } }), { coalesce: `master:${Object.keys(part).sort().join(',')}` });
}

export function setView(view: ViewState) {
  store.updatePatch((p) => ({ ...p, view }), { history: false });
}

export function select(id: string | null) {
  store.set({ selected: id });
}

/** The rack the part buttons, RANDOM and friends act on: the one on screen (the master chain isn't a track rack). */
const currentRack = (): RackView => (getRackView() === 'master' ? 'main' : getRackView());

/** The mixer once parts were replaced: a strip goes with its part, and what was set for the rest goes when none of it is left. */
function mixerAfter(p: Patch, modules: ModuleState[], cables: Patch['cables']): Patch['mixer'] {
  const ids = new Set(modules.map((m) => m.id));
  const mixer = keepChannels(p.mixer, (id) => id.startsWith('rack:') || id === REST || ids.has(id));
  if (!mixer || !(mixer.channels?.[REST] || mixer.off.includes(REST) || mixer.solo.includes(REST))) return mixer;
  const before = restOf(p);
  if ([...restOf({ modules, cables })].some((id) => before.has(id))) return mixer;
  const other = (id: string) => id !== REST;
  return keepChannels(mixerWith(mixer, { off: mixer.off.filter(other), solo: mixer.solo.filter(other) }), other);
}

/** Run a whole-patch generator on one rack only; the other racks and the master chain stay as they are. */
function inRack(p: Patch, rack: RackView, fn: (sub: Patch) => Patch): Patch {
  const mine = (m: ModuleState) => rackOf(m) === rack;
  const ids = new Set(p.modules.filter(mine).map((m) => m.id));
  const { trackOrder: _order, ...r } = fn({ ...p, modules: p.modules.filter(mine), cables: p.cables.filter((c) => ids.has(c.from.module) && ids.has(c.to.module)) });
  const tag = (m: ModuleState): ModuleState => {
    const { rack: _r, ...rest } = m;
    return rack === 'main' ? rest : { ...rest, rack };
  };
  const modules = [...p.modules.filter((m) => !mine(m)), ...r.modules.map(tag)];
  const cables = [...p.cables.filter((c) => !ids.has(c.from.module) && !ids.has(c.to.module)), ...r.cables];
  return { ...r, racks: p.racks, ...(p.firstRack ? { firstRack: p.firstRack } : {}), ...orderAfter(p.trackOrder, p.modules, modules), notes: p.notes, mixer: mixerAfter(p, modules, cables), song: pruneSong(p.song, new Set(modules.map((m) => m.id))), modules, cables };
}

/** True for the modules of the master chain rack (MASTER IN, MASTER OUT and the effects between). */
export const inMasterRack = (m: ModuleState) => m.rack === 'master';

export function addModule(type: ModuleType, x: number, y: number): string {
  const rack = getRackView();
  const m = createModule(type, 0, 0);
  if (rack !== 'main') m.rack = rack;
  Object.assign(m, freeSpot(store.get().patch.modules, type, x, y, rack));
  const pattern = regeneratePattern(m, new Rng());
  if (pattern) m.pattern = pattern;
  store.updatePatch((p) => {
    const cables = [...p.cables];
    // convenience: clock new generators from an existing clock
    const clock = rack === 'master' ? undefined : p.modules.find((x) => x.type === 'clock' && rackOf(x) === rack);
    if (clock && SPECS[type].ports.some((pt) => pt.id === 'clk' && pt.dir === 'in')) {
      cables.push({ id: newId('c'), from: { module: clock.id, port: 'out' }, to: { module: m.id, port: 'clk' } });
    }
    // a free-running generator (noise, oscillator, drone) has nothing to be clocked by: cable it to the rack's output
    const out = type === 'noise' || type === 'osc' || type === 'drone' ? p.modules.find((x) => x.type === 'output' && rackOf(x) === (rack === 'master' ? 'main' : rack)) : undefined;
    if (out) cables.push({ id: newId('c'), from: { module: m.id, port: 'out' }, to: { module: out.id, port: 'in' } });
    return { ...p, modules: [...p.modules, m], cables };
  });
  store.set({ selected: m.id });
  return m.id;
}

export function removeModule(id: string) {
  store.updatePatch((p) => {
    const m = p.modules.find((x) => x.id === id);
    if (!m || m.type === 'output' || m.type === 'masterin' || m.type === 'masterout') return p;
    if (canLead(m) && deskOf(p, m)) p = dissolvePart(p, m); // what it plays goes with it
    return {
      ...p,
      modules: p.modules.filter((x) => x.id !== id),
      cables: p.cables.filter((c) => c.from.module !== id && c.to.module !== id),
      song: pruneSong(p.song, new Set(p.modules.filter((x) => x.id !== id).map((x) => x.id))),
    };
  });
  if (store.get().selected === id) store.set({ selected: null });
}

export function duplicateModule(id: string) {
  const src = store.get().patch.modules.find((m) => m.id === id);
  if (!src || src.type === 'output' || src.type === 'masterin' || src.type === 'masterout') return;
  const copy: ModuleState = { ...src, id: newId(src.type), ...freeSpot(store.get().patch.modules, src.type, src.x, src.y, src.rack), locked: false, params: { ...src.params } };
  store.updatePatch((p) => ({
    ...p,
    modules: [...p.modules, copy],
    mixer: copyChannels(p.mixer, new Map([[id, copy.id]])),
    song: { ...p.song, parts: p.song.parts.map((part) => (part.muted.includes(id) ? { ...part, muted: [...part.muted, copy.id] } : part)) },
  }));
  store.set({ selected: copy.id });
}

const isFixedType = (m: ModuleState) => m.type === 'output' || m.type === 'masterin' || m.type === 'masterout';

/** Remove several modules (and their cables) as one undo step; the fixed output modules stay. */
export function removeModules(ids: string[]) {
  store.updatePatch((p) => {
    const gone = new Set(p.modules.filter((m) => ids.includes(m.id) && !isFixedType(m)).map((m) => m.id));
    if (gone.size === 0) return p;
    const modules = p.modules.filter((m) => !gone.has(m.id));
    return {
      ...p,
      modules,
      cables: p.cables.filter((c) => !gone.has(c.from.module) && !gone.has(c.to.module)),
      song: pruneSong(p.song, new Set(modules.map((m) => m.id))),
    };
  });
  const sel = store.get().selected;
  if (sel && ids.includes(sel)) store.set({ selected: null });
}

/** Duplicate several modules as one undo step, into the row below; cables between the selected modules are copied too. */
export function duplicateModules(ids: string[]) {
  const src = store.get().patch.modules.filter((m) => ids.includes(m.id) && !isFixedType(m));
  if (src.length === 0) return;
  const map = new Map<string, string>();
  const spots = clearBelow(store.get().patch.modules, src);
  const copies = src.map((m, i) => {
    const copy: ModuleState = { ...m, id: newId(m.type), x: spots[i].x, y: spots[i].y, locked: false, params: { ...m.params } };
    map.set(m.id, copy.id);
    return copy;
  });
  store.updatePatch((p) => ({
    ...p,
    modules: [...p.modules, ...copies],
    mixer: copyChannels(p.mixer, map),
    cables: [
      ...p.cables,
      ...p.cables
        .filter((c) => map.has(c.from.module) && map.has(c.to.module))
        .map((c) => ({ ...c, id: newId('c'), from: { ...c.from, module: map.get(c.from.module)! }, to: { ...c.to, module: map.get(c.to.module)! } })),
    ],
    song: { ...p.song, parts: p.song.parts.map((part) => ({ ...part, muted: [...part.muted, ...[...map].filter(([o]) => part.muted.includes(o)).map(([, n]) => n)] })) },
  }));
  store.set({ selected: copies[0].id });
}

/** Move several modules at once ([id, x, y] each); a drag of the group is one undo step. */
export function moveModules(items: [string, number, number][]) {
  // the group moves in steps of the grid, as one
  const dx = items.length ? snap(items[0][1]) - items[0][1] : 0;
  const dy = items.length ? snap(items[0][2]) - items[0][2] : 0;
  const to = new Map(items.map(([id, x, y]) => [id, { x: Math.round(x + dx), y: Math.round(y + dy) }]));
  store.updatePatch((p) => ({ ...p, modules: p.modules.map((m) => (to.has(m.id) ? { ...m, ...to.get(m.id)! } : m)) }), {
    coalesce: `move:${[...to.keys()].sort().join(',')}`,
  });
}

export function moveModule(id: string, x: number, y: number) {
  mapModule(id, (m) => ({ ...m, x: snap(x), y: snap(y) }), { coalesce: `move:${id}` });
}

/** Lay the open rack out in rows: clock and sequencers on top, then every voice with its effects. */
export function tidyRack() {
  store.updatePatch((p) => ({ ...p, modules: tidy(p.modules, p.cables, { rack: currentRack() }) }));
  requestFit();
}

/** A knob of a module, or of a mixer channel (`strip:<channel>`, the shared effects are `strip:fx`). */
export function setParam(id: string, key: string, value: ParamValue) {
  if (id.startsWith(STRIP)) {
    const channel = id.slice(STRIP.length);
    store.updatePatch((p) => (isChannel(p, channel) ? { ...p, mixer: withChannel(p.mixer, channel, { [key]: value }) } : p), { coalesce: `param:${id}:${key === 'midfreq' ? 'mid' : key}` }); // (the middle point of the EQ turns both at once)
    return;
  }
  mapModule(id, (m, p) => {
    const next = { ...m, params: { ...m.params, [key]: value } };
    if (STRUCTURAL[m.type]?.includes(key)) next.pattern = regeneratePattern(next, new Rng(), tonalOf(p));
    // an Acid Seq turned up past its bars: the ones it has go on, ready to be changed
    const line = next.pattern;
    if (m.type === 'acidseq' && key === 'length' && line?.kind === 'notes' && Number(value) > line.steps.length && line.steps.length > 0) {
      const steps = Array.from({ length: Math.min(64, Math.ceil(Number(value) / 16) * 16) }, (_, i) => ({ ...line.steps[i % line.steps.length] }));
      next.pattern = { ...line, length: steps.length, steps };
    }
    return next;
  }, { coalesce: `param:${id}:${key}` });
}

const isChannel = (p: Patch, id: string) => id === FX || id === REST || id === 'rack:main' || p.modules.some((m) => m.id === id) || !!p.racks?.some((r) => id === `rack:${r.id}`);

/** Mixer: a channel's strip back to neutral (`fx`: the shared effects). */
export function resetChannel(id: string) {
  store.updatePatch((p) => (id === FX ? p.mixer?.fx : p.mixer?.channels?.[id]) ? { ...p, mixer: withChannel(p.mixer, id, null) } : p);
}

const isStructural = (m: ModuleState, key: string) => STRUCTURAL[m.type]?.includes(key) ?? false;

/** The style a module is rolled in: that of the patch, in the character its rack has (krautrock). */
const styleOf = (p: Patch, m: ModuleState) => characterOf(p, getGenre(p.genre), rackOf(m));

/** New settings for a noise that plays through a sieve stay air (generate/voices.ts); all others as they are. */
function airy(p: Patch, m: ModuleState, params: ModuleState['params']): ModuleState['params'] {
  if (m.type !== 'noise') return params;
  const sieve = p.modules.find((x) => x.type === 'sieve' && p.cables.some((c) => c.from.module === m.id && c.to.module === x.id));
  // (`settle` keeps its level, and that goes with its colour)
  return sieve ? { ...params, tone: airOf(m, sieve).tone, colour: m.params.colour } : params;
}

/** A new sound and pattern for a module; its place in the mix stays. */
function randomizeOne(m: ModuleState, p: Patch, rng: Rng): ModuleState {
  if (m.locked) return m;
  const g = styleOf(p, m);
  const next = freshModule(m, g, rng);
  const params = airy(p, m, keepBody(p, m, settle(m, next.params, g, rng)));
  return { ...next, params, ...(canLead(m) && next.pattern ? { pattern: regeneratePattern(next, rng, tonalOf(p)) } : {}) };
}

/** Re-roll a random share of the (non-structural, numeric) knobs; cables, pattern and discrete choices stay. */
function nudgeKnobs(m: ModuleState, p: Patch, share: number, rng: Rng): ModuleState {
  const g = styleOf(p, m);
  const fresh = airy(p, m, keepBody(p, m, settle(m, randomParams(m, g, rng), g, rng)));
  const params = { ...m.params };
  for (const [k, v] of Object.entries(fresh)) {
    if (typeof v === 'number' && typeof params[k] === 'number' && !isStructural(m, k) && rng.next() < share) params[k] = v;
  }
  return { ...m, params };
}

export type VariationAmount = 'subtle' | 'medium' | 'wild';
const AMOUNT: Record<VariationAmount, { knobs: number; pattern: number }> = {
  subtle: { knobs: 0.2, pattern: 0.3 },
  medium: { knobs: 0.4, pattern: 0.6 },
  wild: { knobs: 0.7, pattern: 0.95 },
};

/** A stored alternative of one module: its knobs nudged and, often, a fresh pattern. */
export function makeVariant(m: ModuleState, p: Patch, amount: VariationAmount, name: string, rng: Rng = new Rng()): Variant {
  const nudged = nudgeKnobs(m, p, AMOUNT[amount].knobs, rng);
  const pattern = m.pattern && rng.next() < AMOUNT[amount].pattern ? regeneratePattern(nudged, rng, tonalOf(p)) : m.pattern;
  return { id: newId('var'), name, params: nudged.params, ...(pattern ? { pattern } : {}) };
}

/** VARIATION: same patch, new rhythm and a few knobs. Locked modules are untouched. */
export function variation() {
  store.updatePatch((p) => {
    const rng = new Rng();
    const view = getRackView();
    const modules = p.modules.map((m) => {
      if (m.locked || rackOf(m) !== view) return m;
      let next = nudgeKnobs(m, p, 0.25, rng);
      if (m.pattern && rng.next() < 0.7) next = { ...next, pattern: regeneratePattern(next, rng, tonalOf(p)) };
      return next;
    });
    return { ...p, modules };
  });
}

/** RANDOM KNOBS: every unlocked module gets new knob values; cables and patterns stay. */
export function randomKnobs() {
  store.updatePatch((p) => {
    const rng = new Rng();
    const view = getRackView();
    return { ...p, modules: p.modules.map((m) => (m.locked || rackOf(m) !== view ? m : nudgeKnobs(m, p, 1, rng))) };
  });
}

/** Krautrock: the character of the other racks, for the first part of an empty one. */
const besideOf = (rack: RackView) => characterBeside(store.get().patch, getGenre(store.get().patch.genre), rack, true);

export type PartMode = 'replace' | 'add' | 'solo';
export const PART_TYPES: ModuleType[] = ['drums', 'bass', 'lead', 'pad', 'sequencer'];
const SOURCE_SET = new Set<ModuleType>(PART_TYPES);
/** Modules that play a part the modular way (a split drum kit, an Acid Seq + Acid Synth) count as that part. */
const PART_OF: Partial<Record<ModuleType, ModuleType>> = {
  drumseq: 'drums', kick: 'drums', snare: 'drums', clap: 'drums', hat: 'drums', perc: 'drums',
  hardkick: 'drums', deepkick: 'drums', asnare: 'drums', aclap: 'drums', metal: 'drums', fmdrum: 'drums', perc4: 'drums',
  acid: 'bass', acidseq: 'bass',
};
/** Whether there is anything a new part has to fit: more than clocks, outputs and the master chain, in any rack. */
const hasMusic = (p: Patch) => p.modules.some((m) => m.type !== 'clock' && m.type !== 'output' && !inMasterRack(m));
/** The part a module belongs to (drums, bass, lead, pad, sequencer), or null for effects, clocks and the rest. */
export const partOf = (t: ModuleType): ModuleType | null => (SOURCE_SET.has(t) ? t : PART_OF[t] ?? null);

/** Drop every source except `keep` and the effects that no longer receive anything. */
function soloPatch(p: Patch, keep: ModuleType): Patch {
  const alive = new Set(p.modules.filter((m) => partOf(m.type) === null || partOf(m.type) === keep).map((m) => m.id));
  const fed = new Set(p.modules.filter((m) => partOf(m.type) === keep || m.type === 'clock' || m.type === 'lfo' || m.type === 'output' || m.rack === 'master').map((m) => m.id));
  for (let changed = true; changed; ) {
    changed = false;
    for (const c of p.cables) {
      if (fed.has(c.from.module) && !fed.has(c.to.module)) {
        fed.add(c.to.module);
        changed = true;
      }
    }
  }
  const keepIds = new Set([...alive].filter((id) => fed.has(id)));
  return {
    ...p,
    modules: p.modules.filter((m) => keepIds.has(m.id)),
    cables: p.cables.filter((c) => keepIds.has(c.from.module) && keepIds.has(c.to.module)),
    song: pruneSong(p.song, keepIds),
  };
}

/** Part buttons: REPLACE re-rolls the part, ADD layers a second one, SOLO keeps only this part. Locked modules are never re-rolled. */
export function rollPart(type: ModuleType, mode: PartMode, rack: RackView = currentRack()) {
  const beside = besideOf(rack);
  store.updatePatch((whole) => inRack(whole, rack, (p) => {
    const rng = new Rng();
    let base = mode === 'solo' ? soloPatch(p, type) : p;
    const existing = base.modules.filter((m) => partOf(m.type) === type);
    if (existing.length === 0) return addPartSetup(base, type, rng, beside, hasMusic(whole));
    if (mode === 'add') {
      // a second copy of the part's main module; a part played the modular way (no module of that type) gets a new standard one
      const own = existing.filter((m) => m.type === type);
      if (own.length === 0) return addPartSetup(base, type, rng, beside, hasMusic(whole));
      const src = own[own.length - 1];
      const copy = randomizeOne({ ...src, id: newId(type), ...freeSpot(base.modules, src.type, src.x, src.y, src.rack), locked: false }, base, rng);
      const desk = canLead(src) ? deskOf(base, src) : undefined;
      const extra = base.cables
        .filter((c) => c.from.module === src.id || c.to.module === src.id)
        .filter((c) => c.to.port !== 'note' && c.to.port !== 'trig' && !(desk && c.from.module === src.id))
        .map((c) => ({ ...c, id: newId('c'), from: c.from.module === src.id ? { ...c.from, module: copy.id } : c.from, to: c.to.module === src.id ? { ...c.to, module: copy.id } : c.to }));
      // (beside a part of several modules the second one goes its own way, past the first one's mixer)
      if (desk) extra.push(...base.cables.filter((c) => c.from.module === desk.id).map((c) => ({ ...c, id: newId('c'), from: { module: copy.id, port: 'out' } })));
      return { ...base, modules: [...base.modules, copy], cables: [...base.cables, ...extra] };
    }
    const g = characterOf(base, getGenre(base.genre));
    let next: Patch = { ...base, modules: base.modules.map((m) => (partOf(m.type) === type && !canLead(m) ? randomizeOne(m, base, rng) : m)) };
    // a bass or a lead may come back with other modules
    for (const m of existing) if (canLead(m)) next = rerollPart(next, m.id, g, rng, (x) => randomizeOne(x, { ...next, cables: [] }, rng));
    return next;
  }));
  if (mode === 'solo') requestFit(); // (else the view stays where the user has it; one that shows the whole rack goes on doing so)
}

/** Buttons for a single voice (kick, hat, atmos...): REPLACE re-rolls it, ADD puts another one in, SOLO keeps only it and what it hangs on. */
export function rollVoice(voice: VoicePart, mode: PartMode, rack: RackView = currentRack()) {
  store.updatePatch((whole) => inRack(whole, rack, (p) => {
    const rng = new Rng();
    const base = mode === 'solo' ? soloVoice(p, voice) : p;
    const own = base.modules.filter((m) => voiceOf(m.type) === voice);
    if (own.length === 0 || mode === 'add') return finish(addVoice(base, voice, rng), base, getGenre(base.genre), rng, false);
    const again = new Set([...own, ...rhythmsOf(base, own)].map((m) => m.id));
    return { ...base, modules: base.modules.map((m) => (again.has(m.id) ? randomizeOne(m, base, rng) : m)) };
  }));
  if (mode === 'solo') requestFit();
}

const toggleIn = (list: string[], id: string) => (list.includes(id) ? list.filter((x) => x !== id) : [...list, id]);

/** Mixer: switch a track off / on. */
export function toggleTrackOff(id: string) {
  store.updatePatch((p) => ({ ...p, mixer: mixerWith(p.mixer, { off: toggleIn(p.mixer?.off ?? [], id) }) }));
}

/** Mixer: solo a track. A plain click switches the solo to this track; `add` (Ctrl+click) solos several. */
export function toggleTrackSolo(id: string, add = false) {
  store.updatePatch((p) => {
    const cur = p.mixer?.solo ?? [];
    const solo = add ? toggleIn(cur, id) : cur.length === 1 && cur[0] === id ? [] : [id];
    return { ...p, mixer: mixerWith(p.mixer, { solo }) };
  });
}

/** Right-click "Randomize knobs only": new knob values, pattern and cables stay. */
export function randomizeKnobs(id: string) {
  store.updatePatch((p) => ({ ...p, modules: p.modules.map((m) => (m.id === id && !m.locked ? nudgeKnobs(m, p, 1, new Rng()) : m)) }));
}

/** Right-click "Pull out all cables". */
export function unplugModule(id: string) {
  store.updatePatch((p) => ({ ...p, cables: p.cables.filter((c) => c.from.module !== id && c.to.module !== id) }));
}

/** CLEAR: an empty rack (the output stays). One undo step. */
export function clearRack() {
  store.updatePatch((whole) =>
    inRack(whole, currentRack(), (p) => {
      const keep = p.modules.filter((m) => m.type === 'output');
      return { ...p, modules: keep, cables: [] };
    }),
  );
  store.set({ selected: null });
}

/** Store a new variation of a module without placing it in Arrange (it shows in the Mixer strip). */
export function addVariant(id: string, amount: VariationAmount = 'medium') {
  store.updatePatch((p) => ({
    ...p,
    modules: p.modules.map((m) => (m.id === id ? { ...m, variants: [...(m.variants ?? []), makeVariant(m, p, amount, `Var ${(m.variants?.length ?? 0) + 1}`)] } : m)),
  }));
}

export function removeVariant(id: string, variantId: string) {
  store.updatePatch((p) => ({ ...p, modules: p.modules.map((m) => (m.id === id ? { ...m, variants: (m.variants ?? []).filter((v) => v.id !== variantId) } : m)) }));
}

export function undo() {
  store.undo();
}

export function redo() {
  store.redo();
}

export function toggleLock(id: string) {
  mapModule(id, (m) => ({ ...m, locked: !m.locked }));
}

export function randomizeModule(id: string) {
  mapModule(id, (m, p) => randomizeOne(m, p, new Rng()));
}

export function newPattern(id: string) {
  mapModule(id, (m, p) => (m.locked ? m : { ...m, pattern: regeneratePattern(m, new Rng(), tonalOf(p)) }));
}

export function toggleDrumStep(id: string, lane: DrumLane, step: number) {
  mapModule(id, (m) => {
    if (m.pattern?.kind !== 'drums') return m;
    const l = m.pattern.lanes[lane];
    const on = l.w[step] > 0;
    const w = [...l.w];
    const v = [...l.v];
    w[step] = on ? 0 : 1;
    v[step] = on ? v[step] : 0.85;
    return { ...m, pattern: { ...m.pattern, lanes: { ...m.pattern.lanes, [lane]: { w, v } } } };
  });
}

export function toggleNoteStep(id: string, step: number) {
  mapModule(id, (m) => {
    if (m.pattern?.kind !== 'notes') return m;
    const steps = m.pattern.steps.map((s, i) => (i === step ? { ...s, w: s.w > 0 ? 0 : 1 } : s));
    return { ...m, pattern: { ...m.pattern, steps } };
  });
}

/** Edit one step of a note pattern (the Acid Seq grid): note, octave, accent, slide or on / rest. */
export function setNoteStep(id: string, step: number, part: { deg?: number; oct?: number; acc?: boolean; slide?: boolean; w?: number; tie?: boolean; rat?: number }) {
  mapModule(id, (m) => {
    if (m.pattern?.kind !== 'notes' || step < 0) return m;
    // (Quad Seq: the first change in a second bar writes the second bars out; till then they repeat the first)
    const all = m.type === 'multiseq' && step >= 64 && step < 128 && m.pattern.steps.length === 64 ? [...m.pattern.steps, ...m.pattern.steps] : m.pattern.steps;
    if (step >= all.length) return m;
    const steps = all.map((s, i) => (i === step ? { ...s, ...part } : s));
    return { ...m, pattern: { ...m.pattern, length: Math.max(m.pattern.length, all.length > 64 ? all.length : 0), steps } };
  });
}

/** Connect two ports; normalizes direction and validates signal types. Returns false if invalid. */
export function connect(a: PortRef & { dir: 'in' | 'out' }, b: PortRef & { dir: 'in' | 'out' }): boolean {
  if (a.dir === b.dir || a.module === b.module) return false;
  const [from, to] = a.dir === 'out' ? [a, b] : [b, a];
  const p = store.get().patch;
  const fm = p.modules.find((m) => m.id === from.module);
  const tm = p.modules.find((m) => m.id === to.module);
  if (!fm || !tm) return false;
  const fo = portDef(fm.type, from.port, 'out');
  const ti = portDef(tm.type, to.port, 'in');
  if (!fo || !ti || fo.type !== ti.type) return false;
  const cable = { id: newId('c'), from: { module: from.module, port: from.port }, to: { module: to.module, port: to.port } };
  if (p.cables.some((c) => cableKey(c) === cableKey(cable))) return false;
  store.updatePatch((q) => ({ ...q, cables: [...q.cables, cable] }));
  return true;
}

export function disconnect(cableId: string) {
  store.updatePatch((p) => ({ ...p, cables: p.cables.filter((c) => c.id !== cableId) }));
}

/** Switch the rack panel between the track rack and the master chain. */
export function showRack(v: RackView) {
  setRackView(v);
  requestFit();
}


/** A new empty rack (its own Output) as another tab, shown right away. One undo step. */
export function addRack(): string {
  const id = newId('rack');
  store.updatePatch((p) => {
    const taken = rackIds(p).map((r) => rackName(p, r));
    let n = (p.racks?.length ?? 0) + 2;
    while (taken.includes(`Rack ${n}`)) n++;
    const rack: Rack = { id, name: `Rack ${n}` };
    return { ...p, racks: [...(p.racks ?? []), rack], modules: [...p.modules, { ...createModule('output', 1420, 300), rack: id }] };
  });
  store.set({ selected: null });
  showRack(id);
  return id;
}

export function renameRack(id: string, name: string) {
  const n = name.trim().slice(0, 40);
  if (!n) return;
  store.updatePatch((p) => (id === 'main' ? { ...p, firstRack: n } : { ...p, racks: p.racks?.map((r) => (r.id === id ? { ...r, name: n } : r)) }), { coalesce: `rack-name-${id}` });
}

/** Copy a rack with all its modules and cables as a new tab. */
export function duplicateRack(id: RackView) {
  if (id === 'master') return;
  const newRack = newId('rack');
  store.updatePatch((p) => {
    const src = p.modules.filter((m) => rackOf(m) === id);
    const map = new Map(src.map((m) => [m.id, newId(m.type)]));
    const modules = src.map((m) => ({ ...m, id: map.get(m.id)!, rack: newRack, locked: false, params: { ...m.params } }));
    const cables = p.cables.filter((c) => map.has(c.from.module) && map.has(c.to.module)).map((c) => ({ id: newId('c'), from: { ...c.from, module: map.get(c.from.module)! }, to: { ...c.to, module: map.get(c.to.module)! } }));
    return { ...p, racks: [...(p.racks ?? []), { id: newRack, name: `${rackName(p, id)} copy` }], mixer: copyChannels(p.mixer, new Map([...map, [`rack:${id}`, `rack:${newRack}`]])), modules: [...p.modules, ...modules], cables: [...p.cables, ...cables] };
  });
  showRack(newRack);
}

/** Delete a rack with everything in it (the first rack can't be deleted; use CLEAR). One undo step. */
export function removeRack(id: string) {
  store.updatePatch((p) => {
    if (!p.racks?.some((r) => r.id === id)) return p;
    const gone = new Set(p.modules.filter((m) => m.rack === id).map((m) => m.id));
    const modules = p.modules.filter((m) => !gone.has(m.id));
    const key = `rack:${id}`;
    const left = (x: string) => x !== key && !gone.has(x);
    // (the last rack has no strip of its own on screen: its settings go too)
    const last = p.racks.length === 1;
    const lanes = p.song.automation?.filter((l) => l.module !== STRIP + key && !(last && l.module === `${STRIP}rack:main`));
    const withoutRack = (song: Song): Song => (lanes ? { ...song, automation: lanes } : song);
    const mixer = p.mixer && keepChannels(mixerWith(p.mixer, { off: p.mixer.off.filter(left), solo: p.mixer.solo.filter(left) }), (x) => left(x) && !(last && x === 'rack:main'));
    return { ...p, racks: p.racks.filter((r) => r.id !== id), modules, cables: p.cables.filter((c) => !gone.has(c.from.module) && !gone.has(c.to.module)), song: pruneSong(withoutRack(p.song), new Set(modules.map((m) => m.id))), mixer, notes: p.notes?.filter((n) => n.rack !== id) };
  });
  if (getRackView() === id) showRack('main');
}

/** Open the master chain, creating MASTER IN -> MASTER OUT on first use (one undo step). */
export function openMasterChain() {
  if (!store.get().patch.modules.some((m) => m.type === 'masterin')) {
    const a = { ...createModule('masterin', 120, 220), rack: 'master' as const };
    const b = { ...createModule('masterout', 720, 220), rack: 'master' as const };
    store.updatePatch((p) => ({
      ...p,
      modules: [...p.modules, a, b],
      cables: [...p.cables, { id: newId('c'), from: { module: a.id, port: 'out' }, to: { module: b.id, port: 'in' } }],
    }));
  }
  showRack('master');
}

/** Remove the master chain: its modules and cables go, the mix goes straight to the output again (one undo step). */
export function closeMasterChain() {
  store.updatePatch((p) => {
    const gone = new Set(p.modules.filter((m) => m.rack === 'master').map((m) => m.id));
    return { ...p, modules: p.modules.filter((m) => !gone.has(m.id)), cables: p.cables.filter((c) => !gone.has(c.from.module) && !gone.has(c.to.module)) };
  });
  showRack('main');
}

export function requestFit() {
  store.set({ fitTick: store.get().fitTick + 1 });
}

const respectsHarmonyLock = (p: Patch) => (getSettings().randomizeRespectsHarmonyLock ? p.harmony.locked : false);

/** The rack a Random press makes from `whole` with this seed (none = a fresh one), its levels set by the auto-mix when there is one. */
function rolled(whole: Patch, genre: string | undefined, seed?: number, gains?: MixGains): Patch {
  let made: Song | undefined;
  const next = inRack(whole, currentRack(), (p) => {
    const rack = buildSetup(p, genre ?? p.genre, new Rng(seed), [], respectsHarmonyLock(whole), whoseTurn(whole, genre ?? whole.genre)?.is);
    const r = gains ? applyMix(rack, gains) : rack;
    made = r.song;
    return r;
  });
  // the generated arrangement replaces an empty or generated song; one the user made is kept (and remapped)
  if (made && (whole.song.auto || !whole.song.parts.length)) return { ...next, song: made.parts.length ? { ...made, auto: true } : { enabled: false, parts: [] } };
  return { ...next, song: remapSongIds(whole.song, whole.modules, next.modules) };
}

// Auditions: the app renders a few seeds for the next Random press of each style and keeps the best sounding one
// (setNextRoll). A seed only holds while everything the generator starts from is the same: that is what the key says.
interface NextRoll {
  key: string;
  seed?: number;
  /** what the auto-mix does to that take's levels */
  gains?: MixGains;
  /** all its candidates were heard */
  done: boolean;
}
const nextRolls = new Map<string, NextRoll>();
const turns = new Map<string, number>(); // presses per style: a take is used once
// Krautrock, drum & bass: all takes made for one press are the same character. (Heard against each other, the slow and the wooden one never win.)
const whose = new Map<string, number>();
const latest = new Map<string, string>(); // the character of the last press
/** The character of the next press: what goes on playing says it, else the user's choice in the settings, else it is drawn, and never the one of the press before. `is`: as
 *  buildSetup takes it. */
function whoseTurn(p: Patch, genre: string): { id: string; is: Turn } | undefined {
  const g = getGenre(genre);
  if (!hasCharacters(g)) return undefined;
  const beside = characterBeside(p, g, currentRack());
  if (beside) return { id: beside, is: beside };
  const chosen = getSettings().kinds[genre];
  if (charactersOf(g).some((c) => c.id === chosen)) return { id: chosen, is: { pick: chosen } };
  if (!whose.has(genre)) whose.set(genre, Math.random());
  const pool = charactersFor(g, respectsHarmonyLock(p) ? p.scale : undefined);
  let at = Math.floor(whose.get(genre)! * pool.length);
  if (pool[at].id === latest.get(genre)) at = (at + 1) % pool.length;
  return { id: pool[at].id, is: (at + 0.5) / pool.length };
}
/** The next press gets another character: at least one place further in krautrock's row of six (whoseTurn sees to the shorter ones), and not all the way round. */
const nextTurn = (genre: string) => whose.has(genre) && whose.set(genre, (whose.get(genre)! + 1 / 6 + (Math.random() * 4) / 6) % 1);

/** What the next Random of this style depends on ('' = nothing to audition: the free-form styles have no rules to judge by). */
export function auditionKey(genre?: string): string {
  const p = store.get().patch;
  const g = genre ?? p.genre;
  if (getGenre(g).free) return '';
  const rack = currentRack();
  const kept = p.modules.filter((m) => rackOf(m) === rack && m.locked);
  const ids = new Set(kept.map((m) => m.id));
  const cables = p.cables.filter((c) => ids.has(c.from.module) && ids.has(c.to.module));
  return JSON.stringify([g, g === p.genre ? p.bpm : 0, rack, kept, cables, respectsHarmonyLock(p) ? [p.key, p.scale, p.harmony] : 0, p.master, ...(hasCharacters(getGenre(g)) ? [whoseTurn(p, g)!.is] : [])]);
}

/** The style to audition next: the one about to be pressed, the current one, then the others. null = all are ready. */
export function nextAudition(expected?: string): { genre: string; key: string; urgent: boolean; turn: number } | null {
  const now = store.get().patch.genre;
  const order = [expected, now, ...GENRES.map((g) => g.id)].filter((g, i, all): g is string => !!g && all.indexOf(g) === i && GENRES.some((x) => x.id === g));
  for (const genre of order) {
    const key = auditionKey(genre);
    const have = nextRolls.get(genre);
    if (key && !(have?.key === key && have.done)) return { genre, key, urgent: genre === expected || genre === now, turn: turns.get(genre) ?? 0 };
  }
  return null;
}

/** The rack that seed would give, on its own and with every part playing. */
export function auditionPatch(seed: number, genre?: string, gains?: MixGains): Patch {
  const p = rolled(store.get().patch, genre, seed, gains);
  const rack = currentRack();
  const modules = p.modules.filter((m) => rackOf(m) === rack);
  const ids = new Set(modules.map((m) => m.id));
  return { ...p, modules, cables: p.cables.filter((c) => ids.has(c.from.module) && ids.has(c.to.module)), mixer: undefined, song: { enabled: false, parts: [] } };
}

const genreOfKey = (key: string): string => String((JSON.parse(key) as unknown[])[0]);

/** The auto-mix: the rack of that seed, and how to hear its roles one by one. */
export function auditionStems(seed: number, genre?: string) {
  const patch = auditionPatch(seed, genre);
  return { patch, stems: mixStems(patch) };
}

/** The gains for a take of that style whose roles measured like this. */
export const mixBalance = (levels: StemLevel[], genre?: string): MixGains => balance(levels, getGenre(genre ?? store.get().patch.genre));
/** The same, corrected after the whole take was heard with them. */
export const mixTrim = (gains: MixGains, lufs: number, levels: StemLevel[] = []): MixGains => trim(gains, lufs, levels.some((l) => l.locked));

/** The best seed so far for the style this key belongs to (and the gains of its auto-mix). */
export function setNextRoll(key: string, seed: number, gains?: MixGains) {
  if (key) nextRolls.set(genreOfKey(key), { key, seed, done: false, ...(gains ? { gains } : {}) });
}

/** Every candidate for this key was heard. */
export function auditionDone(key: string) {
  if (!key) return;
  const genre = genreOfKey(key);
  const have = nextRolls.get(genre);
  nextRolls.set(genre, { ...(have?.key === key ? have : {}), key, done: true });
}

export function randomizeAll(genre?: string) {
  const id = genre ?? store.get().patch.genre;
  const ready = nextRolls.get(id);
  const take = ready && ready.key === auditionKey(genre) ? ready : undefined;
  const who = whoseTurn(store.get().patch, id);
  nextRolls.delete(id);
  turns.set(id, (turns.get(id) ?? 0) + 1);
  store.updatePatch((whole) => rolled(whole, genre, take?.seed, take?.gains));
  if (who) latest.set(id, who.id);
  nextTurn(id);
  requestFit();
}

/** Add a single source part to the current patch, properly generated and wired. */
export function addPart(type: ModuleType) {
  const beside = besideOf(currentRack());
  store.updatePatch((whole) => inRack(whole, currentRack(), (p) => addPartSetup(p, type, new Rng(), beside, hasMusic(whole))));
}

const FACTORY_SEEDS: Record<string, number> = { minimal: 11, detroit: 23, melodic: 37, industrial: 41, acid: 53, deephouse: 67, proghouse: 71, trance: 83, ambient: 97, synthpop: 101, electro: 113, motorik: 127, italo: 131, minimalwave: 139, dnb: 151, ukg: 157, ebm: 163, bigbeat: 167, krautrock: 173, dub: 179, berlin: 181, chaos: 191, any: 193, modular: 197 };

/** The factory machine of a genre (deterministic). */
export const factoryPatch = (genre: string): Patch => factoryPreset(createEmptyPatch(), genre, FACTORY_SEEDS[genre] ?? 1);

export function loadFactoryPreset(genre: string) {
  store.replacePatch({ ...factoryPatch(genre), view: store.get().patch.view }, { selected: null });
  requestFit();
}

export function regenerateHarmony() {
  store.updatePatch((p) => {
    if (p.harmony.locked) return p;
    const g = getGenre(p.genre);
    const rng = new Rng();
    // (krautrock: chords from the whole style, since some characters have only one pair; how long each lasts stays the character's)
    return { ...p, harmony: { ...p.harmony, progression: generateProgression(rng, g.progressions), barsPerChord: rng.pick(characterOf(p, g).barsPerChord) } };
  });
}

/** Step one chord of the progression up/down the scale (wraps within 0..6). */
export function stepChord(index: number, delta: number) {
  store.updatePatch((p) => {
    if (p.harmony.locked) return p;
    const progression = p.harmony.progression.map((d, i) => (i === index ? (((d + delta) % 7) + 7) % 7 : d));
    return { ...p, harmony: { ...p.harmony, progression } };
  });
}

/** Cycle how many bars each chord lasts: 1 → 2 → 4 → 8. */
export function cycleBarsPerChord() {
  const order = [1, 2, 4, 8];
  store.updatePatch((p) => {
    if (p.harmony.locked) return p;
    const next = order[(order.indexOf(p.harmony.barsPerChord) + 1) % order.length];
    return { ...p, harmony: { ...p.harmony, barsPerChord: next } };
  });
}

export function toggleHarmonyLock() {
  store.updatePatch((p) => ({ ...p, harmony: { ...p.harmony, locked: !p.harmony.locked } }));
}

export function loadPatch(p: Patch) {
  const modules = overlapping(p.modules) ? tidy(p.modules, p.cables) : p.modules; // (racks saved with the older, smaller panels)
  p = { ...p, modules };
  store.replacePatch(p, { selected: null });
  requestFit();
}

export function newPatch() {
  store.replacePatch({ ...createEmptyPatch(), genre: getSettings().startupGenre, view: store.get().patch.view }, { selected: null });
}
