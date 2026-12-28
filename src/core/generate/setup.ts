// Builds a complete, wired, musically coherent setup for a genre while preserving locked modules.
import { addLayers, addTransitions, addMotion, addSong } from './evolve';
import { finish, finishFree } from './finish';
import { getGenre, type Genre } from '../genres';
import { SPECS } from '../moduleSpecs';
import { idFits } from '../strips';
import { tidy } from '../layout';
import { cableKey, createModule, estimateHeight, newId, unstack } from '../patch';
import { deskOf, dissolvePart } from '../parts';
import { Rng } from '../rng';
import type { Cable, ModuleState, ModuleType, NotePattern, Patch } from '../types';
import { generateProgression } from './melodic';
import { crowding, type Tonal } from './lines';
import { hardKick, hardTechnoKick, isHardstyle, isHardTechno, kickChain, kickTune } from './hardstyle';
import { bestOf, musicality } from './phrases';
import { generateAcidLine, randomizeModule, regeneratePattern } from './params';
import { addBreak, breaks } from './breaks';
import { asCharacter, characterOf, drawCharacter, isKept, isKraut } from './characters';
import { addRumble, kickPitch, wantsRumble } from './rumble';
import { dress, dressRack } from './sounds';

const COL = { ctl: 40, srcA: 250, srcB: 620, fx1: 960, fx2: 1190, out: 1420 };
const SRC_COL: Partial<Record<ModuleType, number>> = { drums: COL.srcA, lead: COL.srcA, bass: COL.srcB, pad: COL.srcB, sequencer: COL.ctl };
const SOURCES: ModuleType[] = ['drums', 'bass', 'lead', 'pad', 'sequencer'];

interface Rect {
  x: number;
  y: number;
  w: number;
  h: number;
}

class Builder {
  modules: ModuleState[];
  cables: Cable[];
  private occupied: Rect[];
  private cursors: Record<number, number> = {};

  constructor(
    keep: ModuleState[],
    keepCables: Cable[],
    private g: Genre,
    private rng: Rng,
  ) {
    this.modules = [...keep];
    this.cables = [...keepCables];
    this.occupied = keep.map((m) => ({ x: m.x, y: m.y, w: SPECS[m.type].width, h: estimateHeight(m.type) }));
  }

  /** Reuse a kept module of this type (locked) or create a fresh randomized one. */
  get(type: ModuleType, col: number): ModuleState {
    const existing = this.modules.find((m) => m.type === type && (m.locked || type === 'output'));
    if (existing) return existing;
    return this.fresh(type, col);
  }

  /** Always create a new randomized module, even when a locked one of this type exists. */
  fresh(type: ModuleType, col: number): ModuleState {
    const h = estimateHeight(type);
    const w = SPECS[type].width;
    let y = this.cursors[col] ?? 40;
    while (this.occupied.some((r) => col < r.x + r.w && col + w > r.x && y < r.y + r.h + 20 && y + h + 20 > r.y)) y += 30;
    this.cursors[col] = y + h + 24;
    this.occupied.push({ x: col, y, w, h });
    let m = randomizeModule(createModule(type, col, y), this.g, this.rng);
    if (this.g.free === 'any') m = { ...m, params: wildKnobs(m, this.rng) };
    this.modules.push(m);
    return m;
  }

  /** Is there already a path of cables from `a` to `b`? */
  reaches(a: string, b: string): boolean {
    const seen = new Set<string>();
    const stack = [a];
    while (stack.length) {
      const id = stack.pop()!;
      if (id === b) return true;
      if (seen.has(id)) continue;
      seen.add(id);
      for (const c of this.cables) if (c.from.module === id) stack.push(c.to.module);
    }
    return false;
  }

  hasOut(m: ModuleState, port: string): boolean {
    return this.cables.some((c) => c.from.module === m.id && c.from.port === port);
  }
  hasIn(m: ModuleState, port: string): boolean {
    return this.cables.some((c) => c.to.module === m.id && c.to.port === port);
  }

  connect(a: ModuleState, ap: string, b: ModuleState, bp: string) {
    const c: Cable = { id: newId('c'), from: { module: a.id, port: ap }, to: { module: b.id, port: bp } };
    if (this.cables.some((x) => cableKey(x) === cableKey(c))) return;
    this.cables.push(c);
  }

  /** Route a source through an effect chain to the output. Locked modules that already route out are respected. */
  chain(src: ModuleState, fx: ModuleState[], out: ModuleState) {
    if (src.locked && this.hasOut(src, 'out')) return;
    let cur = src;
    for (const f of fx) {
      this.connect(cur, 'out', f, 'in');
      if (f.locked && this.hasOut(f, 'out')) return;
      cur = f;
    }
    this.connect(cur, 'out', out, 'in');
  }
}

/** Where the chord stabs fall in a bar: never on a beat. */
const HOUSE_STABS = [[2, 6, 10, 14], [3, 6, 11, 14], [2, 7, 10], [3, 6, 10, 14], [2, 5, 10, 13], [3, 7, 10, 14]];

/** Nu disco: a hand on a guitar or a clavinet, on the beat and pushing over it. */
const DISCO_STABS = [[0, 3, 6, 11], [3, 6, 10, 14], [0, 3, 7, 10, 14], [2, 6, 7, 11, 14], [0, 6, 7, 14]];

/** Krautrock at its slowest: two or three short chords in a bar, stiff, with room for the wood blocks between them. */
const WOOD_STABS = [[0, 6], [0, 3, 10], [2, 8], [0, 7, 12], [4, 10], [0, 6, 11], [2, 5, 12]];

/** Writes the chord rhythm of house, nu disco and slow krautrock (a figure of one or two bars) or dub techno and dubstep (one stab every bar or two) into a Sequencer. */
function stabs(seq: ModuleState, pad: ModuleState, fam: string, rng: Rng): void {
  const dub = fam === 'dubtechno' || fam === 'dubstep';
  const figures = fam === 'nudisco' ? DISCO_STABS : fam === 'krautrock' ? WOOD_STABS : HOUSE_STABS;
  let hits: number[];
  let length = 16;
  if (dub) {
    length = rng.pick([16, 32, 32]);
    hits = [rng.pick([2, 3, 6, 10, 11, 14])];
  } else {
    const a = rng.pick(figures);
    length = rng.chance(0.5) ? 32 : 16;
    hits = length === 32 ? [...a, ...rng.pick(figures).map((s) => s + 16)] : a;
  }
  const steps = Array.from({ length }, (_, s) => ({ w: hits.includes(s) ? 1 : 0, deg: 0, oct: 0, len: dub ? 3 : 1, acc: false, slide: false }));
  seq.params = { ...seq.params, length: String(length), mode: 'melodic', rhythm: 'free', density: 1, prob: 0, evolve: 0, octave: Number(pad.params.octave), gate: dub ? 1.2 : 0.6 };
  seq.pattern = { kind: 'notes', length, steps };
}

