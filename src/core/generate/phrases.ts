// What makes a line a tune: short figures that come back changed, mostly small steps, a leap answered the other way, one
// high point, an end that settles. Lines are written from rhythm and contour figures and the best of several is kept
// (musicality), so a random melody is one you could hum.
import { Rng } from '../rng';
import type { NotePattern, Step } from '../types';

export const rest = (): Step => ({ w: 0, deg: 0, oct: 0, len: 1, acc: false, slide: false });
const pitch = (s: Step): number => s.deg + 7 * s.oct;

/** Rhythm figures over 8 steps (a half bar in 16ths), each a list of onsets. */
const RHYTHMS: number[][] = [
  [0, 3, 6], [0, 2, 3, 6], [0, 3, 4, 6], [0, 4, 6, 7], [0, 6], [0, 2, 4, 7], [0, 3, 5, 6], [2, 3, 6], [0, 1, 3, 6], [0, 5, 6], [2, 5, 7], [0, 2, 5], [0, 4], [3, 4, 6, 7], [0, 3, 7], [2, 4, 6],
];
/** Shapes a figure's pitches follow, as steps from its first note (read round and round when the figure is longer). */
const CONTOURS: number[][] = [
  [0, 1, 2, 4], [0, 2, 1, 0], [0, -1, -2, 0], [0, 4, 2, 1], [0, 0, 2, 1], [0, 2, 4, 2], [0, -1, 0, 2], [0, 0, 0, 3], [0, 3, 2, 0], [0, 1, 0, -2], [0, 4, 3, 4], [0, -2, 0, 1],
];

/**
 * How much a line behaves like a tune, 0 (noise) to 1. It looks at one pass of the pattern, notes that are likely to play.
 */
export function musicality(p: NotePattern): number {
  const notes = p.steps.slice(0, p.length).map((s, i) => ({ i, p: pitch(s), w: s.w, len: s.len })).filter((n) => n.w > 0.3);
  if (notes.length < 2) return 0;
  const near = (x: number, lo: number, hi: number, soft: number) => Math.max(0, 1 - Math.max(0, lo - x, x - hi) / soft);
  const jumps = notes.slice(1).map((n, k) => n.p - notes[k].p);
  const small = jumps.filter((j) => Math.abs(j) <= 2).length / jumps.length;
  let leaps = 0;
  let answered = 0;
  jumps.forEach((j, k) => {
    if (Math.abs(j) < 4) return;
    leaps++;
    if (k + 1 >= jumps.length || jumps[k + 1] * j <= 0) answered++;
  });
  const top = Math.max(...notes.map((n) => n.p));
  const range = top - Math.min(...notes.map((n) => n.p));
  const peaks = notes.filter((n, k) => n.p === top && (k === 0 || notes[k - 1].p !== top)).length;
  // the second half of the line should remember the first: same places, not all the same notes
  const half = p.length / 2;
  const a = notes.filter((n) => n.i < half);
  const b = notes.filter((n) => n.i >= half);
  const places = new Set(a.map((n) => n.i));
  const same = b.filter((n) => places.has(n.i - half)).length / Math.max(1, Math.max(a.length, b.length));
  const twin = b.filter((n) => a.some((m) => m.i === n.i - half && m.p === n.p)).length / Math.max(1, b.length);
  const home = (n: { p: number }) => [0, 2, 4].includes(((n.p % 7) + 7) % 7);
  const off = notes.filter((n) => n.i % 4 !== 0).length / notes.length;
  const distinct = new Set(notes.map((n) => n.p)).size;
  return (
    0.12 * near(notes.length / (p.length / 16), 4, 10, 4) +
    0.16 * near(small, 0.45, 0.9, 0.4) +
    0.1 * (leaps ? answered / leaps : 1) +
    0.12 * near(range, 3, 9, 5) +
    0.08 * near(peaks, 1, 2, 3) +
    0.14 * near(same, 0.5, 1, 0.5) +
    0.08 * (twin < 0.99 ? 1 : 0) +
    0.08 * (home(notes[0]) ? 1 : 0) +
    0.04 * (home(notes[notes.length - 1]) ? 1 : 0) +
    0.04 * near(off, 0.3, 0.75, 0.3) +
    0.04 * near(distinct, 3, 6, 3)
  );
}

