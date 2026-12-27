import { describe, expect, it } from 'vitest';
import { getGenre } from '../src/core/genres';
import { buildSetup } from '../src/core/generate/setup';
import { MOST_MODULES } from '../src/core/generate/slim';
import { alongside, dissolvePart } from '../src/core/parts';
import { createEmptyPatch } from '../src/core/patch';
import { Rng } from '../src/core/rng';
import type { DrumPattern, ModuleState, NotePattern, Patch } from '../src/core/types';

const racks = Array.from({ length: 40 }, (_, s) => buildSetup(createEmptyPatch(), 'dubstep', new Rng(s + 1)));
const kit = (p: Patch) => p.modules.find((m) => m.type === 'drums' || m.type === 'drumseq')!;
const full = (w: number[]) => w.flatMap((x, s) => (x >= 1 ? [s] : []));
/** The modules whose cable runs into this jack. */
const into = (p: Patch, m: ModuleState, port: string) => p.cables.filter((c) => c.to.module === m.id && c.to.port === port).map((c) => ({ m: p.modules.find((x) => x.id === c.from.module)!, port: c.from.port }));
const wobble = (p: Patch) => {
  const lfo = p.modules.find((m) => m.type === 'lfo' && into(p, m, 'ratein').length > 0)!;
  const filter = p.modules.find((m) => m.type === 'lowpass' && into(p, m, 'cut').some((x) => x.m === lfo))!;
  return { lfo, filter, hands: into(p, lfo, 'ratein') };
};
/** Wobbles in each half bar of the four-bar round. */
const speeds = (p: Patch): number[] => {
  const { lfo, hands } = wobble(p);
  return Array.from({ length: 8 }, (_, h) => {
    const beat = h * 2;
    const octaves = hands.reduce((sum, { m }) => sum + (((beat / Number(m.params.rate)) % 1) < 0.5 ? 1 : -1) * (m.params.depth as number), 0);
    return (2 / Number(lfo.params.rate)) * 2 ** octaves;
  });
};

describe('dubstep', () => {
  it('walks at half the tempo: one snare, alone on the third beat', () => {
    for (const p of racks) {
      const { lanes } = kit(p).pattern as DrumPattern;
      expect(full(lanes.snare.w)).toEqual([8]);
      expect(lanes.kick.w[0]).toBe(1);
      for (const s of [4, 8, 12]) expect(lanes.kick.w[s]).toBe(0);
      // the only euclid is the one that starts the wobble over: no shaker, no drifting percussion
      expect(p.modules.filter((m) => m.type === 'euclid')).toHaveLength(1);
      expect(p.modules.some((m) => m.type === 'chordarp' || m.type === 'randmem' || m.type === 'duck')).toBe(false);
      expect(p.modules.length).toBeLessThanOrEqual(MOST_MODULES);
    }
  });

  it('has a wobble in time that changes its speed from bar to bar', () => {
    const seen = new Set<string>();
    for (const p of racks) {
      const { lfo, filter, hands } = wobble(p);
      expect(alongside(p).has(filter.id)).toBe(true);
      expect(lfo.params.depth as number).toBeGreaterThanOrEqual(0.75); // (the last pass over the rack leaves it alone)
      for (const h of hands) expect([h.m.type, h.port, h.m.params.shape]).toEqual(['lfo', 'sqr', 'square']);
      const per = speeds(p);
      for (let b = 0; b < 4; b++) {
        const inBar = per[b * 2] + per[b * 2 + 1];
        expect(Math.abs(inBar - Math.round(inBar))).toBeLessThan(0.001);
      }
      expect(new Set(per.map((x) => x.toFixed(2))).size).toBeGreaterThanOrEqual(2);
      seen.add(per.map((x) => x.toFixed(1)).join(' '));
    }
    expect(seen.size).toBeGreaterThanOrEqual(4);
  });

  it('starts the wobble over every four bars, so it fits however the music was started', () => {
    for (const p of racks) {
      const { lfo, hands } = wobble(p);
      const starts = [lfo, ...hands.map((h) => h.m)].map((m) => into(p, m, 'rst')[0]);
      for (const s of starts) expect([s.m.type, s.port, s.m.params.steps, s.m.params.pulses]).toEqual(['euclid', 'hit', 1, 1]);
      expect(into(p, starts[0].m, 'clk').map((x) => [x.m.type, x.port])).toEqual([['clock', 'bar4']]);
    }
  });

  it('holds its bass notes, over a root a loudspeaker can move', () => {
    for (const p of racks) {
      const bass = p.modules.find((m) => m.type === 'bass')!;
      const line = bass.pattern as NotePattern;
      const notes = line.steps.filter((x) => x.w > 0);
      expect(notes.length / (line.length / 16)).toBeLessThanOrEqual(4);
      expect(notes.reduce((n, x) => n + x.len, 0) / line.length).toBeGreaterThan(0.6);
      expect(p.key).toBeGreaterThanOrEqual(4); // E and up, an octave down: 41 to 62 Hz
      expect(bass.params.octave).toBe(0);
    }
  });

  it('takes the whole wobble out with the part', () => {
    for (const p of racks) {
      const bass = p.modules.find((m) => m.type === 'bass')!;
      const own = alongside(p);
      const q = dissolvePart(p, bass);
      for (const id of own) expect(q.modules.some((m) => m.id === id)).toBe(false);
      expect(q.modules.some((m) => m.type === 'euclid')).toBe(false);
      expect(q.cables.some((c) => c.from.module === bass.id && c.from.port === 'out')).toBe(true);
    }
  });

  it('keeps its tempo and its short kick', () => {
    const g = getGenre('dubstep');
    for (const p of racks) {
      expect(p.bpm).toBeGreaterThanOrEqual(138);
      expect(p.bpm).toBeLessThanOrEqual(142);
      const d = kit(p);
      const kick = d.type === 'drums' ? (d.params.kickDecay as number) : (p.modules.find((m) => ['kick', 'deepkick', 'hardkick'].includes(m.type))!.params.decay as number);
      expect(kick).toBeGreaterThanOrEqual(g.kickDecay[0]);
      expect(kick).toBeLessThanOrEqual(g.kickDecay[1]);
    }
  });
});
