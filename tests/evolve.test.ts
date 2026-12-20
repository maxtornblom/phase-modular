import { beforeEach, describe, expect, it } from 'vitest';
import { buildSetup } from '../src/core/generate/setup';
import { createEmptyPatch, parsePatch, serializePatch } from '../src/core/patch';
import { Rng } from '../src/core/rng';
import { songRole, songTracks } from '../src/core/song';
import { loadPatch, randomizeAll } from '../src/state/actions';
import { toggleSongMute } from '../src/state/songActions';
import { store } from '../src/state/store';

const GENRES = ['minimal', 'detroit', 'melodic', 'deephouse', 'trance', 'ambient', 'dub', 'acid', 'industrial', 'electro'];

describe('generated racks move', () => {
  beforeEach(() => loadPatch(createEmptyPatch()));

  it('get a looping arrangement that opens with the groove and thins out somewhere', () => {
    let arranged = 0;
    for (const g of GENRES)
      for (let seed = 0; seed < 6; seed++) {
        const p = buildSetup(createEmptyPatch(), g, new Rng(seed + 1));
        if (!p.song.enabled) continue;
        arranged++;
        const tracks = songTracks(p);
        const first = p.song.parts[0];
        const playing = tracks.filter((m) => !first.muted.includes(m.id)).map((m) => songRole(m.type));
        expect(playing.includes('drums') || g === 'ambient').toBe(true); // Randomize + Play is never an empty intro
        expect(p.song.parts.some((pt) => pt.muted.length > 0)).toBe(true);
        for (const pt of p.song.parts) expect(tracks.some((m) => !pt.muted.includes(m.id))).toBe(true); // no silent section
        for (const id of p.song.parts.flatMap((pt) => pt.muted)) expect(p.modules.some((m) => m.id === id)).toBe(true);
      }
    expect(arranged).toBeGreaterThan(GENRES.length * 6 * 0.8);
  });

  it('get slow cutoff sweeps and (in fitting styles) a modular layer, all wired to real ports', () => {
    let slow = 0, layers = 0;
    for (const g of GENRES)
      for (let seed = 0; seed < 6; seed++) {
        const p = buildSetup(createEmptyPatch(), g, new Rng(seed + 1));
        slow += p.modules.filter((m) => m.type === 'lfo' && (m.params.rate === '16' || m.params.rate === '32')).length;
        layers += p.modules.filter((m) => m.type === 'euclid' || m.type === 'chordarp' || m.type === 'sieve').length;
        const ids = new Set(p.modules.map((m) => m.id));
        for (const c of p.cables) expect(ids.has(c.from.module) && ids.has(c.to.module)).toBe(true);
      }
    expect(slow).toBeGreaterThan(30);
    expect(layers).toBeGreaterThan(10);
  });

  it('Randomize replaces a generated song, keeps one the user edited, and the song survives save / load', () => {
    randomizeAll('detroit');
    const a = store.get().patch.song;
    expect(a.auto).toBe(true);
    randomizeAll('detroit');
    const b = store.get().patch.song;
    expect(b.auto).toBe(true);
    // a hand edit: the arrangement is the user's now
    const p = store.get().patch;
    const track = songTracks(p)[0];
    toggleSongMute(b.parts[0].id, track.id);
    expect(store.get().patch.song.auto).toBeUndefined();
    const mine = store.get().patch.song.parts.map((pt) => pt.name).join();
    randomizeAll('detroit');
    expect(store.get().patch.song.parts.map((pt) => pt.name).join()).toBe(mine);
    expect(store.get().patch.song.auto).toBeUndefined();
    // auto survives a save / load
    loadPatch(createEmptyPatch());
    randomizeAll('minimal');
    const back = parsePatch(serializePatch(store.get().patch));
    expect(back.song.auto).toBe(true);
  });
});
