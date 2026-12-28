// What a generated bass or lead sounds like. The Bass and Lead modules write and play the line; often another source plays it with
// them over NOTE OUT, on a mixer of its own (core/parts.ts):
//  - a bass keeps the Bass module as a clean sub in the middle, with the character on top: folded FM, a wave table, a string, a
//    howl, a talking wobble, a swarm of saws or a 303;
//  - a lead keeps the Lead module as the soft body under a bell, a wave table, FM, a howl, a swarm, a voice that slides from note to
//    note or one that speaks like a machine.
// Which ones a style picks from, and how often it stays with the plain module, is in the tables here.
import type { Genre } from '../genres';
import { SPECS } from '../moduleSpecs';
import { snap } from '../layout';
import { deskOf } from '../parts';
import { createModule, estimateHeight, newId } from '../patch';
import type { Rng } from '../rng';
import type { ModuleState, ModuleType, Patch, Pattern } from '../types';

type Params = ModuleState['params'];
export type VoiceName = 'solo' | 'fm' | 'shelf' | 'string' | 'howl' | 'gargle' | 'swarm' | 'acid' | 'bell' | 'wobble' | 'glide' | 'robot';
type Mix = Partial<Record<VoiceName, number>>;

const BASS_MIX: Record<string, Mix> = {
  minimal: { solo: 4, shelf: 2, fm: 2, string: 2, acid: 1 },
  detroit: { solo: 4, fm: 3, acid: 1, howl: 1, shelf: 2 },
  melodic: { solo: 4, shelf: 2, swarm: 2, fm: 2, acid: 1 },
  industrial: { solo: 2, howl: 4, acid: 2, fm: 2, gargle: 1 },
  berlin: { solo: 3, howl: 3, acid: 2, fm: 2 },
  deephouse: { solo: 4, string: 2, fm: 2, shelf: 2 },
  proghouse: { solo: 3, swarm: 3, shelf: 2, acid: 1, fm: 1 },
  trance: { solo: 3, swarm: 3, acid: 2, fm: 1 },
  hardstyle: { solo: 6, howl: 3, gargle: 1 },
  hardtechno: { solo: 5, howl: 2, acid: 1 },
  techhouse: { solo: 5, fm: 2, shelf: 2 },
  hardgroove: { solo: 5, howl: 1, fm: 1, acid: 1 },
  ambient: { solo: 3, shelf: 2, string: 2 },
  house: { solo: 5, fm: 2, shelf: 1, string: 1 },
  synthpop: { solo: 3, fm: 3, swarm: 1, shelf: 2 },
  electro: { solo: 2, fm: 4, gargle: 2, acid: 1, shelf: 1 },
  motorik: { solo: 4, fm: 2, shelf: 1, acid: 1 },
  krautrock: { solo: 6, fm: 1, shelf: 1 },
  'krautrock:orbit': { solo: 1 }, // (sixteenths: anything that rings on makes a carpet of them)
  'krautrock:neon': { solo: 1 },
  italo: { solo: 3, fm: 2, swarm: 2, acid: 1 },
  minimalwave: { solo: 3, fm: 2, acid: 2, shelf: 1 },
  dnb: { swarm: 5, gargle: 3, howl: 3, solo: 1 },
  ukg: { solo: 2, fm: 4, gargle: 2, swarm: 2 },
  ebm: { acid: 3, howl: 2, fm: 2, solo: 2 },
  bigbeat: { gargle: 2, howl: 2, acid: 2, solo: 2 },
  dub: { solo: 6, string: 1 },
  dubstep: { wobble: 1 },
  nudisco: { solo: 4, fm: 3, string: 1, shelf: 1 },
  triphop: { solo: 5, string: 3 },
  chaos: { gargle: 2, howl: 2, fm: 2, swarm: 1, solo: 1 },
};
const LEAD_MIX: Record<string, Mix> = {
  minimal: { solo: 3, bell: 3, shelf: 2, fm: 2 },
  detroit: { solo: 4, shelf: 2, fm: 2, bell: 1 },
  melodic: { solo: 3, bell: 3, shelf: 2, swarm: 2, fm: 1 },
  industrial: { solo: 2, howl: 4, fm: 2 },
  berlin: { solo: 3, howl: 2, fm: 2, shelf: 1, bell: 1 },
  deephouse: { solo: 4, bell: 3, shelf: 2, fm: 1 },
  proghouse: { solo: 3, shelf: 2, bell: 2, swarm: 2 },
  trance: { solo: 3, swarm: 4, bell: 1, shelf: 1 },
  hardstyle: { swarm: 1 },
  hardtechno: { howl: 4, acid: 3, fm: 3 },
  techhouse: { solo: 2, fm: 3, shelf: 3, howl: 1 },
  hardgroove: { solo: 3, howl: 2, fm: 2 },
  ambient: { solo: 2, bell: 4, shelf: 2 },
  psytrance: { acid: 4, fm: 3, howl: 3 },
  synthpop: { solo: 4, fm: 2, bell: 2, swarm: 1 },
  electro: { solo: 3, fm: 3, shelf: 2, howl: 1 },
  motorik: { solo: 4, shelf: 2, fm: 1 },
  krautrock: { solo: 5, glide: 2, fm: 1 },
  'krautrock:robot': { robot: 4, solo: 1, fm: 1 },
  'krautrock:orbit': { glide: 4, solo: 2 },
  'krautrock:city': { solo: 4, fm: 1, shelf: 1 },
  'krautrock:salon': { solo: 3, glide: 2 },
  'krautrock:neon': { solo: 2, glide: 3 },
  'krautrock:wood': { robot: 3, solo: 1, glide: 2 },
  italo: { solo: 4, swarm: 2, bell: 2 },
  minimalwave: { solo: 4, fm: 2, shelf: 1 },
  dnb: { solo: 3, howl: 1, shelf: 2, bell: 2 },
  ukg: { solo: 3, bell: 3, shelf: 1, fm: 1 },
  ebm: { solo: 3, howl: 3, fm: 1 },
  bigbeat: { solo: 3, howl: 2, fm: 2 },
  dub: { solo: 5, bell: 2 },
  nudisco: { solo: 3, bell: 2, shelf: 2, swarm: 1 },
  triphop: { bell: 4, solo: 2, shelf: 1 },
  chaos: { solo: 2, howl: 2, fm: 2, bell: 2, shelf: 1 },
};
const family = (g: Genre) => g.family ?? g.id;
const r2 = (x: number) => Math.round(x * 100) / 100;

