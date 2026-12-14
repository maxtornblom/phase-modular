import { describe, expect, it } from 'vitest';
import { lanesOf, lanesToSong, normalizeClips, placeClip, songToLanes, splitAt } from '../src/core/arrangement';
import { createSongPart, normalizeSong } from '../src/core/song';
import type { Song } from '../src/core/types';

const ids = ['a', 'b'];

describe('arrangement lanes', () => {
  it('derives clips from section mutes and merges neighbours', () => {
    const song: Song = { enabled: true, parts: [createSongPart('Intro', 4, ['b']), createSongPart('Drop', 8)] };
    const lanes = songToLanes(song, ids);
    expect(lanes.a).toEqual([{ start: 0, len: 12 }]);
    expect(lanes.b).toEqual([{ start: 4, len: 8 }]);
  });

  it('compiles lanes to sections cut at every clip edge', () => {
    const song = lanesToSong({ a: [{ start: 0, len: 12 }], b: [{ start: 4, len: 8 }] }, ids, { enabled: true, parts: [] });
    expect(song.parts.map((p) => [p.bars, p.muted])).toEqual([[4, ['b']], [8, []]]);
    expect(lanesOf(song, ids).b).toEqual([{ start: 4, len: 8 }]);
  });

  it('keeps a split as two clips and silences gaps', () => {
    const lanes = { a: splitAt([{ start: 0, len: 8 }], 4), b: [{ start: 2, len: 2 }, { start: 6, len: 2 }] };
    const song = lanesToSong(lanes, ids, { enabled: false, parts: [] });
    expect(song.lanes!.a).toEqual([{ start: 0, len: 4 }, { start: 4, len: 4 }]);
    expect(song.parts.reduce((n, p) => n + p.bars, 0)).toBe(8);
    expect(song.parts.find((p) => p.bars === 2 && p.muted.length === 2)).toBeUndefined(); // a plays all 8 bars
  });

  it('placing a clip trims what is under it', () => {
    expect(placeClip([{ start: 0, len: 8 }], { start: 2, len: 2 })).toEqual([{ start: 0, len: 2 }, { start: 2, len: 2 }, { start: 4, len: 4 }]);
    expect(normalizeClips([{ start: 0, len: 4 }, { start: 2, len: 4 }])).toEqual([{ start: 0, len: 2 }, { start: 2, len: 4 }]);
  });

  it('splits sections longer than 128 bars and survives normalizeSong', () => {
    const song = lanesToSong({ a: [{ start: 0, len: 200 }], b: [] }, ids, { enabled: true, parts: [] });
    expect(song.parts.map((p) => p.bars)).toEqual([128, 72]);
    const again = normalizeSong(JSON.parse(JSON.stringify(song)), new Set(ids));
    expect(again.lanes!.a).toEqual([{ start: 0, len: 200 }]);
  });
});

describe('loop region', () => {
  const part = (id: string, bars: number, extra: Partial<import('../src/core/types').SongPart> = {}) => ({ id, name: id, bars, muted: [], ...extra });

  it('cuts the sections to the region and keeps glides in step', async () => {
    const { loopSong } = await import('../src/core/arrangement');
    const song = { enabled: true, parts: [part('a', 4), part('b', 4, { glides: { t: { from: null, offset: 1, total: 6 } } })], loop: { start: 2, len: 5 } };
    const out = loopSong(song);
    expect(out.parts.map((p) => [p.id, p.bars])).toEqual([['a', 2], ['b', 3]]);
    expect(out.parts[1].glides!.t.offset).toBe(1);
    const mid = loopSong({ ...song, loop: { start: 5, len: 2 } });
    expect(mid.parts).toHaveLength(1);
    expect(mid.parts[0].glides!.t.offset).toBe(2);
  });

  it('is a no-op without a loop or when the loop lies outside the song', async () => {
    const { loopSong } = await import('../src/core/arrangement');
    const song = { enabled: true, parts: [part('a', 4)] };
    expect(loopSong(song)).toBe(song);
    const far = { ...song, loop: { start: 20, len: 4 } };
    expect(loopSong(far)).toBe(far);
  });
});
