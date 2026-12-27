// Bass and lead lines as phrases of two or four bars. Every line is a motif of a bar that is stated, answered, taken up again
// and turned round at the end (a run, an octave, a leading note into the next downbeat), with rests, ghost notes, accents
// that move against the beat and notes of different lengths. Each style has its own vocabulary.
//
// Pitches here are steps of a seven-note scale over the chord root (0 root, 2 third, 4 fifth, 6 seventh, 7 octave, -3 the
// fifth below, -1 the seventh below); toScale moves them to where the same notes are in a scale of five or six.
import { Rng } from '../rng';
import { SCALES } from '../theory';
import type { Harmony, NotePattern, Step } from '../types';
import { bestOf, musicality, rest } from './phrases';

/** What a line has to fit: the scale of the patch and its chords. Without it: a seven-note scale and one chord. */
export interface Tonal {
  scale: string;
  harmony: Pick<Harmony, 'progression' | 'barsPerChord'>;
}

interface Hit {
  s: number;
  d: number;
  len: number;
  /** 1 = always, 0.9 = the body of the line, less = ghost notes that a low DENS leaves out */
  w: number;
  acc: boolean;
  slide: boolean;
}
type Bar = Hit[];
/** Marks: a accent, g ghost, s slide into the next note. */
const n = (s: number, d: number, len = 1, marks = ''): Hit => ({ s, d, len, w: marks.includes('g') ? 0.74 : 0.95, acc: marks.includes('a'), slide: marks.includes('s') });
const bar = (...hits: [number, number, number?, string?][]): Bar => hits.map((h) => n(...h));
const copy = (b: Bar): Bar => b.map((h) => ({ ...h }));
const before = (b: Bar, s: number): Bar => copy(b.filter((h) => h.s < s));
const same = (a: Bar, b: Bar) => a.length === b.length && a.every((h, i) => h.s === b[i].s && h.d === b[i].d && h.len === b[i].len);
const has = (b: Bar, s: number) => b.some((h) => h.s === s);

const MINOR = [0, 2, 3, 5, 7, 8, 10];
/** The step of `scale` that lies where step `d` of a minor scale is. */
export function toScale(d: number, scale: string): number {
  const steps = SCALES[scale]?.steps ?? MINOR;
  if (steps.length === 7) return d;
  const oct = Math.floor(d / 7);
  const semis = MINOR[((d % 7) + 7) % 7];
  let best = 0;
  // (between two notes the lower one, but never the root: a leading note must lead)
  for (let i = 1; i <= steps.length; i++) {
    const at = i === steps.length ? 12 : steps[i];
    const was = best === steps.length ? 12 : steps[best];
    if (Math.abs(at - semis) < Math.abs(was - semis) || (best === 0 && semis > 0)) best = i;
  }
  return best + oct * steps.length;
}

/** Puts bars one after the other. A note ends where the next begins; a slide needs a note to go to. */
function lay(bars: Bar[], t?: Tonal): NotePattern {
  const length = bars.length * 16;
  const steps: Step[] = Array.from({ length }, rest);
  const at = new Map<number, Hit>();
  bars.forEach((b, i) => b.forEach((h) => h.s >= 0 && h.s < 16 && at.set(i * 16 + h.s, h)));
  const order = [...at.keys()].sort((a, b) => a - b);
  const L = t ? (SCALES[t.scale]?.steps.length ?? 7) : 7;
  order.forEach((s, k) => {
    const h = at.get(s)!;
    const next = k + 1 < order.length ? order[k + 1] : length + order[0];
    const len = Math.max(1, Math.min(h.len, next - s));
    const d = t ? toScale(h.d, t.scale) : h.d;
    // an octave up is written as one, so the step editor and a change of scale keep it
    const oct = d >= L ? 1 : 0;
    steps[s] = { ...rest(), w: h.w, deg: d - oct * L, oct, len, acc: h.acc, slide: h.slide && s + len === next && next < length };
  });
  return { kind: 'notes', length, steps };
}

/** Accents that fall on every n-th note, so they wander against the bar and come home with the phrase. */
function wander(bars: Bar[], every: number): Bar[] {
  let k = 0;
  return bars.map((b) => [...b].sort((x, y) => x.s - y.s).map((h) => ({ ...h, acc: k++ % every === 0 })));
}

/** How the bars of a phrase follow from its motif `a`: stated, answered (`b`), taken up again (`c`), turned round (`end`). */
function phrase(rng: Rng, long: number, a: Bar, b: () => Bar, end: () => Bar, c: () => Bar = () => copy(a)): Bar[] {
  const four = rng.chance(long);
  const middle = four ? [b(), c()] : [];
  let last = end();
  // an end that came out as the beginning is none
  for (let k = 0; k < 4 && same(last, a); k++) last = end();
  if (same(last, a)) last = a.length > 2 ? copy(a.slice(0, -1)) : [...copy(a), n(14, -1, 2)].filter((h, i, all) => all.findIndex((x) => x.s === h.s) === i);
  return [copy(a), ...middle, last];
}

// ---------- endings ----------

/** Last beats that lead back to the root, each a figure on the last four 16ths. The first of them may be left to the kick. */
const RUNS: [number, number][][] = [
  [[13, 0], [14, 4], [15, 6]], [[13, -3], [14, -2], [15, -1]], [[13, 7], [14, 6], [15, 4]], [[13, 0], [14, 2], [15, 4]], [[14, 7], [15, 6]], [[13, 4], [15, -1]], [[13, 7], [14, 0], [15, -1]], [[14, -3], [15, -1]],
];
/** The same in 8ths, over the second half of the bar. */
const WALKS: [number, number][][] = [
  [[8, 0], [10, 2], [12, 3], [14, 4]], [[8, 4], [10, 4], [12, 6], [14, 6]], [[8, 0], [10, 0], [12, -3], [14, -1]], [[8, 7], [10, 6], [12, 4], [14, 2]], [[8, 0], [10, 7], [12, 6], [14, 4]], [[8, 0], [10, 4], [12, 5], [14, 6]], [[10, 2], [12, 4], [14, -1]],
];
const run = (rng: Rng, a: Bar): Bar => [...before(a, 13), ...rng.pick(RUNS).map(([s, d], k, all) => n(s, d, 1, k === all.length - 1 ? 'a' : ''))];
const walk = (rng: Rng, a: Bar): Bar => {
  const w = rng.pick(WALKS);
  return [...before(a, w[0][0]), ...w.map(([s, d], k) => n(s, d, rng.chance(0.4) ? 2 : 1, k === 0 ? 'a' : ''))];
};
/** Leaves the end of the bar open. */
const hole = (a: Bar, from = 10): Bar => {
  const b = before(a, from);
  return b.length ? b : copy(a.slice(0, 1));
};
/** One note goes somewhere else, usually late in the bar. */
function bend(rng: Rng, a: Bar, to: number[]): Bar {
  const b = copy(a);
  const late = b.filter((h) => h.s >= 6);
  if (late.length) rng.pick(late).d = rng.pick(to);
  return b;
}
/** Quiet notes before the strong ones, on 16ths nobody plays. */
function ghosts(rng: Rng, a: Bar, count: number, spots = [1, 3, 5, 7, 9, 11, 13, 15]): Bar {
  const free = spots.filter((s) => !a.some((h) => s >= h.s && s < h.s + h.len));
  const b = copy(a);
  for (let k = 0; k < count && free.length; k++) b.push(n(free.splice(rng.int(0, free.length - 1), 1)[0], rng.pick([0, 0, 0, 7, -3]), 1, 'g'));
  return b;
}