/** Tones of the Bass module on its own. */
const TONES: Record<string, (R: (a: number, b: number) => number, rng: Rng) => Params> = {
  round: (R, rng) => ({ wave: rng.pick(['sine', 'triangle']), cutoff: R(260, 620), res: R(0, 3), envAmt: R(0.1, 0.35), decay: R(0.12, 0.35), drive: R(0.05, 0.3) }),
  pluck: (R, rng) => ({ wave: rng.pick(['saw', 'square']), cutoff: R(170, 380), res: R(2, 7), envAmt: R(0.6, 0.95), decay: R(0.07, 0.18), drive: R(0.1, 0.35) }),
  rubber: (R) => ({ wave: 'square', cutoff: R(240, 480), res: R(7, 12), envAmt: R(0.3, 0.6), decay: R(0.16, 0.32), drive: R(0.1, 0.3), glide: R(0.03, 0.07) }),
  open: (R, rng) => ({ wave: rng.pick(['saw', 'saw', 'square']), cutoff: R(800, 1900), res: R(0, 3), envAmt: R(0.1, 0.35), decay: R(0.15, 0.4), drive: R(0.1, 0.4) }),
  dirty: (R, rng) => ({ wave: rng.pick(['saw', 'square']), cutoff: R(260, 750), res: R(3, 8), envAmt: R(0.3, 0.7), decay: R(0.1, 0.25), drive: R(0.6, 0.95) }),
};
const TONE_MIX: Record<string, string[]> = {
  minimal: ['round', 'round', 'pluck', 'rubber'], detroit: ['pluck', 'pluck', 'rubber', 'round'], melodic: ['pluck', 'open', 'round'], industrial: ['dirty', 'dirty', 'pluck'], berlin: ['pluck', 'dirty', 'rubber'],
  deephouse: ['round', 'round', 'rubber', 'pluck'], proghouse: ['pluck', 'open', 'rubber'], trance: ['pluck', 'open'], hardstyle: ['dirty'], hardtechno: ['dirty', 'pluck'], techhouse: ['pluck', 'pluck', 'rubber', 'round'], hardgroove: ['pluck', 'dirty'], ambient: ['round'], synthpop: ['open', 'pluck', 'rubber'], electro: ['pluck', 'rubber', 'open'],
  house: ['round', 'round', 'round', 'pluck'], psytrance: ['pluck'], dubtechno: ['round'], dubstep: ['dirty'], nudisco: ['pluck', 'pluck', 'rubber', 'round'], triphop: ['round'],
  motorik: ['open', 'pluck'], krautrock: ['open', 'open', 'pluck'], italo: ['open', 'pluck'], minimalwave: ['pluck', 'rubber', 'dirty'], dnb: ['dirty', 'open'], ukg: ['open', 'rubber', 'pluck'], ebm: ['dirty', 'pluck'],
  bigbeat: ['dirty', 'rubber'], chaos: ['dirty', 'rubber', 'open', 'pluck'],
};
/** One of the tones a style's plain bass has (none: the style sets its own, as dub does). */
export function bassTone(fam: string, rng: Rng): Params {
  const names = TONE_MIX[fam];
  if (!names) return {};
  const p = TONES[rng.pick(names)]((a, b) => (b > 20 ? Math.round(rng.range(a, b)) : r2(rng.range(a, b))), rng);
  return p;
}

