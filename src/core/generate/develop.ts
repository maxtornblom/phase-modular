// The same part, played another way in another section: more (lift), less (strip), with a new ending (answer) or as the
// fill that leads into the next section. A section's version is worked out from the part's own pattern each time
// (Variant.from), so editing the steps or turning a knob changes every section.
import { Rng } from '../rng';
import { DRUM_LANES, type Development, type DrumLane, type DrumPattern, type ModuleType, type NotePattern, type Pattern } from '../types';

const copyDrums = (p: DrumPattern): DrumPattern => ({ ...p, lanes: Object.fromEntries(DRUM_LANES.map((l) => [l, { ...p.lanes[l], w: [...p.lanes[l].w], v: [...p.lanes[l].v] }])) as DrumPattern['lanes'] });

function drums(src: DrumPattern, how: Development['how'], rng: Rng): DrumPattern {
  const p = copyDrums(src);
  const n = p.length;
  const used = (l: DrumLane) => src.lanes[l].w.some((w) => w > 0);
  const hit = (l: DrumLane, s: number, v: number, w = 1) => {
    if (s < 0 || s >= n) return;
    p.lanes[l].w[s] = Math.max(p.lanes[l].w[s], w);
    p.lanes[l].v[s] = v;
  };
  const clear = (l: DrumLane, from = 0) => {
    for (let s = from; s < n; s++) p.lanes[l].w[s] = 0;
  };
  const back: DrumLane = used('snare') ? 'snare' : used('clap') ? 'clap' : 'perc';
  if (how === 'lift') {
    // the hats run where they walked, and one more voice joins in
    if (used('chh')) for (let s = 0; s < n; s++) if (!p.lanes.chh.w[s] && s % 4 !== 0) hit('chh', s, 0.4, 0.7);
    if (used('ohh')) for (let s = 2; s < n; s += 4) hit('ohh', s, 0.7, 0.85);
    else if (used('perc')) for (const s of rng.pick([[3, 11], [6, 14], [7, 10, 15]])) hit('perc', s, 0.6, 0.85);
    if (back !== 'perc') hit(back, rng.pick([7, 9, 15]), 0.35, 0.7);
  } else if (how === 'strip') {
    clear('ohh');
    clear('perc');
    if (used('chh') && rng.chance(0.5)) for (let s = 0; s < n; s++) if (s % 4 !== 2) p.lanes.chh.w[s] = 0;
    if (used('snare') && used('clap')) clear(rng.pick(['snare', 'clap']));
  } else if (how === 'fill') {
    const kind = rng.pick(['roll', 'toms', 'stop', 'stutter', 'answer']);
    const from = n - (rng.chance(0.4) ? 8 : 4);
    if (kind === 'roll') for (let s = from; s < n; s++) hit(back, s, 0.35 + (0.6 * (s - from)) / (n - from));
    else if (kind === 'toms') {
      for (const s of rng.pick([[8, 10, 11, 13, 14, 15], [10, 11, 13, 14], [8, 11, 14, 15], [9, 10, 12, 13, 15]])) hit(used('perc') ? 'perc' : back, s, 0.55 + s / 40);
    } else if (kind === 'stop') {
      for (const l of DRUM_LANES) clear(l, n - 4); // a breath before the next section
      hit(back, n - 1, 0.8);
    } else if (kind === 'stutter') {
      clear('kick', from);
      for (let s = from; s < n; s += s >= n - 4 ? 1 : 2) hit('kick', s, 0.6 + (0.3 * (s - from)) / (n - from));
    } else for (const s of [n - 6, n - 3, n - 2]) hit(back, s, 0.8);
  }
  return p;
}

function notes(src: NotePattern, how: Development['how'], rng: Rng): NotePattern {
  const p: NotePattern = { ...src, steps: src.steps.map((s) => ({ ...s })) };
  const on = p.steps.slice(0, p.length).map((s, i) => ({ s, i })).filter((x) => x.s.w > 0);
  if (on.length < 2) return p;
  const pool = on.map((x) => x.s); // new notes come from the line itself
  if (how === 'strip') {
    const keep = on.filter((x) => x.i % 4 === 0 || x.s.acc);
    if (keep.length >= 2) for (const x of on) if (!keep.includes(x)) x.s.w = 0;
  } else if (how === 'lift') {
    // the end of the bar goes up an octave, and two gaps close
    const from = p.length > 16 ? p.length - 4 : Math.floor(p.length * 0.75);
    for (const x of on) if (x.i >= from && x.s.oct < 1) x.s.oct += 1;
    const gaps = p.steps.map((s, i) => ({ s, i })).filter((x) => x.i < p.length && x.i % 2 === 1 && x.s.w === 0);
    for (let k = 0; k < 2 && gaps.length; k++) {
      const g = gaps.splice(rng.int(0, gaps.length - 1), 1)[0];
      const from_ = rng.pick(pool);
      p.steps[g.i] = { ...g.s, w: 0.9, deg: from_.deg, oct: from_.oct, len: 1 };
    }
  } else {
    // the same opening, another way home: the notes of the second half trade places
    const late = on.filter((x) => x.i >= (p.length > 16 ? p.length - 8 : p.length / 2));
    const turned = late.map((x) => ({ deg: x.s.deg, oct: x.s.oct })).reverse();
    late.forEach((x, k) => Object.assign(x.s, turned[k]));
    const last = late[late.length - 1];
    if (last) {
      const to = rng.pick(pool.filter((s) => s.deg !== last.s.deg || s.oct !== last.s.oct).concat(pool[0]));
      last.s.deg = to.deg;
      last.s.oct = to.oct;
    }
  }
  return p;
}

/** The pattern of `type`, developed. Chord Arp grids (drum lanes that are chord notes) lose or trade columns instead of getting drum fills. */
export function develop(pattern: Pattern | undefined, type: ModuleType, by: Development): Pattern | undefined {
  if (!pattern) return pattern;
  const rng = new Rng(by.seed);
  if (pattern.kind === 'notes') return notes(pattern, by.how, rng);
  if (type !== 'chordarp') return drums(pattern, by.how, rng);
  const p = copyDrums(pattern);
  for (const l of DRUM_LANES) {
    const { w, v } = p.lanes[l];
    if (by.how === 'strip') for (let s = 0; s < p.length; s++) { if (s % 2) w[s] = 0; }
    else for (const row of [w, v]) row.splice(p.length / 2, p.length / 2, ...row.slice(p.length / 2, p.length).reverse());
  }
  return p;
}