// ---------- bass ----------

const GAITS: [number[], number[]][] = [
  [[1, 2, 3], [2, 3]], [[2, 3], [1, 2, 3]], [[1, 2, 3], [1, 3]], [[1, 3], [2, 3]], [[1, 2, 3], [1, 2, 3]], [[2], [1, 2, 3]], [[1, 2], [2, 3]], [[2, 3], [2]], [[1, 2, 3], [1, 2]], [[3], [1, 2, 3]],
];

function rolling(rng: Rng): Bar[] {
  // the 16ths between the kicks: one note, but its accents wander, single beats limp or breathe, and a colour comes round
  const [g1, g2] = rng.pick(GAITS);
  const a: Bar = [g1, g2, g1, g2].flatMap((g, b) => g.map((o) => n(b * 4 + o, 0, 1, o === 3 && g.length === 3 ? 'g' : '')));
  const colour = rng.pick([7, 7, -3, -1, 4, 2]);
  const spot = rng.pick([1, 3]) * 4;
  const tint = (b: Bar): Bar => copy(b).map((h) => (h.s >= spot && h.s < spot + 4 && h.s % 4 >= 2 ? { ...h, d: colour } : h));
  const lift = rng.chance(0.5) ? tint(a) : copy(a);
  const breath = () => copy(a).filter((h) => Math.floor(h.s / 4) !== rng.pick([2, 3]) || h.s % 4 === 2);
  const bars = phrase(rng, 0.6, lift, () => (rng.chance(0.5) ? breath() : bend(rng, a, [7, -1, 4])), () => run(rng, lift), () => tint(a));
  // (never a step that comes out even with the bar: the accents would stand still)
  return wander(bars, rng.pick([3, 5, 4, 7].filter((k) => a.length % k !== 0)));
}

function pulse(rng: Rng): Bar[] {
  // the trance gallop: the off 8th leads, 16ths fill in, the pitch climbs over the phrase
  const fill = rng.pick([[1, 2, 3], [2, 3], [1, 2, 3], [2]]);
  const thin = rng.pick(fill.length > 1 ? [[2, 3], [1, 2], [2], [2, 3]] : [[1, 2], [2, 3]]); // every other beat, or the last one, limps
  const where = rng.pick([[1, 3], [3], [2], [1]]);
  const up = rng.pick([0, 0, 7]);
  const steps = rng.pick([[0, 0, 0, 0], [0, 0, 0, 4], [0, 0, 6, 4], [0, 0, 2, 0], [0, 7, 0, 4], [0, 0, -1, 0]]);
  const make = (path: number[]): Bar => path.flatMap((d, b) => (where.includes(b) ? thin : fill).map((o) => n(b * 4 + o, o === 2 ? d + (d <= 0 ? up : 0) : d, o === 2 && fill.length < 3 ? 2 : 1, o === 2 ? 'a' : o === 1 ? 'g' : '')));
  const a = make(steps);
  return phrase(rng, 0.65, a, () => make([...steps.slice(0, 3), rng.pick([2, 4, 6, -1])]), () => (rng.chance(0.6) ? run(rng, a) : make([0, 2, 4, rng.pick([6, 5, -1])])));
}

function offbeat(rng: Rng): Bar[] {
  const long = rng.pick([1, 2, 2]);
  const top = rng.pick([[0, 0, 0, 0], [0, 0, 0, 7], [0, 7, 0, 7], [0, 0, 4, 0], [0, 0, 6, 4], [0, 4, 0, -1]]);
  const a: Bar = [2, 6, 10, 14].map((s, k) => n(s, top[k], long, k % 2 ? 'a' : ''));
  // pickups: a 16th that falls into the next offbeat, or one that hangs on behind it
  const pick = rng.pick([[7], [15], [5, 13], [3, 11], [7, 15], [9]]);
  const picked = (d: number): Bar => [...copy(a).map((h) => ({ ...h, len: pick.includes(h.s + 1) ? 1 : h.len })), ...pick.map((s) => n(s, d, 1, 'g'))];
  const home = rng.pick([0, 0, 7, -3, 4]);
  const bars = phrase(rng, 0.55, picked(home), () => bend(rng, picked(0), [7, 4, 2, -1]), () => {
    const e = rng.pick<[number, number][]>([[[10, 0], [13, 4], [14, 6]], [[10, 7], [11, 6], [14, 4]], [[9, 0], [10, 0], [13, -3], [15, -1]], [[11, 0], [14, -1]], [[10, 2], [12, 3], [14, 4]]]);
    return [...before(picked(home), 9), ...e.map(([s, d], k) => n(s, d, 1, k === 1 ? 'a' : ''))];
  });
  return bars;
}

function sub(rng: Rng): Bar[] {
  // long low notes that ask, and a shorter answer after a breath
  const a = rng.pick([
    bar([0, 0, 7, 'a'], [10, 0, 4]), bar([0, 0, 10, 'a'], [11, -3, 4]), bar([0, 0, 5, 'a'], [6, 0, 2, 'g'], [10, 2, 5]), bar([2, 0, 6, 'a'], [11, -1, 4]),
    bar([0, 0, 3, 'a'], [3, 0, 6], [11, 4, 3]), bar([0, 0, 6, 'as'], [6, -3, 6]), bar([3, 0, 5, 'a'], [11, 0, 2, 'g'], [14, -1, 2]), bar([0, 0, 8, 'a'], [10, 0, 2], [13, -3, 3]),
  ]);
  const answer = () => rng.pick([
    bar([6, 0, 4], [11, 4, 4]), bar([3, 2, 5], [8, 0, 5, 'a']), bar([0, 4, 6], [8, 2, 3], [12, 0, 3]), bar([0, -3, 7, 'a'], [10, -1, 4]), bar([8, 0, 3, 'a'], [11, 2, 2], [14, -1, 2]), bar([0, 0, 4, 'a'], [6, 7, 2], [8, 6, 5]),
  ]);
  return phrase(rng, 0.6, a, () => (a.length < 2 || rng.chance(0.5) ? answer() : bend(rng, a, [4, -3, 2])), answer);
}

