import { beforeEach, describe, expect, it } from 'vitest';
import { createEmptyPatch } from '../src/core/patch';
import { randomKnobs, randomizeAll, redo, setParam, undo, variation } from '../src/state/actions';
import { store } from '../src/state/store';

describe('undo / variation', () => {
  beforeEach(() => store.replacePatch(createEmptyPatch()));

  it('undoes and redoes randomize', () => {
    randomizeAll('acid');
    const after = store.get().patch;
    expect(after.modules.length).toBeGreaterThan(1);
    undo();
    expect(store.get().patch.modules.length).toBeLessThan(after.modules.length);
    redo();
    expect(store.get().patch).toEqual(after);
  });

  it('coalesces a knob drag into one step', () => {
    randomizeAll('acid');
    const m = store.get().patch.modules.find((x) => typeof x.params.cutoff === 'number' || Object.values(x.params).some((v) => typeof v === 'number'))!;
    const key = Object.keys(m.params).find((k) => typeof m.params[k] === 'number')!;
    const before = m.params[key];
    for (let i = 0; i < 10; i++) setParam(m.id, key, i / 10);
    undo();
    expect(store.get().patch.modules.find((x) => x.id === m.id)!.params[key]).toBe(before);
  });

  it('variation keeps cables and locked modules; random knobs keep patterns', () => {
    randomizeAll('acid');
    const p0 = store.get().patch;
    const locked = p0.modules[1];
    store.updatePatch((p) => ({ ...p, modules: p.modules.map((m) => (m.id === locked.id ? { ...m, locked: true } : m)) }));
    const p1 = store.get().patch;
    variation();
    const p2 = store.get().patch;
    expect(p2.cables).toEqual(p1.cables);
    expect(p2.modules.find((m) => m.id === locked.id)).toEqual(p1.modules.find((m) => m.id === locked.id));
    randomKnobs();
    const p3 = store.get().patch;
    expect(p3.modules.map((m) => m.pattern)).toEqual(p2.modules.map((m) => m.pattern));
  });
});

import { rollPart } from '../src/state/actions';

describe('part buttons', () => {
  beforeEach(() => store.replacePatch(createEmptyPatch()));

  it('solo keeps one source, add layers a second, replace keeps cables', () => {
    randomizeAll('acid');
    rollPart('bass', 'solo');
    const solo = store.get().patch;
    // (a random acid rack may play its bass as an Acid Seq + Acid Synth and its drums as split voices: count part voices)
    const voices = (types: string[]) => store.get().patch.modules.filter((m) => types.includes(m.type)).length;
    expect(solo.modules.filter((m) => ['drums', 'drumseq', 'lead', 'pad', 'sequencer'].includes(m.type))).toHaveLength(0);
    expect(voices(['bass', 'acid'])).toBe(1);
    rollPart('bass', 'add');
    expect(voices(['bass', 'acid'])).toBe(2);
    const cables = store.get().patch.cables.length;
    rollPart('bass', 'replace');
    expect(store.get().patch.cables).toHaveLength(cables);
    rollPart('drums', 'replace');
    expect(store.get().patch.modules.some((m) => m.type === 'drums')).toBe(true);
  });
});
