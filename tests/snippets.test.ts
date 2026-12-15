import { beforeEach, describe, expect, it } from 'vitest';
import * as actions from '../src/state/actions';
import { addNote, moveNote, removeNote, setNoteText } from '../src/state/notes';
import { addRackFileText, addSnippet, listSnippets, rackFileText, removeSnippet, saveRack, savePart } from '../src/state/snippets';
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
