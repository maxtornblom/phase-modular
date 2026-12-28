// A part added to music that is already there joins it: key, scale, chords, tempo and feel stay, also with the harmony unlocked.
import { beforeEach, describe, expect, it } from 'vitest';
import { buildSetup } from '../src/core/generate/setup';
import { createEmptyPatch } from '../src/core/patch';
import { Rng } from '../src/core/rng';
import type { ModuleType, Patch } from '../src/core/types';
import * as actions from '../src/state/actions';
import { store } from '../src/state/store';

const patch = () => store.get().patch;
const feel = ({ key, scale, harmony, bpm, swing, groove, genre }: Patch) => ({ key, scale, harmony, bpm, swing, groove, genre });
const PARTS: ModuleType[] = ['drums', 'bass', 'lead', 'pad'];

beforeEach(() => {
  actions.showRack('main');
  store.set({ patch: createEmptyPatch() });
});

describe('a part joins the music that is there', () => {
  it('with the harmony unlocked, whatever button adds it', () => {
    for (const genre of ['house', 'dnb', 'techno', 'ambient', 'krautrock'])
      for (let seed = 1; seed <= 3; seed++)
        for (const type of PARTS) {
          const made = buildSetup(createEmptyPatch(), genre, new Rng(seed));
          const start: Patch = { ...made, bpm: 97, harmony: { ...made.harmony, locked: false } };   // (a tempo of the user's own)
          for (const add of [() => actions.addPart(type), () => actions.rollPart(type, 'add'), () => actions.rollVoice('kick', 'add'), () => actions.rollVoice('hat', 'add')]) {
            store.set({ patch: start });
            add();
            expect(patch().modules.length, `${genre} ${type}`).toBeGreaterThanOrEqual(start.modules.length);
            expect(feel(patch()), `${genre} ${seed} ${type}`).toEqual(feel(start));
          }
        }
  });

  it('from an empty rack beside it', () => {
    for (let seed = 1; seed <= 5; seed++) {
      const start = buildSetup(createEmptyPatch(), 'house', new Rng(seed));
      store.set({ patch: start });
      const id = actions.addRack();
      actions.showRack(id);
      actions.rollPart('lead', 'replace');
      expect(patch().modules.some((m) => m.rack === id && m.type !== 'output')).toBe(true);
      expect(feel(patch())).toEqual(feel(start));
      actions.showRack('main');
    }
  });

  it('but the first part of an empty project still brings its own', () => {
    const keys = new Set<number>();
    for (let i = 0; i < 30; i++) {
      store.set({ patch: createEmptyPatch() });
      actions.rollPart('bass', 'replace');
      keys.add(patch().key);
    }
    expect(keys.size).toBeGreaterThan(3);
  });
});
