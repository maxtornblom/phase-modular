// The last pass over a generated rack: what a producer does to a finished pattern before anybody hears it.
//  - shape: kicks that hit and stop (the bass gets the room behind them), brighter hats, a drum compressor that adds
//    weight next to the dry hits instead of flattening them;
//  - spread: every part but kick, bass and the main hats has its own place between left and right;
//  - pump: held parts step back on each beat in the styles that breathe that way;
//  - room: one short reverb behind the dry parts, each sent to it by its own amount (a mixer as the send desk);
//  - stir: the slow filter sweeps on tune and chords swing further;
//  - setLevels: the starting balance per role; the app's auto-mix (mixdown.ts) corrects it for the take it has heard;
//  - slim: a rack that came out too large loses its least important layers (slim.ts);
//  - openUp: the hats and the tune get brighter through the song's sections;
//  - rides: the filter of the bass line and the echo, played by hand (movement.ts).
// Draws from its own forked Rngs only. Locked modules, the parts already there and a master the user changed stay as they are.
import type { Genre } from '../genres';
import { alongside } from '../parts';
import { createEmptyPatch, createModule, newId } from '../patch';
import type { Rng } from '../rng';
import type { AutoLane, Cable, MasterState, ModuleState, ModuleType, Patch } from '../types';
import { moves, rides, sweepChords } from './movement';
import { MOST_MODULES, slim } from './slim';
import { fader, mixKnobs, roleOffset, turnKnobs, type MixRole } from './mixdown';

const HARD = ['industrial', 'berlin', 'ebm', 'chaos', 'bigbeat', 'hardstyle', 'hardtechno', 'hardgroove'];
const SOFT = ['dub', 'ambient', 'deephouse', 'krautrock', 'dubtechno'];
/** Styles whose kick marks every beat: a clocked duck lands with it. */
const FOUR = ['minimal', 'detroit', 'melodic', 'industrial', 'acid', 'deephouse', 'proghouse', 'trance', 'italo', 'berlin', 'hardstyle', 'hardtechno', 'techhouse', 'hardgroove', 'house', 'nudisco'];

type P = ModuleState['params'];
const r2 = (n: number) => Math.round(n * 100) / 100;
const r3 = (n: number) => Math.round(n * 1000) / 1000;
const clamp = (v: number, a: number, b: number) => Math.min(b, Math.max(a, v));
const val = (m: ModuleState, k: string, d: number) => (typeof m.params[k] === 'number' ? (m.params[k] as number) : d);
const family = (g: Genre) => g.family ?? g.id;

// ---------- sound ----------

function shape(m: ModuleState, fam: string): P | null {
  const hard = HARD.includes(fam);
  const len = 0.92;
  const [lo, hi] = hard ? [0.32, 0.75] : fam === 'ambient' ? [0.3, 0.9] : [0.32, 0.7];
  const dirt = hard ? 0.55 : 0.35;
  const short = (k: string, d: number) => r3(clamp(val(m, k, d) * len, lo, hi));
  // (some styles keep the kick as long as the style itself says)
  const kick = (k: string, d: number) => (['techhouse', 'hardgroove', 'house', 'psytrance', 'dubtechno', 'dubstep', 'nudisco', 'triphop', 'krautrock'].includes(fam) ? val(m, k, d) : short(k, d));
  const air = ['dub', 'ambient', 'dnb', 'ukg', 'dubtechno', 'dubstep', 'triphop', 'krautrock'].includes(fam) ? 0 : SOFT.includes(fam) ? 0.12 : 0.2;
  const bright = (k: string) => r3(Math.min(0.9, val(m, k, 0.5) + air));
  switch (m.type) {
    case 'drums': return { kickDecay: kick('kickDecay', 0.45), kickDrive: r3(val(m, 'kickDrive', 0.2) * dirt), hatTone: bright('hatTone'), hatDecay: r3(Math.min(0.7, val(m, 'hatDecay', 0.3) * 1.2)) };
    case 'kick': return { decay: kick('decay', 0.45), drive: r3(val(m, 'drive', 0.2) * dirt) };
    case 'deepkick': return { decay: kick('decay', 0.6), drive: r3(val(m, 'drive', 0.2) * dirt) };
    case 'hardkick': return fam === 'hardstyle' || fam === 'hardtechno' ? null : { decay: kick('decay', 0.6), dist: r3(val(m, 'dist', 0.4) * dirt), clip: r3(val(m, 'clip', 0.3) * dirt) };
    case 'hat':
    case 'metal': return { tone: bright('tone'), decay: r3(Math.min(0.75, val(m, 'decay', 0.3) * 1.25)) };
    case 'bass': return m.params.style === 'acid' || m.params.octave === 0 ? null : { sub: r3(Math.min(0.95, val(m, 'sub', 0.6) + 0.18)) };
    // slow enough to let the hit through, and mixed under it
    case 'compressor': return { threshold: r2(clamp(val(m, 'threshold', -18) + 2, -24, -10)), ratio: r2(clamp(val(m, 'ratio', 4) * 0.7, 1.5, 4)), attack: r3(clamp(val(m, 'attack', 0.01) * 2, 0.012, 0.05)), makeup: r2(clamp(val(m, 'makeup', 4) * 0.5, 1, 3)), cmix: hard ? 0.5 : 0.35 };
    default: return null;
  }
}

