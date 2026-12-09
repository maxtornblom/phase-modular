import { describe, expect, it } from 'vitest';
import { buildSetup } from '../src/core/generate/setup';
import { createEmptyPatch, createModule, parsePatch, serializePatch } from '../src/core/patch';
import { Rng } from '../src/core/rng';
import { autoArrange, createSongPart, normalizeSong, partAtBar, pruneSong, remapSongIds, songTotalBars, songTracks } from '../src/core/song';
import type { ModuleType, Patch } from '../src/core/types';

const rack = (types: ModuleType[]): Patch => {
  const p = createEmptyPatch();
  return { ...p, modules: [...types.map((t) => createModule(t, 0, 0)), ...p.modules] };
};

describe('song persistence', () => {
  it('old files without song load as empty disabled song', () => {
    const p = createEmptyPatch();
    const raw = JSON.parse(serializePatch(p));
    delete raw.song;
    expect(parsePatch(JSON.stringify(raw)).song).toEqual({ enabled: false, parts: [] });
  });
  it('round-trips identically', () => {
    const p = rack(['drums', 'bass']);
    p.song = { enabled: true, parts: [createSongPart('Intro', 8, [p.modules[0].id]), createSongPart('Drop', 16)] };
    const s = serializePatch(p);
    expect(serializePatch(parsePatch(s))).toBe(s);
  });
});

describe('normalizeSong', () => {
  const ids = new Set(['a', 'b']);
  it('survives garbage', () => {
    for (const g of [null, undefined, 5, 'x', [], { parts: 'no' }, { parts: [null, 3, {}, { bars: 'x' }] }]) {
      expect(() => normalizeSong(g, ids)).not.toThrow();
      expect(normalizeSong(g, ids).parts.length).toBe(0);
    }
  });
  it('clamps, dedupes, repairs', () => {
    const s = normalizeSong({ enabled: true, parts: [{ id: 'p', name: 7, bars: 999, muted: ['a', 'a', 'zzz', 4, 'b'] }, { bars: 0.2 }] }, ids);
    expect(s.parts[0]).toEqual({ id: 'p', name: 'Part 1', bars: 128, muted: ['a', 'b'] });
    expect(s.parts[1].bars).toBe(1);
    expect(s.parts[1].id).toMatch(/^part-/);
  });
});

describe('partAtBar', () => {
  const song = { enabled: true, parts: [createSongPart('A', 4), createSongPart('B', 8)] };
  it('handles boundaries, wrap and empty', () => {
    expect(partAtBar(song, 0)?.index).toBe(0);
    expect(partAtBar(song, 3)?.barInPart).toBe(3);
    expect(partAtBar(song, 4)).toMatchObject({ index: 1, barInPart: 0, startBar: 4 });
    expect(partAtBar(song, 12)?.index).toBe(0);
    expect(partAtBar(song, -1)?.index).toBe(1);
    expect(songTotalBars(song)).toBe(12);
    expect(partAtBar({ enabled: true, parts: [] }, 3)).toBeNull();
  });
});

describe('autoArrange', () => {
  const p = rack(['drums', 'bass', 'lead', 'pad']);
  const U = 8;
  const song = autoArrange(p, U);
  const type = (id: string) => p.modules.find((m) => m.id === id)!.type;
  const mutedTypes = (i: number) => song.parts[i].muted.map(type).sort();
  it('structure', () => {
    expect(song.enabled).toBe(true);
    expect(song.parts.map((x) => x.name)).toEqual(['Intro', 'Build', 'Drop', 'Breakdown', 'Drop 2', 'Outro']);
    for (const part of song.parts) expect(part.bars % U).toBe(0);
    expect(mutedTypes(3)).toEqual(['bass', 'drums']);
    expect(mutedTypes(0)).toEqual(['bass', 'lead']);
    expect(mutedTypes(2)).toEqual([]);
  });
  it('no silent parts', () => {
    for (const types of [['bass'], ['lead'], ['drums', 'bass'], ['bass', 'lead']] as ModuleType[][]) {
      const r = rack(types);
      for (const part of autoArrange(r, U).parts) expect(songTracks(r).some((m) => !part.muted.includes(m.id))).toBe(true);
    }
  });
  it('empty rack', () => {
    expect(autoArrange(createEmptyPatch(), U).parts).toEqual([]);
  });
});

describe('remap / prune', () => {
  it('remapSongIds over buildSetup runs', () => {
    for (let i = 0; i < 25; i++) {
      const base = createEmptyPatch();
      const first = buildSetup(base, 'minimal', new Rng(i + 1), ['drums', 'bass', 'lead', 'pad']);
      const lockedBass = first.modules.find((m) => m.type === 'bass')!;
      first.modules = first.modules.map((m) => (m.id === lockedBass.id ? { ...m, locked: true } : m));
      const muted = songTracks(first).map((m) => m.id);
      first.song = { enabled: true, parts: [createSongPart('x', 4, muted)] };
      const next = buildSetup(first, 'minimal', new Rng(i + 100));
      const song = remapSongIds(first.song, first.modules, next.modules);
      const nextIds = new Set(next.modules.map((m) => m.id));
      for (const id of song.parts[0].muted) expect(nextIds.has(id)).toBe(true);
      expect(song.parts[0].muted).toContain(lockedBass.id);
      expect(new Set(song.parts[0].muted).size).toBe(song.parts[0].muted.length);
    }
  });
  it('drops ids with no same-type replacement', () => {
    const before = rack(['lead']).modules;
    const after = rack(['bass']).modules;
    const s = remapSongIds({ enabled: true, parts: [createSongPart('x', 4, [before[0].id])] }, before, after);
    expect(s.parts[0].muted).toEqual([]);
  });
  it('pruneSong', () => {
    const s = pruneSong({ enabled: true, parts: [createSongPart('x', 4, ['a', 'b'])] }, new Set(['b']));
    expect(s.parts[0].muted).toEqual(['b']);
  });
});

describe('buildSetup keepHarmony', () => {
  const lockedP = (): Patch => ({ ...createEmptyPatch(), harmony: { progression: [0, 1, 2, 3], barsPerChord: 4, locked: true } });
  it('defaults to locked flag, override rerolls but keeps lock flag', () => {
    const kept = buildSetup(lockedP(), 'minimal', new Rng(3));
    expect(kept.harmony.progression).toEqual([0, 1, 2, 3]);
    let changed = false;
    for (let i = 1; i < 20; i++) {
      const r = buildSetup(lockedP(), 'minimal', new Rng(i), [], false);
      expect(r.harmony.locked).toBe(true);
      if (r.harmony.progression.join() !== '0,1,2,3' || r.harmony.barsPerChord !== 4) changed = true;
    }
    expect(changed).toBe(true);
    expect(buildSetup(createEmptyPatch(), 'minimal', new Rng(2), [], true).harmony.progression).toEqual([0, 0, 5, 3]);
  });
});