/** 'any' style: move about a third of the knobs to a random spot in their full range (levels, resonance, drive and feedback stay musical). */
function wildKnobs(m: ModuleState, rng: Rng): ModuleState['params'] {
  const keep = new Set(['level', 'makeup', 'res', 'drive', 'feedback', 'threshold', 'ratio']);
  const params = { ...m.params };
  for (const d of SPECS[m.type].params) {
    if (d.omitDefault || d.kind !== 'knob' || d.min === undefined || d.max === undefined || keep.has(d.id) || !rng.chance(0.35)) continue; // (omitDefault: pan etc. stay out, the rng stream as before)
    let v = d.curve === 'exp' && d.min > 0 ? d.min * Math.pow(d.max / d.min, rng.next()) : rng.range(d.min, d.max);
    v = d.int ? Math.round(v) : Math.round(v * 1000) / 1000;
    params[d.id] = Math.min(d.max, Math.max(d.min, v));
  }
  return params;
}

const FREE_SOURCES: ModuleType[] = ['drums', 'bass', 'lead', 'pad', 'osc', 'noise', 'drone'];
const FREE_FX: ModuleType[] = ['reverb', 'delay', 'distortion', 'lowpass', 'highpass', 'compressor', 'bitcrusher', 'chorus', 'flanger', 'fold', 'eq', 'duck', 'tremolo', 'ringmod', 'transient'];
const FREE_CONTROL: ModuleType[] = ['lfo', 'sequencer'];
const WIRE_CHANCE: Record<string, number> = { audio: 1, clock: 1, mod: 0.8, note: 0.6 };

/**
 * Free-form rack for the 'any' and 'modular' styles: a random pile of modules wired at random.
 * Cables only run from earlier to later modules in a random order (and never close a loop), every source is clocked,
 * and every audio chain ends in the output.
 */
function buildFreeSetup(patch: Patch, g: Genre, rng: Rng, keepHarmony: boolean): Patch {
  const keep = patch.modules.filter((m) => m.locked || m.type === 'output' || m.rack === 'master');
  if (keep.every((m) => m.type === 'output' || m.rack === 'master')) keep.forEach((m, i) => { if (m.rack !== 'master') keep[i] = { ...m, x: COL.out, y: 300 }; });
  const keepIds = new Set(keep.map((m) => m.id));
  const keepCables = patch.cables.filter((c) => keepIds.has(c.from.module) && keepIds.has(c.to.module));
  const b = new Builder(keep, keepCables, g, rng);
  const out = b.get('output', COL.out);
  const lockedTypes = new Set(keep.filter((m) => m.locked).map((m) => m.type));
  const free = (list: ModuleType[]) => list.filter((t) => !lockedTypes.has(t));
  const sources = free(FREE_SOURCES);
  const effects = free(FREE_FX);
  const controls = free(FREE_CONTROL);

  // choose what to build
  const modular = g.free === 'modular';
  const total = modular ? rng.int(5, 10) : rng.int(6, 14);
  const picks: ModuleType[] = [];
  if (sources.length) {
    picks.push(rng.pick(sources));
    if (modular && rng.chance(0.6)) picks.push(rng.pick(sources));
  }
  while (picks.length < total) {
    const roll = rng.next();
    const pool = roll < 0.4 ? sources : roll < 0.85 ? effects : controls;
    if (pool.length) picks.push(rng.pick(pool));
  }
  const colFor = (t: ModuleType) => (FREE_SOURCES.includes(t) ? (rng.chance(0.5) ? COL.srcA : COL.srcB) : FREE_FX.includes(t) ? (rng.chance(0.5) ? COL.fx1 : COL.fx2) : COL.ctl);
  for (const t of picks) b.fresh(t, colFor(t));

  // every clocked module needs a clock
  const clocked = (m: ModuleState) => SPECS[m.type].ports.some((p) => p.dir === 'in' && p.type === 'clock');
  let clock = b.modules.find((m) => m.type === 'clock');
  if (!clock && (modular || b.modules.some(clocked))) clock = b.fresh('clock', COL.ctl);

  // random order, but with an audio source in front so every effect has something to listen to
  const order = b.modules.filter((m) => m.type !== 'output' && m.type !== 'clock' && m.rack !== 'master');
  for (let i = order.length - 1; i > 0; i--) {
    const j = rng.int(0, i);
    [order[i], order[j]] = [order[j], order[i]];
  }
  const first = order.findIndex((m) => SPECS[m.type].ports.some((p) => p.dir === 'out' && p.type === 'audio') && !SPECS[m.type].ports.some((p) => p.dir === 'in' && p.type === 'audio'));
  if (first > 0) [order[0], order[first]] = [order[first], order[0]];
  const clockList = b.modules.filter((m) => m.type === 'clock');

  order.forEach((m, i) => {
    const earlier = order.slice(0, i);
    for (const port of SPECS[m.type].ports) {
      if (port.dir !== 'in' || port.aux || b.hasIn(m, port.id)) continue;
      if (port.type !== 'clock' && !rng.chance(WIRE_CHANCE[port.type] ?? 0.5)) continue;
      const pool = port.type === 'clock' ? clockList : earlier;
      const cands: { m: ModuleState; port: string }[] = [];
      for (const o of pool) {
        if (o.id === m.id || b.reaches(m.id, o.id)) continue;
        for (const op of SPECS[o.type].ports) if (op.dir === 'out' && !op.aux && op.type === port.type) cands.push({ m: o, port: op.id });
      }
      if (!cands.length) continue;
      // prefer sources whose output is still free, so chains form instead of a fan-out
      const free = cands.filter((c) => !b.hasOut(c.m, c.port));
      const pick = rng.pick(free.length && rng.chance(0.75) ? free : cands);
      b.connect(pick.m, pick.port, m, port.id);
    }
  });

  // ensure all audio ends in the output: every audio-out module that cannot reach it gets patched in
  const audioOut = (m: ModuleState) => SPECS[m.type].ports.some((p) => p.dir === 'out' && p.type === 'audio');
  for (const m of order) if (audioOut(m) && !b.reaches(m.id, out.id)) b.connect(m, 'out', out, 'in');
  if (!b.cables.some((c) => c.to.module === out.id)) {
    const any = order.find(audioOut);
    if (any) b.connect(any, 'out', out, 'in');
  }

  const bpm = patch.bpm >= g.bpm[0] && patch.bpm <= g.bpm[1] && patch.genre === g.id ? patch.bpm : Math.round(rng.range(g.bpm[0], g.bpm[1]));
  return {
    ...patch,
    genre: g.id,
    bpm,
    swing: Math.round(rng.range(g.swing[0], g.swing[1]) * 100) / 100,
    groove: Math.round(rng.range(g.groove[0], g.groove[1]) * 100) / 100,
    key: keepHarmony ? patch.key : rng.int(0, 11),
    scale: keepHarmony ? patch.scale : rng.pick(g.scales),
    harmony: keepHarmony ? patch.harmony : { progression: generateProgression(rng, g.progressions), barsPerChord: rng.pick(g.barsPerChord), locked: patch.harmony.locked },
    modules: b.modules,
    cables: b.cables,
  };
}