/** Pan ranges for the parts that had none yet or sat close to the middle. */
const PLACE: Partial<Record<ModuleType, [number, number]>> = {
  lead: [0.15, 0.35], pad: [0.08, 0.22], vco: [0.15, 0.35], aclap: [0.04, 0.12], asnare: [0.04, 0.1], drone: [0.1, 0.25],
};

function spread(modules: ModuleState[], fresh: (m: ModuleState) => boolean, rng: Rng): ModuleState[] {
  let side = rng.chance(0.5) ? 1 : -1;
  return modules.map((m) => {
    const at = PLACE[m.type];
    if (!at || !fresh(m)) return m;
    side = -side;
    return { ...m, params: { ...m.params, pan: r2(side * rng.range(at[0], at[1])) } };
  });
}

/** The slow LFOs on the filters of the tune and the chords reach further: the brightness of the mix moves with them. (A wobble inside a
 *  part is a sound of its own.) */
function stir(p: Patch, fresh: (m: ModuleState) => boolean): Patch {
  const along = alongside(p);
  const swept = new Set(p.cables.filter((c) => c.to.port === 'cut' && !along.has(c.to.module) && ['lead', 'pad', 'lowpass', 'drone'].includes(p.modules.find((m) => m.id === c.to.module)?.type ?? '')).map((c) => c.from.module));
  return { ...p, modules: p.modules.map((m) => (m.type === 'lfo' && swept.has(m.id) && fresh(m) ? { ...m, params: { ...m.params, depth: r2(clamp(val(m, 'depth', 0.3) * 1.35, 0.3, 0.7)) } } : m)) };
}

// ---------- wiring ----------

const typeOf = (p: Patch, id: string) => p.modules.find((m) => m.id === id)?.type;
/** The cables that carry a source onward, without its sends (a VCA or a mixer beside the main way). */
function mainOuts(p: Patch, id: string): Cable[] {
  const outs = p.cables.filter((c) => c.from.module === id && c.from.port === 'out');
  return outs.length < 2 ? outs : outs.filter((c) => !['vca', 'mixer', 'mix8', 'mix16', 'stereomix'].includes(typeOf(p, c.to.module)!));
}

/** Sends of a distorted source leave after the distortion: its LEVEL is then the fader for all of it. */
function sendsAfterDrive(p: Patch, fresh: (m: ModuleState) => boolean): Patch {
  const move = new Map<string, string>();
  for (const m of p.modules) {
    if (!['bass', 'acid', 'lead'].includes(m.type) || !fresh(m)) continue;
    const outs = p.cables.filter((c) => c.from.module === m.id && c.from.port === 'out');
    const main = mainOuts(p, m.id);
    const drive = main.length === 1 ? p.modules.find((x) => x.id === main[0].to.module) : undefined;
    if (drive?.type === 'distortion' && fresh(drive)) for (const c of outs) if (c !== main[0]) move.set(c.id, drive.id);
  }
  return move.size ? { ...p, cables: p.cables.map((c) => (move.has(c.id) ? { ...c, from: { module: move.get(c.id)!, port: 'out' } } : c)) } : p;
}