/** The best of `n` tries. */
export function bestOf<T>(n: number, make: () => T, score: (x: T) => number): T {
  let best = make();
  let top = score(best);
  for (let i = 1; i < n; i++) {
    const x = make();
    const s = score(x);
    if (s > top) [best, top] = [x, s];
  }
  return best;
}

/** One melody of 16 steps: a half-bar figure, then its answer (the same figure moved, turned over or with a new ending). */
function tune(rng: Rng): NotePattern {
  const steps = Array.from({ length: 16 }, rest);
  const rhythm = rng.pick(RHYTHMS);
  const shape = rng.pick(CONTOURS);
  const from = rng.pick([0, 0, 2, 4, 4, 7]);
  const figure = rhythm.map((s, k) => ({ s, p: from + shape[k % shape.length] }));
  const how = rng.pick(['ending', 'ending', 'higher', 'lower', 'turned', 'thin'] as const);
  const move = how === 'higher' ? rng.pick([1, 2]) : how === 'lower' ? rng.pick([-1, -2]) : 0;
  const answer = figure
    .map((n, k) => ({ s: n.s, p: how === 'turned' ? from - (n.p - from) : n.p + move, last: k === figure.length - 1 }))
    .filter((n, k) => how !== 'thin' || k % 2 === 0 || n.last)
    .map((n) => (n.last ? { ...n, p: rng.pick([0, 0, 2, 4]) } : n));
  const all = [...figure, ...answer.map((n) => ({ s: n.s + 8, p: n.p }))];
  // sometimes a short run into the next bar
  if (rng.chance(0.3) && !all.some((n) => n.s >= 14)) all.push({ s: 14, p: rng.pick([1, 2, -1]) });
  all.forEach((n, k) => {
    const p = Math.max(-3, Math.min(10, n.p));
    const gap = (all[k + 1]?.s ?? 16) - n.s;
    steps[n.s] = { ...rest(), w: n.s % 8 === 0 ? 1 : rng.range(0.7, 1), deg: p, len: Math.max(1, Math.min(4, rng.chance(0.55) ? gap : 1)), acc: n.s % 8 === 0 };
  });
  return { kind: 'notes', length: 16, steps };
}

export const writeTune = (rng: Rng): NotePattern => bestOf(8, () => tune(rng), musicality);

/**
 * A 303 line from a cell of 3 to 8 steps that repeats with small changes, over few notes: `pool` holds the notes in the
 * order they matter, root first. Slides lead into accents, the way the machine is played.
 */
export function writeAcid(rng: Rng, pool: number[]): NotePattern {
  const few = rng.pick([2, 3, 3, 4]);
  const others = pool.slice(1);
  const used = [pool[0], ...Array.from({ length: Math.min(few - 1, others.length) }, () => others.splice(rng.int(0, others.length - 1), 1)[0])];
  const len = rng.pick([3, 4, 5, 6, 8, 8, 8]);
  const busy = rng.range(0.55, 0.92);
  const cell = Array.from({ length: len }, (_, i) => ({
    on: i === 0 || rng.chance(busy),
    n: i === 0 || rng.chance(0.42) ? used[0] : rng.pick(used),
    oct: i > 0 && rng.chance(0.2) ? 1 : 0,
    acc: rng.chance(0.28),
    slide: rng.chance(0.24),
  }));
  const steps = Array.from({ length: 16 }, (_, s): Step => {
    const c = cell[s % len];
    // the last quarter turns: another note or an octave, so the bar has an end
    const turn = s >= 12 && rng.chance(0.4);
    return { ...rest(), w: (turn ? rng.chance(0.85) : c.on) ? 1 : 0, deg: turn ? rng.pick(used) : c.n, oct: turn && rng.chance(0.35) ? 1 : c.oct, acc: c.acc || (s % 4 === 0 && rng.chance(0.2)), slide: c.slide };
  });
  steps[0].w = 1;
  // a line that came out on one note jumps an octave on the way to the end
  const on = steps.filter((x) => x.w > 0);
  if (on.every((x) => x.deg === on[0].deg && x.oct === on[0].oct)) for (const x of on.slice(1).filter((_, i) => i % 3 === 1 || i === on.length - 2)) x.oct = 1;
  for (let s = 0; s < 16; s++) {
    const next = steps[(s + 1) % 16];
    if (steps[s].slide && (steps[s].w === 0 || next.w === 0)) steps[s].slide = false; // a slide needs a note to go to
    if (steps[s].slide && rng.chance(0.4)) next.acc = true;
  }
  return { kind: 'notes', length: 16, steps };
}
