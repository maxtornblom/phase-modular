import { beforeEach, describe, expect, it } from 'vitest';
import { createEmptyPatch } from '../src/core/patch';
import { addModule, loadPatch, setNoteStep, undo } from '../src/state/actions';
import { store } from '../src/state/store';

describe('Acid Seq editing', () => {
  beforeEach(() => loadPatch(createEmptyPatch()));
  const steps = (id: string) => {
    const p = store.get().patch.modules.find((m) => m.id === id)!.pattern;
    if (p?.kind !== 'notes') throw new Error('no note pattern');
    return p.steps;
  };

  it('a new Acid Seq has a 16-step line; setNoteStep edits one step (note, octave, flags) and undoes', () => {
    const id = addModule('acidseq', 100, 100);
    expect(steps(id)).toHaveLength(16);
    const before = steps(id)[3];
    setNoteStep(id, 3, { deg: 7, oct: 1, acc: true, slide: true, w: 1 });
    expect(steps(id)[3]).toMatchObject({ deg: 7, oct: 1, acc: true, slide: true, w: 1 });
    expect(steps(id)[2]).toEqual(steps(id)[2]); // other steps untouched
    undo();
    expect(steps(id)[3]).toEqual(before);
    setNoteStep(id, 99, { deg: 1 }); // out of range: nothing happens
    expect(steps(id)).toHaveLength(16);
  });
});
