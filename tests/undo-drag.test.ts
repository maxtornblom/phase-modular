import { afterAll, beforeEach, describe, expect, it } from 'vitest';
import { createEmptyPatch, createModule } from '../src/core/patch';
import * as actions from '../src/state/actions';
import { store } from '../src/state/store';

const before = store.get();
afterAll(() => store.set(before));

describe('one drag is one undo step', () => {
  const start = () => ({ ...createEmptyPatch(), modules: [{ ...createModule('bass', 0, 0), id: 'low' }] });
  beforeEach(() => store.replacePatch(start()));

  it('the middle point of a channel EQ, which turns two values', () => {
    for (let i = 1; i <= 8; i++) {
      actions.setParam('strip:low', 'mid', i);
      actions.setParam('strip:low', 'midfreq', 1000 + i * 100);
    }
    expect(store.get().patch.mixer?.channels?.low).toMatchObject({ mid: 8, midfreq: 1800 });
    actions.undo();
    expect(store.get().patch.mixer?.channels?.low).toBeUndefined();
  });

  it('the volume of the master, apart from its other knobs', () => {
    const { volume, drive } = store.get().patch.master;
    for (let i = 1; i <= 8; i++) actions.setMaster({ volume: 0.1 * i });
    actions.setMaster({ drive: 0.7 });
    actions.undo();
    expect(store.get().patch.master).toMatchObject({ volume: 0.8, drive });
    actions.undo();
    expect(store.get().patch.master.volume).toBe(volume);
  });
});
