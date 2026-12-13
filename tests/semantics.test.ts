import { describe, expect, it } from 'vitest';
import { Rng } from '../src/core/rng';
import { DRUM_MIDI, cableIsValid, chordRootAt, gateTargetAt, humanize, songActive, songBarAt, stepDur, stepFires, swingOffset } from '../src/core/semantics';
import type { Song } from '../src/core/types';

const song: Song = {
  enabled: true,
  parts: [
    { id: 'a', name: 'A', bars: 2, muted: ['bass'] },
    { id: 'b', name: 'B', bars: 3, muted: ['drums'] },
  ],
};

describe('stepFires', () => {
  it('reference vectors', () => {
    expect(stepFires(1, 0.3, 0, 0.99)).toBe(true);
    expect(stepFires(0.4, 0.3, 0, 0.0)).toBe(false);
    expect(stepFires(0.4, 0.9, 0, 0.99)).toBe(true);
    expect(stepFires(0, 1, 1, 0)).toBe(false);
    // p = (0.5 + 0.5 - 1) * 4 = 0 -> never fires; p = 0.5 -> det 1, randomness 0.5 -> threshold 0.5
    expect(stepFires(0.5, 0.5, 1, 0)).toBe(false);
    expect(stepFires(0.5, 0.625, 1, 0.49)).toBe(true); // p = 0.5, det 1 -> fires while rnd < 0.5
    expect(stepFires(0.5, 0.625, 1, 0.5)).toBe(false);
  });
});

describe('humanize', () => {
  it('uses injected rnd: jitter first, velocity second', () => {
    const seq = [1, 0];
    let i = 0;
    const [t, v] = humanize(1, 0.8, 0.5, false, () => seq[i++]);
    expect(t).toBeCloseTo(1 + 0.5 * 0.5 * 0.014, 12);
    expect(v).toBeCloseTo(0.8, 12);
    const [t2, v2] = humanize(0, 1, 1, true, () => 0);
    expect(t2).toBe(0); // clamped at 0
    expect(v2).toBe(1);
    expect(humanize(1, 1, 1, true, () => 1)[1]).toBeCloseTo(0.65, 12);
  });
});

describe('timing', () => {
  it('stepDur', () => {
    expect(stepDur(120)).toBeCloseTo(0.125, 12);
    expect(stepDur(128)).toBeCloseTo(60 / 128 / 4, 12);
  });
  it('swingOffset pushes odd steps only', () => {
    const d = 0.125;
    expect(swingOffset(0, 0.5, d)).toBe(0);
    expect(swingOffset(2, 0.5, d)).toBe(0);
    expect(swingOffset(1, 0.5, d)).toBeCloseTo(0.5 * 0.42 * d, 12);
    expect(swingOffset(17, 1, d)).toBeCloseTo(0.42 * d, 12);
    expect(swingOffset(1, 0, d)).toBe(0);
  });
});

describe('song', () => {
  it('songActive', () => {
    expect(songActive(song)).toBe(true);
    expect(songActive({ ...song, enabled: false })).toBe(false);
    expect(songActive({ ...song, enabled: false }, true)).toBe(true);
    expect(songActive({ enabled: true, parts: [] })).toBe(false);
    expect(songActive(undefined)).toBe(false);
  });
  it('songBarAt wraps and honours origin', () => {
    expect(songBarAt(song, 0)).toBe(0);
    expect(songBarAt(song, 4)).toBe(4);
    expect(songBarAt(song, 5)).toBe(0);
    expect(songBarAt(song, 12)).toBe(2);
    expect(songBarAt(song, 7, 3)).toBe(4);
    expect(songBarAt(song, 1, 3)).toBe(3); // before the origin wraps backwards
    expect(songBarAt({ ...song, enabled: false }, 3)).toBeNull();
    expect(songBarAt({ ...song, enabled: false }, 3, 0, true)).toBe(3);
  });
  it('gateTargetAt mutes per part', () => {
    expect(gateTargetAt(song, 'bass', 0)).toBe(0);
    expect(gateTargetAt(song, 'bass', 1)).toBe(0);
    expect(gateTargetAt(song, 'bass', 2)).toBe(1);
    expect(gateTargetAt(song, 'drums', 2)).toBe(0);
    expect(gateTargetAt(song, 'drums', 5)).toBe(1); // wrapped to part A
    expect(gateTargetAt({ ...song, enabled: false }, 'bass', 0)).toBe(1);
  });
});

describe('chordRootAt', () => {
  const h = { progression: [0, 5, 3, 4], barsPerChord: 2 };
  it('table', () => {
    const table: [number, number][] = [
      [0, 0], [31, 0], [32, 5], [63, 5], [64, 3], [96, 4], [127, 4], [128, 0], [160, 5],
    ];
    for (const [step, root] of table) expect(chordRootAt(h, step), `step ${step}`).toBe(root);
  });
  it('barsPerChord < 1 is treated as 1; empty progression gives 0', () => {
    expect(chordRootAt({ progression: [0, 5], barsPerChord: 0 }, 16)).toBe(5);
    expect(chordRootAt({ progression: [], barsPerChord: 1 }, 5)).toBe(0);
  });
});

describe('drum map / cables', () => {
  it('DRUM_MIDI', () => {
    expect(DRUM_MIDI).toEqual({ kick: 36, snare: 38, clap: 39, chh: 42, ohh: 46, perc: 37 });
  });
  it('cableIsValid matches signal types and directions', () => {
    expect(cableIsValid('drums', 'out', 'output', 'in')).toBe(true);
    expect(cableIsValid('drums', 'nope', 'output', 'in')).toBe(false);
    expect(cableIsValid('output', 'in', 'drums', 'out')).toBe(false);
  });
});

// Reference vectors for the C++ port of mulberry32 (src/core/rng.ts). next() = u32 / 2^32 (exact in a double).
describe('Rng reference vectors', () => {
  const vectors: Record<number, number[]> = {
    1: [0.62707394058816135, 0.0027357211802154779, 0.52744703995995224, 0.98105096747167408, 0.96837789821438491],
    2: [0.73425094434060156, 0.32499843230471015, 0.28529605525545776, 0.53795515745878220, 0.87528794701211154],
    3: [0.72022678377106786, 0.038662160513922572, 0.45619219262152910, 0.074928009649738669, 0.76300538983196020],
  };
  it('first 5 next() values', () => {
    for (const seed of [1, 2, 3]) {
      const r = new Rng(seed);
      expect(Array.from({ length: 5 }, () => r.next())).toEqual(vectors[seed]);
    }
  });
  it('u32 outputs (what C++ computes before dividing by 2^32)', () => {
    const u32: Record<number, number[]> = {
      1: [2693262067, 11749833, 2265367787, 4213581821, 4159151403],
      2: [3153583793, 1395857638, 1225337227, 2310499808, 3759333107],
      3: [3093350482, 166052715, 1959330548, 321813351, 3277083196],
    };
    for (const seed of [1, 2, 3]) {
      const r = new Rng(seed);
      expect(Array.from({ length: 5 }, () => r.next() * 4294967296)).toEqual(u32[seed]);
    }
  });
});
