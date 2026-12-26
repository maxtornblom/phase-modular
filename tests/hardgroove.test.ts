import { describe, expect, it } from 'vitest';
import { getGenre } from '../src/core/genres';
import { buildSetup } from '../src/core/generate/setup';
import { MOST_MODULES } from '../src/core/generate/slim';
import { createEmptyPatch } from '../src/core/patch';
import { Rng } from '../src/core/rng';
import type { DrumPattern, Patch } from '../src/core/types';

const racks = Array.from({ length: 40 }, (_, s) => buildSetup(createEmptyPatch(), 'hardgroove', new Rng(s + 1)));
const drums = (p: Patch) => p.modules.find((m) => (m.type === 'drums' || m.type === 'drumseq') && m.params.style === 'hardgroove')!.pattern as DrumPattern;
const source = (p: Patch, to: string) => p.modules.find((m) => m.id === p.cables.find((c) => c.to.module === to && c.to.port.startsWith('trig'))?.from.module);

describe('hard groove', () => {
  const g = getGenre('hardgroove');

  it('has a kick on every beat', () => {
    for (const p of racks) for (const s of [0, 4, 8, 12]) expect(drums(p).lanes.kick.w[s]).toBe(1);
  });

  it('keeps its tempo, its size and one chord', () => {
    for (const p of racks) {
      expect(p.bpm).toBeGreaterThanOrEqual(135);
      expect(p.bpm).toBeLessThanOrEqual(145);
      expect(p.modules.length).toBeLessThanOrEqual(MOST_MODULES);
      expect(new Set(p.harmony.progression).size).toBe(1);
    }
  });

  it('has two percussion voices of a bar each, panned apart, and a ride', () => {
    for (const p of racks) {
      const voices = p.modules.filter((m) => m.type === 'perc4' && source(p, m.id)?.params.steps === 16);
      expect(voices).toHaveLength(2);
      const [low, mid] = voices.sort((a, b) => (a.params.tune as number) - (b.params.tune as number));
      expect(mid.params.tune as number).toBeGreaterThan(low.params.tune as number);
      expect((low.params.pan as number) * (mid.params.pan as number)).toBeLessThan(0);
      expect(p.modules.some((m) => m.type === 'metal' && m.params.metalMode === 'ride')).toBe(true);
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

  it('keeps the kick as short as the style says', () => {
    for (const p of racks) {
      const kit = p.modules.find((m) => m.type === 'drumseq' && m.params.style === 'hardgroove');
      const kick = kit ? p.modules.find((m) => m.id === p.cables.find((c) => c.from.module === kit.id && c.from.port === 'bd')!.to.module)! : p.modules.find((m) => m.type === 'drums')!;
      const decay = (kit ? kick.params.decay : kick.params.kickDecay) as number;
      expect(decay).toBeGreaterThanOrEqual(g.kickDecay[0]);
      expect(decay).toBeLessThanOrEqual(g.kickDecay[1]);
    }
  });

  it('leaves the front to the percussion: no filler line, no shaker, a drone only now and then', () => {
    for (const p of racks) {
      for (const t of ['chordarp', 'randmem'] as const) expect(p.modules.some((m) => m.type === t), t).toBe(false);
      // the only metal voices a Euclid rhythm plays are the ride and, rarely, a drum machine's missing open hat
      for (const m of p.modules.filter((x) => x.type === 'metal' && source(p, x.id)?.type === 'euclid')) expect(m.params.metalMode).not.toBe('closed');
    }
    expect(racks.filter((p) => p.modules.some((m) => m.type === 'drone')).length).toBeLessThanOrEqual(4);
  });
});
