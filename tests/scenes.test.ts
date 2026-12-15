import { describe, expect, it } from 'vitest';
import { lanesToSong } from '../src/core/arrangement';
import { createModule, createEmptyPatch } from '../src/core/patch';
import type { Patch } from '../src/core/types';
import { toEnginePatch } from '../src/engine-client/protocol';
import { loopSong } from '../src/core/arrangement';
import { blendVariants, buildScenes, fadeGain } from '../src/engine-client/scenes';

function rack(): Patch {
  const p = createEmptyPatch();
  const bass = createModule('bass', 0, 0);
  bass.params = { ...bass.params, cutoff: 400 };
  bass.variants = [{ id: 'v1', name: 'Var 1', params: { ...bass.params, cutoff: 2000, wave: 'square' } }];
  p.modules.push(bass);
  return p;
}

describe('variation scenes', () => {
  it('sends nothing when no clip plays a variant', () => {
    const p = rack();
    const bass = p.modules.find((m) => m.type === 'bass')!;
    p.song = lanesToSong({ [bass.id]: [{ start: 0, len: 4 }] }, [bass.id], { enabled: true, parts: [] });
    expect(toEnginePatch(p).scenes).toBeUndefined();
  });

  it('a variant clip becomes one scene that its part starts in', () => {
    const p = rack();
    const bass = p.modules.find((m) => m.type === 'bass')!;
    p.song = lanesToSong({ [bass.id]: [{ start: 0, len: 2 }, { start: 2, len: 2, variant: 'v1' }] }, [bass.id], { enabled: true, parts: [] }, () => true);
    const e = toEnginePatch(p);
    expect(e.scenes).toHaveLength(1);
    expect(e.scenes![0].modules[0].params.cutoff).toBe(2000);
    expect(e.song.parts.map((x) => x.scene)).toEqual([0, 1]);
    expect(e.song.parts[0]).not.toHaveProperty('variants');
  });

  it('a glide becomes a ramp of blended scenes, one per beat, ending on the variant', () => {
    const p = rack();
    const bass = p.modules.find((m) => m.type === 'bass')!;
    p.song = lanesToSong({ [bass.id]: [{ start: 0, len: 2 }, { start: 2, len: 4, variant: 'v1', glide: 2 }] }, [bass.id], { enabled: true, parts: [] }, () => true);
    const built = buildScenes(p);
    const glidePart = p.song.parts.find((x) => x.glides)!;
    expect(glidePart.bars).toBe(2);
    const info = built.parts.get(glidePart.id)!;
    expect(info.ramp).toHaveLength(8);
    const cutoffs = info.ramp!.map((r) => Number(built.scenes[r.scene - 1].modules[0].params.cutoff));
    expect(cutoffs).toEqual([...cutoffs].sort((a, b) => a - b)); // rises monotonically
    expect(cutoffs[0]).toBeGreaterThan(400);
    expect(cutoffs[7]).toBeCloseTo(400 + 1600 * (8 / 8) * 1, 0); // last beat of the glide reaches the variant
    // the part after the glide plays the plain variant scene
    const after = p.song.parts.find((x) => !x.glides && x.variants)!;
    expect(built.scenes[built.parts.get(after.id)!.scene - 1].modules[0].params.cutoff).toBe(2000);
  });

  it('a fade-in becomes a ramp of scenes whose level rises, a fade-out one that falls', () => {
    const p = rack();
    const bass = p.modules.find((m) => m.type === 'bass')!;
    p.song = lanesToSong({ [bass.id]: [{ start: 0, len: 6, fadeIn: 2, fadeOut: 2 }] }, [bass.id], { enabled: true, parts: [] }, () => true);
    expect(p.song.parts.map((x) => [x.bars, x.fades?.[bass.id]?.dir])).toEqual([[2, 'in'], [2, undefined], [2, 'out']]);
    const built = buildScenes(p);
    const levels = (i: number) => built.parts.get(p.song.parts[i].id)!.ramp!.map((r) => Number(built.scenes[r.scene - 1]?.modules[0].params.level ?? 0.8));
    const up = levels(0);
    expect(up).toHaveLength(8);
    expect(up).toEqual([...up].sort((a, b) => a - b));
    expect(up[0]).toBeLessThan(0.2);
    const down = levels(2);
    expect(down).toEqual([...down].sort((a, b) => b - a));
    expect(down[7]).toBe(0);
    expect(built.parts.get(p.song.parts[1].id)!.ramp).toBeUndefined(); // the middle plays at full level
  });

  it('fade curves and the loop region keep the fade in step', () => {
    expect(fadeGain('in', 'linear', 0.5)).toBe(0.5);
    expect(fadeGain('in', 'slow', 0.5)).toBe(0.25);
    expect(fadeGain('in', 'fast', 0.5)).toBe(0.75);
    expect(fadeGain('out', 'linear', 0.25)).toBe(0.75);
    const song = lanesToSong({ t: [{ start: 0, len: 4, fadeIn: 4 }] }, ['t'], { enabled: true, parts: [], loop: { start: 2, len: 2 } });
    expect(loopSong(song).parts[0].fades!.t.offset).toBe(2);
  });

  it('blends numbers and switches choices at the midpoint', () => {
    const a = { id: 'a', name: 'a', params: { x: 0, wave: 'saw' }, pattern: undefined };
    const b = { id: 'b', name: 'b', params: { x: 10, wave: 'square' }, pattern: undefined };
    expect(blendVariants(a, b, 0.25).params).toEqual({ x: 2.5, wave: 'saw' });
    expect(blendVariants(a, b, 0.75).params).toEqual({ x: 7.5, wave: 'square' });
  });
});

describe('mixer switches', () => {
  it('off and solo silence tracks on the way to the engine without touching their knobs', () => {
    const p = rack();
    const bass = p.modules.find((m) => m.type === 'bass')!;
    const lead = createModule('lead', 0, 0);
    p.modules.push(lead);
    const level = (e: ReturnType<typeof toEnginePatch>, id: string) => e.modules.find((m) => m.id === id)!.params.level;
    expect(level(toEnginePatch(p), bass.id)).not.toBe(0);
    p.mixer = { off: [bass.id], solo: [] };
    expect(level(toEnginePatch(p), bass.id)).toBe(0);
    expect(level(toEnginePatch(p), lead.id)).not.toBe(0);
    p.mixer = { off: [], solo: [lead.id] };
    expect(level(toEnginePatch(p), bass.id)).toBe(0);
    expect(level(toEnginePatch(p), lead.id)).not.toBe(0);
    expect(bass.params.level).not.toBe(0); // the stored patch is unchanged
  });
});