/** The Bass module as the sub under another source: a sine (and what it has of the octave below), nothing to colour. */
const subTone = (rng: Rng): Params => ({ wave: 'sine', cutoff: Math.round(rng.range(260, 420)), res: 0, envAmt: 0.05, drive: r2(rng.range(0, 0.12)), glide: 0.03 });

/** The modules of a source, from what gets the notes to what is heard. `level`: how loud it goes into the part's mixer. */
interface Made {
  modules: ModuleState[];
  wires: [ModuleState, string, ModuleState, string][];
  /** where the notes go, and the gates (a Funnel makes them from the notes: NOTE OUT has no gate) */
  notes: [ModuleState, string][];
  gates?: [ModuleState, string][];
  out: ModuleState;
  level: number;
  /** what starts again every four bars, so that it keeps to the bar however the music was started */
  bars?: [ModuleState, string][];
}

/** Channel levels at which these sources sit right beside the module they play with (measured with their usual settings): over a sub the
 *  character is a few decibels under it, over the body of a lead it is in front. */
const OVER_SUB: Record<Exclude<VoiceName, 'solo'>, number> = { fm: 1, shelf: 0.8, string: 1, howl: 0.72, gargle: 0.62, swarm: 0.9, acid: 0.36, bell: 1, wobble: 0.23, glide: 0.8, robot: 0.62 };
const OVER_BODY: Record<Exclude<VoiceName, 'solo'>, number> = { fm: 0.85, shelf: 0.45, string: 0.65, howl: 0.48, gargle: 0.4, swarm: 0.55, acid: 0.3, bell: 0.65, wobble: 0.5, glide: 0.19, robot: 0.42 };
/** Styles whose bass is heard in the middle as much as at the bottom. */
const MID_BASS = ['dnb', 'ukg', 'bigbeat', 'ebm', 'chaos', 'hardstyle', 'dubstep'];
/** Styles that are mostly kick and sub: what plays over the sub is a shade, not a second lead. */
const LOW_END = ['detroit', 'berlin'];
/** A part's mixer: level of the sub, and its MASTER. */
const SUB_LEVEL = 0.42;