/** Randomize the whole machine in the given genre. Locked modules and harmony survive untouched. (`turn`: see drawCharacter; or the name of the character.) */
export function buildSetup(patch: Patch, genreId: string, rng: Rng = new Rng(), forceParts: ModuleType[] = [], keepHarmony: boolean = patch.harmony.locked, turn?: number | string): Patch {
  const made = composeSetup(patch, genreId, rng, forceParts, keepHarmony, turn);
  // everything new goes into the rows of the rack; what was kept stays put
  const kept = new Set(patch.modules.filter((m) => m.locked && m.type !== 'output').map((m) => m.id));
  for (const m of made.modules) if (m.rack === 'master' || (forceParts.length && m.locked)) kept.add(m.id);
  return { ...made, modules: tidy(made.modules, made.cables, { fixed: kept }) };
}

/** A number of its own for every style, so the same seed does not write the same line in two of them. */
const saltOf = (id: string): number => [...id].reduce((h, c) => Math.imul(h ^ c.charCodeAt(0), 0x01000193) >>> 0, 0x811c9dc5);

/** The style a rack is made in. Krautrock is one of its characters: another one for a new rack, the same one where something of the old
 *  rack stays. A part that is added never changes the tempo. */
function styleFor(patch: Patch, genreId: string, rng: Rng, adding: boolean, keepHarmony: boolean, turn?: number | string): Genre {
  const g = getGenre(genreId);
  if (!isKraut(g)) return g;
  if (typeof turn === 'string') return asCharacter(patch, g, turn);
  const stays = patch.genre === g.id && patch.modules.some(isKept);
  const who = stays ? characterOf(patch, g) : drawCharacter(g, rng.fork(0xc4a2ac7e), keepHarmony ? patch.scale : undefined, turn);
  return adding ? { ...who, bpm: [patch.bpm, patch.bpm] } : who;
}

function composeSetup(patch: Patch, genreId: string, rng: Rng, forceParts: ModuleType[], keepHarmony: boolean, turn?: number | string): Patch {
  const salt = saltOf(genreId);
  const mixRng = rng.fork(0x5eed57e0); // (forked before the build draws anything: the rack itself comes out as before)
  const kitRng = rng.fork(0x6b17d5e9);
  const acidRng = rng.fork(0x0ac1d5e9);
  const motionRng = rng.fork(0x30710e5a);
  const songRng = rng.fork(0x5049aa11);
  const layerRng = rng.fork(0x1a7e45c3);
  const tuneRng = rng.fork(0x7c4e5a11 ^ salt);
  const finishRng = rng.fork(0x7f1a15e5);
  const soundRng = rng.fork(0x50bad0e5 ^ salt);
  const rumbleRng = rng.fork(0x2b0bb1e5 ^ salt);
  const breakRng = rng.fork(0x0b4eab17 ^ salt);
  const g = styleFor(patch, genreId, rng, forceParts.length > 0, keepHarmony, turn);
  const rack = buildRack(patch, g, rng, forceParts, keepHarmony);
  if (forceParts.length) return finish(dressRack(placeInStereo(g.free ? rack : fitLines(rack, tuneRng), mixRng), g, soundRng, false), patch, g, finishRng, false);
  const rumble = !g.free && wantsRumble(g, rumbleRng);
  const built = placeInStereo(splitAcid(splitKit(g.free ? rack : fitLines(rack, tuneRng), g, kitRng, rumble ? 0.5 : 1), acidRng), mixRng);
  if (g.free) return finishFree(built, patch, g, finishRng);
  const crowded = !isHardstyle(g) && (rumble || built.modules.length > (breaks(g) ? 17 : 22)); // (a break and a rumble come on top)
  const dressed = dressRack(built, g, soundRng, crowded);
  // movement over time: slow cutoff sweeps and a looping arrangement
  const filled = addLayers(addMotion(dressed, g, motionRng), g, layerRng, rumble || dressed.modules.length > 22);
  const moving = rumble && filled.modules.length < 34 ? addRumble(filled, rumbleRng) : breaks(g) ? addBreak(filled, g, breakRng) : filled;
  return finish(addTransitions(addSong(moving, g, songRng), songRng.fork(0x7215e), ['triphop', 'krautrock'].includes(g.family ?? g.id)), patch, g, finishRng);
}

export const tonalOf = (p: Patch): Tonal => ({ scale: p.scale, harmony: p.harmony });

/** Writes the lines of a new bass and a new lead for the key and the chords the rack has got. The lead gets the line, of several, that
 *  leaves room for the bass: they may meet on the beat, but the lead should mostly speak where the bass rests, and not add to a busy one. */
function fitLines(p: Patch, rng: Rng): Patch {
  const played = (m: ModuleState) => p.cables.some((c) => c.to.module === m.id && c.to.port === 'note');
  const part = (type: ModuleType) => p.modules.find((m) => m.type === type && !m.locked && m.rack !== 'master' && !played(m));
  const fresh = part('bass');
  const bassRng = rng.fork(0xba5e);
  const wrote = fresh && (regeneratePattern(fresh, bassRng, tonalOf(p)) as NotePattern);
  const low = wrote ?? p.modules.find((m) => m.type === 'bass' && m.rack !== 'master')?.pattern;
  const lead = part('lead');
  const line = lead && writeOver(lead, low?.kind === 'notes' ? low : undefined, tonalOf(p), rng);
  return { ...p, modules: p.modules.map((m) => (m === fresh ? { ...m, params: { ...m.params, ...depth(p, m) }, pattern: wrote } : m === lead ? { ...m, pattern: line } : m)) };
}

