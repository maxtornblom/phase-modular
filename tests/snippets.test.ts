import { beforeEach, describe, expect, it } from 'vitest';
import * as actions from '../src/state/actions';
import { addNote, moveNote, removeNote, setNoteText } from '../src/state/notes';
import { addRackFileText, addSnippet, listSnippets, rackFileText, removeSnippet, saveRack, savePart, saveSound } from '../src/state/snippets';
import { parsePatch, serializePatch } from '../src/core/patch';
import { setRackView } from '../src/state/rackView';
import { store } from '../src/state/store';

const mem = new Map<string, string>();
(globalThis as unknown as { localStorage: Storage }).localStorage = { getItem: (k: string) => mem.get(k) ?? null, setItem: (k: string, v: string) => void mem.set(k, v), removeItem: (k: string) => void mem.delete(k), clear: () => mem.clear(), key: () => null, length: 0 };

beforeEach(() => {
  mem.clear();
  setRackView('main');
  actions.randomizeAll('acid');
});

describe('notes', () => {
  it('add, edit, move, remove, and survive a save', () => {
    const id = addNote(10, 20, 'hi');
    setNoteText(id, 'kick too loud');
    moveNote(id, 50, 60);
    const n = store.get().patch.notes!;
    expect(n).toEqual([{ id, x: 50, y: 60, text: 'kick too loud' }]);
    expect(parsePatch(serializePatch(store.get().patch)).notes).toEqual(n);
    removeNote(id);
    expect(store.get().patch.notes).toBeUndefined();
  });

  it('a note on a second rack belongs to that rack and goes with it', () => {
    actions.addRack();
    const rack = store.get().patch.racks![0].id;
    addNote(0, 0, 'on rack 2');
    expect(store.get().patch.notes![0].rack).toBe(rack);
    actions.removeRack(rack);
    expect(store.get().patch.notes ?? []).toHaveLength(0);
  });
});

describe('saved parts and racks', () => {
  it('saves a part and adds it again with new ids, clocked from the rack clock', () => {
    // (a random acid rack may play its bass as an Acid Seq + Acid Synth: make sure there is a bass module to save)
    if (!store.get().patch.modules.some((m) => m.type === 'bass')) actions.addModule('bass', 400, 400);
    const bass = store.get().patch.modules.find((m) => m.type === 'bass')!;
    savePart(bass.id, 'My bass');
    expect(listSnippets()).toHaveLength(1);
    const before = store.get().patch.modules.length;
    addSnippet('My bass', 100, 100);
    const p = store.get().patch;
    expect(p.modules).toHaveLength(before + 1);
    const copy = p.modules[p.modules.length - 1];
    expect(copy.id).not.toBe(bass.id);
    expect(copy.params).toEqual(bass.params);
    expect(p.cables.some((c) => c.to.module === copy.id && c.to.port === 'clk')).toBe(true);
  });

  it('saves a rack without its output and adds it to a new rack', () => {
    saveRack('Acid rack');
    const saved = listSnippets()[0];
    expect(saved.modules.some((m) => m.type === 'output')).toBe(false);
    actions.addRack();
    const rack = store.get().patch.racks![0].id;
    setRackView(rack);
    addSnippet('Acid rack', 0, 0);
    const added = store.get().patch.modules.filter((m) => m.rack === rack && m.type !== 'output');
    expect(added.length).toBe(saved.modules.length);
    expect(store.get().patch.cables.filter((c) => added.some((m) => m.id === c.from.module)).length).toBeGreaterThan(0);
    removeSnippet('Acid rack');
    expect(listSnippets()).toHaveLength(0);
  });
});

describe('saved sounds', () => {
  it('keeps only the chosen modules and the cables between them, and adds them with fresh ids', () => {
    const p0 = store.get().patch;
    const fixed = ['output', 'masterin', 'masterout', 'clock'];
    const inner = p0.cables.find((c) => {
      const a = p0.modules.find((m) => m.id === c.from.module)!;
      const b = p0.modules.find((m) => m.id === c.to.module)!;
      return fixed.indexOf(a.type) < 0 && fixed.indexOf(b.type) < 0 && a.id !== b.id;
    })!;
    expect(inner).toBeTruthy();
    const ids = [inner.from.module, inner.to.module];
    const third = p0.modules.find((m) => fixed.indexOf(m.type) < 0 && ids.indexOf(m.id) < 0 && p0.cables.some((c) => (c.from.module === m.id && ids.indexOf(c.to.module) >= 0) || (c.to.module === m.id && ids.indexOf(c.from.module) >= 0)));
    if (third) ids.push(third.id);
    // a module outside the selection that is cabled to it: those cables must be dropped
    const expected = p0.cables.filter((c) => ids.indexOf(c.from.module) >= 0 && ids.indexOf(c.to.module) >= 0).length;
    const outside = p0.cables.filter((c) => (ids.indexOf(c.from.module) >= 0) !== (ids.indexOf(c.to.module) >= 0)).length;
    expect(outside).toBeGreaterThan(0);
    saveSound(ids, 'My sound');
    const s = listSnippets()[0];
    expect(s.kind).toBe('sound');
    expect(s.modules).toHaveLength(ids.length);
    expect(s.cables).toHaveLength(expected);
    expect(s.modules.every((m) => m.locked !== true)).toBe(true);
    saveSound([p0.modules.find((m) => m.type === 'output')!.id], 'Nothing');
    expect(listSnippets()).toHaveLength(1);

    actions.addRack();
    const rack = store.get().patch.racks![0].id;
    setRackView(rack);
    const before = store.get().patch;
    addSnippet('My sound', 10, 10);
    const after = store.get().patch;
    const added = after.modules.slice(before.modules.length);
    expect(added).toHaveLength(ids.length);
    expect(added.every((m) => ids.indexOf(m.id) < 0 && m.rack === rack)).toBe(true);
    const newCables = after.cables.slice(before.cables.length);
    expect(newCables).toHaveLength(expected);
    expect(newCables.every((c) => added.some((m) => m.id === c.from.module) && added.some((m) => m.id === c.to.module))).toBe(true);
  });
});

describe('rack files', () => {
  it('a rack saved as text comes back into another rack with new ids', () => {
    const text = rackFileText()!;
    expect(JSON.parse(text).modules.some((m: { type: string }) => m.type === 'output')).toBe(false);
    actions.addRack();
    const rack = store.get().patch.racks![0].id;
    setRackView(rack);
    const before = store.get().patch.modules.length;
    const n = addRackFileText(text, 20, 20);
    const added = store.get().patch.modules.slice(before);
    expect(added.length).toBeGreaterThanOrEqual(n - 1); // the rack's clock is reused
    expect(added.every((m) => m.rack === rack)).toBe(true);
    expect(() => addRackFileText('{"hello":1}', 0, 0)).toThrow();
  });
});

describe('free-running generators', () => {
  it('noise, osc and drone are cabled to the output when added', () => {
    for (const type of ['noise', 'osc', 'drone'] as const) {
      const id = actions.addModule(type, 100, 100);
      const p = store.get().patch;
      const out = p.modules.find((m) => m.type === 'output' && !m.rack)!;
      expect(p.cables.some((c) => c.from.module === id && c.to.module === out.id)).toBe(true);
    }
  });
});