/** Puts a new module into the one cable that carries `src` onward. */
function insertAfter(p: Patch, src: ModuleState, type: ModuleType, params: P): Patch {
  const outs = mainOuts(p, src.id);
  if (outs.length !== 1) return p;
  const fx = createModule(type, src.x + 330, src.y);
  const m: ModuleState = { ...fx, ...(src.rack ? { rack: src.rack } : {}), params: { ...fx.params, ...params } };
  const cable: Cable = { id: newId('c'), from: { module: src.id, port: 'out' }, to: { module: m.id, port: 'in' } };
  return { ...p, modules: [...p.modules, m], cables: [...p.cables.map((c) => (c === outs[0] ? { ...c, from: { module: m.id, port: 'out' } } : c)), cable] };
}

/** Does this source already run through a module of that type? */
function runsThrough(p: Patch, id: string, type: ModuleType): boolean {
  const seen = new Set([id]);
  const todo = [id];
  while (todo.length) {
    const at = todo.pop()!;
    for (const c of p.cables) {
      if (c.from.module !== at || c.from.port !== 'out' || seen.has(c.to.module)) continue;
      const m = p.modules.find((x) => x.id === c.to.module);
      if (m?.type === type) return true;
      seen.add(c.to.module);
      todo.push(c.to.module);
    }
  }
  return false;
}

function pump(p: Patch, fam: string, fresh: (m: ModuleState) => boolean, rng: Rng): Patch {
  if (!FOUR.includes(fam)) return p;
  let q = p;
  for (const m of p.modules) {
    if (!fresh(m)) continue;
    const held = m.type === 'pad' ? (m.params.movement === 'stab' ? 0.35 : 0.85) : m.type === 'drone' ? 0.8 : m.type === 'bass' ? 0.5 : m.type === 'lead' && fam === 'hardstyle' ? 1 : 0;
    if (!held || !rng.chance(held) || runsThrough(q, m.id, 'duck')) continue;
    const deep = m.type === 'bass' ? rng.range(0.35, 0.6) : m.type === 'lead' ? rng.range(0.3, 0.45) : rng.range(0.5, 0.8);
    q = insertAfter(q, fader(q, m), 'duck', { depth: r2(deep), release: r2(rng.range(0.14, 0.28)), every: '1', shape: r2(rng.range(0.4, 0.7)) });
  }
  return q;
}

/** How much of each part goes to the room. */
const SEND: Partial<Record<ModuleType, [number, number]>> = {
  aclap: [0.45, 0.7], clap: [0.45, 0.7], asnare: [0.35, 0.55], snare: [0.35, 0.55], perc4: [0.4, 0.7], perc: [0.4, 0.7], fmdrum: [0.4, 0.65],
  metal: [0.15, 0.3], hat: [0.15, 0.3], drums: [0.3, 0.45], acid: [0.15, 0.3], lead: [0.25, 0.45], vco: [0.2, 0.35], pad: [0.3, 0.5],
};
const SEND_FIRST: ModuleType[] = ['aclap', 'clap', 'asnare', 'snare', 'drums', 'perc4', 'fmdrum', 'perc', 'lead', 'acid', 'metal', 'hat', 'pad'];