/** Styles that live on the bottom octave. */
const DEEP = ['detroit', 'berlin', 'industrial', 'electro', 'trance', 'minimal', 'melodic', 'proghouse', 'dnb', 'ukg', 'hardstyle', 'hardtechno', 'techhouse', 'hardgroove', 'psytrance', 'dubtechno', 'dubstep', 'triphop'];
/** Puts the root of a bass where a sub sits, 41 to 78 Hz: the upper keys go down an octave, and their octave-below oscillator with them
 *  nearly out, which would only be felt as mud there. */
function depth(p: Patch, m: ModuleState): ModuleState['params'] {
  if (!DEEP.includes(getGenre(p.genre).family ?? p.genre) || m.params.style === 'acid') return {};
  return p.key >= 4 ? { octave: 0, sub: Math.round(Number(m.params.sub ?? 0.5) * 25) / 100 } : { octave: 1, sub: Math.max(0.7, Number(m.params.sub ?? 0.5)) };
}

/** A line for a lead over this bass. */
function writeOver(lead: ModuleState, low: NotePattern | undefined, t: Tonal, rng: Rng): NotePattern {
  const mode = String(lead.params.mode);
  const write = () => regeneratePattern(lead, rng, t) as NotePattern;
  if (!low) return write();
  if (mode === 'anthem') return write(); // (written over the chords as a whole, the best of several already)
  return bestOf(8, write, (x) => (mode === 'melody' || mode === 'riff' ? 0.6 * musicality(x) : 0) - crowding(low, x, t.scale, mode === 'stab'));
}

/** The Bass and Lead buttons: a new line and a new sound for a part, whatever modules made the old one, at the level it had. */
export function rerollPart(p: Patch, id: string, g: Genre, rng: Rng, fresh: (m: ModuleState) => ModuleState): Patch {
  const was = p.modules.find((m) => m.id === id);
  if (!was || was.locked) return p;
  const levelOf = (q: Patch) => {
    const m = q.modules.find((x) => x.id === id)!;
    const desk = deskOf(q, m);
    return { m: desk ?? m, knob: desk ? 'master' : 'level' };
  };
  const old = levelOf(p);
  const level = Number(old.m.params[old.knob] ?? 0.6);
  const bare = dissolvePart(p, was);
  const next = fresh(was);
  const low = p.modules.find((m) => m.type === 'bass' && m.id !== id && (m.rack ?? '') === (was.rack ?? ''))?.pattern;
  const write = () => (was.type === 'lead' ? writeOver(next, low?.kind === 'notes' ? low : undefined, tonalOf(p), rng) : regeneratePattern(next, rng, tonalOf(p)));
  // (a short bass figure can come out the same twice: the button must give another line)
  const same = JSON.stringify(was.pattern);
  let pattern = write();
  for (let i = 0; i < 12 && JSON.stringify(pattern) === same; i++) pattern = write();
  const q = dress({ ...bare, modules: bare.modules.map((m) => (m.id === id ? { ...next, pattern } : m)) }, { ...next, pattern }, g, rng);
  const now = levelOf(q);
  // (a mixer's MASTER and a module's LEVEL have their usual places apart)
  const usual = (knob: string) => (knob === 'master' ? 0.8 : was.type === 'bass' ? 0.76 * 0.4 : 0.45);
  const to = Math.round(Math.min(1, (level / usual(old.knob)) * usual(now.knob)) * 1000) / 1000;
  return withLanes({ ...q, modules: q.modules.map((m) => (m.id === now.m.id ? { ...m, params: { ...m.params, [now.knob]: to } } : m)) }, was);
}

/** The rides on a part that got a new sound: those on modules that are gone go with them, the ones on its own knobs move to where the new
 *  sound has the knob. */
function withLanes(p: Patch, was: ModuleState): Patch {
  if (!p.song.automation) return p;
  const now = p.modules.find((m) => m.id === was.id)!;
  const ids = new Set(p.modules.map((m) => m.id));
  const automation = p.song.automation.filter((l) => idFits(l.module, (id) => ids.has(id))).map((l) => {
    const [a, b, d] = [was.params[l.param], now.params[l.param], SPECS[now.type].params.find((x) => x.id === l.param)];
    if (l.module !== was.id || typeof a !== 'number' || typeof b !== 'number' || a <= 0 || !d || d.min === undefined || d.max === undefined) return l;
    return { ...l, points: l.points.map((pt) => ({ ...pt, v: Math.round(Math.min(d.max!, Math.max(d.min!, (pt.v * b) / a)) * 1000) / 1000 })) };
  });
  return { ...p, song: { ...p.song, automation } };
}

/** Sometimes plays a generated acid bass the modular way: an Acid Seq (a fresh 303 line with accents and slides)
 *  driving an Acid Synth that takes over the bass's sound (wave, cutoff, resonance, envelope, decay, drive, glide,
 *  level) and its cables (clock, LFO on CUT, audio out). Own forked Rng: racks it leaves alone come out as before. */
