import { describe, expect, it } from 'vitest';
import { develop } from '../src/core/generate/develop';
import { generateDrums } from '../src/core/generate/drums';
import { addSong } from '../src/core/generate/evolve';
import { bestOf, musicality, writeAcid, writeTune } from '../src/core/generate/phrases';
import { buildSetup } from '../src/core/generate/setup';
import { GENRES } from '../src/core/genres';
import { lanesOf, lanesToSong } from '../src/core/arrangement';
import { createEmptyPatch, parsePatch, serializePatch } from '../src/core/patch';
import { Rng } from '../src/core/rng';
import { songTracks } from '../src/core/song';
import type { DrumPattern, NotePattern, Patch } from '../src/core/types';
import { buildScenes } from '../src/engine-client/scenes';

const rack = (genre: string, seed = 3): Patch => buildSetup(createEmptyPatch(), genre, new Rng(seed));
const hits = (p: DrumPattern) => Object.values(p.lanes).reduce((n, l) => n + l.w.filter((w) => w > 0).length, 0);

describe('lines', () => {
  it('a written tune scores well above random notes', () => {
    const random = (rng: Rng): NotePattern => ({ kind: 'notes', length: 16, steps: Array.from({ length: 16 }, () => ({ w: rng.chance(0.6) ? 1 : 0, deg: rng.int(-3, 9), oct: 0, len: 1, acc: false, slide: false })) });
    const mean = (f: (r: Rng) => NotePattern) => Array.from({ length: 40 }, (_, i) => musicality(f(new Rng(i)))).reduce((a, b) => a + b) / 40;
    expect(mean(writeTune)).toBeGreaterThan(mean(random) + 0.2);
  });
  it('bestOf keeps the best try', () => {
    let n = 0;
    expect(bestOf(5, () => [3, 9, 4, 1, 7][n++], (x) => x)).toBe(9);
  });
  it('an acid line starts on the root, uses few notes and only slides into a note', () => {
    for (let s = 0; s < 60; s++) {
      const p = writeAcid(new Rng(s), [0, 3, 7, 10, 12]);
      expect(p.steps[0]).toMatchObject({ w: 1, deg: 0 });
      expect(new Set(p.steps.map((x) => x.deg)).size).toBeLessThanOrEqual(4);
      p.steps.forEach((x, i) => x.slide && expect(p.steps[(i + 1) % 16].w).toBe(1));
    }
  });
});

describe('develop', () => {
  const beat = generateDrums(new Rng(4), 'four');
  it('is the same every time and leaves the part alone', () => {
    const before = JSON.stringify(beat);
    const by = { how: 'fill', seed: 9 } as const;
    expect(develop(beat, 'drums', by)).toEqual(develop(beat, 'drums', by));
    expect(JSON.stringify(beat)).toBe(before);
  });
  it('lift adds hits, strip takes some away and keeps the kick', () => {
    expect(hits(develop(beat, 'drums', { how: 'lift', seed: 1 }) as DrumPattern)).toBeGreaterThan(hits(beat));
    const less = develop(beat, 'drums', { how: 'strip', seed: 1 }) as DrumPattern;
    expect(hits(less)).toBeLessThan(hits(beat));
    expect(less.lanes.kick).toEqual(beat.lanes.kick);
  });
  it('an answer keeps the first half of a line and only uses its notes', () => {
    const line = writeTune(new Rng(8));
    const out = develop(line, 'lead', { how: 'answer', seed: 2 }) as NotePattern;
    expect(out.steps.slice(0, 8)).toEqual(line.steps.slice(0, 8));
    const known = new Set(line.steps.filter((s) => s.w > 0).map((s) => s.deg + 7 * s.oct));
    for (const s of out.steps) if (s.w > 0) expect(known.has(s.deg + 7 * s.oct)).toBe(true);
  });
});

describe('sections play their parts differently', () => {
  it('in every style with an arrangement some section has its own version of a part, and all of them exist', () => {
    for (const g of GENRES.filter((x) => !x.free)) {
      const songs = [1, 2, 3, 4].map((s) => rack(g.id, s)).filter((p) => p.song.enabled);
      expect(songs.some((p) => p.song.parts.some((x) => x.variants)), g.id).toBe(true);
      for (const p of songs)
        for (const part of p.song.parts)
          for (const [id, v] of Object.entries(part.variants ?? {})) {
            expect(p.modules.find((m) => m.id === id)?.variants?.some((x) => x.id === v)).toBe(true);
            expect(part.muted).not.toContain(id);
          }
    }
  });
  it('a fill is one bar and the sections keep their length', () => {
    const p = rack('acid');
    const fills = p.song.parts.filter((x) => x.name === 'Fill');
    expect(fills.length).toBeGreaterThan(0);
    expect(fills.every((x) => x.bars === 1)).toBe(true);
    const plain = addSong({ ...p, song: { enabled: false, parts: [] } }, GENRES.find((g) => g.id === 'acid')!, new Rng(1));
    expect(plain.song.parts.reduce((n, x) => n + x.bars, 0) % 4).toBe(0);
  });
  it('a knob turned and a step edited in the rack are heard in the sections too', () => {
    const p = rack('acid');
    const drums = p.modules.find((m) => m.variants?.some((v) => v.from) && m.pattern?.kind === 'drums')!;
    const turned: Patch = { ...p, modules: p.modules.map((m) => (m.id === drums.id ? { ...m, params: { ...m.params, density: 0.123 } } : m)) };
    const scenes = buildScenes(turned).scenes.flatMap((s) => s.modules).filter((m) => m.id === drums.id);
    expect(scenes.length).toBeGreaterThan(0);
    for (const m of scenes) expect(m.params.density).toBe(0.123);
    const kick = drums.pattern as DrumPattern;
    const edited: Patch = { ...p, modules: p.modules.map((m) => (m.id === drums.id ? { ...m, pattern: { ...kick, lanes: { ...kick.lanes, kick: { ...kick.lanes.kick, v: kick.lanes.kick.v.map(() => 0.321) } } } } : m)) };
    const lift = buildScenes(edited).scenes.flatMap((s) => s.modules).filter((m) => m.id === drums.id).map((m) => (m.pattern as DrumPattern).lanes.kick.v[0]);
    expect(lift).toContain(0.321);
  });
  it('survives saving, and the lanes of the Arrange view show and keep the versions', () => {
    const p = rack('acid');
    const back = parsePatch(serializePatch(p));
    expect(back.modules.map((m) => m.variants)).toEqual(p.modules.map((m) => m.variants));
    const ids = songTracks(p).map((m) => m.id);
    const lanes = lanesOf(p.song, ids);
    expect(Object.values(lanes).flat().some((c) => c.variant)).toBe(true);
    const again = lanesToSong(lanes, ids, p.song);
    const flat = (s: typeof again) => s.parts.flatMap((x) => Array.from({ length: x.bars }, () => JSON.stringify([[...x.muted].sort(), Object.entries(x.variants ?? {}).sort()])));
    expect(flat(again)).toEqual(flat(p.song));
  });
});