function room(p: Patch, fam: string, fresh: (m: ModuleState) => boolean, rng: Rng): Patch {
  const out = p.modules.find((m) => m.type === 'output' && m.rack !== 'master');
  if (!out) return p;
  const along = alongside(p);
  const dry = SEND_FIRST.flatMap((t) => p.modules.filter((m) => m.type === t && fresh(m) && !along.has(m.id) && !runsThrough(p, m.id, 'reverb'))).slice(0, 6);
  if (!dry.length) return p;
  const put = (type: ModuleType, x: number, params: P): ModuleState => {
    const m = createModule(type, x, 40);
    return { ...m, ...(out.rack ? { rack: out.rack } : {}), params: { ...m.params, ...params } };
  };
  const wide = fam === 'dub' || fam === 'ambient' || fam === 'dubtechno';
  const near = fam === 'krautrock' ? 0.45 : wide ? 1.25 : 1; // (krautrock is recorded close: only a trace of the room)
  const size = wide ? rng.range(2.4, 3.8) : HARD.includes(fam) ? rng.range(0.9, 1.8) : rng.range(0.8, 1.5);
  const desk = put('mixer', 620, { master: 0.8 });
  const verb = put('reverb', 960, { size: r2(size), damp: r2(rng.range(0.25, 0.5)), predelay: r3(rng.range(0.008, 0.025)), mix: 1, stereo: 'stereo' });
  const cable = (a: string, b: string, port: string): Cable => ({ id: newId('c'), from: { module: a, port: 'out' }, to: { module: b, port } });
  const modules = [...p.modules, desk, verb];
  const cables = [...p.cables];
  dry.forEach((m, i) => {
    const [a, b] = SEND[m.type]!;
    desk.params[`level${i + 1}`] = r2(rng.range(a, b) * near);
    let from = fader(p, m).id;
    if (m.type === 'drums') {
      // the whole machine in one cable: its kick stays out of the room
      const hp = put('highpass', 330, { cutoff: Math.round(rng.range(380, 520)), res: 0 });
      modules.push(hp);
      cables.push(cable(m.id, hp.id, 'in'));
      from = hp.id;
    }
    cables.push(cable(from, desk.id, `in${i + 1}`));
  });
  cables.push(cable(desk.id, verb.id, 'in'), cable(verb.id, out.id, 'in'));
  return { ...p, modules, cables };
}

// ---------- levels ----------

/** What the balance does to the level the generators gave a part, in dB. */
const CUT: Record<MixRole, number> = { kick: 0.5, snare: 3.5, hats: 9.5, perc: 2.5, bass: -8, lead: -0.5, pad: -5, atmos: -2, rumble: -2 };
/** Modules that come out louder or softer than the usual player of their role at the same knob. */
const TYPE_CUT: Partial<Record<ModuleType, number>> = { noise: 5, vco: -4, deepkick: 2, acid: -3.5 };
/** (a part's mixer already holds the level its parts were measured at) */
const typeCut = (m: ModuleState, role: MixRole) => (m.type === 'mixer' ? -CUT[role] : TYPE_CUT[m.type] ?? 0);
const cutOf = (role: MixRole, fam: string) => CUT[role] + 0.7 * roleOffset(role, fam);

/** Where the generators put the level of a part, on average: what a rack is compared with to see how loud it runs. */
const USUAL: Partial<Record<ModuleType, number>> = { kick: 0.9, hardkick: 1, deepkick: 1, bass: 0.76, acid: 0.76, lead: 0.45, pad: 0.34, distortion: 0.68, mixer: 0.8 };

/** How hot the parts that are already there run against the balance used here (1 = the same): racks from before it, or ones the user turned
 *  up, get new parts that match. */
function heatOf(p: Patch, old: (id: string) => boolean, fam: string): number {
  const found: number[] = [];
  for (const k of mixKnobs(p)) {
    const m = p.modules.find((x) => x.id === k.module)!;
    if (!old(m.id)) continue;
    const usual = k.param === 'kickLevel' ? 0.9 * 0.85 : USUAL[m.type];
    if (!usual || (k.param !== 'level' && k.param !== 'master' && k.param !== 'kickLevel')) continue;
    const level = val(m, k.param, 0) * (k.param === 'kickLevel' ? val(m, 'level', 0.85) : 1);
    if (level > 0) found.push(20 * Math.log10(level / usual) - cutOf(k.role, fam) - typeCut(m, k.role));
  }
  if (!found.length) return 0;
  found.sort((a, b) => a - b);
  return clamp(found[Math.floor(found.length / 2)], -9, 9);
}

