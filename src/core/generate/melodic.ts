// Melodic pattern generators for bass, lead and sequencer. Degrees are relative to chord root.
import { Rng } from '../rng';
import { toScale, writeBass, writeLead, type Tonal } from './lines';
import { writeAcid } from './phrases';
import type { NotePattern, Step } from '../types';

const rest = (): Step => ({ w: 0, deg: 0, oct: 0, len: 1, acc: false, slide: false });

function blank(len: number): Step[] {
  return Array.from({ length: len }, rest);
}

function put(steps: Step[], s: number, st: Partial<Step>) {
  steps[s % steps.length] = { ...rest(), w: 1, ...st };
}

/** A bass line for one of the styles of the Bass module: a phrase of two or four bars (lines.ts). */
export function generateBass(rng: Rng, style: string, tonal?: Tonal): NotePattern {
  if (style !== 'acid') return writeBass(rng, style, tonal);
  // a 303 loops a bar; its second one keeps the opening and turns
  const pool = rng.pick([[0, 7, 2, 4, 6], [0, 2, 3, 7], [0, 4, 6, 7, 2], [0, 1, 7, 4], [0, 6, 7, 3]]).map((d) => (tonal ? toScale(d, tonal.scale) : d));
  const a = writeAcid(rng, pool);
  const b = writeAcid(rng, pool);
  const steps = [...a.steps, ...a.steps.slice(0, 10).map((x) => ({ ...x })), ...b.steps.slice(10)];
  if (steps[25].slide && steps[26].w === 0) steps[25].slide = false;
  return { kind: 'notes', length: 32, steps };
}

/** A line for one of the modes of the Lead module: two or four bars. */
export const generateLead = (rng: Rng, mode: string, tonal?: Tonal): NotePattern => writeLead(rng, mode, tonal);

/** Euclidean rhythm: `pulses` hits spread as evenly as possible over `length` steps. */
export const euclidHit = (step: number, length: number, pulses: number): boolean => pulses > 0 && (step * pulses) % length < pulses;

/** With `euclid` > 0 the pattern holds exactly that many evenly spread notes (every one plays); otherwise every step is a candidate, as before. */
export function generateSequence(rng: Rng, length: number, range: number, mode: string, euclid = 0): NotePattern {
  const steps = blank(length);
  // the notes come from a figure that returns, now and then with another note in it
  const cell = Array.from({ length: Math.min(length, rng.pick([3, 4, 5, 6, 8, 8])) }, (_, i) => ({ on: i === 0 || rng.chance(0.62), deg: 0 }));
  let deg = rng.pick([0, 0, 2, 4]);
  for (const c of cell) {
    c.deg = deg;
    deg = Math.max(-2, Math.min(range, deg + rng.pick([-2, -1, 1, 2, 2, 4, -3])));
  }
  for (let s = 0; s < length; s++) {
    if (euclid > 0 && !euclidHit(s, length, Math.min(euclid, length))) continue;
    const strong = s % 4 === 0;
    const c = cell[(s % 16) % cell.length];
    const w = euclid > 0 ? 1 : strong ? rng.range(0.6, 1) : rng.range(0.1, 0.9);
    if (mode === 'drums') {
      put(steps, s, { w, deg: rng.weighted([[0, strong ? 5 : 1], [1, 1], [2, 1], [3, 3], [4, 1], [5, 2]]), acc: strong });
    } else if (mode === 'rhythmic') {
      put(steps, s, { w: euclid > 0 ? 1 : c.on ? 0.95 : 0.4, deg: s % 16 >= 12 && c.deg > 0 ? c.deg : 0, acc: s % cell.length === 0, len: 1 });
    } else {
      const turn = s >= length - 3 && length > 8;
      put(steps, s, { w: euclid > 0 ? 1 : c.on ? 1 : 0.45, deg: turn ? rng.pick([0, 2, 4]) : c.deg, acc: s % cell.length === 0, slide: rng.chance(0.08), len: rng.chance(0.2) ? 2 : 1 });
    }
  }
  return { kind: 'notes', length, steps };
}

export function generateProgression(rng: Rng, options: number[][]): number[] {
  return [...rng.pick(options)];
}
