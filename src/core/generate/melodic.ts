// Melodic pattern generators for bass, lead and sequencer. Degrees are relative to chord root.
import { Rng } from '../rng';
import type { NotePattern, Step } from '../types';

const rest = (): Step => ({ w: 0, deg: 0, oct: 0, len: 1, acc: false, slide: false });

function blank(len: number): Step[] {
  return Array.from({ length: len }, rest);
}

function put(steps: Step[], s: number, st: Partial<Step>) {
  steps[s % steps.length] = { ...rest(), w: 1, ...st };
}

const CHORD_TONES = [0, 0, 0, 2, 4, 4, 7];

export function generateBass(rng: Rng, style: string): NotePattern {
  const len = 16;
  const steps = blank(len);
  switch (style) {
    case 'rolling':
      for (let b = 0; b < 4; b++)
        for (const o of [1, 2, 3]) put(steps, b * 4 + o, { w: o === 2 ? 1 : rng.range(0.6, 1), deg: rng.chance(0.85) ? 0 : rng.pick([2, 4, -1]), oct: rng.chance(0.1) ? 1 : 0, acc: o === 2 });
      break;
    case 'acid':
      for (let s = 0; s < len; s++) {
        if (rng.chance(0.25) && s % 4 === 0) continue;
        put(steps, s, {
          w: rng.range(0.35, 1),
          deg: rng.weighted([[0, 5], [2, 1], [4, 2], [-1, 1], [5, 1], [7, 2], [3, 1]]),
          oct: rng.chance(0.25) ? 1 : 0,
          acc: rng.chance(0.3),
          slide: rng.chance(0.3),
        });
      }
      break;
    case 'sub':
      put(steps, 0, { len: rng.pick([4, 6, 8]), w: 1 });
      put(steps, rng.pick([8, 10]), { len: rng.pick([2, 4]), w: 0.9, deg: rng.pick([0, 0, 4]) });
      if (rng.chance(0.5)) put(steps, 14, { w: 0.5, deg: rng.pick([0, -1, 2]) });
      break;
    case 'house':
      for (const s of [0, 3, 6, 7, 10, 11, 14]) if (rng.chance(0.65)) put(steps, s, { w: rng.range(0.5, 1), deg: rng.pick([0, 0, 4, 7, 2]), len: rng.pick([1, 1, 2]) });
      put(steps, 3, { w: 1, deg: 0, len: 2 });
      break;
    case 'pulse':
      for (let s = 0; s < len; s++) if (s % 4 !== 0) put(steps, s, { w: s % 2 === 0 ? 1 : 0.6, deg: 0, oct: s % 4 === 2 && rng.chance(0.2) ? 1 : 0 });
      break;
    case 'octave':
      // bouncing 8th-note octaves (synth pop / italo)
      for (let s = 0; s < len; s += 2) put(steps, s, { w: 1, deg: 0, oct: (s / 2) % 2, acc: s % 4 === 0 });
      if (rng.chance(0.5)) for (let s = 1; s < len; s += 4) put(steps, s, { w: rng.range(0.3, 0.6), deg: 0, oct: 1 });
      break;
    case 'eighths':
      // straight driving 8ths on the root, a passing tone at the end of the bar
      for (let s = 0; s < len; s += 2) put(steps, s, { w: 1, deg: 0, acc: s % 8 === 0 });
      put(steps, 14, { w: 0.8, deg: rng.pick([2, 4, -1, 5]) });
      break;
    case 'arpbass': {
      // sequenced 16th arpeggio over chord tones
      const cell = rng.pick([[0, 2, 4, 2], [0, 4, 7, 4], [0, 0, 4, 7], [0, 7, 4, 2]]);
      for (let s = 0; s < len; s++) put(steps, s, { w: s % 2 === 0 ? 1 : rng.range(0.5, 0.85), deg: cell[s % 4] % 7, oct: cell[s % 4] >= 7 ? 1 : 0, acc: s % 4 === 0 });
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
      for (let s = 0; s < len; s++) put(steps, s, { w: s % 2 === 0 ? 1 : rng.range(0.45, 0.95), acc: s % 4 === 0 });
      break;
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
      const spots = rng.pick([[2, 6, 10, 14], [3, 6, 11, 14], [2, 7, 10], [0, 3, 6, 10, 13]]);
      for (const s of spots) put(steps, s, { w: rng.range(0.7, 1), len: rng.pick([1, 1, 2]), acc: rng.chance(0.4) });
      break;
    }
    case 'riff': {
      const cellLen = rng.pick([3, 3, 4, 5]);
      const cell = Array.from({ length: cellLen }, () => ({ on: rng.chance(0.75), deg: rng.pick([0, 2, 4, 7, 5, -1]), oct: rng.chance(0.2) ? 1 : 0 }));
      cell[0].on = true;
      for (let s = 0; s < len; s++) {
        const c = cell[s % cellLen];
        if (c.on) put(steps, s, { w: s % cellLen === 0 ? 1 : 0.75, deg: c.deg, oct: c.oct });
      }
      break;
    }
    case 'melody':
    default: {
      // 8-step motif, second half is a variation (call & response)
      let deg = rng.pick([0, 2, 4]);
      let s = 0;
      const motif: { s: number; deg: number; len: number }[] = [];
      while (s < 8) {
        const l = rng.weighted([[1, 3], [2, 4], [3, 2], [4, 1]] as [number, number][]);
        if (rng.chance(0.72)) motif.push({ s, deg, len: l });
        s += l;
        deg = rng.chance(0.6) ? deg + rng.pick([-1, 1, -2, 2]) : rng.pick(CHORD_TONES);
        deg = Math.max(-3, Math.min(9, deg));
      }
      if (motif.length === 0) motif.push({ s: 0, deg: 0, len: 2 });
      for (const m of motif) put(steps, m.s, { w: m.s === 0 ? 1 : rng.range(0.55, 1), deg: m.deg, len: m.len });
      for (const m of motif) {
        const vary = rng.chance(0.4);
        put(steps, m.s + 8, { w: rng.range(0.5, 1), deg: vary ? m.deg + rng.pick([-2, 2, 1]) : m.deg, len: m.len });
      }
      break;
    }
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
