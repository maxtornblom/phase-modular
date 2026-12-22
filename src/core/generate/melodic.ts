// Melodic pattern generators for bass, lead and sequencer. Degrees are relative to chord root.
import { Rng } from '../rng';
import { bestOf, musicality, writeAcid, writeTune } from './phrases';
import type { NotePattern, Step } from '../types';

const rest = (): Step => ({ w: 0, deg: 0, oct: 0, len: 1, acc: false, slide: false });

function blank(len: number): Step[] {
  return Array.from({ length: len }, rest);
}

function put(steps: Step[], s: number, st: Partial<Step>) {
  steps[s % steps.length] = { ...rest(), w: 1, ...st };
}

export function generateBass(rng: Rng, style: string): NotePattern {
  const len = 16;
  const steps = blank(len);
  switch (style) {
    case 'rolling': {
      // the 16ths between the kicks, in one of several gaits; now and then a passing note, always at the same place
      const gait = rng.pick([[1, 2, 3], [1, 2, 3], [2, 3], [1, 3], [1, 2], [2, 3], [2]]);
      const odd = rng.pick([gait, gait, [2], [1, 2, 3], []]); // the last beat of the bar may break step
      const at = rng.pick([-1, -1, 1, 2, 3]);
      const other = rng.pick([2, 4, -1, 6, 3]);
      const up = rng.chance(0.25) ? rng.pick([1, 3]) : -1;
      for (let b = 0; b < 4; b++)
        for (const o of b === 3 ? odd : gait) put(steps, b * 4 + o, { w: o === 2 ? 1 : rng.range(0.75, 1), deg: b === at ? other : 0, oct: b === up && o === 3 ? 1 : 0, acc: o === 2 });
      if (!steps.some((x) => x.w > 0)) put(steps, 2, {});
      break;
    }
    case 'acid':
      return writeAcid(rng, rng.pick([[0, 7, 2, 4, 6], [0, 2, 3, 7], [0, 4, 6, 7, 2], [0, 1, 7, 4], [0, 6, 7, 3]]));
    case 'sub':
      for (const [at, l, deg] of rng.pick([
        [[0, 6, 0], [8, 4, 0]], [[0, 8, 0], [10, 3, 4]], [[0, 4, 0], [6, 2, 0], [10, 4, 0]], [[0, 3, 0], [3, 3, 0], [8, 6, 4]], [[0, 10, 0], [12, 3, -1]], [[2, 4, 0], [8, 2, 0], [11, 4, 2]], [[0, 6, 0], [7, 2, 0], [10, 4, -3]],
      ])) put(steps, at, { len: l, w: at === 0 ? 1 : 0.9, deg });
      if (rng.chance(0.4)) put(steps, 14, { w: 0.7, deg: rng.pick([0, -1, 2, 4]) });
      break;
    case 'dub': {
      // a dub bass line: heavy, round, few notes and a hole where the ear expects one; the answer may differ
      const line = rng.pick([
        [[0, 3, 0], [3, 2, 0], [6, 2, 2], [8, 4, 4]], [[2, 2, 0], [4, 2, 0], [6, 2, 2], [10, 2, 0], [12, 3, -3]], [[0, 2, 0], [4, 2, 4], [6, 2, 2], [8, 6, 0]],
        [[0, 4, 0], [6, 1, 0], [7, 3, 0], [12, 2, 4], [14, 2, 2]], [[4, 2, 0], [6, 2, 0], [8, 3, 2], [12, 3, 0]], [[0, 2, 0], [3, 2, 0], [6, 4, -1], [11, 1, -3], [12, 4, 0]],
        [[0, 3, 0], [4, 2, 2], [6, 2, 4], [8, 2, 7], [12, 3, 4]], [[2, 3, 0], [6, 2, -3], [8, 5, 0], [14, 2, 2]],
      ]);
      const by = rng.pick([0, 0, 0, 2]);
      for (const [at, l, deg] of line) put(steps, (at + by) % 16, { w: 1, len: l, deg, acc: at % 8 === 0 });
      break;
    }
    case 'house': {
      const line = rng.pick([[0, 3, 6, 10], [0, 3, 7, 10, 14], [3, 6, 11, 14], [0, 6, 7, 10], [2, 3, 6, 10, 11], [0, 5, 6, 10, 13], [0, 3, 6, 8, 11, 14], [3, 7, 10, 15]]);
      const tones = rng.pick([[0, 0, 4, 7], [0, 7, 0, 4], [0, 2, 4, 0], [0, 0, 0, 6], [0, 7, 6, 4], [0, 0, 2, 4]]);
      line.forEach((s, k) => put(steps, s, { w: k === 0 ? 1 : rng.range(0.75, 1), deg: tones[k % 4] % 7, oct: tones[k % 4] >= 7 ? 1 : 0, len: rng.pick([1, 1, 2]) }));
      break;
    }
    case 'pulse': {
      const shape = rng.pick(['plain', 'plain', 'octave', 'walk', 'gaps']);
      const walk = rng.pick([2, 4, -1, 6]);
      for (let s = 0; s < len; s++) {
        if (s % 4 === 0 || (shape === 'gaps' && s % 8 === 5)) continue;
        put(steps, s, { w: s % 2 === 0 ? 1 : 0.8, deg: shape === 'walk' && s >= 12 ? walk : 0, oct: shape === 'octave' && s % 4 === 2 ? 1 : 0, acc: s % 4 === 2 });
      }
      break;
    }
    case 'octave': {
      // bouncing 8th-note octaves (synth pop / italo); the last beat may step to the next chord or run in 16ths
      const bounce = rng.pick([[0, 1, 0, 1], [0, 1, 0, 1], [0, 0, 1, 0], [0, 1, 1, 0], [0, 0, 1, 1]]);
      const last = rng.pick([0, 0, 4, -1, 2, 5]);
      for (let s = 0; s < len; s += 2) put(steps, s, { w: 1, deg: s >= 12 ? last : 0, oct: bounce[(s / 2) % 4], acc: s % 4 === 0 });
      const run = rng.pick([[], [], [3, 11], [7, 15], [1, 5, 9, 13], [13, 15], [3, 7, 11, 15]]);
      for (const s of run) put(steps, s, { w: 0.85, deg: s >= 12 ? last : 0, oct: 1 });
      break;
    }
    case 'eighths': {
      // driving 8ths on the root; where they step away from it, and to what, is the line
      const walk = rng.pick([[[14, 2]], [[14, 4]], [[12, 2], [14, 4]], [[6, 2], [14, -1]], [[12, -1], [14, -1]], [[8, 4], [10, 4]], [[4, 2], [6, 2], [12, 4], [14, 4]], [[14, 5]], [[10, 2], [12, 3], [14, 4]]]);
      const drop = rng.pick([-1, -1, -1, 4, 8, 6, 10]);
      for (let s = 0; s < len; s += 2) if (s !== drop) put(steps, s, { w: 1, deg: walk.find(([at]) => at === s)?.[1] ?? 0, acc: s % 8 === 0 });
      if (rng.chance(0.3)) for (const s of rng.pick([[7], [15], [7, 15], [3, 11]])) put(steps, s, { w: 0.8, deg: 0 });
      break;
    }
    case 'arpbass': {
      // sequenced 16th arpeggio over chord tones
      const cell = rng.pick([[0, 2, 4, 2], [0, 4, 7, 4], [0, 0, 4, 7], [0, 7, 4, 2], [0, 0, 7, 0], [0, 4, 0, 7], [0, 2, 4, 7], [0, 7, 0, 4], [7, 4, 2, 0]]);
      const skip = rng.pick([[], [], [3, 11], [7, 15], [6, 14], [5, 13]]);
      for (let s = 0; s < len; s++) if (!skip.includes(s)) put(steps, s, { w: s % 2 === 0 ? 1 : rng.range(0.6, 0.9), deg: cell[s % 4] % 7, oct: cell[s % 4] >= 7 ? 1 : 0, acc: s % 4 === 0 });
      break;
    }
    case 'minimal': {
      const n = rng.int(2, 4);
      for (let i = 0; i < n; i++) put(steps, rng.pick([2, 3, 6, 7, 9, 10, 11, 14, 15]), { w: rng.range(0.6, 1), deg: rng.pick([0, 0, -3, 2]), len: rng.pick([1, 2]) });
      break;
    }
    case 'reese':
      // long sustained root notes with slow movement — DnB reese bass pattern
      put(steps, 0, { len: rng.pick([6, 8]), w: 1, deg: 0 });
      put(steps, rng.pick([8, 9]), { len: rng.pick([4, 6]), w: 0.9, deg: rng.pick([0, 0, -3]) });
      if (rng.chance(0.5)) put(steps, 14, { w: 0.6, deg: rng.pick([-1, 2, -3]) });
      break;
    case 'stepbass': {
      // syncopated 16ths skipping the grid — UK Garage feel
      const slots = [0, 2, 3, 6, 8, 10, 11, 14];
      for (const s of slots) if (rng.chance(0.65)) put(steps, s, { w: s % 4 === 0 ? 1 : rng.range(0.5, 0.9), deg: rng.pick([0, 0, 4, 7]), len: rng.pick([1, 1, 2]) });
      put(steps, 0, { w: 1, deg: 0, len: 1 });
      break;
    }
    case 'robot': {
      // Kraftwerk-style sequenced bass: one fixed 8th-note figure with octave jumps, repeated exactly
      const figure = rng.pick([
        [[0, 0], [0, 1], [0, 0], [0, 1], [0, 0], [0, 1], [0, 0], [0, 1]],
        [[0, 0], [0, 0], [0, 1], [0, 0], [4, 0], [0, 0], [0, 1], [-1, 0]],
        [[0, 0], [0, 1], [4, 0], [0, 1], [0, 0], [0, 1], [5, 0], [4, 0]],
        [[0, 0], [0, 0], [0, 1], [0, 1], [-3, 0], [-3, 0], [-3, 1], [-1, 0]],
      ]);
      const doubled = rng.chance(0.3);
      figure.forEach(([deg, oct], i) => {
        put(steps, i * 2, { w: 1, deg, oct, acc: i % 4 === 0 });
        if (doubled) put(steps, i * 2 + 1, { w: 1, deg, oct });
      });
      break;
    }
    case 'offbeat':
    default:
      for (const s of [2, 6, 10, 14]) put(steps, s, { w: 1, deg: rng.chance(0.8) ? 0 : rng.pick([2, 4, 7]), len: rng.pick([1, 2]), acc: s === 6 || s === 14 });
      if (rng.chance(0.5)) put(steps, rng.pick([3, 11, 15]), { w: rng.range(0.4, 0.7), deg: rng.pick([0, 4, 7]) });
      break;
  }
  return { kind: 'notes', length: len, steps };
}