function splitAcid(p: Patch, rng: Rng): Patch {
  const bass = p.modules.find((m) => m.type === 'bass' && !m.locked && m.rack !== 'master' && m.params.style === 'acid');
  if (!bass || !rng.chance(0.55)) return p;
  const bp = bass.params as Record<string, number | string | boolean>;
  const num = (k: string, d: number) => (typeof bp[k] === 'number' ? (bp[k] as number) : d);
  const at = (m: ModuleState) => (bass.rack ? { ...m, rack: bass.rack } : m);
  const seq = at({ ...createModule('acidseq', bass.x, bass.y), params: { ...createModule('acidseq', 0, 0).params, length: 64, octave: Math.max(1, Math.min(4, Math.round(num('octave', 1) + 1))) }, pattern: generateAcidLine(rng, 4) });
  const acid = at({
    ...createModule('acid', bass.x, bass.y + estimateHeight('acidseq') + 40),
    params: {
      ...createModule('acid', 0, 0).params,
      wave: bp.wave === 'square' ? 'square' : 'saw',
      cutoff: Math.min(8000, Math.max(40, num('cutoff', 600))),
      res: Math.min(20, num('res', 8)),
      envAmt: num('envAmt', 0.6),
      decay: Math.min(1, Math.max(0.03, num('decay', 0.2))),
      drive: num('drive', 0.3),
      glide: Math.min(0.2, num('glide', 0.04)),
      level: num('level', 0.8),
      sub: Math.round(rng.range(0.1, 0.25) * 100) / 100, // (a line this high needs a floor)
    },
  });
  const cable = (from: string, fp: string, to: string, tp: string): Cable => ({ id: newId('c'), from: { module: from, port: fp }, to: { module: to, port: tp } });
  const cables: Cable[] = [];
  for (const c of p.cables) {
    if (c.to.module === bass.id) {
      if (c.to.port === 'clk') cables.push({ ...c, to: { module: seq.id, port: 'clk' } });
      else if (c.to.port === 'cut') cables.push({ ...c, to: { module: acid.id, port: 'cut' } });
    } else if (c.from.module === bass.id) {
      if (c.from.port === 'out') cables.push({ ...c, from: { module: acid.id, port: 'out' } });
    } else cables.push(c);
  }
  cables.push(cable(seq.id, 'cv', acid.id, 'cv'), cable(seq.id, 'gate', acid.id, 'gate'));
  const all = [...p.modules.filter((m) => m !== bass).map((m) => ({ ...m })), seq, acid];
  unstack(all.filter((m) => !m.locked));
  return { ...p, modules: all, cables };
}

const HARD_KITS = ['industrial', 'berlin', 'ebm', 'chaos', 'bigbeat', 'hardstyle', 'hardtechno', 'hardgroove'];
const DEEP_KITS = ['dub', 'minimal', 'deephouse', 'ambient', 'krautrock', 'dubtechno', 'triphop'];
const KIT_PORT: Record<string, string> = { kick: 'bd', snare: 'sd', clap: 'cp', chh: 'ch', ohh: 'oh', perc: 'pc' };

/** The fourth voice of a krautrock kit: a wood block (the tune of the slow ones), a zap that falls, or something struck in a workshop. */
function small(who: string | undefined, R: (a: number, b: number) => number, rng: Rng): Record<string, number> {
  const kind = who === 'wood' ? 'wood' : who === 'robot' ? rng.pick(['zap', 'zap', 'wood']) : who === 'city' ? rng.pick(['iron', 'iron', 'wood']) : rng.pick(['wood', 'zap']);
  if (kind === 'wood') return { pitch: Math.round(R(560, 1050)), fm: R(0.06, 0.2), modRatio: R(1.4, 2.6), decay: R(0.05, 0.1), snap: R(0.1, 0.3), drive: R(0, 0.1) };
  if (kind === 'zap') return { pitch: Math.round(R(220, 460)), fm: R(0.25, 0.5), modRatio: R(0.5, 1.5), decay: R(0.1, 0.2), snap: 1, drive: R(0, 0.15) };
  return { pitch: Math.round(R(320, 620)), fm: R(0.3, 0.5), modRatio: R(2.6, 3.8), decay: R(0.12, 0.26), snap: R(0.1, 0.4), drive: 0 };
}

/** Sometimes plays a generated drum machine as separate voices instead, the way a modular rack does it: a drum
 *  sequencer with the drum machine's pattern, one synth drum module per lane the pattern uses, and a mixer that
 *  places them in the stereo field (hats and perc off-centre). Hard kicks in industrial styles, deep kicks in dub
 *  and minimal ones. Draws only from its own forked Rng; racks it leaves alone come out exactly as before. */
