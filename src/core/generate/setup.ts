// Builds a complete, wired, musically coherent setup for a genre while preserving locked modules.
import { getGenre, type Genre } from '../genres';
import { SPECS } from '../moduleSpecs';
import { cableKey, createModule, estimateHeight, newId } from '../patch';
import { Rng } from '../rng';
import type { Cable, ModuleState, ModuleType, Patch } from '../types';
import { generateProgression } from './melodic';
import { randomizeModule, regeneratePattern } from './params';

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

/** Randomize the whole machine in the given genre. Locked modules and harmony survive untouched. */
export function buildSetup(patch: Patch, genreId: string, rng: Rng = new Rng(), forceParts: ModuleType[] = [], keepHarmony: boolean = patch.harmony.locked): Patch {
  const g = getGenre(genreId);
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
  if (src.pad) {
    const fx: ModuleState[] = [];
    if (fxOn('chorus')) fx.push(b.get('chorus', COL.fx1));
    if (duckOn) fx.push(b.get('duck', COL.fx2));
    if (reverb) fx.push(reverb);
    b.chain(src.pad, fx, out);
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
    key: keepHarmony ? patch.key : rng.int(0, 11),
    scale: keepHarmony ? patch.scale : rng.pick(g.scales),
    harmony: keepHarmony ? patch.harmony : { progression: generateProgression(rng, g.progressions), barsPerChord: rng.pick(g.barsPerChord), locked: patch.harmony.locked },
    modules: b.modules,
    cables: b.cables,
  };
}

/**
 * Add a single source part to an existing patch, properly wired.
 * All existing modules are locked for this call so they're preserved as-is.
 */
export function addPartSetup(patch: Patch, type: ModuleType, rng: Rng = new Rng()): Patch {
  const lockedPatch: Patch = {
    ...patch,
    modules: patch.modules.map((m) => ({ ...m, locked: true })),
  };
  const result = buildSetup(lockedPatch, patch.genre, rng, [type]);
  // Restore original locked state for pre-existing modules
  const origLocked = new Map(patch.modules.map((m) => [m.id, m.locked]));
  return {
    ...result,
    modules: result.modules.map((m) => (origLocked.has(m.id) ? { ...m, locked: origLocked.get(m.id)! } : m)),
  };
}

/** A deterministic factory preset for a genre. */
export function factoryPreset(base: Patch, genreId: string, seed: number): Patch {
  const clean: Patch = { ...base, modules: base.modules.filter((m) => m.type === 'output' || m.rack === 'master').map((m) => ({ ...m, locked: false })), cables: [], harmony: { ...base.harmony, locked: false } };
  return buildSetup(clean, genreId, new Rng(seed));
}
