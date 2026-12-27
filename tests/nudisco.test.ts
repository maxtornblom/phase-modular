import { describe, expect, it } from 'vitest';
import { getGenre } from '../src/core/genres';
import { buildSetup } from '../src/core/generate/setup';
import { MOST_MODULES } from '../src/core/generate/slim';
import { createEmptyPatch } from '../src/core/patch';
import { Rng } from '../src/core/rng';
import { SCALES } from '../src/core/theory';
import type { DrumPattern, NotePattern, Patch } from '../src/core/types';

const racks = Array.from({ length: 40 }, (_, s) => buildSetup(createEmptyPatch(), 'nudisco', new Rng(s + 1)));
const kit = (p: Patch) => (p.modules.find((m) => m.type === 'drums' || m.type === 'drumseq')!.pattern as DrumPattern).lanes;
const hits = (w: number[]) => w.flatMap((x, s) => (x > 0 ? [s] : []));

describe('nu disco', () => {
  const g = getGenre('nudisco');

  it('has four on the floor, the clap on two and four and an open hat against every kick', () => {
    for (const p of racks) {
      const lanes = kit(p);
      for (const s of [0, 4, 8, 12]) expect(lanes.kick.w[s]).toBe(1);
      expect(hits(lanes.clap.w)).toEqual([4, 12]);
      expect(hits(lanes.ohh.w)).toEqual([2, 6, 10, 14]);
      expect(p.modules.length).toBeLessThanOrEqual(MOST_MODULES);
      expect(p.bpm).toBeGreaterThanOrEqual(g.bpm[0]);
      expect(p.bpm).toBeLessThanOrEqual(g.bpm[1]);
    }
  });

  it('has a bass that pops up to the octave', () => {
    for (const p of racks) {
      const bass = p.modules.find((m) => m.type === 'bass')!;
      const line = bass.pattern as NotePattern;
      const up = line.steps.filter((x) => x.w > 0 && x.oct === 1).length;
      expect(up / (line.length / 16)).toBeGreaterThanOrEqual(1);
      expect(SCALES[p.scale]).toBeDefined();
    }
  });

  it('plays seventh chords in a rhythm, through a filter that is moved by hand', () => {
    for (const p of racks) {
      const pad = p.modules.find((m) => m.type === 'pad' && p.cables.some((c) => c.to.module === m.id && c.to.port === 'note'))!;
      expect(['seventh', 'ninth']).toContain(pad.params.voicing);
      expect(pad.params.movement).toBe('stab');
      const filter = p.modules.find((m) => m.type === 'lowpass')!;
      const sweep = (p.song.automation ?? []).filter((l) => l.module === filter.id && l.param === 'cutoff');
      expect(sweep).toHaveLength(1);
      const v = sweep[0].points.map((x) => x.v);
      expect(Math.log2(Math.max(...v) / Math.min(...v))).toBeGreaterThan(1.5);
      expect(new Set(p.harmony.progression).size).toBeGreaterThanOrEqual(3);
    }
  });
});
