import { describe, expect, it } from 'vitest';
import { getGenre } from '../src/core/genres';
import { develop } from '../src/core/generate/develop';
import { buildSetup } from '../src/core/generate/setup';
import { MOST_MODULES } from '../src/core/generate/slim';
import { createEmptyPatch } from '../src/core/patch';
import { Rng } from '../src/core/rng';
import type { DrumPattern, NotePattern, Patch } from '../src/core/types';

const racks = Array.from({ length: 40 }, (_, s) => buildSetup(createEmptyPatch(), 'psytrance', new Rng(s + 1)));
const drums = (p: Patch) => p.modules.find((m) => (m.type === 'drums' || m.type === 'drumseq') && m.params.style === 'psytrance')!.pattern as DrumPattern;

/** Kick, bass, bass, bass: nothing on the beat, the three 16ths behind it, all on the root. */
const rolls = (line: NotePattern) => {
  for (let s = 0; s < line.length; s++) {
    if (s % 4 === 0) expect(line.steps[s].w).toBe(0);
    else {
      expect(line.steps[s].w).toBeGreaterThan(0);
      expect(line.steps[s].deg).toBe(0);
      expect(line.steps[s].len).toBe(1);
    }
  }
};

describe('psytrance', () => {
  const g = getGenre('psytrance');

  it('has a kick on every beat and a bass on the three 16ths between, on one note', () => {
    for (const p of racks) {
      for (const s of [0, 4, 8, 12]) expect(drums(p).lanes.kick.w[s]).toBe(1);
      const bass = p.modules.find((m) => m.type === 'bass')!;
      expect(bass.params.style).toBe('psy');
      expect(bass.params.density).toBe(1);
      expect(bass.params.prob).toBe(0);
      rolls(bass.pattern as NotePattern);
    }
  });

  it('keeps the beat free when a section plays the bass another way', () => {
    for (const p of racks) {
      const bass = p.modules.find((m) => m.type === 'bass')!;
      for (const v of bass.variants ?? []) {
        const line = develop(bass.pattern, 'bass', v.from!) as NotePattern;
        for (let s = 0; s < line.length; s += 4) expect(line.steps[s].w).toBe(0);
        expect(line.steps.every((x) => x.deg === 0)).toBe(true);
      }
    }
  });

  it('keeps its tempo, its size, a short kick and one chord nearly always', () => {
    for (const p of racks) {
      expect(p.bpm).toBeGreaterThanOrEqual(138);
      expect(p.bpm).toBeLessThanOrEqual(146);
      expect(p.swing).toBe(0);
      expect(p.modules.length).toBeLessThanOrEqual(MOST_MODULES);
      expect(p.modules.some((m) => m.type === 'pad')).toBe(false);
      const kit = p.modules.find((m) => m.type === 'drumseq' && m.params.style === 'psytrance');
      const kick = kit ? p.modules.find((m) => m.id === p.cables.find((c) => c.from.module === kit.id && c.from.port === 'bd')!.to.module)! : p.modules.find((m) => m.type === 'drums')!;
      const decay = (kit ? kick.params.decay : kick.params.kickDecay) as number;
      expect(decay).toBeGreaterThanOrEqual(g.kickDecay[0]);
      expect(decay).toBeLessThanOrEqual(g.kickDecay[1]);
    }
    expect(racks.filter((p) => new Set(p.harmony.progression).size === 1).length).toBeGreaterThanOrEqual(26);
  });

  it('has a lead of its own kind in every take', () => {
    for (const p of racks) {
      const leads = p.modules.filter((m) => m.type === 'lead');
      expect(leads.length).toBeGreaterThan(0);
      for (const m of leads) expect(g.leadModes).toContain(m.params.mode);
    }
  });
});
