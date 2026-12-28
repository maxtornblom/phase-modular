import { Rng } from '../rng';
import { DRUM_LANES, type DrumLane, type DrumPattern } from '../types';

type Lanes = DrumPattern['lanes'];

function empty(len: number): Lanes {
  const l = {} as Lanes;
  for (const k of DRUM_LANES) l[k] = { w: new Array(len).fill(0), v: new Array(len).fill(0) };
  return l;
}

/** Generate a 16-step drum pattern in a given style. */
export function generateDrums(rng: Rng, style: string): DrumPattern {
  const len = 16;
  const L = empty(len);
  const set = (lane: DrumLane, s: number, w: number, v = 0.85) => {
    L[lane].w[s % len] = Math.max(L[lane].w[s % len], w);
    L[lane].v[s % len] = Math.min(1, v);
  };
  const four = () => [0, 4, 8, 12].forEach((s) => set('kick', s, 1, 1));
  const backbeat = (lane: DrumLane, w = 1) => [4, 12].forEach((s) => set(lane, s, w, 0.9));
  const offHats = (lane: DrumLane, w = 1) => [2, 6, 10, 14].forEach((s) => set(lane, s, w, 0.8));
  const sixteenths = (lane: DrumLane, base: number, spread: number) => {
    for (let s = 0; s < len; s++) set(lane, s, Math.min(1, base + rng.range(-spread, spread)), s % 2 === 0 ? 0.55 : 0.8);
  };
  const sprinkle = (lane: DrumLane, n: number, wMin: number, wMax: number, avoid: number[] = []) => {
    for (let i = 0; i < n; i++) {
      const s = rng.int(0, len - 1);
      if (!avoid.includes(s)) set(lane, s, rng.range(wMin, wMax), rng.range(0.5, 0.95));
    }
  };

  // ---- figures the club styles choose from, so two takes of one style do not share every hit ----
  const extraKick = (p: number) => {
    if (rng.chance(p)) for (const s of rng.pick([[14], [15], [7], [10], [11], [3], [6, 14], [10, 15], [7, 11]])) set('kick', s, rng.range(0.5, 0.9), 0.75);
  };
  const clapFigure = (lane: DrumLane, w: number) => {
    const f = rng.weighted([['back', 5], ['last', 1], ['ghost', 2], ['early', 1], ['push', 1.5]] as [string, number][]);
    if (f === 'last') set(lane, 12, w, 0.9);
    else backbeat(lane, w);
    if (f === 'ghost') set(lane, rng.pick([7, 9, 15]), 0.55, 0.45);
    if (f === 'early') set(lane, 11, 0.6, 0.55);
    if (f === 'push') set(lane, rng.pick([14, 15]), 0.65, 0.6);
  };
  const hatFigure = (open: number) => {
    const f = rng.pick(['off', 'eighths', 'running', 'accents', 'gallop', 'tresillo', 'gaps']);
    if (f === 'off') { offHats('chh'); sprinkle('chh', rng.int(1, 4), 0.5, 0.75); }
    else if (f === 'eighths') for (let s = 0; s < len; s += 2) set('chh', s, 0.95, s % 4 === 2 ? 0.85 : 0.5);
    else if (f === 'running') sixteenths('chh', 0.72, 0.2);
    else if (f === 'accents') { const at = rng.pick([[2, 5, 8, 11, 14], [3, 7, 11, 15], [1, 6, 9, 14], [2, 6, 11, 14]]); for (let s = 0; s < len; s++) set('chh', s, 0.7, at.includes(s) ? 0.9 : 0.4); }
    else if (f === 'gallop') for (let s = 0; s < len; s++) { if (s % 4 !== 1) set('chh', s, 0.85, s % 4 === 2 ? 0.9 : 0.55); }
    else if (f === 'tresillo') for (const s of [0, 3, 6, 8, 11, 14]) set('chh', s, 0.9, s % 8 === 0 ? 0.6 : 0.85);
    else for (let s = 0; s < len; s++) if (s % 4 !== 0 && rng.chance(0.75)) set('chh', s, 0.75, s % 2 === 0 ? 0.8 : 0.5);
    if (rng.chance(open)) {
      const o = rng.pick([[2, 6, 10, 14], [2, 6, 10, 14], [6, 14], [14], [2, 10], [10], [7, 14]]);
      for (const s of o) set('ohh', s, 0.85, 0.75);
    }
  };
  const percFigure = (p: number) => {
    if (!rng.chance(p)) return;
    const f = rng.pick([[3, 6, 9, 12, 15], [0, 3, 6, 10, 12], [2, 5, 10, 13], [3, 11], [7, 10, 15], [1, 4, 7, 10, 13], [6, 9, 14], [5, 13], [3, 7, 10], [2, 3, 10, 11], [11, 14, 15]]);
    const by = rng.pick([0, 0, 0, 1, 2]);
    for (const s of f) set('perc', s + by, rng.range(0.6, 0.95), rng.range(0.5, 0.85));
  };

  switch (style) {
    case 'rolling':
      four();
      extraKick(0.35);
      if (rng.chance(0.5)) {
        sixteenths('chh', 0.65, 0.2);
        offHats('chh', 1);
      } else hatFigure(0.5);
      clapFigure('clap', rng.range(0.6, 0.9));
      if (rng.chance(0.4)) for (let s = 3; s < len; s += 3) set('perc', s, rng.range(0.5, 0.9), 0.7);
      else percFigure(1);
      break;
    case 'broken':
      set('kick', 0, 1, 1);
      set('kick', rng.pick([6, 7]), 0.9, 0.9);
      set('kick', rng.pick([10, 11]), 0.85, 0.85);
      sprinkle('kick', 2, 0.3, 0.6, [4, 12]);
      backbeat('snare', 1);
      for (let s = 0; s < len; s += 2) set('chh', s, rng.range(0.6, 1), 0.7);
      sprinkle('chh', 4, 0.3, 0.6);
      sprinkle('perc', 4, 0.3, 0.8);
      sprinkle('snare', 2, 0.2, 0.45, [4, 12]);
      break;
    case 'house':
      four();
      extraKick(0.3);
      clapFigure('clap', 1);
      if (rng.chance(0.65)) offHats('ohh', 1);
      if (rng.chance(0.45)) for (let s = 0; s < len; s++) { if (s % 2 === 1) set('chh', s, rng.range(0.5, 0.9), 0.6); }
      else hatFigure(0.35);
      percFigure(0.75);
      if (rng.chance(0.35)) for (const s of rng.pick([[4, 12], [7, 15], [10], [3, 14]])) set('snare', s, 0.6, 0.5); // rim
      break;
    case 'industrial':
      four();
      rng.pick([[2, 3, 10, 11], [3, 7, 11, 15], [14, 15], [6, 7], [10, 11, 14]]).forEach((s) => set('kick', s, rng.range(0.45, 0.8), 0.6));
      backbeat('snare', 1);
      backbeat('clap', 0.7);
      if (rng.chance(0.5)) sixteenths('chh', 0.75, 0.2);
      else hatFigure(0.4);
      if (rng.chance(0.5)) sprinkle('perc', 5, 0.4, 0.95);
      else percFigure(1);
      break;
    case 'minimal':
      four();
      extraKick(0.25);
      for (const s of rng.pick([[12], [12], [4, 12], [4, 11], [15], [7, 12]])) set('clap', s, rng.range(0.6, 0.9), 0.75);
      if (rng.chance(0.45)) {
        offHats('chh', rng.range(0.7, 1));
        sprinkle('chh', 3, 0.35, 0.6);
      } else hatFigure(0.35);
      percFigure(0.85);
      break;
    case 'trance':
      four();
      extraKick(0.2);
      offHats('ohh', 1);
      clapFigure('clap', 1);
      if (rng.chance(0.4)) sixteenths('chh', 0.6, 0.15);
      else hatFigure(0);
      percFigure(0.7);
      break;
    case 'electro':
      // broken 808-style electro: syncopated kick, hard backbeat, busy hats, cowbell-ish perc
      set('kick', 0, 1, 1);
      for (const s of rng.pick([[6, 10], [7, 10], [3, 6, 10], [6, 11], [3, 10], [5, 10, 11], [6, 9, 14], [2, 7, 10], [10, 13]])) set('kick', s, rng.range(0.75, 1), 0.88);
      backbeat('snare', 1);
      if (rng.chance(0.6)) backbeat('clap', rng.range(0.5, 0.8));
      if (rng.chance(0.4)) for (let s = 0; s < len; s++) set('chh', s, s % 2 === 0 ? rng.range(0.8, 1) : rng.range(0.35, 0.7), s % 4 === 2 ? 0.85 : 0.6);
      else hatFigure(0.4);
      if (rng.chance(0.5)) sprinkle('perc', 3, 0.5, 0.9, [0, 4, 12]);
      else percFigure(1);
      if (rng.chance(0.5)) set('ohh', 14, 0.7, 0.7);
      break;
    case 'motorik':
      // steady motorik pulse: kick on 1 and 3 (+ push), snare on 2 and 4, driving 8th hats
      set('kick', 0, 1, 1);
      // the apache beat and its relatives: where the kick answers the snare is what tells one drummer from another
      for (const s of rng.pick([[2, 8, 10], [8, 10], [8, 11], [6, 8], [2, 6, 8, 10], [8], [7, 8, 10], [2, 8, 14]])) set('kick', s, rng.range(0.8, 1), s === 8 ? 1 : 0.8);
      backbeat('snare', 1);
      if (rng.chance(0.3)) set('snare', rng.pick([7, 9, 14, 15]), 0.55, 0.4);
      const ride = rng.pick(['chh', 'chh', 'ohh'] as DrumLane[]);
      for (let s = 0; s < len; s += 2) set(ride, s, ride === 'ohh' ? 0.8 : 1, s % 4 === 0 ? 0.6 : 0.85);
      if (rng.chance(0.45)) for (let s = 1; s < len; s += 2) set('chh', s, rng.range(0.45, 0.65), 0.4);
      if (rng.chance(0.5)) for (const s of rng.pick([[15], [13, 14, 15], [2, 10], [6, 14], [3, 11]])) set('perc', s, 0.7, 0.6);
      break;
    case 'synthpop':
      // tight pop drum machine: kick 1 & 3, snare+clap backbeat, straight 8th hats
      set('kick', 0, 1, 1);
      for (const s of rng.pick([[8], [8, 10], [7, 8], [4, 8, 12], [6, 8, 14], [8, 11], [3, 8], [6, 10]])) set('kick', s, rng.range(0.8, 1), 0.9);
      backbeat(rng.chance(0.75) ? 'snare' : 'clap', 1);
      if (rng.chance(0.5)) backbeat('clap', rng.range(0.6, 0.9));
      const hats = rng.pick(['eighths', 'sixteenths', 'off', 'figure']);
      if (hats === 'eighths') for (let s = 0; s < len; s += 2) set('chh', s, rng.range(0.85, 1), 0.75);
      else if (hats === 'sixteenths') for (let s = 0; s < len; s++) set('chh', s, 0.85, s % 4 === 0 ? 0.8 : 0.5);
      else if (hats === 'off') offHats('chh');
      else hatFigure(0);
      if (rng.chance(0.5)) for (const s of rng.pick([[6, 14], [14], [2, 6, 10, 14]])) set('ohh', s, 0.7, 0.6);
      percFigure(0.6);
      break;
    case 'italo':
      // italo disco: four-on-floor, clap, offbeat open hats, 16th hats, tom fill at the end
      four();
      extraKick(0.2);
      clapFigure(rng.chance(0.7) ? 'clap' : 'snare', 1);
      if (rng.chance(0.75)) offHats('ohh', 1);
      if (rng.chance(0.5)) sixteenths('chh', 0.6, 0.2);
      else hatFigure(0);
      rng.pick([[13, 14, 15], [10, 11, 14, 15], [7, 15], [3, 6, 11, 14], [12, 13, 14, 15], [5, 6, 13, 14]]).forEach((s, k) => set('perc', s, rng.range(0.55, 0.8), 0.5 + k * 0.12));
      break;
    case 'jungle':
      // after the great breaks: a kick that answers itself around the snares, ghost strokes, hats that push
      set('kick', 0, 1, 1);
      for (const s of rng.pick([[10], [2, 10], [10, 11], [6, 10], [3, 10], [2, 10, 11], [10, 13], [7, 10]])) set('kick', s, s === 10 ? 1 : rng.range(0.7, 0.95), s === 10 ? 0.95 : 0.78);
      backbeat('snare', 1);
      for (const s of rng.pick([[7, 9], [7, 9, 15], [9, 14], [7, 15], [9], [6, 9, 15]])) set('snare', s, rng.range(0.6, 0.85), rng.range(0.3, 0.45));
      if (rng.chance(0.5)) for (let s = 0; s < len; s++) set('chh', s, s % 2 === 0 ? 1 : rng.range(0.4, 0.75), s % 4 === 2 ? 0.85 : s % 2 === 0 ? 0.65 : 0.35);
      else for (const s of rng.pick([[0, 2, 4, 6, 7, 8, 10, 12, 14, 15], [0, 2, 3, 4, 6, 8, 10, 11, 12, 14], [2, 3, 6, 7, 10, 11, 14, 15]])) set('chh', s, 0.95, s % 2 ? 0.4 : s % 4 === 2 ? 0.85 : 0.6);
      for (const s of rng.pick([[14], [10], [6, 14], [2], [7]])) set('ohh', s, 0.75, 0.7);
      for (const s of rng.pick([[3, 11], [5, 13], [6, 11, 14], [2, 9], [7, 10, 15]])) set('perc', s, rng.range(0.55, 0.85), rng.range(0.45, 0.75));
      break;
    case 'liquid':
    case 'twostep':
      // drum & bass with room in it: kick, snare, kick, snare and even hats; the rolling one has a ghost stroke and an open hat
      set('kick', 0, 1, 1);
      set('kick', 10, 1, 0.92);
      backbeat('snare', 1);
      if (style === 'twostep') set('snare', rng.pick([7, 9, 15]), 0.8, 0.35);
      for (const s of [0, 2, 4, 6, 8, 10, 12, 14]) set('chh', s, 1, s % 4 === 2 ? 0.75 : 0.45);
      if (style === 'twostep') set('ohh', 14, 0.75, 0.6);
      break;
    case 'ukg':
      // 2-step: nothing where the third kick should be, the hats skip into the claps, a rim or wood block in the gaps
      set('kick', 0, 1, 1);
      for (const s of rng.pick([[10], [10], [7, 10], [10, 15], [3, 10], [6, 10], [10, 13]])) set('kick', s, s === 10 ? 1 : rng.range(0.6, 0.85), s === 10 ? 0.92 : 0.68);
      backbeat('clap', 1);
      if (rng.chance(0.5)) backbeat('snare', 0.85);
      for (const s of rng.pick([[7], [15], [9, 15], [7, 11], [13]])) set('snare', s, rng.range(0.6, 0.85), rng.range(0.35, 0.5));
      for (const s of rng.pick([[2, 3, 6, 7, 10, 13, 14, 15], [1, 2, 5, 6, 9, 10, 14, 15], [2, 6, 7, 10, 11, 14], [0, 2, 3, 6, 8, 10, 11, 14], [2, 3, 5, 6, 10, 11, 13, 14]])) set('chh', s, 0.95, s % 4 === 2 ? 0.85 : 0.5);
      for (const s of rng.pick([[2, 6, 10, 14], [2, 10], [6, 14], [14], [10]])) set('ohh', s, 0.85, 0.72);
      for (const s of rng.pick([[3, 6, 11], [1, 7, 9, 14], [5, 11, 13], [3, 9], [7, 15], [6, 11, 14]])) set('perc', s, rng.range(0.7, 0.95), rng.range(0.45, 0.75));
      break;
    case 'ebm':
      // marching EBM: kick on 1 and 3 with pickups, hard snare
      set('kick', 0, 1, 1);
      set('kick', 8, 1, 0.95);
      set('kick', rng.pick([2, 3]), rng.range(0.6, 0.85), 0.75);
      set('kick', rng.pick([10, 11]), rng.range(0.6, 0.85), 0.75);
      backbeat('snare', 1);
      if (rng.chance(0.5)) backbeat('clap', rng.range(0.5, 0.8));
      for (let s = 0; s < len; s += 2) set('chh', s, rng.range(0.75, 1), 0.7);
      sprinkle('perc', 4, 0.4, 0.9, [0, 4, 8, 12]);
      break;
    case 'bigbeat':
      // funky breakbeat: syncopated kick, snare on 2 and 4, busy hats
      set('kick', 0, 1, 1);
      set('kick', rng.pick([6, 7]), rng.range(0.8, 1), 0.9);
      set('kick', 10, rng.range(0.7, 0.95), 0.85);
      if (rng.chance(0.4)) set('kick', 3, rng.range(0.4, 0.65), 0.7);
      backbeat('snare', 1);
      sprinkle('snare', 2, 0.25, 0.55, [4, 12]);
      for (let s = 0; s < len; s++) set('chh', s, s % 2 === 0 ? rng.range(0.75, 1) : rng.range(0.3, 0.6), s % 4 === 0 ? 0.6 : 0.75);
      if (rng.chance(0.6)) offHats('ohh', rng.range(0.6, 0.9));
      sprinkle('perc', 3, 0.4, 0.85, [0, 4, 8, 12]);
      break;
    case 'electronic':
    {
      // Kraftwerk-style drum machine: fixed figures, every hit at full weight so each bar repeats exactly
      const eighthHats = () => { for (let s = 0; s < len; s += 2) set('chh', s, 1, s % 4 === 0 ? 0.55 : 0.8); };
      switch (rng.pick(['robots', 'trans', 'numbers'])) {
        case 'robots': {
          set('kick', 0, 1, 1);
          set('kick', 8, 1, 1);
          const pickup = rng.pick([6, 10, -1]);
          if (pickup >= 0) set('kick', pickup, 1, 0.8);
          backbeat('snare', 1);
          eighthHats();
          for (const s of rng.pick([[3, 11], [7, 15], [6, 14], []])) set('perc', s, 1, 0.75);
          break;
        }
        case 'trans':
          four();
          backbeat('snare', 1);
          backbeat('clap', 1);
          eighthHats();
          for (const s of [2, 6, 10, 14]) set('perc', s, 1, 0.6);
          break;
        default:
          set('kick', 0, 1, 1);
          set('kick', 6, 1, 0.9);
          set('kick', 10, 1, 0.9);
          backbeat('clap', 1);
          set('snare', 12, 1, 0.7);
          for (let s = 0; s < len; s++) set('chh', s, 1, s % 4 === 2 ? 0.85 : s % 2 === 0 ? 0.6 : 0.45);
          for (const s of rng.pick([[3, 9, 13], [2, 7, 14], [5, 11, 15]])) set('perc', s, 1, 0.8);
      }
      break;
    }
    // ---- the characters of krautrock (characters.ts): a machine, so every hit counts in full and each bar is the same ----
    case 'robot':
      // stiff: one and three, two and four, and a zap that answers
      set('kick', 0, 1, 1);
      set('kick', 8, 1, 1);
      for (const s of rng.pick([[], [], [6], [10], [11], [14]])) set('kick', s, 1, 0.8);
      backbeat('snare', 1);
      for (const s of rng.pick([[2, 6, 10, 14], [2, 10], [6, 14], [0, 2, 4, 6, 8, 10, 12, 14]])) set('chh', s, 1, s % 4 === 2 ? 0.7 : 0.45);
      for (const s of rng.pick([[3, 11], [7], [15], [6, 7], [10, 13], [14]])) set('perc', s, 1, 0.75);
      break;
    case 'orbit':
      // an even four and the hats against it; everything else is up to the bass
      four();
      if (rng.chance(0.7)) for (const s of rng.pick([[4, 12], [12]])) set('snare', s, 1, 0.65);
      offHats('chh', 1);
      if (rng.chance(0.4)) for (const s of rng.pick([[3, 11], [7, 15], [15]])) set('chh', s, 1, 0.4);
      if (rng.chance(0.4)) for (const s of rng.pick([[7], [11], [14, 15], [3, 10]])) set('perc', s, 1, 0.55);
      break;
    case 'city':
      // the pulse of a hall full of machines: eighths, one of them struck harder, and something metal between
      set('kick', 0, 1, 1);
      set('kick', 8, 1, 0.95);
      for (const s of rng.pick([[4, 12], [4, 12], [6], [10, 14]])) set('kick', s, 1, 0.85);
      backbeat('snare', 1);
      for (let s = 0; s < len; s += 2) set('chh', s, 1, s % 8 === 6 ? 0.8 : s % 4 === 2 ? 0.6 : 0.4);
      for (const s of rng.pick([[3, 6, 11, 14], [2, 5, 10, 13], [6, 14], [3, 7, 11]])) set('perc', s, 1, s % 2 ? 0.6 : 0.75);
      break;
    case 'salon':
      // dry and plain: a kick, a snare, not much on top
      set('kick', 0, 1, 1);
      for (const s of rng.pick([[8], [8], [8, 10], [7, 8], [6, 8]])) set('kick', s, 1, s === 8 ? 1 : 0.8);
      backbeat('snare', 1);
      for (const s of rng.pick([[2, 6, 10, 14], [0, 4, 8, 12], [2, 10], [0, 2, 4, 6, 8, 10, 12, 14]])) set('chh', s, 1, s % 4 === 2 ? 0.65 : 0.45);
      if (rng.chance(0.3)) set('perc', rng.pick([7, 11, 14, 15]), 1, 0.55);
      break;
    case 'neon':
      // light on its feet: soft hats, a snare that hardly touches
      set('kick', 0, 1, 1);
      for (const s of rng.pick([[8], [8], [4, 8, 12], [8, 14], [6, 8]])) set('kick', s, 1, s % 4 === 0 ? 0.95 : 0.7);
      backbeat('snare', 1);
      for (let s = 0; s < len; s += 2) set('chh', s, 1, s % 4 === 2 ? 0.6 : 0.4);
      if (rng.chance(0.5)) set('ohh', rng.pick([14, 6]), 1, 0.45);
      if (rng.chance(0.4)) for (const s of rng.pick([[3, 11], [7, 14], [10, 13]])) set('perc', s, 1, 0.5);
      break;
    case 'wood': {
      // the tune is on wood blocks: a figure of one bar, off the beat, and only a kick and a snare to hold it
      const holes = rng.pick([[2, 5, 8, 11], [1, 4, 9, 14], [3, 6, 9, 13], [2, 7, 10, 13], [1, 5, 8, 12]]);
      const spots = Array.from({ length: len }, (_, s) => s).filter((s) => !holes.includes(s));
      const many = rng.int(6, 8);
      // (the beat it starts on stays; of the others some fall out, so that there are gaps to hear it by)
      while (spots.length > many) spots.splice(rng.int(1, spots.length - 1), 1);
      spots.forEach((s, k) => set('perc', s, 1, k === 0 ? 0.95 : s % 4 === 0 ? 0.6 : 0.8));
      set('kick', 0, 1, 1);
      for (const s of rng.pick([[8], [7], [10], [7, 10], [6, 9]])) set('kick', s, 1, 0.9);
      for (const s of rng.pick([[4, 12], [4, 12], [12]])) set('snare', s, 1, 0.9);
      if (rng.chance(0.5)) for (const s of rng.pick([[6, 14], [2, 10], [14]])) set('chh', s, 1, 0.5);
      break;
    }
    case 'onedrop':
      // reggae one drop: the bar's weight is on the third beat, kick and rim together, nothing on the first
      set('kick', 8, 1, 1);
      set('snare', 8, 1, 0.75);
      if (rng.chance(0.35)) set('kick', rng.pick([14, 15, 6]), 0.7, 0.6);
      for (let s = 0; s < len; s++) if (s % 4 === 2 || (s % 2 === 0 && rng.chance(0.55))) set('chh', s, 0.9, s % 4 === 2 ? 0.8 : 0.45);
      if (rng.chance(0.5)) set('ohh', rng.pick([14, 6]), 0.8, 0.6);
      for (const s of rng.pick([[3, 6, 11], [7, 10], [13, 14, 15], [2, 5], [11, 14]])) set('perc', s, 0.75, rng.range(0.45, 0.7));
      break;
    case 'steppers':
      // four on the floor, rim shots that answer it: the marching dub beat
      four();
      for (const s of rng.pick([[8], [4, 12], [6, 12], [3, 6, 12], [8, 11]])) set('snare', s, 0.95, 0.75);
      for (let s = 0; s < len; s += 2) set('chh', s, 0.85, s % 4 === 2 ? 0.8 : 0.4);
      if (rng.chance(0.4)) for (const s of rng.pick([[7, 15], [3, 11], [13]])) set('chh', s, 0.7, 0.45);
      if (rng.chance(0.6)) set('ohh', rng.pick([14, 6, 10]), 0.8, 0.65);
      for (const s of rng.pick([[3, 6, 11], [7, 10, 14], [5, 13], [11, 14]])) set('perc', s, 0.75, rng.range(0.45, 0.7));
      break;
    case 'hardstyle':
      // the kick is the track: every beat at full weight, the clap on it, open hats against it and little else in the way
      four();
      if (rng.chance(0.3)) for (const s of rng.pick([[15], [14], [14, 15], [7, 15]])) set('kick', s, 0.9, 0.9);
      backbeat('clap', 1);
      if (rng.chance(0.6)) backbeat('snare', 1);
      offHats('ohh', 1);
      if (rng.chance(0.5)) for (let s = 0; s < len; s++) { if (s % 4 !== 0) set('chh', s, 0.9, s % 4 === 2 ? 0.85 : 0.5); }
      else offHats('chh', 1);
      if (rng.chance(0.4)) for (const s of rng.pick([[3, 11], [7, 15], [6, 14], [3, 6, 11, 14]])) set('perc', s, 0.8, 0.7);
      break;
    case 'hardtechno':
      // nothing but the kick on the floor: the open hat against it, sixteenths that roll on, a clap some of the time
      four();
      offHats('ohh', 1);
      for (let s = 0; s < len; s++) if (s % 4 !== 2) set('chh', s, s % 4 === 0 ? 0.6 : 0.85, s % 2 ? 0.55 : 0.4);
      if (rng.chance(0.6)) backbeat('clap', rng.range(0.7, 0.9));
      if (rng.chance(0.35)) for (const s of rng.pick([[3, 11], [7, 15], [6, 14], [10]])) set('perc', s, 0.8, 0.65);
      break;
    case 'techhouse':
      // the clap on two and four and nowhere else, the open hat against the kick, closed sixteenths that lean on the swung ones
      four();
      backbeat('clap', 1);
      offHats('ohh', 1);
      for (let s = 0; s < len; s++) set('chh', s, s % 2 ? 0.9 : 0.75, s % 2 ? rng.range(0.7, 0.85) : s % 4 === 2 ? 0.6 : 0.4);
      percFigure(0.85);
      break;
    case 'hardgroove': {
      // accented sixteenths, a light clap and a busy percussion figure that stays the same bar after bar
      four();
      const accents = rng.pick([[2, 5, 8, 11, 14], [3, 6, 11, 14], [2, 6, 10, 14], [3, 7, 11, 15]]);
      for (let s = 0; s < len; s++) set('chh', s, 0.95, accents.includes(s) ? 0.85 : 0.4);
      for (const s of [4, 12]) set('clap', s, 0.8, 0.5);
      for (const s of rng.pick([[2, 3, 6, 9, 10, 13, 15], [1, 3, 6, 7, 11, 14, 15], [3, 5, 6, 10, 11, 13, 14], [2, 3, 7, 9, 11, 14]])) set('perc', s, 1, s % 2 ? 0.6 : 0.8);
      break;
    }
    case 'classichouse':
      // the clap on two and four, the open hat against every kick, light closed hats and a little percussion
      four();
      backbeat('clap', 1);
      offHats('ohh', 1);
      if (rng.chance(0.5)) for (let s = 1; s < len; s += 2) set('chh', s, rng.range(0.55, 0.85), 0.55);
      else for (let s = 0; s < len; s++) { if (s % 4 !== 2) set('chh', s, 0.75, s % 4 === 0 ? 0.35 : 0.55); }
      percFigure(0.7);
      break;
    case 'psytrance':
      // the bass fills the gaps, so the top stays out of the way: hats against the kick or in sixteenths, a light clap
      four();
      for (const s of [4, 12]) set('clap', s, 0.7, 0.45);
      if (rng.chance(0.5)) {
        offHats('chh', 1);
        if (rng.chance(0.5)) offHats('ohh', 0.9);
      } else for (let s = 0; s < len; s++) { if (s % 4 !== 0) set('chh', s, 0.95, s % 4 === 2 ? 0.8 : 0.45); }
      break;
    case 'dubtechno':
      // hardly more than the kick: a hat or two, a rim or a soft clap somewhere
      four();
      for (const s of rng.pick([[2, 10], [6, 14], [10], [6], [2, 6, 10, 14]])) set('chh', s, 0.85, rng.range(0.3, 0.5));
      if (rng.chance(0.55)) for (const s of rng.pick([[12], [4, 12]])) set('clap', s, 0.7, 0.35);
      for (const s of rng.pick([[7], [11], [3, 14], [13], [6, 9]])) set('perc', s, 0.75, rng.range(0.3, 0.5));
      break;
    case 'halftime':
      // 140 that walks like 70: a kick on the first beat, the snare alone on the third, and air around them
      set('kick', 0, 1, 1);
      for (const s of rng.pick([[], [10], [6], [3], [14], [11], [6, 10], [3, 10]])) set('kick', s, 0.95, 0.78);
      set('snare', 8, 1, 1);
      set('clap', 8, 0.95, 0.75);
      for (const s of rng.pick([[2, 6, 10, 14], [0, 3, 6, 10, 12, 14], [2, 4, 6, 10, 12, 14, 15], [4, 6, 7, 12, 14]])) set('chh', s, 0.95, s % 4 === 2 ? 0.75 : 0.45);
      if (rng.chance(0.5)) set('ohh', rng.pick([14, 6, 4]), 0.85, 0.6);
      if (rng.chance(0.3)) set('snare', rng.pick([15, 6]), 0.85, 0.3);
      for (const s of rng.pick([[3, 11], [7, 13], [5, 14], [6, 11, 15]])) set('perc', s, 0.85, rng.range(0.35, 0.55));
      break;
    case 'nudisco':
      // four on the floor, the clap on two and four, the open hat against every kick, hand percussion that leans on the swing
      four();
      if (rng.chance(0.25)) set('kick', rng.pick([10, 14, 15]), 0.7, 0.6);
      backbeat('clap', 1);
      if (rng.chance(0.4)) backbeat('snare', 0.8);
      offHats('ohh', 1);
      for (let s = 0; s < len; s++) if (s % 4 !== 2) set('chh', s, s % 4 === 0 ? 0.85 : 0.75, s % 4 === 0 ? 0.4 : 0.55);
      for (const s of rng.pick([[3, 6, 11, 14], [2, 5, 10, 13], [3, 7, 11, 15], [6, 7, 14, 15], [3, 6, 10, 13]])) set('perc', s, 0.9, s % 2 ? 0.55 : 0.7);
      break;
    case 'triphop': {
      // a lazy break: the kick answers itself behind the beat, ghost strokes around the snares, eighth hats with a late 16th
      set('kick', 0, 1, 1);
      for (const s of rng.pick([[10], [7, 10], [2, 10], [10, 11], [9], [7, 11]])) set('kick', s, 1, s === 10 ? 0.92 : 0.7);
      backbeat('snare', 1);
      for (const s of rng.pick([[7, 9], [9, 15], [6, 15], [7, 15], [9, 11]])) set('snare', s, 0.85, rng.range(0.22, 0.36));
      const gaps = rng.pick([[], [12], [6], [0, 8]]);
      for (let s = 0; s < len; s += 2) if (!gaps.includes(s)) set('chh', s, 0.95, s % 4 === 2 ? 0.75 : 0.5);
      for (const s of rng.pick([[7], [15], [3, 11], [7, 15]])) set('chh', s, 0.8, 0.3);
      if (rng.chance(0.5)) set('ohh', rng.pick([6, 14]), 0.8, 0.5);
      if (rng.chance(0.6)) for (const s of rng.pick([[3], [11], [5, 13]])) set('perc', s, 0.75, rng.range(0.3, 0.5));
      break;
    }
    case 'sparse':
      set('kick', 0, rng.range(0.6, 1), 0.8);
      set('kick', rng.pick([10, 11]), rng.range(0.2, 0.45), 0.6);
      sprinkle('chh', 5, 0.25, 0.7);
      sprinkle('perc', 3, 0.3, 0.7);
      set('clap', 12, rng.range(0.2, 0.5), 0.5);
      break;
    case 'four':
    default:
      four();
      extraKick(0.45);
      clapFigure(rng.chance(0.6) ? 'clap' : 'snare', rng.range(0.8, 1));
      hatFigure(0.6);
      percFigure(0.8);
      break;
  }
  return { kind: 'drums', length: len, lanes: L };
}