function splitKit(p: Patch, g: Genre, rng: Rng, often = 1): Patch {
  const fam = g.family ?? g.id;
  const kraut = isKraut(g);
  const chance = isHardstyle(g) || g.character === 'wood' ? 1 : kraut ? 0.9 : HARD_KITS.includes(fam) ? 0.6 : DEEP_KITS.includes(fam) ? 0.5 : 0.35;
  const drums = p.modules.find((m) => m.type === 'drums' && !m.locked && m.rack !== 'master');
  // (`often`: less in a rack that gets a rumble too, which is large enough; hard techno needs its kick chain either way)
  if (!drums || !rng.chance(isHardTechno(g) ? 1 : chance * often)) return p;
  const R = (a: number, b: number) => Math.round(rng.range(a, b) * 1000) / 1000;
  const dp = drums.params as Record<string, number | string | boolean>;
  const num = (k: string, d: number) => (typeof dp[k] === 'number' ? (dp[k] as number) : d);
  const clamp = (v: number, a: number, b: number) => Math.min(b, Math.max(a, v));
  const pattern = drums.pattern as { length?: number; lanes?: Record<string, { w: number[] }> } | undefined;
  const used = (lane: string) => !pattern?.lanes || (pattern.lanes[lane]?.w ?? []).some((w) => w > 0);
  const kickType: ModuleType = HARD_KITS.includes(fam) ? 'hardkick' : DEEP_KITS.includes(fam) || fam === 'psytrance' ? 'deepkick' : rng.chance(0.5) ? 'deepkick' : 'kick';
  const tune = num('kickTune', 46), kdec = num('kickDecay', 0.5), kdrv = num('kickDrive', 0.2);
  const hatTune = R(0.3, 0.7);
  // (the kit's kick rings a little longer than the drum machine's, but not where the style keeps its own length)
  const ownKick = ['techhouse', 'hardgroove', 'house', 'psytrance', 'dubtechno', 'dubstep', 'nudisco', 'triphop', 'krautrock'].includes(fam);
  const chain = isHardstyle(g) || isHardTechno(g) ? kickChain(p, rng, isHardTechno(g)) : undefined;
  const voice = (lane: string): [ModuleType, Record<string, number | string>] => {
    // krautrock: small, dry voices with an edge. The kick clicks, the snare has more wood than wires, the hats hardly hiss
    if (kraut) switch (lane) {
      case 'kick': return ['deepkick', { tune: clamp(tune, 30, 70), sweep: R(0.45, 0.75), pdecay: R(0.018, 0.04), decay: clamp(kdec, 0.15, 0.4), click: R(0.5, 0.8), drive: kdrv, level: 1 }];
      case 'snare': return ['asnare', { tune: R(185, 255), decay: R(0.1, 0.18), snappy: R(0.45, 0.65), tone: R(0.2, 0.5), drop: R(0.4, 0.65), level: 0.6 }];
      case 'chh':
      case 'ohh': return ['metal', { metalMode: lane === 'chh' ? 'closed' : 'open', tune: hatTune, decay: lane === 'chh' ? num('hatDecay', 0.1) : R(0.1, 0.25), tone: num('hatTone', 0.2), grit: R(0.05, 0.2), level: 0.7 }];
      case 'perc': return ['fmdrum', { ...small(g.character, R, rng), level: 0.5 }];
    }
    switch (lane) {
      case 'kick':
        if (chain && isHardTechno(g)) return ['hardkick', hardTechnoKick(rng, kickPitch(p.key)) as Record<string, number>];
        if (chain) return ['hardkick', hardKick(rng, kickTune(p, chain)) as Record<string, number>];
        if (kickType === 'hardkick') return ['hardkick', { pitch: clamp(tune, 35, 80), punch: R(0.4, 0.8), ptime: R(0.015, 0.05), decay: clamp(kdec * (ownKick ? 1 : 1.1), 0.2, 2), dist: fam === 'industrial' ? R(0.5, 0.9) : R(0.2, 0.6), tailAt: R(0.012, 0.03), tailTone: R(400, 1500), clip: R(0.1, 0.5), level: 1 }];
        if (kickType === 'deepkick') return ['deepkick', { tune: clamp(tune, 30, 70), sweep: R(0.3, 0.7), pdecay: R(0.03, 0.1), decay: clamp(kdec * (ownKick ? 1 : 1.3), 0.15, 2.5), click: fam === 'psytrance' ? R(0.55, 0.85) : R(0.1, 0.5), drive: clamp(kdrv * 0.6, 0, 1), level: 1 }];
        return ['kick', { tune: clamp(tune, 35, 80), decay: clamp(kdec, 0.1, 1.2), drive: kdrv, level: 1 }];
      case 'snare':
        return ['asnare', { tune: R(160, 240), decay: R(0.15, 0.3), snappy: R(0.4, 0.8), tone: num('snareTone', 0.5), drop: R(0.1, 0.5), level: 0.6 }];
      case 'clap':
        return ['aclap', { tone: R(0.3, 0.7), decay: R(0.15, 0.4), spread: R(0.3, 0.7), body: R(0.4, 0.8), level: 0.55 }];
      case 'chh':
        return ['metal', { metalMode: 'closed', tune: hatTune, decay: num('hatDecay', 0.3), tone: num('hatTone', 0.5), grit: R(0.1, 0.4), level: 0.45 }];
      case 'ohh':
        return ['metal', { metalMode: 'open', tune: hatTune, decay: R(0.3, 0.7), tone: num('hatTone', 0.5), grit: R(0.1, 0.4), level: 0.4 }];
      default:
        return ['fmdrum', { pitch: Math.round(120 * Math.pow(6, num('percTune', 0.5))), fm: R(0.2, 0.7), modRatio: R(1, 4), decay: R(0.1, 0.4), snap: R(0.2, 0.6), drive: R(0, 0.3), level: 0.5 }];
    }
  };
  const laneLevel: Record<string, number> = { kick: num('kickLevel', 0.9), snare: num('snareLevel', 0.6), clap: num('clapLevel', 0.55), chh: num('hatLevel', 0.5), ohh: num('ohhLevel', 0.45), perc: num('percLevel', 0.45) };
  const rackOf = drums.rack;
  // the voices and the mixer go in a row right under the drum sequencer; whatever was there moves down (unstack below)
  const row = drums.y + estimateHeight('drumseq') + 40;
  const at = (m: ModuleState) => (rackOf ? { ...m, rack: rackOf } : m);
  const seq = at({ ...createModule('drumseq', drums.x, drums.y), params: { style: dp.style ?? 'four', density: num('density', 0.6), prob: num('prob', 0.2), variation: num('variation', 0.3) }, ...(drums.pattern ? { pattern: drums.pattern } : {}) });
  const lanes = ['kick', 'snare', 'clap', 'chh', 'ohh', 'perc'].filter(used);
  let x = drums.x;
  const voices = lanes.map((lane) => {
    const [type, params] = voice(lane);
    const m = at({ ...createModule(type, x, row), params: { ...createModule(type, 0, 0).params, ...params } });
    x += SPECS[type].width + 12;
    return { lane, m };
  });
  const side = rng.chance(0.5) ? 1 : -1;
  const panOf = (lane: string) => (lane === 'chh' ? side * R(0.2, 0.35) : lane === 'ohh' ? -side * R(0.2, 0.35) : lane === 'perc' ? -side * R(0.3, 0.5) : 0);
  const mixer = at({ ...createModule('mixer', x, row), params: { ...createModule('mixer', 0, 0).params, master: kraut ? 1 : num('level', 0.85) } });
  voices.forEach(({ lane }, i) => {
    mixer.params[`level${i + 1}`] = Math.round(laneLevel[lane] * 1000) / 1000;
    const pan = Math.round(panOf(lane) * 100) / 100;
    if (pan !== 0) mixer.params[`pan${i + 1}`] = pan;
  });
  const cable = (from: string, fp: string, to: string, tp: string): Cable => ({ id: newId('c'), from: { module: from, port: fp }, to: { module: to, port: tp } });
  const cables: Cable[] = [];
  for (const c of p.cables) {
    if (c.to.module === drums.id) {
      if (c.to.port === 'clk' || c.to.port === 'rst') cables.push({ ...c, to: { module: seq.id, port: c.to.port } });
    } else if (c.from.module === drums.id) cables.push({ ...c, from: { module: mixer.id, port: 'out' } });
    else cables.push(c);
  }
  const extra = chain ? [chain.eq, chain.drive, ...(chain.roots ? [chain.roots] : [])].map((m, i) => at({ ...m, x: x + 260 * (i + 1), y: row })) : [];
  voices.forEach(({ lane, m }, i) => {
    cables.push(cable(seq.id, KIT_PORT[lane], m.id, 'trig'));
    const [eq, drive, roots] = lane === 'kick' ? extra : [];
    if (eq) cables.push(cable(m.id, 'out', eq.id, 'in'), cable(eq.id, 'out', drive.id, 'in'));
    cables.push(cable(drive?.id ?? m.id, 'out', mixer.id, `in${i + 1}`));
    const clk = roots && cables.find((c) => c.to.module === seq.id && c.to.port === 'clk');
    if (clk) cables.unshift(cable(clk.from.module, clk.from.port, roots.id, 'clk'), cable(roots.id, 'hroot', m.id, 'voct')); // (first: the clock reaches it before the drums)
  });
  // the kit is stereo now: effects it feeds that have a stereo mode switch to it (a mono effect would fold it back)
  const fed = new Set(cables.filter((c) => c.from.module === mixer.id).map((c) => c.to.module));
  const modules = p.modules.filter((m) => m !== drums).map((m) => (fed.has(m.id) && !m.locked && SPECS[m.type].params.some((d) => d.id === 'stereo') ? { ...m, params: { ...m.params, stereo: 'stereo' } } : { ...m }));
  // (what tunes the kick comes before what plays it: the first hit is in tune too)
  const all = [...modules, ...extra.slice(2), seq, ...voices.map((v) => v.m), ...extra.slice(0, 2), mixer];
  unstack(all.filter((m) => !m.locked));
  return { ...p, modules: all, cables };
}

