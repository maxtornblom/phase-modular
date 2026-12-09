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

  switch (style) {
    case 'rolling':
      four();
      sixteenths('chh', 0.65, 0.2);
      offHats('chh', 1);
      backbeat('clap', rng.range(0.6, 0.9));
      for (let s = 3; s < len; s += 3) set('perc', s, rng.range(0.5, 0.9), 0.7);
      if (rng.chance(0.5)) set('ohh', rng.pick([6, 14]), 0.7);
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
      backbeat('clap', 1);
      offHats('ohh', 1);
      for (let s = 0; s < len; s++) if (s % 2 === 1) set('chh', s, rng.range(0.5, 0.9), 0.6);
      sprinkle('perc', 3, 0.3, 0.7, [0, 4, 8, 12]);
      if (rng.chance(0.4)) backbeat('snare', 0.5);
      break;
    case 'industrial':
      four();
      [2, 3, 10, 11].forEach((s) => set('kick', s, rng.range(0.35, 0.75), 0.6));
      backbeat('snare', 1);
      backbeat('clap', 0.7);
      sixteenths('chh', 0.75, 0.2);
      sprinkle('perc', 5, 0.4, 0.95);
      if (rng.chance(0.6)) offHats('ohh', 0.6);
      break;
    case 'minimal':
      four();
      set('clap', 12, rng.range(0.55, 0.9), 0.75);
      offHats('chh', rng.range(0.7, 1));
      sprinkle('chh', 3, 0.25, 0.5);
      sprinkle('perc', 4, 0.35, 0.85, [0, 8]);
      if (rng.chance(0.5)) set('ohh', 14, 0.5, 0.6);
      break;
    case 'trance':
      four();
      offHats('ohh', 1);
      backbeat('clap', 1);
      sixteenths('chh', 0.55, 0.15);
      set('perc', 15, 0.5, 0.6);
      set('perc', 13, 0.4, 0.5);
      break;
    case 'electro':
      // broken 808-style electro: syncopated kick, hard backbeat, busy hats, cowbell-ish perc
      set('kick', 0, 1, 1);
      set('kick', rng.pick([6, 7]), 1, 0.9);
      set('kick', 10, rng.range(0.7, 1), 0.85);
      if (rng.chance(0.5)) set('kick', 3, rng.range(0.4, 0.7), 0.7);
      backbeat('snare', 1);
      backbeat('clap', rng.range(0.5, 0.8));
      for (let s = 0; s < len; s++) set('chh', s, s % 2 === 0 ? rng.range(0.8, 1) : rng.range(0.35, 0.7), s % 4 === 2 ? 0.85 : 0.6);
      sprinkle('perc', 3, 0.5, 0.9, [0, 4, 12]);
      if (rng.chance(0.5)) set('ohh', 14, 0.7, 0.7);
      break;
    case 'motorik':
      // steady motorik pulse: kick on 1 and 3 (+ push), snare on 2 and 4, driving 8th hats
      set('kick', 0, 1, 1);
      set('kick', 8, 1, 1);
      set('kick', rng.pick([10, 11]), rng.range(0.7, 0.95), 0.8);
      backbeat('snare', 1);
      for (let s = 0; s < len; s += 2) set('chh', s, 1, s % 4 === 0 ? 0.6 : 0.85);
      for (let s = 1; s < len; s += 2) set('chh', s, rng.range(0.15, 0.4), 0.4);
      if (rng.chance(0.4)) set('perc', 15, 0.6, 0.6);
      break;
    case 'synthpop':
      // tight pop drum machine: kick 1 & 3, snare+clap backbeat, straight 8th hats
      set('kick', 0, 1, 1);
      set('kick', 8, 1, 1);
      if (rng.chance(0.6)) set('kick', rng.pick([7, 10, 11]), rng.range(0.6, 0.9), 0.8);
      backbeat('snare', 1);
      backbeat('clap', rng.range(0.6, 0.9));
      for (let s = 0; s < len; s += 2) set('chh', s, rng.range(0.85, 1), 0.75);
      if (rng.chance(0.5)) [6, 14].forEach((s) => set('ohh', s, 0.7, 0.6));
      sprinkle('perc', 2, 0.3, 0.6, [0, 4, 8, 12]);
      break;
    case 'italo':
      // italo disco: four-on-floor, clap, offbeat open hats, 16th hats, tom fill at the end
      four();
      backbeat('clap', 1);
      offHats('ohh', 1);
      sixteenths('chh', 0.55, 0.2);
      [13, 14, 15].forEach((s) => set('perc', s, rng.range(0.35, 0.6), 0.5 + (s - 13) * 0.15));
      break;
    case 'jungle':
      // broken amen-style: displaced kick, ghost snares, busy 16th hats
      set('kick', 0, 1, 1);
      set('kick', rng.pick([10, 11]), rng.range(0.8, 1), 0.9);
      if (rng.chance(0.5)) set('kick', rng.pick([6, 7]), rng.range(0.5, 0.75), 0.75);
      backbeat('snare', 1);
      sprinkle('snare', 3, 0.2, 0.55, [4, 12]);
      sixteenths('chh', 0.6, 0.25);
      sprinkle('ohh', 2, 0.4, 0.75);
      sprinkle('perc', 3, 0.35, 0.8, [0, 8]);
      break;
    case 'ukg':
      // 2-step garage: displaced kick, snap clap, syncopated hats
      set('kick', 0, 1, 1);
      set('kick', 10, rng.range(0.85, 1), 0.9);
      if (rng.chance(0.5)) set('kick', rng.pick([3, 6]), rng.range(0.4, 0.7), 0.7);
      backbeat('clap', 1);
      if (rng.chance(0.4)) set('snare', rng.pick([9, 13]), rng.range(0.4, 0.7), 0.7);
      offHats('ohh', rng.range(0.7, 1));
      for (let s = 0; s < len; s += 2) set('chh', s, rng.range(0.5, 0.9), 0.65);
      sprinkle('chh', 3, 0.25, 0.55);
      sprinkle('perc', 2, 0.4, 0.75, [0, 10]);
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
      if (rng.chance(0.4)) set('kick', rng.pick([7, 14, 15]), rng.range(0.25, 0.55), 0.7);
      backbeat(rng.chance(0.6) ? 'clap' : 'snare', rng.range(0.8, 1));
      if (rng.chance(0.5)) {
        offHats('ohh', 0.9);
        sixteenths('chh', 0.5, 0.25);
      } else {
        offHats('chh', 1);
        sprinkle('chh', 5, 0.3, 0.7);
      }
      sprinkle('perc', 4, 0.3, 0.85, [0, 4, 8, 12]);
      break;
  }
  return { kind: 'drums', length: len, lanes: L };
}