const DUB: Bar[] = [
  bar([0, 0, 3, 'a'], [3, 0, 2], [6, 2, 2], [8, 4, 4, 'a']), bar([2, 0, 2], [4, 0, 2, 'a'], [6, 2, 2], [10, 0, 2], [12, -3, 3]), bar([0, 0, 2, 'a'], [4, 4, 2], [6, 2, 2], [8, 0, 6, 'a']),
  bar([0, 0, 4, 'a'], [6, 0, 1, 'g'], [7, 0, 3], [12, 4, 2], [14, 2, 2]), bar([4, 0, 2], [6, 0, 2], [8, 2, 3, 'a'], [12, 0, 3]), bar([0, 0, 2, 'a'], [3, 0, 2], [6, -1, 4], [11, -3, 1], [12, 0, 4]),
  bar([0, 0, 3, 'a'], [4, 2, 2], [6, 4, 2], [8, 7, 2], [12, 4, 3]), bar([2, 0, 3], [6, -3, 2], [8, 0, 5, 'a'], [14, 2, 2]), bar([0, 0, 2, 'a'], [2, 0, 2], [6, 4, 2], [10, 2, 2], [12, -1, 3]),
];
function dub(rng: Rng): Bar[] {
  // heavy and round, few notes and a hole where the ear expects one
  const a = rng.pick(DUB);
  const answer = () => rng.pick([() => hole(a, 8), () => copy(rng.pick(DUB)), () => bend(rng, a, [4, 2, -3, 6])])();
  return phrase(rng, 0.5, a, answer, () => (rng.chance(0.4) ? hole(a, 9) : [...before(a, 10), ...rng.pick([bar([10, 4, 2], [12, 2, 2], [14, -1, 2]), bar([11, -3, 2], [14, -1, 2]), bar([12, 0, 3, 'a'])])]));
}

const HOUSE: Bar[] = [
  // written with the swing in mind: on the one, around the beats, up to the octave and back over the seventh
  bar([0, 0, 2, 'a'], [3, 0, 1, 'g'], [6, 7, 2], [10, 6, 1], [11, 4, 2]),
  bar([0, 0, 3, 'a'], [6, 0, 1, 'g'], [7, 4, 2], [10, 0, 2], [14, 6, 1], [15, 7, 1, 'g']),
  bar([2, 0, 1], [3, 0, 3, 'a'], [8, 4, 1], [10, 6, 2, 'a'], [13, 4, 1, 'g']),
  bar([0, 0, 1, 'a'], [3, 7, 1], [4, 6, 2], [7, 4, 2], [10, 2, 1], [11, 0, 3, 'a']),
  bar([0, 0, 3, 'a'], [4, 2, 1, 'g'], [6, 3, 1], [7, 4, 3, 'a'], [12, 6, 1], [14, 4, 2]),
  bar([3, 0, 2, 'a'], [6, 0, 1], [9, 7, 1, 'g'], [10, 7, 2, 'a'], [14, 4, 2]),
  bar([0, 0, 2, 'a'], [5, 0, 1, 'g'], [6, 0, 2], [10, -3, 2], [13, -1, 2, 'a']),
];
/** Walking: a note on most 8ths, stepwise up to the fifth or the seventh and down again. */
const WALKING: Bar[] = [
  bar([0, 0, 3, 'a'], [4, 2, 2], [7, 3, 1, 'g'], [8, 4, 2, 'a'], [11, 4, 1, 'g'], [12, 6, 2], [14, 4, 2]),
  bar([0, 0, 2, 'a'], [3, 0, 1, 'g'], [4, -3, 2], [7, -1, 1, 'g'], [8, 0, 3, 'a'], [12, 2, 2], [15, 3, 1, 'g']),
  bar([0, 7, 2, 'a'], [4, 6, 2], [7, 6, 1, 'g'], [8, 4, 2, 'a'], [11, 3, 1, 'g'], [12, 2, 2], [14, 1, 2]),
];
function house(rng: Rng): Bar[] {
  const a = rng.chance(0.3) ? rng.pick(WALKING) : rng.pick(HOUSE);
  const other = rng.pick(HOUSE);
  // the answer keeps the first half: the ear hears the riff again before it goes another way
  const answer = () => (rng.chance(0.5) ? [...before(a, 8), ...copy(other.filter((h) => h.s >= 8))] : bend(rng, a, [7, 6, 4, 2]));
  return phrase(rng, 0.5, a, answer, () => (rng.chance(0.35) ? hole(a, 11) : walk(rng, a)), () => (rng.chance(0.5) ? copy(a) : ghosts(rng, a, 1)));
}

function octave(rng: Rng): Bar[] {
  // the bounce of italo and synth pop: low on the beat, high behind it, and a bass line hidden in the low notes
  const low = rng.pick([[0, 0, 0, 0], [0, 0, 0, 4], [0, 0, 4, 4], [0, 0, -1, -3], [0, 2, 4, 2], [0, 0, 2, 4], [0, 4, 0, 4]]);
  const shape = rng.pick<[number, number][]>([[[0, 0], [2, 7]], [[0, 0], [2, 7], [3, 7]], [[0, 0], [1, 0], [2, 7]], [[0, 0], [2, 7], [3, 0]], [[0, 0], [3, 7]]]);
  const odd = rng.pick<[number, number][]>([shape, [[0, 0], [2, 7], [3, 7]], [[0, 0], [2, 0]], [[2, 7]]]);
  const make = (path: number[]): Bar => path.flatMap((d, b) => (b % 2 ? odd : shape).map(([o, up]) => n(b * 4 + o, up && d + up > 9 ? d : d + up, o === 0 && rng.chance(0.3) ? 2 : 1, o === 0 ? (b % 2 ? '' : 'a') : o % 2 ? 'g' : '')));
  const a = make(low);
  return phrase(rng, 0.6, a, () => make([...low.slice(0, 2), rng.pick([2, 4, -1]), rng.pick([4, 5, 6])]), () => (rng.chance(0.5) ? walk(rng, a) : make(rng.pick([[0, 2, 3, 4], [0, 0, -3, -1], [4, 3, 2, -1], [0, 4, 5, 6]]))));
}

