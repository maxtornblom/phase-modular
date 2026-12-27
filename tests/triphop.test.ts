import { describe, expect, it } from 'vitest';
import { buildSetup } from '../src/core/generate/setup';
import { MOST_MODULES } from '../src/core/generate/slim';
import { createEmptyPatch } from '../src/core/patch';
import { Rng } from '../src/core/rng';
import type { DrumPattern, NotePattern, Patch } from '../src/core/types';

const racks = Array.from({ length: 40 }, (_, s) => buildSetup(createEmptyPatch(), 'triphop', new Rng(s + 1)));
/** The drummer in front, and the worn one behind (generate/breaks.ts). */
const drummers = (p: Patch) => p.modules.filter((m) => m.type === 'drums' || m.type === 'drumseq').map((m) => (m.pattern as DrumPattern).lanes);

describe('trip hop', () => {
  it('is a slow, lazy break: snares on two and four, ghosts around them, a second drummer', () => {
    for (const p of racks) {
      const [front, behind] = drummers(p);
      expect(behind).toBeDefined();
      for (const s of [4, 12]) expect(front.snare.w[s]).toBe(1);
      const ghosts = front.snare.w.flatMap((w, s) => (w > 0 && s % 8 !== 4 ? [front.snare.v[s]] : []));
      expect(ghosts.length).toBeGreaterThanOrEqual(1);
      for (const v of ghosts) expect(v).toBeLessThan(0.4);
      expect(p.swing).toBeGreaterThanOrEqual(0.4);
      expect(p.bpm).toBeGreaterThanOrEqual(84);
      expect(p.bpm).toBeLessThanOrEqual(92);
      expect(p.modules.length).toBeLessThanOrEqual(MOST_MODULES);
    }
  });

  it('has few bass notes and dark chords', () => {
    for (const p of racks) {
      const line = p.modules.find((m) => m.type === 'bass')!.pattern as NotePattern;
      expect(line.steps.filter((x) => x.w > 0.8).length / (line.length / 16)).toBeLessThanOrEqual(4);
      const pad = p.modules.find((m) => m.type === 'pad')!;
      expect(['seventh', 'ninth']).toContain(pad.params.voicing);
      expect(pad.params.cutoff as number).toBeLessThanOrEqual(1700);
    }
  });

  it('comes from an old record: crackle, and nothing that pumps, rolls or rises', () => {
    for (const p of racks) {
      const old = p.modules.filter((m) => m.type === 'weather');
      expect(old).toHaveLength(1);
      expect(old[0].params.level as number).toBeGreaterThan(0);
      expect(p.modules.some((m) => ['duck', 'euclid', 'noise', 'chordarp', 'randmem'].includes(m.type))).toBe(false);
    }
  });

  it('gives its master back to the next Random press', () => {
    const next = buildSetup({ ...racks[0], modules: racks[0].modules.filter((m) => m.type === 'output'), cables: [] }, 'house', new Rng(5));
    expect(next.master.glue).toBe(0.45);
  });
});
