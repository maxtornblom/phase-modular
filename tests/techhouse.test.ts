import { describe, expect, it } from 'vitest';
import { getGenre } from '../src/core/genres';
import { buildSetup } from '../src/core/generate/setup';
import { MOST_MODULES } from '../src/core/generate/slim';
import { createEmptyPatch } from '../src/core/patch';
import { Rng } from '../src/core/rng';
import type { DrumPattern, Patch } from '../src/core/types';

const racks = Array.from({ length: 40 }, (_, s) => buildSetup(createEmptyPatch(), 'techhouse', new Rng(s + 1)));
const drums = (p: Patch) => p.modules.find((m) => (m.type === 'drums' || m.type === 'drumseq') && m.params.style === 'techhouse')!.pattern as DrumPattern;
const hits = (w: number[]) => w.flatMap((x, s) => (x > 0 ? [s] : []));

describe('tech house', () => {
  const g = getGenre('techhouse');

  it('has a kick on every beat and the clap on two and four only', () => {
    for (const p of racks) {
      const { lanes } = drums(p);
      for (const s of [0, 4, 8, 12]) expect(lanes.kick.w[s]).toBe(1);
      expect(hits(lanes.clap.w)).toEqual([4, 12]);
      expect(hits(lanes.snare.w)).toEqual([]);
    }
  });

  it('keeps its tempo, its size and at most two chords', () => {
    for (const p of racks) {
      expect(p.bpm).toBeGreaterThanOrEqual(124);
      expect(p.bpm).toBeLessThanOrEqual(130);
      expect(p.modules.length).toBeLessThanOrEqual(MOST_MODULES);
      expect(new Set(p.harmony.progression).size).toBeLessThanOrEqual(2);
    }
  });

  it('plays its own bass and lead styles, the bass short', () => {
    for (const p of racks) {
      for (const m of p.modules) {
        if (m.type === 'bass') {
          expect(g.bassStyles).toContain(m.params.style);
          expect(m.params.decay as number).toBeLessThanOrEqual(0.2);
        }
        if (m.type === 'lead') expect(g.leadModes).toContain(m.params.mode);
      }
    }
  });

  it('keeps the kick as short as the style says', () => {
    for (const p of racks) {
      const kit = p.modules.find((m) => m.type === 'drumseq' && m.params.style === 'techhouse');
      const kick = kit ? p.modules.find((m) => m.id === p.cables.find((c) => c.from.module === kit.id && c.from.port === 'bd')!.to.module)! : p.modules.find((m) => m.type === 'drums')!;
      const decay = (kit ? kick.params.decay : kick.params.kickDecay) as number;
      expect(decay).toBeGreaterThanOrEqual(g.kickDecay[0]);
      expect(decay).toBeLessThanOrEqual(g.kickDecay[1]);
    }
  });

  it('has chords in only a few takes', () => {
    expect(racks.filter((p) => p.modules.some((m) => m.type === 'pad')).length).toBeLessThanOrEqual(10);
  });
});