function eighths(rng: Rng): Bar[] {
  // driving 8ths, grouped in threes and twos by accents and gaps
  const group = rng.pick([[0, 6, 12], [0, 6, 10], [0, 4, 10], [0, 3, 6, 8, 11, 14]]);
  const gap = rng.pick([[4], [14], [10], [2, 10], [8], [6, 14], [2, 14]]);
  const second = rng.pick([0, 7, 4, 6]);
  const at = group.length > 4 ? group : [0, 2, 4, 6, 8, 10, 12, 14].filter((s) => !gap.includes(s) || s === 0);
  const a: Bar = at.map((s, k) => n(s, s >= 12 && second ? second : 0, gap.includes(s + 2) && rng.chance(0.5) ? 3 : 1, group.length > 4 ? (k % 3 === 0 ? 'a' : '') : group.includes(s) ? 'a' : ''));
  const b = () => bend(rng, ghosts(rng, a, rng.int(1, 2), [3, 7, 11, 15]), [7, 4, 2, -1]);
  return phrase(rng, 0.55, a, b, () => (rng.chance(0.7) ? walk(rng, a) : run(rng, a)), () => bend(rng, a, [7, -1, 4]));
}

function arpbass(rng: Rng): Bar[] {
  // chord tones in 16ths with holes: the cell is shorter than the bar, so it lands somewhere else each beat until the phrase ends
  const cell = rng.pick([[0, 0, 7, 4, 7, 2], [0, 4, 7, 0, 4], [0, 7, 4], [0, 0, 7, 0, 4, 6], [0, 7, 0, 6, 4], [0, 4, 7, 9, 7, 4], [0, 2, 4, 7, 4, 2], [0, 0, 7, 0, 0, 6, 4, 2]]);
  const rests = rng.pick([[3, 9], [1, 5, 9, 13], [2, 7, 13], [4, 5, 12], [3, 7, 11, 15], [6, 7, 14, 15], [1, 4, 9, 12], [5, 13]]);
  const make = (from: number, tones: number[]): Bar => {
    let k = from;
    return Array.from({ length: 16 }, (_, s) => s).filter((s) => !rests.includes(s)).map((s) => {
      const at = k++ % tones.length;
      return n(s, tones[at], 1, at === 0 ? 'a' : s % 2 ? 'g' : '');
    });
  };
  const a = make(0, cell);
  const moved = cell.map((d) => (d === 4 ? rng.pick([5, 3]) : d));
  return phrase(rng, 0.6, a, () => make(16 - rests.length, cell), () => (rng.chance(0.5) ? run(rng, make(0, moved)) : hole(make(0, moved), 13)), () => make(0, moved));
}

function minimal(rng: Rng): Bar[] {
  // two to four notes that know where the kick is not, and as much air
  const a = rng.pick([
    bar([3, 0, 1], [6, 0, 2, 'a'], [11, -3, 1]), bar([2, 0, 1, 'a'], [5, 0, 1, 'g'], [10, 2, 2]), bar([0, 0, 1, 'a'], [3, 0, 1], [10, -1, 2]), bar([6, 0, 1], [7, 7, 1, 'g'], [14, 0, 2, 'a']),
    bar([2, 0, 3, 'a'], [9, -3, 1], [11, 0, 1]), bar([3, 0, 2, 'a'], [10, 0, 1, 'g'], [11, 3, 1], [14, 2, 1]), bar([0, 0, 1], [6, 4, 1], [7, 0, 3, 'a']),
  ]);
  const answer = () => rng.pick([() => hole(a, 6), () => bend(rng, a, [7, 4, -3]), () => ghosts(rng, a, 1), () => copy(a).map((h) => ({ ...h, s: h.s + 2 })).filter((h) => h.s < 16)])();
  return phrase(rng, 0.65, a, answer, () => [...before(a, 9), ...rng.pick([bar([11, 2, 1], [14, -1, 2, 'a']), bar([10, 0, 1], [13, 7, 1, 'g'], [14, 6, 1]), bar([12, -3, 3, 'a']), bar([9, 0, 1], [11, 4, 1], [15, -1, 1, 'g'])])]);
}

function reese(rng: Rng): Bar[] {
  // long growls between a kick on the one and the one before the three, and a stepped answer in the turn
  const a = rng.pick([
    bar([0, 0, 9, 'a'], [10, 0, 5]), bar([0, 0, 6, 'as'], [6, -1, 4], [10, 0, 6, 'a']), bar([0, 0, 3, 'a'], [3, 0, 6], [10, -3, 5, 'a']), bar([0, 0, 13, 'a'], [14, -1, 2]),
    bar([0, 0, 3, 'a'], [6, 0, 3], [10, 2, 2, 's'], [12, 0, 4]), bar([2, 0, 7, 'a'], [10, 4, 2], [12, 2, 4]),
  ]);
  const step = () => rng.pick([
    bar([0, -3, 4, 'a'], [6, -1, 3], [10, 0, 2, 'a'], [13, 2, 2]), bar([0, 0, 2, 'a'], [3, 0, 1, 'g'], [6, 7, 2], [8, 6, 1], [10, 4, 2, 'a'], [14, 2, 2]), bar([0, 2, 6, 'as'], [6, 0, 3], [10, -1, 5]), bar([3, 0, 3, 'a'], [8, 0, 1, 'g'], [10, 4, 3, 'as'], [13, 2, 3]),
    bar([0, 0, 1, 'a'], [2, 0, 1], [5, 0, 1], [7, 7, 1, 'a'], [10, 0, 2], [13, -1, 2]),
  ]);
  return phrase(rng, 0.65, a, () => (rng.chance(0.5) ? step() : bend(rng, a, [-1, 2, -3, 4])), step);
}

function stepbass(rng: Rng): Bar[] {
  // two-step: around the snares, short notes that skip and a long one that falls
  const a = rng.pick([
    bar([0, 0, 2, 'a'], [3, 0, 1, 'g'], [6, 7, 1], [7, 0, 2], [10, 4, 1], [11, 6, 1, 'a'], [14, 0, 2]), bar([0, 0, 3, 'a'], [6, 0, 1], [9, 7, 1, 'g'], [10, 0, 2, 'a'], [14, -1, 1], [15, -3, 1, 'g']),
    bar([2, 0, 1, 'a'], [3, 0, 1], [6, 4, 2, 'a'], [10, 7, 1], [11, 0, 3]), bar([0, 0, 1, 'a'], [3, 7, 1], [6, 0, 1], [7, 0, 1, 'g'], [10, -3, 2, 'a'], [13, -1, 2]), bar([0, 0, 5, 'as'], [5, -3, 3], [10, 0, 1], [11, 2, 1], [14, 4, 1, 'a']),
  ]);
  return phrase(rng, 0.6, a, () => (rng.chance(0.5) ? hole(a, 8) : bend(rng, a, [7, 6, 4, 2])), () => [...before(a, 8), ...rng.pick([bar([10, 0, 1, 'a'], [11, 2, 1], [13, 4, 1], [14, 6, 2]), bar([8, 7, 1, 'a'], [10, 6, 1], [11, 4, 1], [14, -1, 2]), bar([10, 0, 5, 'a'])])], () => ghosts(rng, a, 1, [1, 5, 9, 13]));
}