function make(name: Exclude<VoiceName, 'solo'>, low: boolean, fam: string, rng: Rng, clean = false): Made {
  const R = (a: number, b: number) => r2(rng.range(a, b));
  const mod = (type: ModuleType, params: Params): ModuleState => {
    const m = createModule(type, 0, 0);
    return { ...m, params: { ...m.params, ...params } };
  };
  const hard = ['industrial', 'berlin', 'ebm', 'chaos', 'bigbeat', 'dnb', 'hardstyle', 'hardtechno', 'hardgroove', 'psytrance'].includes(fam);
  const mid = MID_BASS.includes(fam);
  const growls = low && ['dnb', 'ukg'].includes(fam) && !clean;
  const level = low ? r2(Math.min(1, OVER_SUB[name] * (mid ? 1.45 : LOW_END.includes(fam) ? 0.6 : 1))) : OVER_BODY[name];
  /** Behind a low pass gate that each note plucks. */
  const plucked = (src: ModuleState, resp: number): Made => {
    const gate = mod('lpg', { resp: fam === 'techhouse' ? Math.min(resp, 0.35) : resp, mode: 'both' }); // (tech house notes are short)
    return { modules: [src, gate], wires: [[src, 'out', gate, 'in']], notes: [[src, 'note']], gates: [[gate, 'trig']], out: gate, level };
  };
  /** A bass source that has its own bottom loses it: the sub is the Bass module's. */
  const lean = (x: Made, cutoff: number): Made => {
    if (!low || growls) return x;
    const hp = mod('highpass', { cutoff: Math.round(cutoff), res: 0 });
    return { ...x, modules: [...x.modules, hp], wires: [...x.wires, [x.out, 'out', hp, 'in']], out: hp };
  };
  /** The growl: what the note is made of, overdriven above the clean sub. */
  const growl = (x: Made): Made => {
    if (!growls) return x;
    const dirt = mod('distortion', { mode: rng.pick(['hard', 'fold', 'tube']), drive: fam === 'dnb' ? R(0.5, 0.75) : R(0.35, 0.6), tone: Math.round(rng.range(4000, 7500)), mix: R(0.7, 1), level: 0.7 });
    const hp = mod('highpass', { cutoff: Math.round(rng.range(300, 420)), res: 0 });
    return { ...x, modules: [...x.modules, dirt, hp], wires: [...x.wires, [x.out, 'out', dirt, 'in'], [dirt, 'out', hp, 'in']], out: hp, level: r2(x.level * 0.45) };
  };
  /** Hardstyle and hard techno: the lead is driven like everything else, and leaves the bottom to the kick. */
  const scream = (x: Made): Made => {
    if (low || (fam !== 'hardstyle' && fam !== 'hardtechno')) return x;
    const dirt = mod('distortion', { mode: name === 'howl' ? rng.pick(['hard', 'fold']) : rng.pick(['tube', 'soft']), drive: name === 'howl' ? R(0.5, 0.8) : R(0.2, 0.4), tone: Math.round(rng.range(7000, 11000)), mix: name === 'howl' ? R(0.7, 1) : R(0.4, 0.65), level: 0.7 });
    const hp = mod('highpass', { cutoff: Math.round(rng.range(220, 320)), res: 0 });
    return { ...x, modules: [...x.modules, dirt, hp], wires: [...x.wires, [x.out, 'out', dirt, 'in'], [dirt, 'out', hp, 'in']], out: hp };
  };
  /** Hard techno: every screech is over at once, so the next kick is alone. */
  const clipped = (x: Made): Made => {
    if (low || fam !== 'hardtechno') return x;
    for (const m of x.modules) {
      if (m.type === 'acid') m.params = { ...m.params, cutoff: Math.round(rng.range(700, 1600)), res: R(10, 16), decay: R(0.06, 0.16), drive: R(0.6, 0.9) };
      if (m.type === 'lpg') m.params = { ...m.params, resp: R(0.1, 0.3) };
    }
    return x;
  };
  return scream(growl(clipped(source())));

  function source(): Made {
  switch (name) {
    case 'fm': return plucked(mod('foldpair', { coarse: low ? rng.pick([0, 12, 12]) : 0, ratiob: rng.pick([12, 0, 19, 24]), fmamt: R(0.12, hard ? 0.55 : 0.4), foldamt: R(0.1, hard ? 0.6 : 0.45), shapeb: R(0, 0.3), age: R(0, 0.2) }), low ? R(0.2, 0.5) : R(0.3, 0.7));
    case 'shelf': return plucked(mod('waveshelf', { shelf: rng.int(0, 15), wavepos: R(0.1, 0.8), coarse: low ? 12 : 0, crush: rng.chance(0.2) ? R(0.1, 0.3) : 0, age: R(0, 0.2), level: 0.8 }), low ? R(0.25, 0.5) : R(0.35, 0.75));
    case 'string':
    case 'bell': {
      const s = name === 'string'
        ? mod('chimebox', { model: rng.pick(['string', 'strung']), poly: '1', coarse: rng.pick([0, 12]), struct: R(0.25, 0.6), bright: fam === 'triphop' ? R(0.12, 0.3) : R(0.35, 0.65), damp: R(0.4, 0.65), pos: R(0.15, 0.5), fx: 0 })
        : mod('chimebox', { model: rng.pick(['bars', 'bars', 'fm', 'string', 'ensemble']), poly: '4', coarse: 0, struct: R(0.2, 0.55), bright: R(0.35, 0.7), damp: R(0.35, 0.65), pos: R(0.2, 0.6), fx: R(0.1, 0.4) });
      return { modules: [s], wires: [], notes: [[s, 'note']], out: s, level };
    }
    case 'howl': {
      const s = mod('howl', { tune: 0, detune: R(0.08, 0.3), fmamt: rng.chance(0.4) ? R(0.05, 0.3) : 0, ring: rng.chance(0.3) ? R(0.1, 0.4) : 0, ratio: rng.pick([0.5, 1, 1.5, 2]), cutoff: Math.round(low ? rng.range(280, 800) * (mid ? 1.8 : 1) : rng.range(700, 2200)), res: R(0.2, 0.55), drive: R(0.3, 0.7), fenv: R(0.3, 0.7), decay: R(0.12, 0.45) });
      // a screech: the second oscillator bends it, the filter howls on every note
      if (!low && fam === 'hardstyle') s.params = { ...s.params, fmamt: R(0.35, 0.8), ring: R(0, 0.4), ratio: rng.pick([1, 1.5, 2, 3]), cutoff: Math.round(rng.range(1400, 3600)), res: R(0.55, 0.8), drive: R(0.7, 1), fenv: R(0.5, 0.9), decay: R(0.2, 0.5) };
      // a short screech: the same howl, gone before the next kick
      if (!low && fam === 'hardtechno') s.params = { ...s.params, fmamt: R(0.3, 0.75), ring: R(0, 0.35), ratio: rng.pick([1, 1.5, 2, 3]), cutoff: Math.round(rng.range(1500, 4000)), res: R(0.55, 0.8), drive: R(0.6, 0.95), fenv: R(0.55, 0.9), decay: R(0.08, 0.22) };
      if (!low && fam === 'psytrance') s.params = { ...s.params, fmamt: R(0.25, 0.65), res: R(0.45, 0.75), fenv: R(0.5, 0.85), decay: R(0.08, 0.2) };
      if (fam === 'techhouse') s.params = { ...s.params, drive: R(0.1, 0.3), decay: R(0.08, 0.2) };
      return lean({ modules: [s], wires: [], notes: [[s, 'note']], gates: [[s, 'gate']], out: s, level }, rng.range(110, 150));
    }
    case 'gargle': {
      const s = mod('gargle', { fmamt: R(0.2, 0.6), ratio: rng.pick(['0.5', '1', '2']), rough: R(0.05, 0.4), vowel: R(0.15, 0.7), wob: R(0.35, 0.85), wobrate: fam === 'dnb' ? rng.pick(['0.5', '1', '2', '4']) : rng.pick(['0.5', '1', '1', '2', '8']), wobshape: rng.pick(['sine', 'tri', 'sawdown', 'sh']), sub: 0, dark: mid ? R(0, 0.12) : R(0.05, 0.3), drive: R(0.2, mid ? 0.7 : 0.5) });
      return lean({ modules: [s], wires: [], notes: [[s, 'note']], gates: [[s, 'gate']], out: s, level }, rng.range(120, 160));
    }
    case 'swarm': {
      const s = mod('swarm', { coarse: low ? 12 : 0, crowd: R(0.55, 0.9), detune: low ? R(0.15, 0.45) : R(0.25, 0.5), blendw: rng.chance(0.3) ? R(0.2, 1) : 0, spread: low ? 0.15 : R(0.5, 0.8), age: R(0, 0.25), level: 1 });
      // the supersaw of an anthem: wide, in tune, an octave over the body at times
      const big = !low && fam === 'hardstyle';
      if (big) s.params = { ...s.params, coarse: rng.pick([0, 0, 12]), crowd: R(0.75, 0.95), detune: R(0.22, 0.34), blendw: 0, spread: R(0.7, 0.9), age: 0 };
      // held as long as the note is, and closing with it
      const env = mod('adsr', { attack: 0.004, decay: R(0.2, 0.6), sustain: low ? R(0.35, 0.65) : R(0.3, 0.55), release: low ? 0.06 : R(0.12, 0.3) });
      if (big) env.params = { ...env.params, attack: 0.003, decay: 0.3, sustain: 0.8, release: 0.12 };
      const gate = mod('lpg', { resp: 0.15, mode: 'both' });
      return { modules: [s, env, gate], wires: [[s, 'out', gate, 'in'], [env, 'out', gate, 'lpgcv']], notes: [[s, 'note']], gates: [[env, 'gate']], out: gate, level };
    }
    case 'glide': {
      // one oscillator that slides into every note, held by an envelope that also opens its filter, with a light vibrato
      const s = mod('vco', { wave: rng.pick(['saw', 'saw', 'square']), pw: R(0.3, 0.5), glide: R(0.03, 0.08), fm: 0.03, age: R(0.05, 0.2), level: 0.8 });
      const vib = mod('lfo', { shape: 'sine', rate: '0.333333', depth: R(0.3, 0.5) });
      const env = mod('adsr', { attack: R(0.01, 0.03), decay: R(0.3, 0.6), sustain: R(0.76, 0.88), release: R(0.1, 0.25) });
      const gate = mod('lpg', { resp: 0.1, mode: 'both' });
      return { modules: [s, vib, env, gate], wires: [[vib, 'out', s, 'pitch'], [s, 'out', gate, 'in'], [env, 'out', gate, 'lpgcv']], notes: [[s, 'note']], gates: [[env, 'gate']], out: gate, level };
    }
    case 'robot': {
      // a voice without a throat: a plain buzz through vowels that change in steps, an octave under the tune
      const s = mod('gargle', { coarse: rng.pick([-12, -12, 0]), fmamt: R(0.1, 0.28), ratio: '1', rough: R(0.05, 0.2), vowel: R(0.35, 0.65), wob: R(0.35, 0.6), wobrate: rng.pick(['0.5', '0.5', '1']), wobshape: 'sh', sub: 0, dark: R(0, 0.1), drive: R(0.05, 0.2) });
      return { modules: [s], wires: [], notes: [[s, 'note']], gates: [[s, 'gate']], out: s, level };
    }
    case 'wobble': {
      // a steady growl, overdriven, behind a low pass that one LFO opens and closes in time. Two slow square waves on the RATE of that
      // LFO are its hands: they double and halve its speed from bar to bar, and every bar still holds a whole number of wobbles
      const s = rng.chance(0.5)
        ? mod('gargle', { fmamt: R(0.35, 0.7), ratio: rng.pick(['0.5', '1', '2']), rough: R(0.1, 0.4), vowel: R(0.25, 0.6), wob: 0, sub: 0, dark: 0, drive: R(0.3, 0.6) })
        : mod('howl', { tune: 0, detune: R(0.12, 0.3), fmamt: 0, ring: 0, cutoff: 9000, res: 0.1, drive: R(0.4, 0.7), fenv: 0 });
      const dirt = mod('distortion', { mode: rng.pick(['hard', 'tube', 'fold']), drive: R(0.35, 0.65), tone: Math.round(rng.range(6000, 9000)), mix: R(0.7, 1), level: 0.7 });
      const lp = mod('lowpass', { cutoff: Math.round(rng.range(1000, 1600)), res: R(2, 5) }); // (closed it stops above 250 Hz: any lower and its resonance sits on the mud)
      // speed in the middle, then the two hands: [how long a turn takes, how far it goes]. Wobbles in four bars: 8 4 4 2, triplets 12 6 6 3,
      // 8-4 8-4 4-2 4-2 (twice a bar), 16 8 8 4, and 8 2 8 2
      const [rate, ...hands] = rng.pick<[string, [string, number], [string, number]?]>([
        ['1', ['8', 0.5], ['16', 0.5]], ['1', ['8', 0.5], ['16', 0.5]], ['0.666667', ['8', 0.5], ['16', 0.5]], ['0.666667', ['8', 0.5], ['16', 0.5]],
        ['1', ['4', 0.5], ['16', 0.5]], ['1', ['4', 0.5], ['16', 0.5]], ['0.5', ['8', 0.5], ['16', 0.5]], ['1', ['8', 1]],
      ]);
      const lfo = mod('lfo', { shape: rng.pick(['sine', 'sine', 'triangle', 'sawtooth']), rate, depth: R(0.75, 1) });
      const slow = hands.map((h) => mod('lfo', { shape: 'square', rate: h![0], depth: h![1] }));
      return {
        ...lean({
          modules: [s, dirt, lp, lfo, ...slow],
          wires: [[s, 'out', dirt, 'in'], [dirt, 'out', lp, 'in'], [lfo, 'out', lp, 'cut'], ...slow.map((q): Made['wires'][number] => [q, 'sqr', lfo, 'ratein'])],
          notes: [[s, 'note']], gates: [[s, 'gate']], out: lp, level,
        }, rng.range(170, 220)),
        bars: [lfo, ...slow].map((m): [ModuleState, string] => [m, 'rst']),
      };
    }
    case 'acid': {
      const s = mod('acid', { wave: rng.pick(['saw', 'saw', 'square']), cutoff: Math.round(rng.range(280, 900)), res: R(5, 13), envAmt: R(0.45, 0.9), decay: R(0.1, 0.3), drive: R(0.25, 0.7), glide: R(0.04, 0.08), level: 0.8 });
      return lean({ modules: [s], wires: [], notes: [[s, 'cv']], out: s, level }, rng.range(110, 150));
    }
  }
  }
}

