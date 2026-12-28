// Quad Seq: four lines of one or two bars.
import { beforeEach, describe, expect, it } from 'vitest';
import { createEmptyPatch, parsePatch, serializePatch } from '../src/core/patch';
import type { NotePattern } from '../src/core/types';
import { addModule, newPattern, setNoteStep, setParam, undo } from '../src/state/actions';
import { store } from '../src/state/store';

const quad = () => store.get().patch.modules.find((m) => m.type === 'multiseq')!;
const steps = () => (quad().pattern as NotePattern).steps;

describe('Quad Seq with two bars', () => {
  let id = '';
  beforeEach(() => { store.set({ patch: createEmptyPatch() }); id = addModule('multiseq', 0, 0); });

  it('has one bar a line; the first change in a second bar writes them all out, as they sounded', () => {
    expect(steps().length).toBe(64);
    const before = steps();
    setNoteStep(id, 64 + 16 + 3, { deg: 9, w: 1 });
    expect(steps().length).toBe(128);
    expect(steps().slice(0, 64)).toEqual(before);
    expect(steps()[83].deg).toBe(9);
    steps().slice(64).forEach((s, i) => { if (i !== 19) expect(s).toEqual(before[i]); });
    expect(parsePatch(serializePatch(store.get().patch)).modules.find((m) => m.id === id)!.pattern).toEqual(quad().pattern);
    undo();
    expect(steps()).toEqual(before);
    setNoteStep(id, 128, { deg: 1 });
    expect(steps()).toEqual(before);
  });
  it('a new line of two bars starts both alike and leaves the other lines', () => {
    setParam(id, 'edit', 'b');
    setParam(id, 'b_len', 32);
    const a = steps().slice(0, 16);
    newPattern(id);
    expect(steps().length).toBe(128);
    expect(steps().slice(0, 16)).toEqual(a);
    expect(steps().slice(64, 80)).toEqual(a);
    expect(steps().slice(80, 88)).toEqual(steps().slice(16, 24));
  });
  it('a line of one bar stays 64 steps', () => {
    newPattern(id);
    expect(steps().length).toBe(64);
  });
});