function setLevels(p: Patch, fam: string, fresh: (m: ModuleState) => boolean, old: (id: string) => boolean): Patch {
  const heat = heatOf(p, old, fam);
  return turnKnobs(p, (k, m) => (fresh(m) ? cutOf(k.role, fam) + typeCut(m, k.role) + heat : 0));
}

/** A free-form rack has no roles to arrange: its sources only get their sound and level. */
export function finishFree(p: Patch, before: Patch, g: Genre, rng: Rng): Patch {
  const q = finish(p, { ...before, modules: before.modules.filter((m) => m.locked || m.rack === 'master' || m.type === 'output') }, g, rng, false);
  return { ...q, master: masterUntouched(before.master) ? { ...before.master, ...FREE_MASTER } : before.master };
}

/** The master of a generated rack: little glue, the peaks nearly full scale. */
export const FINISH_MASTER: Partial<MasterState> = { volume: 0.95, glue: 0.45, drive: 0.05 };
/** A free-form rack can be anything: it gets the room a rack without a mix needs. */
const FREE_MASTER: Partial<MasterState> = { volume: 0.8, glue: 0.2, drive: 0.1 };
/** Hardstyle is one loud block: the master holds it together and adds an edge of its own. */
const HARDSTYLE_MASTER: Partial<MasterState> = { volume: 0.95, glue: 0.8, drive: 0.35 };
/** Dub techno has few loud hits to carry it: a little more glue and level. */
const DUBTECHNO_MASTER: Partial<MasterState> = { volume: 0.97, glue: 0.65, drive: 0.15 };
/** Dubstep and trip hop are held together a little more, and warmer. */
const WARM_MASTER: Partial<MasterState> = { volume: 0.95, glue: 0.6, drive: 0.12 };
const same = (a: MasterState, b: Partial<MasterState>) => (Object.keys(b) as (keyof MasterState)[]).every((k) => a[k] === b[k]);
/** True for a master nobody has touched: the app's default, or what a Random press left there (now or in earlier versions). */
export function masterUntouched(m: MasterState): boolean {
  const d = createEmptyPatch().master;
  return same(m, d) || same(m, { ...d, ...FREE_MASTER }) || same(m, { ...d, ...FINISH_MASTER }) || same(m, { ...d, ...HARDSTYLE_MASTER }) || same(m, { ...d, ...DUBTECHNO_MASTER }) || same(m, { ...d, ...WARM_MASTER });
}
const finishedMaster = (m: MasterState, fam: string): MasterState => (masterUntouched(m) ? { ...m, ...(fam === 'hardstyle' ? HARDSTYLE_MASTER : fam === 'dubtechno' ? DUBTECHNO_MASTER : fam === 'dubstep' || fam === 'triphop' ? WARM_MASTER : FINISH_MASTER) } : m);

// ---------- the song ----------

/** Brightness that moves with the sections: hats and tune start veiled and are fully open when the band is. */
function openUp(p: Patch, fam: string, fresh: (m: ModuleState) => boolean, rng: Rng): Patch {
  const { parts } = p.song;
  if (!p.song.enabled || parts.length < 3 || fam === 'ambient') return p;
  const lanes: AutoLane[] = [];
  const taken = new Set((p.song.automation ?? []).map((l) => l.module + l.param));
  for (const m of p.modules) {
    const param = m.type === 'drums' ? 'hatTone' : m.type === 'metal' ? 'tone' : m.type === 'lead' ? 'cutoff' : '';
    if (!param || !fresh(m) || taken.has(m.id + param) || lanes.length >= 3) continue;
    const base = val(m, param, 0.5);
    const from = (dark: number) => (param === 'cutoff' ? Math.round(base * (1 - dark)) : r3(Math.max(0.05, base - dark * 0.6)));
    const points: AutoLane['points'] = [];
    let at = 0;
    for (const part of parts) {
      const full = /Full|Drop/.test(part.name);
      const dark = full ? rng.range(0.1, 0.25) : /Groove|Riddim/.test(part.name) ? rng.range(0.3, 0.45) : rng.range(0.15, 0.35);
      if (part.bars >= 2) points.push({ bar: at, v: from(dark) }, { bar: at + part.bars - 1 / 16, v: from(full ? 0 : dark * 0.4) });
      at += part.bars;
    }
    if (points.length) lanes.push({ id: newId('auto'), module: m.id, param, points });
  }
  return lanes.length ? { ...p, song: { ...p.song, automation: [...(p.song.automation ?? []), ...lanes] } } : p;
}