/** Where a slow LFO moves each of these sources. */
export const MOTION_PORT: Partial<Record<ModuleType, string>> = { foldpair: 'foldcv', waveshelf: 'wavecv', chimebox: 'brightcv', howl: 'cutcv', gargle: 'vowelcv', swarm: 'detcv', acid: 'cut' };

/** Every note rings on towards the next one, at most `most` steps: a voice needs time for a word, and a slide a note to come from. */
function held(p: Pattern | undefined, most: number): Pattern | undefined {
  if (p?.kind !== 'notes') return p;
  const on = p.steps.flatMap((s, i) => (i < p.length && s.w > 0 ? [i] : []));
  return { ...p, steps: p.steps.map((s, i) => (on.includes(i) ? { ...s, len: Math.max(s.len, Math.min(most, (on[on.indexOf(i) + 1] ?? p.length) - i)) } : s)) };
}

/** Figures in sixteenths are over before a voice has said or slid anything: those voices are for the other lines. */
const spoken = (track: ModuleState, mix: Mix | undefined): Mix | undefined => (mix && ['cell', 'arp'].includes(String(track.params.mode)) ? { solo: 4, fm: 1, shelf: 1 } : mix);

/** Gives a Bass or Lead its sound: often another source beside it. `name`: this one, instead of a draw from the style. */
export function dress(p: Patch, track: ModuleState, g: Genre, rng: Rng, name?: VoiceName): Patch {
  const fam = family(g);
  const low = track.type === 'bass';
  const mixes = low ? BASS_MIX : LEAD_MIX;
  const mix = (g.character && spoken(track, mixes[`${fam}:${g.character}`])) || mixes[fam];
  // (chords stay with the module that can play three notes at once, except in hard techno, whose stabs are screeches; a 303 line has its
  // own way of being split up)
  if (track.locked || (!name && !mix) || (low && track.params.style === 'acid') || (!low && track.params.mode === 'stab' && fam !== 'hardtechno') || deskOf(p, track)) return p;
  const pick = name ?? rng.weighted(Object.entries(mix) as [VoiceName, number][]);
  if (pick === 'solo') return p;
  const outs = p.cables.filter((c) => c.from.module === track.id && c.from.port === 'out');
  if (!outs.length) return p;
  const made = make(pick, low, fam, rng, g.character === 'calm');
  // a bass an octave down: its character stays where it was, in the middle
  if (low && track.params.octave === 0) for (const m of made.modules) for (const k of ['coarse', 'tune']) if (typeof m.params[k] === 'number') m.params = { ...m.params, [k]: Math.min(24, (m.params[k] as number) + (m.type === 'acid' ? 0 : 12)) };
  const base = createModule('mixer', 0, 0);
  const desk: ModuleState = {
    ...base,
    params: { ...base.params, part: true, level1: pick === 'wobble' ? 0.38 : pick === 'glide' || pick === 'robot' ? r2(rng.range(0.14, 0.24)) : low ? r2(SUB_LEVEL * (MID_BASS.includes(fam) ? 0.85 : 1)) : r2(rng.range(0.35, 0.55)), level2: made.level, master: 0.8, ...(low ? {} : { pan2: r2(rng.range(0.08, 0.25) * (rng.chance(0.5) ? 1 : -1)) }) },
  };
  const body: Params = low
    ? { ...subTone(rng), level: 0.8 }
    : fam === 'hardstyle' ? { wave: 'saw', wave2: 'saw', cutoff: Math.round(rng.range(4000, 8000)), res: 1, envAmt: 0.2, fmAmt: 0, level: 0.6 }
    : { wave: rng.pick(['triangle', 'sine', 'triangle', 'square']), wave2: 'none', cutoff: Math.round(rng.range(900, 2200)), res: 1, envAmt: 0.2, fmAmt: 0, level: 0.6 };
  const at = (m: ModuleState, x: number): ModuleState => ({ ...m, x, y, ...(track.rack ? { rack: track.rack } : {}) });
  const y = snap(Math.max(...p.modules.filter((m) => m.rack === track.rack).map((m) => m.y + estimateHeight(m.type))) + 60);
  let x = track.x;
  const funnel = made.gates ? createModule('funnel', 0, 0) : undefined;
  const clock = made.bars && p.modules.find((m) => m.type === 'clock' && m.rack === track.rack);
  const four = clock ? { ...createModule('euclid', 0, 0), params: { ...createModule('euclid', 0, 0).params, steps: 1, pulses: 1 } } : undefined;
  const placed = [...(funnel ? [funnel] : []), ...(four ? [four] : []), ...made.modules, desk].map((m) => {
    const q = at(m, x);
    x += SPECS[m.type].width + 12;
    return q;
  });
  const cable = (a: string, ap: string, b: string, bp: string) => ({ id: newId('c'), from: { module: a, port: ap }, to: { module: b, port: bp } });
  const moved = new Set(outs.map((c) => c.id));
  return {
    ...p,
    modules: [...p.modules.map((m) => (m.id === track.id ? { ...m, params: { ...m.params, ...body }, ...(pick === 'robot' || pick === 'glide' ? { pattern: held(m.pattern, pick === 'robot' ? 3 : 5) } : {}) } : m)), ...placed],
    cables: [
      ...p.cables.map((c) => (moved.has(c.id) ? { ...c, from: { module: desk.id, port: 'out' } } : c)),
      ...(funnel ? [cable(track.id, 'nout', funnel.id, 'note')] : []),
      ...made.notes.map(([m, port]) => cable(funnel?.id ?? track.id, 'nout', m.id, port)),
      ...(made.gates ?? []).map(([m, port]) => cable(funnel!.id, 'hit', m.id, port)),
      ...made.wires.map(([a, ap, b, bp]) => cable(a.id, ap, b.id, bp)),
      ...(four ? [cable(clock!.id, 'bar4', four.id, 'clk'), ...made.bars!.map(([m, port]) => cable(four.id, 'hit', m.id, port))] : []),
      cable(track.id, 'out', desk.id, 'in1'),
      cable(made.out.id, 'out', desk.id, 'in2'),
    ],
  };
}

