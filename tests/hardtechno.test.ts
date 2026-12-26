import { describe, expect, it } from 'vitest';
import { buildSetup } from '../src/core/generate/setup';
import { MOST_MODULES } from '../src/core/generate/slim';
import { createEmptyPatch } from '../src/core/patch';
import { Rng } from '../src/core/rng';
import type { DrumPattern, Patch } from '../src/core/types';

const build = (id: string) => Array.from({ length: 40 }, (_, s) => buildSetup(createEmptyPatch(), id, new Rng(s + 1)));
const racks = build('hardtechno');
const next = (p: Patch, id: string) => p.modules.find((m) => m.id === p.cables.find((c) => c.from.module === id && c.from.port === 'out')?.to.module)!;
const kickOf = (p: Patch) => {
  const seq = p.modules.find((m) => m.type === 'drumseq' && m.params.style === 'hardtechno')!;
  const to = p.cables.find((c) => c.from.module === seq.id && c.from.port === 'bd')!.to.module;
  return { seq, kick: p.modules.find((m) => m.id === to)! };
};

describe('hard techno', () => {
  it('has a kick on every beat that runs through an EQ and an overdrive into the mixer', () => {
    for (const p of racks) {
      const { seq, kick } = kickOf(p);
      expect(kick.type).toBe('hardkick');
      const eq = next(p, kick.id);
      const drive = next(p, eq.id);
      expect([eq.type, drive.type, next(p, drive.id).type]).toEqual(['eq', 'distortion', 'mixer']);
      const { lanes } = seq.pattern as DrumPattern;
      for (const s of [0, 4, 8, 12]) expect(lanes.kick.w[s]).toBe(1);
      expect(p.bpm).toBeGreaterThanOrEqual(148);
      expect(p.bpm).toBeLessThanOrEqual(158);
      expect(p.modules.length).toBeLessThanOrEqual(MOST_MODULES);
    }
  });

  it('has a shorter tail than hardstyle', () => {
    const decay = (p: Patch) => p.modules.find((m) => m.type === 'hardkick')!.params.decay as number;
    const longest = Math.max(...racks.map(decay));
    expect(longest).toBeLessThanOrEqual(0.4);
    expect(Math.min(...racks.map(decay))).toBeGreaterThanOrEqual(0.25);
    expect(longest).toBeLessThan(Math.min(...build('hardstyle').map(decay)));
  });

  it('keeps the kick on one low note, also where the chords move', () => {
    expect(racks.some((p) => new Set(p.harmony.progression).size > 1)).toBe(true);
    for (const p of racks) {
      const { kick } = kickOf(p);
      expect(p.modules.some((m) => m.type === 'harmony')).toBe(false);
      expect(p.cables.some((c) => c.to.module === kick.id && c.to.port === 'voct')).toBe(false);
      expect(kick.params.pitch).toBeLessThanOrEqual(52.5);
    }
  });

  it('gets a rumble in most takes', () => {
    const rumbling = racks.filter((p) => p.modules.some((m) => m.type === 'deepkick') && p.modules.some((m) => m.type === 'lowpass' && (m.params.cutoff as number) <= 125));
    expect(rumbling.length).toBeGreaterThan(28);
  });

  it('never plays an anthem or a reverse bass', () => {
    for (const p of racks) {
      for (const m of p.modules) {
        if (m.type === 'lead') expect(['stab', 'riff']).toContain(m.params.mode);
        if (m.type === 'bass') expect(m.params.style).not.toBe('reverse');
      }
    }
  });

  it('turns its stabs and its riffs into screeches that are over at once', () => {
    let stabs = 0;
    for (const p of racks) {
      const screech = p.modules.find((m) => ['howl', 'acid', 'foldpair'].includes(m.type))!;
      expect(screech).toBeDefined();
      if (p.modules.some((m) => m.type === 'lead' && m.params.mode === 'stab')) stabs++;
      if (screech.type !== 'foldpair') expect(screech.params.decay as number).toBeLessThanOrEqual(0.22);
      else expect(p.modules.find((m) => m.type === 'lpg')!.params.resp as number).toBeLessThanOrEqual(0.3);
      // overdriven, and cut away under it where the kick is
      let at = screech;
      const seen: string[] = [];
      while (at.type !== 'mixer' && seen.length < 8) seen.push((at = next(p, at.id)).type);
      expect(seen).toEqual(expect.arrayContaining(['distortion', 'highpass', 'mixer']));
    }
    expect(stabs).toBeGreaterThan(8);
  });

  it('stays bare: no atmosphere and no Euclid percussion, about two dozen modules', () => {
    const sizes: number[] = [];
    for (let seed = 1; seed <= 200; seed++) {
      const p = buildSetup(createEmptyPatch(), 'hardtechno', new Rng(seed));
      sizes.push(p.modules.length);
      for (const t of ['euclid', 'perc4', 'drone', 'sieve'] as const) expect(p.modules.some((m) => m.type === t), t).toBe(false);
    }
    sizes.sort((a, b) => a - b);
    expect(sizes[100]).toBeGreaterThanOrEqual(22);
    expect(sizes[100]).toBeLessThanOrEqual(28);
    expect(sizes[199]).toBeLessThanOrEqual(MOST_MODULES);
  });
});