function robot(rng: Rng): Bar[] {
  // one 8th-note figure of a sequencer, the same every time; its second bar goes somewhere
  const [one, two] = rng.pick([
    [[0, 7, 0, 7, 0, 7, 0, 7], [0, 7, 0, 7, -1, 6, -3, 4]], [[0, 0, 7, 0, 4, 0, 7, -1], [0, 0, 7, 0, 2, 0, 4, 6]], [[0, 7, 4, 7, 0, 7, 5, 4], [0, 7, 4, 7, 2, 9, 4, -1]], [[0, 0, 7, 7, -3, -3, 4, -1], [0, 0, 7, 7, 2, 2, 4, 6]], [[0, 4, 7, 4, 0, 4, 6, 4], [0, 3, 7, 3, 0, 2, 4, -1]],
  ]);
  const doubled = rng.pick([[], [], [3], [6, 7], [1, 5]]);
  const make = (fig: number[]): Bar => fig.flatMap((d, i) => [n(i * 2, d, 1, i % 4 === 0 ? 'a' : ''), ...(doubled.includes(i) ? [n(i * 2 + 1, d, 1, 'g')] : [])]);
  return rng.chance(0.4) ? [make(one), make(one), make(one), make(two)] : [make(one), make(two)];
}

function reverse(rng: Rng): Bar[] {
  // the reverse bass: the kick has the beat, the bass everything behind it, on the root; it moves only to turn the phrase round
  const beat = rng.pick<[number, number, string][]>([[[2, 2, 'a']], [[2, 2, 'a']], [[1, 1, 'g'], [2, 2, 'a']], [[1, 1, ''], [2, 1, 'a'], [3, 1, '']], [[2, 1, 'a'], [3, 1, '']]]);
  const make = (path: number[]): Bar => path.flatMap((d, b) => beat.map(([o, len, marks]) => ({ ...n(b * 4 + o, d, len, marks), w: 1 })));
  const a = make([0, 0, 0, 0]);
  return phrase(rng, 0.7, a, () => make([0, 0, 0, rng.pick([7, 4, -1])]), () => make(rng.pick([[0, 0, 2, 4], [0, 0, 6, 4], [0, 7, 0, -1], [0, 0, -3, -1], [0, 2, 4, 6]])));
}

function psy(rng: Rng): Bar[] {
  // kick, bass, bass, bass: the three 16ths behind every kick, short, all on the root; only the accent and the last octave change
  const lean = rng.pick([2, 2, 3]);
  const make = (lift: boolean): Bar => Array.from({ length: 16 }, (_, s) => s).filter((s) => s % 4 !== 0).map((s) => ({ ...n(s, lift && s === 15 ? 7 : 0, 1, s % 4 === lean ? 'a' : ''), w: 1 }));
  const a = make(false);
  const turn = make(rng.chance(0.6));
  return rng.chance(0.6) ? [a, copy(a), copy(a), turn] : [a, turn];
}

/** Long notes for a wobble to move in. */
const WOB: Bar[] = [
  bar([0, 0, 8, 'a'], [8, 0, 6]), bar([0, 0, 6, 'a'], [6, 0, 2], [10, 0, 6, 'a']), bar([0, 0, 7, 'a'], [10, -1, 4], [14, 0, 2]),
  bar([0, 0, 12, 'a'], [12, 2, 4]), bar([0, 0, 4, 'a'], [4, 0, 4], [9, -3, 3], [12, 0, 4, 'a']), bar([2, 0, 6, 'a'], [10, 0, 4], [14, 2, 2]),
];
const WOB_END: Bar[] = [bar([0, 0, 8, 'a'], [8, 3, 4], [12, 2, 4]), bar([0, 0, 6, 'a'], [10, -1, 6]), bar([0, 0, 4, 'a'], [4, 0, 4], [8, 7, 3], [12, -1, 4]), bar([0, 2, 8, 'a'], [10, 0, 2], [12, -3, 4])];
function wobble(rng: Rng): Bar[] {
  const a = rng.pick(WOB);
  return phrase(rng, 0.75, a, () => bend(rng, a, [-1, 2, -3]), () => copy(rng.pick(WOB_END)));
}

/** Disco: the root on the beat, its octave popped behind it, and a fourth beat that walks on. */
const DISCO: Bar[] = [
  bar([0, 0, 2, 'a'], [2, 7, 1], [4, 0, 1, 'g'], [6, 7, 1, 'a'], [7, 0, 1, 'g'], [8, 0, 2], [10, 7, 1, 'a'], [12, 4, 1], [14, 6, 1]),
  bar([0, 0, 2, 'a'], [3, 0, 1, 'g'], [4, 7, 1], [6, 0, 1], [7, 7, 1, 'a'], [10, 0, 1], [11, 7, 1], [13, 4, 1, 'g'], [14, 6, 1]),
  bar([0, 0, 1, 'a'], [2, 7, 1], [3, 0, 1, 'g'], [6, 7, 1, 'a'], [8, 0, 1], [10, 7, 1], [11, 4, 1, 'g'], [12, 2, 1], [14, 4, 1]),
  bar([0, 0, 2, 'a'], [2, 7, 1], [5, 0, 1, 'g'], [6, 7, 1], [8, 0, 1, 'a'], [9, 0, 1, 'g'], [10, 7, 1], [13, 7, 1], [14, 6, 1, 'a']),
  bar([0, 0, 3, 'a'], [3, 7, 1], [6, 0, 1], [7, 7, 1, 'a'], [8, 0, 2], [11, 7, 1], [12, 4, 1, 'g'], [14, 2, 1]),
];
function disco(rng: Rng): Bar[] {
  const a = rng.pick(DISCO);
  const other = rng.pick(DISCO.filter((x) => x !== a));
  return phrase(rng, 0.6, a, () => (rng.chance(0.5) ? [...before(a, 8), ...copy(other.filter((h) => h.s >= 8))] : ghosts(rng, a, 1)), () => (rng.chance(0.55) ? walk(rng, a) : run(rng, a)), () => bend(rng, a, [7, 6, 4]));
}