export function generateLead(rng: Rng, mode: string): NotePattern {
  const len = 16;
  const steps = blank(len);
  switch (mode) {
    case 'arp':
    {
      const gaps = rng.pick([[], [], [3, 11], [2, 5, 10, 13], [7, 15], [1, 4, 7, 9, 12, 15], [6, 7, 14, 15], [3, 7, 11, 15]]);
      const accents = rng.pick([[0, 4, 8, 12], [0, 3, 6, 8, 11, 14], [0, 6, 12], [2, 6, 10, 14]]);
      for (let s = 0; s < len; s++) if (!gaps.includes(s)) put(steps, s, { w: s % 2 === 0 ? 1 : rng.range(0.6, 0.95), acc: accents.includes(s) });
      break;
    }
    case 'cell': {
      // Kraftwerk-style sequence: a fixed figure of chord tones locked to the bar, repeated exactly
      const cellLen = rng.pick([4, 8, 8, 16]);
      const grid = cellLen === 16 ? 1 : rng.pick([1, 2]);
      const tones = [0, 0, 2, 4, 4, 7];
      const cell = Array.from({ length: cellLen }, () => ({ deg: rng.pick(tones), oct: rng.chance(0.3) ? 1 : 0 }));
      cell[0] = { deg: 0, oct: 0 };
      for (let s = 0; s < len; s += grid) {
        const c = cell[(s / grid) % cellLen];
        put(steps, s, { w: 1, deg: c.deg, oct: c.oct, acc: s % 4 === 0, len: grid });
      }
      break;
    }
    case 'stab': {
      const spots = rng.pick([[2, 6, 10, 14], [3, 6, 11, 14], [2, 7, 10], [0, 3, 6, 10, 13], [3, 10], [0, 3, 8, 11], [2, 5, 10, 13], [6, 14], [0, 6, 12], [2, 3, 10], [4, 7, 12, 15], [1, 4, 9, 14], [0, 5, 10]]);
      const move = rng.pick([[0], [0], [0, 0, 0, 1], [0, -1], [0, 2, 0], [0, 0, -2]]); // the chord itself may shift under the rhythm
      spots.forEach((s, k) => put(steps, s, { w: rng.range(0.8, 1), deg: move[k % move.length], len: rng.pick([1, 1, 2]), acc: rng.chance(0.4) }));
      break;
    }
    case 'riff': {
      const write = (): NotePattern => {
        const out = blank(len);
        const cellLen = rng.pick([3, 3, 4, 5, 6, 8]);
        const tones = rng.pick([[0, 2, 4, 7], [0, 4, 5, 7], [0, 2, 3, 4], [0, 6, 7, 4], [0, -1, 2, 4]]);
        const cell = Array.from({ length: cellLen }, (_, i) => ({ on: i === 0 || rng.chance(0.62), deg: i === 0 ? 0 : rng.pick(tones), oct: rng.chance(0.15) ? 1 : 0 }));
        const turn = rng.chance(0.5) ? rng.pick(tones) : 0;
        for (let s = 0; s < len; s++) {
          const c = cell[s % cellLen];
          if (c.on) put(out, s, { w: s % cellLen === 0 ? 1 : 0.8, deg: s >= 12 && turn ? turn : c.deg, oct: c.oct, acc: s % cellLen === 0 });
        }
        return { kind: 'notes', length: len, steps: out };
      };
      return bestOf(5, write, musicality);
    }
    case 'melody':
    default:
      return writeTune(rng);
  }
  return { kind: 'notes', length: len, steps };
}

