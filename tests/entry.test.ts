import { expect, it } from 'vitest';
import '../src/logic/entry';
import { toEnginePatch } from '../src/engine-client/protocol';
import { store } from '../src/state/store';
import { BUILTIN_GENRES } from '../src/core/genres';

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

it('the styles are listed by name everywhere, your own among them, and the fallback style stays the same', () => {
  const phase = (globalThis as any).phase;
  const id = phase.styles.save({ label: 'dub (mine)', base: 'dub' });
  const names = (list: { label?: string; name?: string }[]) => list.map((g) => (g.label ?? g.name)!);
  const row = names(phase.genres());
  expect(row).toHaveLength(BUILTIN_GENRES.length + 1);
  expect(row).toEqual([...row].sort((a, b) => a.localeCompare(b, 'en', { sensitivity: 'base' })));
  expect(row.slice(0, 3)).toEqual(['Acid Techno', 'Ambient', 'Any (no rules)']);
  expect(row.indexOf('dub (mine)')).toBe(row.indexOf('Dub') + 1);
  expect(names(phase.styles.list())).toEqual(row);
  expect(names(phase.welcome.list().demos)).toEqual(row);
  phase.styles.remove(id);
  expect(BUILTIN_GENRES[0].id).toBe('minimal');
});
