import { describe, expect, it } from 'vitest';
import { soundingTracks } from '../src/core/audible';
import { buildSetup } from '../src/core/generate/setup';
import { createEmptyPatch } from '../src/core/patch';
import { Rng } from '../src/core/rng';
import { inOrder, trackNames } from '../src/logic/names';

describe('the names of the parts', () => {
  const racks = ['hardgroove', 'melodic', 'industrial', 'dnb', 'trance'].flatMap((g) => [1, 2, 3].map((s) => buildSetup(createEmptyPatch(), g, new Rng(s))));
  it('say what a rhythm plays, and no two are the same', () => {
    for (const p of racks) {
      const names = [...trackNames(p, inOrder(p, soundingTracks(p))).values()];
      expect(new Set(names).size).toBe(names.length);
      expect(names.join()).not.toMatch(/Euclid|undefined/);
    }
  });
  it('tell the drums of hard groove apart', () => {
    for (const p of racks.slice(0, 3)) {
      const names = [...trackNames(p, soundingTracks(p)).values()].join();
      expect(names).toMatch(/Toms/);
      expect(names).toMatch(/Ride/);
    }
  });
  it('drums stand first, then bass, lead and chords', () => {
    const rank = ['drums', 'drumseq', 'euclid', 'bass', 'acidseq', 'lead', 'multiseq', 'pad', 'chordarp'];
    for (const p of racks) {
      const at = inOrder(p, soundingTracks(p)).map((m) => rank.indexOf(m.type));
      const group = at.map((i) => (i < 2 ? 0 : i < 3 ? 1 : i < 5 ? 2 : i < 7 ? 3 : 4));
      expect(group).toEqual([...group].sort((a, b) => a - b));
    }
  });
});
