import { describe, expect, it } from 'vitest';
import { getGenre } from '../src/core/genres';
import { buildSetup } from '../src/core/generate/setup';
import { MOST_MODULES } from '../src/core/generate/slim';
import { createEmptyPatch } from '../src/core/patch';
import { Rng } from '../src/core/rng';
import type { DrumPattern, NotePattern, Patch } from '../src/core/types';

const racks = Array.from({ length: 40 }, (_, s) => buildSetup(createEmptyPatch(), 'house', new Rng(s + 1)));
const drums = (p: Patch) => p.modules.find((m) => (m.type === 'drums' || m.type === 'drumseq') && m.params.style === 'classichouse')!.pattern as DrumPattern;
const hits = (w: number[]) => w.flatMap((x, s) => (x > 0 ? [s] : []));
/** The pad that is played from a written rhythm, and that rhythm. */
const stab = (p: Patch) => {
  const cable = p.cables.find((c) => c.to.port === 'note' && p.modules.find((m) => m.id === c.to.module)!.type === 'pad')!;
  return { pad: p.modules.find((m) => m.id === cable.to.module)!, pattern: p.modules.find((m) => m.id === cable.from.module)!.pattern as NotePattern };
};

describe('house', () => {
  const g = getGenre('house');

  it('has a kick on every beat, the clap on two and four, an open hat against the kick and a shaker', () => {
    for (const p of racks) {
      const { lanes } = drums(p);
      for (const s of [0, 4, 8, 12]) expect(lanes.kick.w[s]).toBe(1);
      expect(hits(lanes.clap.w)).toEqual([4, 12]);
      expect(hits(lanes.ohh.w)).toEqual([2, 6, 10, 14]);
      expect(p.modules.some((m) => m.type === 'metal' && m.params.metalMode === 'closed' && p.cables.some((c) => c.to.module === m.id && p.modules.find((x) => x.id === c.from.module)!.type === 'euclid'))).toBe(true);
    }
  });

  it('keeps its tempo, its size, its kick and two to four chords', () => {
    for (const p of racks) {
      expect(p.bpm).toBeGreaterThanOrEqual(120);
      expect(p.bpm).toBeLessThanOrEqual(126);
      expect(p.modules.length).toBeLessThanOrEqual(MOST_MODULES);
      expect(new Set(p.harmony.progression).size).toBeGreaterThanOrEqual(2);
      const kit = p.modules.find((m) => m.type === 'drumseq' && m.params.style === 'classichouse');
      const kick = kit ? p.modules.find((m) => m.id === p.cables.find((c) => c.from.module === kit.id && c.from.port === 'bd')!.to.module)! : p.modules.find((m) => m.type === 'drums')!;
      const decay = (kit ? kick.params.decay : kick.params.kickDecay) as number;
      expect(decay).toBeGreaterThanOrEqual(g.kickDecay[0]);
      expect(decay).toBeLessThanOrEqual(g.kickDecay[1]);
    }
  });

  it('stabs its chords between the beats', () => {
    for (const p of racks) {
      const { pad, pattern } = stab(p);
      expect(pad.params.movement).toBe('stab');
      const on = pattern.steps.flatMap((x, s) => (x.w > 0 ? [s] : []));
      expect(on.length).toBeGreaterThanOrEqual(2);
      for (const s of on) expect(s % 4).not.toBe(0);
    }
  });

  it('plays its own bass and lead styles', () => {
    for (const p of racks) {
      for (const m of p.modules) {
        if (m.type === 'bass') expect(g.bassStyles).toContain(m.params.style);
        if (m.type === 'lead') expect(g.leadModes).toContain(m.params.mode);
      }
    }
  });
});