/** Where the notes of a short figure may start: a group on the beat, a hole, and a push. */
const STARTS: number[][] = [[0, 2, 3], [0, 3, 6], [0, 1, 3], [0, 2, 5], [0, 3, 4], [0, 4, 6]];
const PUSHES: number[][] = [[8, 11], [10, 11], [7, 10], [10, 14], [8, 10, 11], [11, 14], [9, 10], [12, 14]];
function figure(rng: Rng): Bar[] {
  // a cell of a few short notes and a hole, over and over; the last bar closes the hole or falls through it
  const tones = rng.pick([[0, 0, 6], [0, 0, 2], [0, 7, 6], [0, 4, 6], [0, -1, 2], [0, 0, 4], [0, 2, 3], [0, -3, -1]]);
  const way = rng.pick([[0, 0, 1, 0, 2], [0, 1, 0, 2, 0], [0, 0, 0, 2, 1], [0, 1, 2, 0, 0], [0, 2, 0, 0, 1]]);
  const spots = [...rng.pick(STARTS), ...rng.pick(PUSHES)];
  const a: Bar = spots.map((s, k) => n(s, tones[way[k % 5]], k + 1 < spots.length && spots[k + 1] - s > 2 && rng.chance(0.4) ? 2 : 1, k === 0 || s === 8 || s === 10 ? 'a' : ''));
  return phrase(rng, 0.5, a, () => bend(rng, a, [tones[1], tones[2], 0]), () => (rng.chance(0.4) ? hole(a, 7) : rng.chance(0.5) ? walk(rng, a) : run(rng, a)));
}

function running(rng: Rng): Bar[] {
  // sixteenths without a stop: the root, and one or two others that come round in threes, fours or sixes
  const high = rng.pick([7, 7, 7, 4]);
  const other = rng.pick([6, 4, 2].filter((d) => d !== high));
  const cell = rng.pick([[0, 0, high, 0], [0, high, 0, other], [0, 0, high, other], [0, high, other, high], [0, 0, 0, high, 0, other], [0, high, 0, 0, other, high, 0, high]]);
  const gaps = rng.pick([[], [], [15], [7, 15], [3, 11]]);
  const make = (tones: number[]): Bar => Array.from({ length: 16 }, (_, s) => s).filter((s) => !gaps.includes(s)).map((s) => ({ ...n(s, tones[s % tones.length], 1, s % 4 === 0 ? 'a' : ''), w: 1 }));
  const a = make(cell);
  const moved = cell.map((d) => (d === other ? rng.pick([3, 5, 2].filter((x) => x !== other)) : d));
  return phrase(rng, 0.7, a, () => make(moved), () => (rng.chance(0.5) ? run(rng, a) : make([...cell.slice(0, -1), rng.pick([-1, 9, 5])])));
}

const BASS: Record<string, (rng: Rng) => Bar[]> = { reverse, rolling, pulse, offbeat, sub, dub, house, octave, eighths, arpbass, minimal, reese, stepbass, robot, psy, wobble, disco, figure, running };

/** Where the chord changes behind the last note of a bar, that note leads there: a step under or over the coming root if it is always
 *  the same way off, else the fifth, which goes anywhere. */
function leadOn(p: NotePattern, t: Tonal): NotePattern {
  const { progression, barsPerChord } = t.harmony;
  if (!progression.length) return p;
  const L = SCALES[t.scale]?.steps.length ?? 7;
  const bars = p.length / 16;
  const cycle = progression.length * barsPerChord;
  const chord = (b: number) => progression[Math.floor(b / barsPerChord) % progression.length];
  const low = (r: number) => (r > 3 ? r - L : r); // the engine plays chords above the fourth an octave down
  const steps = p.steps.map((s) => ({ ...s }));
  for (let b = 0; b < bars; b++) {
    const ways = new Set<number>();
    for (let at = b; at < cycle * bars; at += bars) ways.add(low(chord(at + 1)) - low(chord(at)));
    if (ways.size === 1 && ways.has(0)) continue;
    let last = b * 16 + 15;
    while (last >= b * 16 + 12 && steps[last].w === 0) last--;
    if (last < b * 16 + 12) continue;
    const to = ways.size === 1 ? [...ways][0] : toScale(4, t.scale) - L;
    const deg = ways.size === 1 ? to + (to > 0 ? -1 : 1) : to;
    Object.assign(steps[last], { deg: Math.max(-L, Math.min(L, deg)), oct: 0, slide: false });
  }
  return { ...p, steps };
}

/** A bass line for one of the styles of the Bass module (all but acid), two or four bars long. */
export function writeBass(rng: Rng, style: string, t?: Tonal): NotePattern {
  const p = lay((BASS[style] ?? offbeat)(rng), t);
  return t && style !== 'psy' ? leadOn(p, t) : p; // (psy stays on its one note)
}

// ---------- leads ----------

/** Rhythms of a bar that speak and then listen. */
const HOOKS: number[][] = [
  [0, 3, 6, 10], [0, 3, 6, 8, 11], [2, 3, 6, 10, 11], [0, 6, 7, 10, 14], [3, 6, 7, 11, 14], [0, 2, 5, 8], [0, 3, 4, 7, 10], [2, 5, 8, 11, 14], [0, 4, 7, 10, 12], [0, 1, 3, 6, 9], [6, 8, 11, 12, 14], [0, 3, 8, 11, 12],
];
const TONES: number[][] = [[0, 2, 4, 7], [0, 4, 7, 6], [0, 2, 3, 4], [4, 7, 6, 2], [0, -1, 2, 4], [7, 6, 4, 2], [0, 4, 5, 4], [2, 4, 7, 9]];

function riff(rng: Rng): Bar[] {
  const rhythm = rng.pick(HOOKS);
  const tones = rng.pick(TONES);
  const way = rng.pick([[0, 1, 2, 3], [0, 2, 1, 0], [0, 0, 1, 2], [3, 2, 1, 0], [0, 3, 1, 2], [0, 1, 0, 3]]);
  const a: Bar = rhythm.map((s, k) => ({ ...n(s, tones[way[k % 4]], Math.min(3, (rhythm[k + 1] ?? 16) - s) > 2 && rng.chance(0.5) ? 2 : 1, k === 0 || (s % 4 !== 0 && rng.chance(0.3)) ? 'a' : ''), w: k % 2 ? 0.93 : 1 }));
  const step = rng.pick([1, -1, 2]);
  // the answer: the same words a step higher or lower, cut short, or only their beginning
  const answer = () => rng.pick([() => copy(a).map((h) => (h.s >= 6 ? { ...h, d: h.d + step } : h)), () => hole(a, 7), () => hole(a, 9)])();
  const end = () => [...before(a, 8), ...rng.pick([bar([10, 4, 1, 'a'], [12, 2, 3]), bar([11, 2, 1], [14, 0, 2, 'a']), bar([8, 7, 2, 'a'], [11, 6, 1], [14, 4, 2]), bar([8, 0, 4, 'a'])]).map((h) => ({ ...h, w: 1 }))];
  return phrase(rng, 0.55, a, answer, end);
}

