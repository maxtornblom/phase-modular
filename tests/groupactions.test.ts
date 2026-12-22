import { beforeEach, describe, expect, it } from 'vitest';
import { createEmptyPatch } from '../src/core/patch';
import { duplicateModules, moveModules, randomizeAll, removeModules, undo } from '../src/state/actions';
import { store } from '../src/state/store';

const patch = () => store.get().patch;

describe('group module actions', () => {
  beforeEach(() => {
    store.replacePatch(createEmptyPatch());
    randomizeAll('acid');
  });

  it('removes several modules and their cables in one undo step, skipping the fixed ones', () => {
    const before = patch();
    const out = before.modules.find((m) => m.type === 'output')!;
    const free = before.modules.filter((m) => m.type !== 'output').slice(0, 2).map((m) => m.id);
    removeModules([...free, out.id]);
    const after = patch();
    expect(after.modules.length).toBe(before.modules.length - 2);
    expect(after.modules.some((m) => m.id === out.id)).toBe(true);
    expect(after.cables.every((c) => !free.includes(c.from.module) && !free.includes(c.to.module))).toBe(true);
    undo();
    expect(patch()).toEqual(before);
  });

  it('duplicates a group in one undo step and copies the cables between the copies', () => {
    const before = patch();
    const c = before.cables.find((k) => {
      const a = before.modules.find((m) => m.id === k.from.module)!;
      const b = before.modules.find((m) => m.id === k.to.module)!;
      return a.type !== 'output' && b.type !== 'output';
    })!;
    expect(c).toBeTruthy();
    duplicateModules([c.from.module, c.to.module]);
    const after = patch();
    expect(after.modules.length).toBe(before.modules.length + 2);
    expect(after.cables.length).toBe(before.cables.length + 1);
    const added = new Set(after.modules.slice(before.modules.length).map((m) => m.id));
    const nc = after.cables[after.cables.length - 1];
    expect(added.has(nc.from.module) && added.has(nc.to.module)).toBe(true);
    expect(nc.id).not.toBe(c.id);
    undo();
    expect(patch()).toEqual(before);
  });

  it('duplicating only fixed modules does nothing', () => {
    const out = patch().modules.find((m) => m.type === 'output')!;
    const n = patch().modules.length;
    duplicateModules([out.id]);
    expect(patch().modules.length).toBe(n);
  });

  it('moves a group as one coalesced undo step', () => {
    const before = patch();
    const [a, b] = before.modules.filter((m) => m.type !== 'output');
    for (let i = 1; i <= 5; i++) moveModules([[a.id, a.x + i * 10, a.y], [b.id, b.x + i * 10, b.y + 3]] /* in steps of the grid, led by the first */);
    const after = patch();
    expect(after.modules.find((m) => m.id === a.id)!.x).toBe(a.x + 48);
    expect(after.modules.find((m) => m.id === b.id)!.y).toBe(b.y + 3);
    undo();
    expect(patch()).toEqual(before);
  });
});
