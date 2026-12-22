import { beforeEach, describe, expect, it } from 'vitest';
import { createEmptyPatch } from '../src/core/patch';
import * as actions from '../src/state/actions';
import { store } from '../src/state/store';

const shape = () => store.get().patch.modules.map((m) => [m.type, m.params, m.pattern]);

describe('auditions for the next Random', () => {
  beforeEach(() => {
    store.replacePatch(createEmptyPatch());
    actions.randomizeAll('minimal');
  });

  it('the auditioned seed gives the rack that was auditioned', () => {
    const heard = actions.auditionPatch(1234);
    expect(heard.song.enabled).toBe(false); // every part plays
    actions.setNextRoll(actions.auditionKey(), 1234);
    actions.randomizeAll();
    expect(shape()).toEqual(heard.modules.map((m) => [m.type, m.params, m.pattern]));
  });

  it('auditioning changes nothing, and a seed is used once', () => {
    const before = store.get().patch;
    actions.auditionPatch(7);
    expect(store.get().patch).toBe(before);
    const key = actions.auditionKey();
    actions.setNextRoll(key, 7);
    actions.randomizeAll();
    expect(actions.auditionKey()).not.toBe(key);
  });

  it('a seed does not hold for another style or another set of locked parts', () => {
    const key = actions.auditionKey();
    expect(actions.auditionKey('dub')).not.toBe(key);
    const bass = store.get().patch.modules.find((m) => m.type !== 'output')!;
    store.updatePatch((p) => ({ ...p, modules: p.modules.map((m) => (m.id === bass.id ? { ...m, locked: true } : m)) }));
    expect(actions.auditionKey()).not.toBe(key);
  });

  it('free-form styles are not auditioned', () => {
    expect(actions.auditionKey('any')).toBe('');
  });
});