/** Two bars that ask and two that answer (or one and one): the same opening, an open end, then one that comes home. */
function melody(rng: Rng): Bar[] {
  const rhythm = rng.pick([[0, 3, 6], [0, 2, 3, 6], [0, 4, 6, 7], [0, 6], [0, 3, 4, 6], [2, 3, 6], [0, 3, 6, 10], [0, 4, 7, 10], [0, 6, 8, 11], [4, 6, 7, 10], [0, 3, 8], [0, 2, 6, 10]]);
  const shape = rng.pick([[0, 1, 2, 4], [0, 2, 1, 0], [0, -1, -2, 0], [0, 4, 2, 1], [0, 0, 2, 1], [0, 2, 4, 2], [0, 4, 3, 4], [0, 3, 2, 0], [0, -2, 0, 1]]);
  const from = rng.pick([0, 2, 4, 4, 7]);
  const say = (move: number, w = 1): Bar => rhythm.map((s, k) => {
    const gap = (rhythm[k + 1] ?? 16) - s;
    return { ...n(s, Math.max(-3, Math.min(11, from + shape[k % 4] + move)), Math.min(gap, rng.pick([1, 2, 3, 6])), k === 0 ? 'a' : ''), w: k === 0 || k === rhythm.length - 1 ? 1 : Math.min(1, w) };
  });
  const a = say(0);
  const top = a[a.length - 1].d;
  const close = (d: number): Bar => {
    const s = rng.pick([0, 2, 3]);
    return rng.chance(0.5) ? [{ ...n(s, d, rng.pick([4, 6, 8]), 'a'), w: 1 }] : [{ ...n(s, d + (top > d ? 1 : -1), 2), w: 0.95 }, { ...n(s + 3, d, rng.pick([5, 8])), w: 1 }];
  };
  const open = rng.pick([4, 1, 6, 3]);
  const home = rng.pick([0, 2, 0, 7]);
  if (rng.chance(0.65)) return [a, close(open), rng.chance(0.5) ? copy(a) : say(rng.pick([1, -1, 2])), close(home)];
  const b = rng.chance(0.5) ? copy(a) : say(rng.pick([1, -1]));
  b[b.length - 1].d = home;
  return [a, b];
}

function stab(rng: Rng): Bar[] {
  const a: Bar = rng.pick([[3, 6], [2, 7], [3, 10], [6, 9], [0, 3, 11], [2, 5, 11], [6, 7], [4, 7, 14], [3, 6, 11], [10, 13], [0, 7], [2, 10, 11]]).map((s, k) => ({ ...n(s, 0, rng.pick([1, 1, 2, 3]), k === 0 ? 'a' : ''), w: k < 2 ? 1 : 0.92 }));
  const shift = rng.pick([1, -1, 2, -2, 3]);
  const more = () => {
    const spot = rng.pick([11, 13, 14, 15].filter((s) => !has(a, s)));
    return [...copy(a), { ...n(spot, shift, 1), w: 0.95 }];
  };
  const late = () => copy(a).map((h, k) => (k === a.length - 1 ? { ...h, d: shift, len: 3 } : h));
  return phrase(rng, 0.55, a, () => rng.pick([() => hole(a, 5), late, () => copy(a)])(), rng.pick([more, late, more]));
}

/** An arpeggio with a face: a cell of chord notes over an octave and a half, holes, and one voice of the chord that moves from bar to bar. */
function cell(rng: Rng): Bar[] {
  const tones = rng.pick([[0, 2, 4, 7], [0, 4, 7, 9], [7, 4, 2, 0], [0, 4, 2, 7, 4, 9], [0, 7, 4, 2, 9, 4], [0, 4, 7, 4, 9, 7], [7, 9, 4, 7, 2], [0, 7, 2, 4, 9], [4, 0, 7, 4, 2, 9, 7, 4], [0, 4, 7, 11, 9, 7, 4, 2]]);
  const slow = rng.chance(0.25);
  const rests = slow ? rng.pick([[14], [6], [10], [4, 14]]) : rng.pick([[3, 9], [3, 11], [2, 5, 10, 13], [7, 15], [1, 4, 9, 12, 15], [6, 7, 14], [3, 7, 10, 15], [5, 13]]);
  const make = (cellNow: number[]): Bar => {
    let k = 0;
    const out: Bar = [];
    for (let s = 0; s < 16; s += slow ? 2 : 1) {
      if (rests.includes(s)) continue;
      const at = k++ % cellNow.length;
      out.push({ ...n(s, cellNow[at], slow ? 2 : 1, at === 0 ? 'a' : ''), w: at === 0 || s % 4 === 0 ? 1 : 0.92 });
    }
    return out;
  };
  const voice = rng.int(1, tones.length - 1);
  const move = (by: number) => tones.map((d, i) => (i === voice ? d + by : d));
  const way = rng.pick([[0, 1, 0, -1], [0, 1, 2, 1], [0, -1, 0, 1], [0, 0, 1, -1]]);
  return (rng.chance(0.6) ? way : [0, way[1] || 1]).map((by) => make(move(by)));
}

/** For the ARP mode, which picks its own notes: when it plays. (The degrees are what UP would play, for the MIDI file and the step view.) */
function arp(rng: Rng): Bar[] {
  const mask = rng.pick([[3, 11], [2, 5, 10, 13], [7, 15], [1, 4, 7, 9, 12, 15], [6, 7, 14, 15], [3, 7, 11, 15], [1, 5, 9], [4, 5, 12, 13]]);
  const every = rng.pick([3, 4, 5, 6]);
  let k = 0;
  const up = [0, 2, 4, 6, 7, 9, 11, 13];
  const make = (off: number[]): Bar => Array.from({ length: 16 }, (_, s) => s).filter((s) => !off.includes(s)).map((s) => ({ ...n(s, up[k % 8], 1, k++ % every === 0 ? 'a' : ''), w: s % 2 ? 0.93 : 1 }));
  return [make(mask), make([...mask, 12, 13, 14].slice(0, mask.length + rng.pick([0, 1, 3])))];
}

