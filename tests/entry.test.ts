import { expect, it } from 'vitest';
import '../src/logic/entry';
import { toEnginePatch } from '../src/engine-client/protocol';
import { store } from '../src/state/store';

// what the app hands to its engine for playing and exporting (the window reads the same text)
it('the engine gets the chords, key and scale of the patch', () => {
  const phase = (globalThis as any).phase;
  for (const style of ['hardstyle', 'trance', 'deephouse', 'melodic']) {
    phase.actions.randomizeAll(style);
    const p = store.get().patch;
    const got = JSON.parse(phase.snapshotJson());
    const want = toEnginePatch(p);
    expect(got.harmony).toMatchObject(want.harmony);
    expect(got.harmony.progression.length).toBeGreaterThan(1);
    expect(got.harmony.labels).toHaveLength(got.harmony.progression.length);
    for (const k of ['bpm', 'key', 'scale', 'swing', 'groove'] as const) expect(got[k]).toEqual(want[k]);
  }
});