/** Where a generated part sits in the stereo field, as a pan range (sign chosen at random, alternating for repeats).
 *  Kick, bass, drones and the whole drum kit stay in the centre, like a club mix. */
const PAN: Partial<Record<ModuleType, [number, number]>> = {
  hat: [0.15, 0.35], perc: [0.3, 0.6], clap: [0, 0.12], snare: [0, 0.08], lead: [0.08, 0.3], osc: [0.2, 0.5], noise: [0.3, 0.6],
};
/** How likely a generated effect runs in stereo (delay ping-pong, chorus and flanger spread, reverb's wide tail, auto-pan). */
const STEREO_FX: Partial<Record<ModuleType, number>> = { delay: 0.85, chorus: 0.9, flanger: 0.8, reverb: 0.9, tremolo: 0.5 };

/** Spreads a freshly generated rack across the stereo field: pans the parts that would sit off-centre in a mix and
 *  switches most time/modulation effects to stereo. Locked (kept) modules and saved values are left alone. */
function placeInStereo(p: Patch, rng: Rng): Patch {
  const side: Partial<Record<ModuleType, number>> = {};
  const modules = p.modules.map((m) => {
    if (m.locked || m.rack === 'master') return m;
    const range = PAN[m.type];
    const stereo = STEREO_FX[m.type];
    if (range) {
      const s = (side[m.type] = side[m.type] === undefined ? (rng.chance(0.5) ? 1 : -1) : -side[m.type]!);
      return { ...m, params: { ...m.params, pan: Math.round(s * rng.range(range[0], range[1]) * 100) / 100 } };
    }
    if (stereo !== undefined && rng.chance((p.genre === 'dub' ? 1.2 : 1) * stereo)) return { ...m, params: { ...m.params, stereo: 'stereo' } };
    return m;
  });
  return { ...p, modules };
}

/** Styles that are mostly sub are written where the root of the bass is one: E and up (41 Hz). From C to D sharp it would lie an octave
 *  higher, beside the kick instead of under it. */
const keyFor = (g: Genre, key: number): number => (isHardstyle(g) ? 5 + (key % 7) : ['detroit', 'berlin', 'dubstep'].includes(g.family ?? g.id) && key < 4 ? key + 4 : key);