/** The bass and the lead of a fresh rack, dressed. At most one of them gets extra modules when the rack is large already. */
export function dressRack(p: Patch, g: Genre, rng: Rng, crowded: boolean): Patch {
  const one = (q: Patch, type: 'bass' | 'lead', r: Rng) => {
    const m = q.modules.find((x) => x.type === type && !x.locked && x.rack !== 'master');
    return m ? dress(q, m, g, r) : q;
  };
  // (hardstyle: the tune gets the modules, and the overdrive behind the bass is its character; hard techno has little bass to dress.
  // The Bass button offers the others)
  const bass = family(g) === 'hardstyle' || family(g) === 'hardtechno' ? p : one(p, 'bass', rng.fork(0xba55));
  const r = rng.fork(0x1ead);
  if (bass !== p && crowded && r.chance(0.85)) return bass;
  return one(bass, 'lead', r);
}

const BODY = ['wave', 'wave2', 'octave', 'sub', 'cutoff', 'res', 'envAmt', 'decay', 'drive', 'glide', 'level', 'fmAmt'];
/** New knobs for a Bass or Lead that is the sub or the body under another source: its sound stays that. */
export function keepBody(p: Pick<Patch, 'modules' | 'cables'>, m: ModuleState, fresh: Params): Params {
  if (!deskOf(p, m)) return fresh;
  return { ...fresh, ...Object.fromEntries(BODY.flatMap((k) => (m.params[k] === undefined ? [] : [[k, m.params[k]]]))) };
}