/** Euclidean rhythm: `pulses` hits spread as evenly as possible over `length` steps. */
export const euclidHit = (step: number, length: number, pulses: number): boolean => pulses > 0 && (step * pulses) % length < pulses;

/** With `euclid` > 0 the pattern holds exactly that many evenly spread notes (every one plays); otherwise every step is a candidate, as before. */
export function generateSequence(rng: Rng, length: number, range: number, mode: string, euclid = 0): NotePattern {
  const steps = blank(length);
  let deg = 0;
  for (let s = 0; s < length; s++) {
    if (euclid > 0 && !euclidHit(s, length, Math.min(euclid, length))) continue;
    const strong = s % 4 === 0;
    const w = euclid > 0 ? 1 : strong ? rng.range(0.6, 1) : rng.range(0.1, 0.9);
    if (mode === 'drums') {
      put(steps, s, { w, deg: rng.weighted([[0, strong ? 5 : 1], [1, 1], [2, 1], [3, 3], [4, 1], [5, 2]]), acc: strong });
    } else if (mode === 'rhythmic') {
      put(steps, s, { w, deg: rng.chance(0.8) ? 0 : rng.pick([4, 7]), acc: rng.chance(0.3), len: 1 });
    } else {
      deg = rng.chance(0.65) ? deg + rng.pick([-2, -1, 1, 2]) : rng.int(0, range);
      deg = Math.max(-2, Math.min(range, deg));
      put(steps, s, { w, deg, acc: strong, slide: rng.chance(0.12), len: rng.chance(0.2) ? 2 : 1 });
    }
  }
  return { kind: 'notes', length, steps };
}

export function generateProgression(rng: Rng, options: number[][]): number[] {
  return [...rng.pick(options)];
}