function buildRack(patch: Patch, g: Genre, rng: Rng, forceParts: ModuleType[], keepHarmony: boolean): Patch {
  // free-form styles build their own rack; adding one part (forceParts) falls back to the standard wiring
  if (g.free && !forceParts.length) return buildFreeSetup(patch, g, rng, keepHarmony);
  let keep = patch.modules.filter((m) => m.locked || m.type === 'output' || m.rack === 'master');
  // on a fresh rack, put the output where the layout expects it
  if (keep.every((m) => m.type === 'output' || m.rack === 'master')) keep = keep.map((m) => (m.rack === 'master' ? m : { ...m, x: COL.out, y: 300 }));
  const keepIds = new Set(keep.map((m) => m.id));
  const keepCables = patch.cables.filter((c) => keepIds.has(c.from.module) && keepIds.has(c.to.module));
  const b = new Builder(keep, keepCables, g, rng);
  const chance = (t: ModuleType, def: number) => rng.chance(g.parts[t] ?? def);
  const fxOn = (t: ModuleType) => rng.chance(g.fx[t] ?? 0);

  const out = b.get('output', COL.out);
  const clock = b.get('clock', COL.ctl);

  const want: Record<string, boolean> = {
    drums: chance('drums', 1),
    bass: true,
    lead: chance('lead', 0.7),
    pad: chance('pad', 0.5),
    sequencer: chance('sequencer', 0.3),
  };
  // always honour locked modules and forced parts
  for (const m of keep) if (SOURCES.includes(m.type)) want[m.type] = true;
  for (const t of forceParts) want[t] = true;

  const src: Partial<Record<ModuleType, ModuleState>> = {};
  for (const t of SOURCES) if (want[t]) src[t] = b.get(t, SRC_COL[t]!);

  // clocks
  for (const t of SOURCES) {
    const m = src[t];
    if (m && !b.hasIn(m, 'clk')) b.connect(clock, 'out', m, 'clk');
  }

  // shared effects
  const reverb = (src.lead || src.pad) && fxOn('reverb') ? b.get('reverb', COL.fx2) : undefined;
  if (src.drums) {
    const fx: ModuleState[] = [];
    if (fxOn('bitcrusher') && rng.chance(0.5)) fx.push(b.get('bitcrusher', COL.fx1));
    if (fxOn('compressor')) fx.push(b.get('compressor', COL.fx1));
    b.chain(src.drums, fx, out);
  }
  // a sidechain-style pump on the bass and pad in styles that have it (only rolls dice where the style asks for it, so other styles generate as before)
  const duckOn = (g.fx.duck ?? 0) > 0 && rng.chance(g.fx.duck ?? 0);
  if (src.bass) {
    const fx: ModuleState[] = [];
    if (fxOn('distortion')) fx.push(b.get('distortion', COL.fx1));
    if (duckOn) fx.push(b.get('duck', COL.fx1));
    b.chain(src.bass, fx, out);
  }
  let filterForLfo: ModuleState | undefined;
  if (src.lead) {
    const fx: ModuleState[] = [];
    if (fxOn('lowpass')) fx.push((filterForLfo = b.get('lowpass', COL.fx1)));
    else if (fxOn('highpass')) fx.push(b.get('highpass', COL.fx1));
    if (fxOn('bitcrusher') && !b.modules.some((m) => m.type === 'bitcrusher')) fx.push(b.get('bitcrusher', COL.fx1));
    if (fxOn('flanger')) fx.push(b.get('flanger', COL.fx1));
    else if (!src.pad && fxOn('chorus')) fx.push(b.get('chorus', COL.fx1));
    if (fxOn('delay')) fx.push(b.get('delay', COL.fx1));
    if (reverb) fx.push(reverb);
    b.chain(src.lead, fx, out);
  }
  const fam = g.family ?? g.id;
  if (src.pad) {
    const fx: ModuleState[] = [];
    if (fxOn('chorus')) fx.push(b.get('chorus', COL.fx1));
    // dub techno's chord goes dark and into a long echo (the lead, which would have used them, is not there)
    if (fam === 'dubtechno') {
      if (fxOn('lowpass')) fx.push((filterForLfo = b.get('lowpass', COL.fx1)));
      fx.push(b.get('eq', COL.fx1)); // (the pad's knob only goes to full: the body of the stab is lifted here)
      if (fxOn('delay')) fx.push(b.get('delay', COL.fx1));
    }
    // dubstep: one dark stab and its echo; nu disco: the filter the whole band goes through
    if (fam === 'dubstep' && fxOn('delay')) fx.push(b.get('delay', COL.fx1));
    if (fam === 'nudisco') fx.push((filterForLfo = b.get('lowpass', COL.fx1)));
    if (fam === 'krautrock') fx.push(b.get('warmwash', COL.fx1)); // (what makes a string machine of it)
    if (duckOn) fx.push(b.get('duck', COL.fx2));
    if (reverb) fx.push(reverb);
    b.chain(src.pad, fx, out);
  }

  // house, nu disco, dub techno, dubstep and the slow krautrock: the chords are played in a written rhythm
  if (src.pad && (['house', 'dubtechno', 'dubstep', 'nudisco'].includes(fam) || g.character === 'wood') && !src.pad.locked && !b.hasIn(src.pad, 'note')) {
    const seq = b.fresh('sequencer', COL.ctl);
    stabs(seq, src.pad, fam, rng);
    b.connect(clock, 'out', seq, 'clk');
    b.connect(seq, 'nout', src.pad, 'note');
    // a warm held chord behind the stabs, some of the time (the strings of a disco record)
    if ((fam === 'house' && rng.chance(0.35)) || (fam === 'nudisco' && rng.chance(0.6))) {
      const warm = b.fresh('pad', COL.srcB);
      warm.params = { ...warm.params, movement: 'sustain', wave: rng.pick(['triangle', 'saw']), attack: 0.6, release: 1.5, cutoff: Math.round(rng.range(700, 1400)), level: Math.round(rng.range(0.2, 0.28) * 100) / 100 };
      b.connect(clock, 'out', warm, 'clk');
      b.chain(warm, reverb ? [reverb] : [], out);
    }
  }

  // sequencer drives the lead or adds a percussion layer
  if (src.sequencer && !b.hasOut(src.sequencer, 'nout')) {
    if (src.lead && !src.lead.locked && src.lead.params.mode !== 'arp' && rng.chance(0.6)) {
      b.connect(src.sequencer, 'nout', src.lead, 'note');
    } else if (src.drums && !src.sequencer.locked) {
      src.sequencer.params = { ...src.sequencer.params, mode: 'drums', octave: 3 };
      src.sequencer.pattern = regeneratePattern(src.sequencer, rng);
      b.connect(src.sequencer, 'nout', src.drums, 'trig');
    } else if (src.lead) {
      b.connect(src.sequencer, 'nout', src.lead, 'note');
    } else if (src.bass) {
      b.connect(src.sequencer, 'nout', src.bass, 'note');
    }
  }

  // modulation
  if (chance('lfo', 0.5) || b.modules.some((m) => m.type === 'lfo' && m.locked)) {
    const lfo = b.get('lfo', COL.ctl);
    if (!b.hasOut(lfo, 'out')) {
      const target = rng.chance(g.sweep) && src.bass ? src.bass : filterForLfo ?? src.pad ?? src.lead ?? src.bass;
      if (target) b.connect(lfo, 'out', target, 'cut');
    }
  }

  const bpm = patch.bpm >= g.bpm[0] && patch.bpm <= g.bpm[1] && patch.genre === g.id ? patch.bpm : Math.round(rng.range(g.bpm[0], g.bpm[1]));
  return {
    ...patch,
    genre: g.id,
    bpm,
    swing: Math.round(rng.range(g.swing[0], g.swing[1]) * 100) / 100,
    groove: Math.round(rng.range(g.groove[0], g.groove[1]) * 100) / 100,
    key: keepHarmony ? patch.key : keyFor(g, rng.int(0, 11)),
    scale: keepHarmony ? patch.scale : rng.pick(g.scales),
    harmony: keepHarmony ? patch.harmony : { progression: generateProgression(rng, g.progressions), barsPerChord: rng.pick(g.barsPerChord), locked: patch.harmony.locked },
    modules: b.modules,
    cables: b.cables,
  };
}

/**
 * Add a single source part to an existing patch, properly wired.
 * All existing modules are locked for this call so they're preserved as-is. `character`: krautrock, when the rack does not say it itself.
 * `joins`: there is music already (in this rack or another one): its key, scale, chords, tempo and feel stay.
 */
export function addPartSetup(patch: Patch, type: ModuleType, rng: Rng = new Rng(), character?: string, joins = false): Patch {
  const lockedPatch: Patch = {
    ...patch,
    modules: patch.modules.map((m) => ({ ...m, locked: true })),
  };
  const result = buildSetup(lockedPatch, patch.genre, rng, [type], joins || undefined, character);
  // Restore original locked state for pre-existing modules
  const origLocked = new Map(patch.modules.map((m) => [m.id, m.locked]));
  return {
    ...result,
    ...(joins ? { bpm: patch.bpm, swing: patch.swing, groove: patch.groove } : {}),
    modules: result.modules.map((m) => (origLocked.has(m.id) ? { ...m, locked: origLocked.get(m.id)! } : m)),
  };
}

/** A deterministic factory preset for a genre. */
export function factoryPreset(base: Patch, genreId: string, seed: number): Patch {
  const clean: Patch = { ...base, modules: base.modules.filter((m) => m.type === 'output' || m.rack === 'master').map((m) => ({ ...m, locked: false })), cables: [], harmony: { ...base.harmony, locked: false } };
  return buildSetup(clean, genreId, new Rng(seed));
}
