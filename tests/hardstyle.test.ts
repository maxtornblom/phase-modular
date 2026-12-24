import { describe, expect, it } from 'vitest';
import { tailPitch } from '../src/core/generate/hardstyle';
import { mixKnobs } from '../src/core/generate/mixdown';
import { MOST_MODULES } from '../src/core/generate/slim';
import { buildSetup } from '../src/core/generate/setup';
import { createEmptyPatch } from '../src/core/patch';
import { Rng } from '../src/core/rng';
import type { DrumPattern, NotePattern, Patch } from '../src/core/types';

const racks = Array.from({ length: 40 }, (_, s) => buildSetup(createEmptyPatch(), 'hardstyle', new Rng(s + 1)));
const next = (p: Patch, id: string) => p.modules.find((m) => m.id === p.cables.find((c) => c.from.module === id && c.from.port === 'out')?.to.module)!;

describe('hardstyle', () => {
  it('has a kick on every beat that runs through an EQ and an overdrive, whose level is its fader', () => {
    for (const p of racks) {
      const kick = p.modules.find((m) => m.type === 'hardkick')!;
      const eq = next(p, kick.id);
      const drive = next(p, eq.id);
      expect([eq.type, drive.type, next(p, drive.id).type]).toEqual(['eq', 'distortion', 'mixer']);
      expect(kick.params.dist as number).toBeGreaterThanOrEqual(0.8); // (the finish leaves it as hard as it was made)
      expect(mixKnobs(p).filter((k) => k.role === 'kick').map((k) => k.module)).toEqual([drive.id]);
      const { lanes } = p.modules.find((m) => m.type === 'drumseq' && m.params.style === 'hardstyle')!.pattern as DrumPattern;
      for (const s of [0, 4, 8, 12]) expect(lanes.kick.w[s]).toBe(1);
    }
  });

  it('tunes the tail to the key, or to every chord where they move', () => {
    let moving = 0;
    for (const p of racks) {
      const kick = p.modules.find((m) => m.type === 'hardkick')!;
      const roots = p.modules.find((m) => m.type === 'harmony');
      expect(!!roots).toBe(new Set(p.harmony.progression).size > 1);
      expect(tailPitch(p.key)).toBeGreaterThan(43);
      expect(tailPitch(p.key)).toBeLessThan(62);
      if (!roots) { expect(kick.params.pitch).toBe(tailPitch(p.key)); continue; }
      moving++;
      expect(roots.params.hbars).toBe(p.harmony.barsPerChord);
      expect(p.harmony.progression.map((_, i) => Number(roots.params[`hd${i + 1}`]))).toEqual(p.harmony.progression);
      expect(p.cables.some((c) => c.from.module === roots.id && c.from.port === 'hroot' && c.to.module === kick.id && c.to.port === 'voct')).toBe(true);
      // the clock reaches it before the drums, or the first kick would be out of tune
      const ticks = p.cables.filter((c) => c.to.port === 'clk').map((c) => p.modules.find((m) => m.id === c.to.module)!.type);
      expect(ticks.indexOf('harmony')).toBeLessThan(ticks.indexOf('drumseq'));
    }
    expect(moving).toBeGreaterThan(20);
  });

  it('leaves the beat to the kick: the bass plays behind it and ducks', () => {
    for (const p of racks) {
      const bass = p.modules.find((m) => m.type === 'bass')!;
      expect((bass.pattern as NotePattern).steps.every((s, i) => i % 4 !== 0 || s.w === 0)).toBe(true);
      // the bass and the tune both step back for the kick, however large the rack is
      for (const role of ['bass', 'lead'] as const) {
        let at = p.modules.find((m) => m.id === mixKnobs(p).find((k) => k.role === role)!.module)!;
        const seen: string[] = [];
        while (at.type !== 'output' && seen.length < 12) seen.push((at = next(p, at.id)).type);
        expect(seen, role).toContain('duck');
      }
      expect(p.modules.length).toBeLessThanOrEqual(MOST_MODULES);
      expect(p.bpm).toBeGreaterThanOrEqual(150);
    }
  });

  it('has one tune over all its chords: a hook that returns, no wild leaps, the same notes in every section', () => {
    for (const p of racks) {
      const lead = p.modules.find((m) => m.type === 'lead')!;
      const { steps, length } = lead.pattern as NotePattern;
      expect([lead.params.mode, length, lead.params.variation, lead.params.prob]).toEqual(['anthem', 64, 0, 0]);
      const root = (b: number) => { const r = p.harmony.progression[Math.floor(b / p.harmony.barsPerChord) % p.harmony.progression.length]; return r > 4 ? r - 7 : r; };
      const tune = steps.flatMap((x, i) => (x.w > 0 ? [root(Math.floor(i / 16)) + x.deg + 7 * x.oct] : []));
      tune.slice(1).forEach((d, i) => expect(Math.abs(d - tune[i])).toBeLessThanOrEqual(4));
      expect(Math.max(...tune) - Math.min(...tune)).toBeLessThanOrEqual(10);
      const places = (b: number) => steps.slice(b * 16, b * 16 + 16).map((x) => x.w > 0).join();
      expect([places(1), places(2)]).toEqual([places(0), places(0)]);
      expect(lead.variants ?? []).toEqual([]);
      expect(p.modules.some((m) => m.type === 'howl')).toBe(false);
      const swarm = p.modules.find((m) => m.type === 'swarm')!;
      expect(p.cables.some((c) => c.to.module === swarm.id && c.to.port === 'detcv')).toBe(false); // (it would drift out of tune)
    }
  });
});