/** Knobs that belong to the balance of the mix, not to the sound of the module. */
const BALANCE_KNOBS: Partial<Record<ModuleType, string[]>> = {
  drums: ['level', 'kickLevel', 'snareLevel', 'clapLevel', 'hatLevel', 'ohhLevel', 'percLevel'],
  compressor: ['threshold', 'ratio', 'attack', 'release', 'makeup', 'cmix'],
  bitcrusher: ['bits'],
};

/** New random knob values for a module that is already in a mix: the sound changes, its place in the balance stays (within a decibel or so). */
export function settle(m: ModuleState, fresh: P, g: Genre, rng: Rng): P {
  const params: P = { ...fresh };
  // (a knob the dice left alone has been through this already)
  for (const [k, v] of Object.entries(shape({ ...m, params: fresh }, family(g)) ?? {})) if (fresh[k] !== m.params[k]) params[k] = v;
  for (const k of BALANCE_KNOBS[m.type] ?? ['level']) {
    const v = m.params[k];
    if (typeof v !== 'number') continue;
    params[k] = m.type === 'compressor' || m.type === 'bitcrusher' ? v : r3(clamp(v * rng.range(0.88, 1.13), 0, 1));
  }
  return params;
}

/**
 * Finishes the freshly generated modules of a rack. `before` is the patch the generator started from: what was in it and locked is kept as
 * it was. `whole`: a whole new rack (false = parts added to one: they get their sound and level, the rack around them no new effects).
 */
export function finish(p: Patch, before: Patch, g: Genre, rng: Rng, whole = true): Patch {
  const fam = family(g);
  const kept = new Set(before.modules.filter((m) => !whole || m.locked || m.rack === 'master' || m.type === 'output').map((m) => m.id));
  const fresh = (m: ModuleState) => !kept.has(m.id) && !m.locked && m.rack !== 'master';
  const shaped = p.modules.map((m) => {
    const params = fresh(m) ? shape(m, fam) : null;
    return params ? { ...m, params: { ...m.params, ...params } } : m;
  });
  let q: Patch = { ...p, modules: spread(shaped, fresh, rng.fork(0x5b4ead01)) };
  q = sendsAfterDrive(q, fresh);
  q = setLevels(q, fam, fresh, (id) => kept.has(id));
  if (!whole) return q;
  q = stir(q, fresh);
  q = pump(q, fam, fresh, rng.fork(0x90b9a3c5));
  q = room(q, fam, fresh, rng.fork(0x2007be11));
  // (hard groove's percussion voices and ride are the tune: something else makes room)
  const along = alongside(q);
  const spare = fam === 'hardgroove' ? (m: ModuleState) => fresh(m) && m.type !== 'perc4' && m.params.metalMode !== 'ride' : fam === 'dubstep' ? (m: ModuleState) => fresh(m) && !along.has(m.id) : fresh; // (nor is anything taken out of the wobble)
  q = slim(q, spare, MOST_MODULES, fam === 'hardstyle' || fam === 'hardtechno'); // (their ducks stay)
  q = openUp(q, fam, fresh, rng.fork(0x0be4a9c7));
  if (moves(g)) q = rides(q, fresh, rng.fork(0x51de5a1e));
  if (fam === 'nudisco') q = sweepChords(q, fresh, rng.fork(0xd15c0f17));
  return { ...q, master: finishedMaster(before.master, fam) };
}