/** Rhythms of an anthem: they push over the beat, and every note rings until the next one. */
const ANTHEM: number[][] = [[0, 3, 6, 8, 11, 14], [0, 3, 6, 8, 12, 14], [0, 4, 6, 8, 11, 14], [0, 3, 6, 10, 12, 14], [0, 6, 8, 11, 14], [0, 3, 6, 8, 12]];
/** The figure of an anthem, a word per note: a number is a step on the ladder of the chord's notes (0 where the bar sits), + and - lean on
 *  the scale step beside the note before. The leaps of the chord make it a hook, the leaning notes make it sing. */
const HOOK: (number | '+' | '-')[][] = [
  [0, 0, 1, 0, '-', 0], [0, 1, '-', 0, 0, '+'], [1, 0, 0, 1, '+', 1], [0, '+', 1, 1, '-', 0], [1, '-', 0, 1, 1, 0], [0, 1, 1, 0, '+', 0], [0, -1, 0, 1, '-', 0], [1, 1, 0, '-', 0, 1], [0, 0, '+', 1, 0, '-'], [1, 0, 1, 2, 1, '-'],
];
/** The last bar: a long way home, or a climb back to the start. */
const TURN: [number[], (number | '+' | '-')[]][] = [
  [[0, 3, 6, 8], [1, 0, '-', 0]], [[0, 4, 8, 12], [1, 1, 0, 1]], [[0, 3, 6, 8, 11, 14], [0, 1, '+', 1, '-', 0]], [[0, 6, 8, 12], [1, '-', 0, 0]], [[0, 2, 4, 6, 8, 12], [1, 1, 0, 0, '-', 0]], [[0, 3, 6, 10, 12, 14], [1, 0, 0, 1, '-', 0]],
];
/** Where the bars sit: the third is the high point. */
const ARCHES = [[2, 2, 4, 2], [3, 2, 5, 3], [4, 3, 5, 2], [2, 4, 5, 3], [4, 4, 6, 4], [3, 4, 5, 4]];

/** A tune for thousands of people. It is written over the chords as one melody, not as a figure that is moved along with each of them: the
 *  hook of the first bar comes back on the notes of every chord, near where it was, and the last bar brings it home. */
function anthem(rng: Rng, t?: Tonal): Bar[] {
  const progression = t?.harmony.progression.length ? t.harmony.progression : [0];
  const per = Math.max(1, t?.harmony.barsPerChord ?? 1);
  /** the root as the engine plays it: chords above the fifth lie under the key */
  const root = (b: number) => { const r = progression[Math.floor(b / per) % progression.length]; return r > 4 ? r - 7 : r; };
  const write = (): Bar[] => {
    const rhythm = rng.pick(ANTHEM);
    const hook = rng.pick(HOOK);
    const [turn, home] = rng.pick(TURN);
    return rng.pick(ARCHES).map((sits, b) => {
      const ladder = Array.from({ length: 22 }, (_, i) => i - 7).filter((d) => [0, 2, 4].includes((((d - root(b)) % 7) + 7) % 7));
      const at = ladder.reduce((best, d, i) => (Math.abs(d - sits) < Math.abs(ladder[best] - sits) ? i : best), 0);
      const [places, words] = b === 3 ? [turn, home] : [rhythm, hook];
      let d = sits;
      return places.map((s, k) => {
        const word = words[k % words.length];
        d = word === '+' ? d + 1 : word === '-' ? d - 1 : ladder[at + word];
        return { s, d, len: (places[k + 1] ?? 16) - s, w: 1, acc: s === 0 || s === 8, slide: false };
      });
    });
  };
  const bars = bestOf(24, write, (b) => {
    const tune = b.flat().map((h) => h.d);
    const moves = tune.map((d, i) => Math.abs(tune[(i + 1) % tune.length] - d));
    const [low, high] = [Math.min(...tune), Math.max(...tune)];
    const leaps = moves.filter((x) => x === 2 || x === 3).length / moves.length;
    return -2 * moves.filter((x) => x > 4).length - 3 * Math.abs(leaps - 0.4) - 0.7 * Math.max(0, high - low - 8) - 0.7 * Math.max(0, 5 - (high - low)) - Math.max(0, -low) - (Math.max(...b[2].map((h) => h.d)) < high ? 1 : 0);
  });
  return bars.map((b, i) => b.map((h) => ({ ...h, d: h.d - root(i) })));
}

const LEAD: Record<string, (rng: Rng, t?: Tonal) => Bar[]> = { anthem, riff, melody, stab, cell, arp };

/** A line for one of the modes of the Lead module. */
export function writeLead(rng: Rng, mode: string, t?: Tonal): NotePattern {
  const make = () => (LEAD[mode] ?? melody)(rng, t);
  if (mode === 'melody' || mode === 'riff') return lay(bestOf(6, make, (b) => musicality(lay(b))), t);
  return lay(make(), t);
}

/** Notes of a pattern that sound, with where they start and end (16ths) and their pitch as scale steps over the chord root. */
export function sounding(p: NotePattern, scale = 'minor'): { s: number; end: number; p: number }[] {
  const L = SCALES[scale]?.steps.length ?? 7;
  return p.steps.slice(0, p.length).flatMap((x, s) => (x.w > 0.6 ? [{ s, end: s + x.len, p: x.deg + L * x.oct }] : []));
}

/** How much a lead gets in the way of the bass, 0 (they take turns) and up: starts at the same moment off the beat, a second or a
 *  seventh held against it, and too many notes in all. */
export function crowding(bass: NotePattern, lead: NotePattern, scale = 'minor', chords = false): number {
  const b = sounding(bass, scale);
  const l = sounding(lead, scale);
  if (!b.length || !l.length) return 0;
  const L = SCALES[scale]?.steps.length ?? 7;
  const total = Math.max(bass.length, lead.length);
  const all = (list: typeof b, len: number) => Array.from({ length: total / len }, (_, k) => list.map((x) => ({ ...x, s: x.s + k * len, end: x.end + k * len }))).flat();
  const low = all(b, bass.length);
  const high = all(l, lead.length);
  const starts = new Set(low.map((x) => x.s));
  const together = high.filter((x) => x.s % 4 !== 0 && starts.has(x.s)).length / high.length;
  const rub = high.filter((x) => low.some((y) => {
    if (y.s >= x.end || x.s >= y.end) return false;
    const by = (((x.p - y.p) % L) + L) % L;
    return L === 7 && !chords && (by === 1 || by === 6) && Math.min(x.end, y.end) - Math.max(x.s, y.s) >= 1;
  })).length / high.length;
  const busy = Math.max(0, (low.length + high.length) / (total / 16) - 15) / 10;
  return together * 0.5 + rub * 0.5 + busy;
}
