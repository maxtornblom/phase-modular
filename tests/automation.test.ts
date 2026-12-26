import { beforeEach, describe, expect, it } from 'vitest';
import { automationValueAt, cutLaneToLoop } from '../src/core/automation';
import { loopSong } from '../src/core/arrangement';
import { createEmptyPatch, createModule, parsePatch, serializePatch } from '../src/core/patch';
import { createSongPart, normalizeSong, pruneSong, remapSongIds } from '../src/core/song';
import type { AutoLane, ModuleType, Patch, Song } from '../src/core/types';
import { toEnginePatch } from '../src/engine-client/protocol';
import { addAutomation, clearAutomation, holdAutomation, removeAutomation, setAutomationPoints, setSongPartBars, addSongPart, toggleSongMute } from '../src/state/songActions';
import { redo, setGlobal, undo } from '../src/state/actions';
import { store } from '../src/state/store';

const types = new Map<string, ModuleType>([['t', 'drums'], ['f', 'lowpass']]);
const ids = new Set(types.keys());
const lane = (over: Partial<AutoLane> = {}): AutoLane => ({ id: 'a1', module: 't', param: 'level', points: [{ bar: 0, v: 0 }, { bar: 4, v: 1 }], ...over });
const song = (over: Partial<Song> = {}): Song => ({ enabled: true, parts: [createSongPart('x', 8)], ...over });

describe('normalizeSong automation', () => {
  it('round-trips valid input unchanged', () => {
    const s = song({ automation: [lane({ collapsed: true, points: [{ bar: 0, v: 0.25 }, { bar: 2.5, v: 1, hold: true }] })] });
    expect(normalizeSong(JSON.parse(JSON.stringify(s)), ids, types).automation).toEqual(s.automation);
  });
  it('drops invalid lanes, bad points and unknown modules / params', () => {
    const s = normalizeSong({ enabled: true, parts: [], automation: [null, 5, { module: 'zz', param: 'level', points: [] }, { module: 't', param: 'nope', points: [] }, { module: 't', param: 'level', points: [{ bar: 'x', v: 1 }, { bar: -1, v: 1 }, { bar: 1, v: NaN }, null, { bar: 2, v: 0.5 }] }] }, ids, types);
    expect(s.automation).toHaveLength(1);
    expect(s.automation![0].points).toEqual([{ bar: 2, v: 0.5 }]);
  });
  it('drops automation of select / toggle params and without a type map', () => {
    expect(normalizeSong({ enabled: true, parts: [], automation: [{ module: 't', param: 'style', points: [] }] }, ids, types).automation).toBeUndefined();
    expect(normalizeSong({ enabled: true, parts: [], automation: [lane()] }, ids).automation).toBeUndefined();
  });
  it('clamps values, sorts, dedups bars, caps points', () => {
    const s = normalizeSong({ enabled: true, parts: [], automation: [{ id: 'a', module: 't', param: 'level', points: [{ bar: 4, v: 9 }, { bar: 1, v: -3 }, { bar: 1, v: 0.5 }] }] }, ids, types);
    const pts = s.automation![0].points;
    expect(pts).toEqual([{ bar: 1, v: 0.5 }, { bar: 4, v: 1 }]);
    const many = Array.from({ length: 3000 }, (_, i) => ({ bar: i / 16, v: 0.5 }));
    expect(normalizeSong({ enabled: true, parts: [], automation: [{ id: 'a', module: 't', param: 'level', points: many }] }, ids, types).automation![0].points).toHaveLength(1024);
  });
  it('keeps one lane per (module, param) and unique ids', () => {
    const s = normalizeSong({ enabled: true, parts: [], automation: [lane(), lane({ id: 'a2' }), lane({ param: 'prob', id: 'a1' })] }, ids, types);
    expect(s.automation).toHaveLength(2);
    expect(new Set(s.automation!.map((l) => l.id)).size).toBe(2);
  });
});

describe('prune / remap / loop', () => {
  it('prunes lanes of removed modules', () => {
    const s = pruneSong(song({ automation: [lane(), lane({ id: 'a2', module: 'f', param: 'cutoff' })] }), new Set(['f']));
    expect(s.automation!.map((l) => l.module)).toEqual(['f']);
    expect(pruneSong(song({ automation: [lane()] }), new Set()).automation).toBeUndefined();
  });
  it('remaps lane modules like muted', () => {
    const a = createModule('drums', 0, 0);
    const b = createModule('drums', 0, 0);
    const s = remapSongIds(song({ automation: [{ ...lane(), module: a.id }] }), [a], [b]);
    expect(s.automation![0].module).toBe(b.id);
    expect(remapSongIds(song({ automation: [{ ...lane(), module: a.id }] }), [a], []).automation).toBeUndefined();
  });
  it('loopSong cuts, shifts and adds boundary values', () => {
    const l = lane({ points: [{ bar: 0, v: 0 }, { bar: 4, v: 1 }, { bar: 6, v: 0.5, hold: true }, { bar: 8, v: 0 }] });
    const cut = loopSong(song({ loop: { start: 2, len: 5 }, automation: [l] })).automation![0];
    expect(cut.points).toEqual([{ bar: 0, v: 0.5 }, { bar: 2, v: 1 }, { bar: 4, v: 0.5, hold: true }, { bar: 5, v: 0.5 }]);
    const held = cutLaneToLoop(l, 7, 1);
    expect(held.points).toEqual([{ bar: 0, v: 0.5, hold: true }, { bar: 1, v: 0 }]);
  });
  it('loopSong without loop leaves automation as is', () => {
    const s = song({ automation: [lane()] });
    expect(loopSong(s)).toBe(s);
  });
});

describe('automationValueAt', () => {
  it('interpolates linearly, flat outside', () => {
    const l = lane();
    expect(automationValueAt(l, 0)).toBe(0);
    expect(automationValueAt(l, 32)).toBeCloseTo(0.5);
    expect(automationValueAt(l, 16)).toBeCloseTo(0.25);
    expect(automationValueAt(l, 1000)).toBe(1);
    expect(automationValueAt({ points: [] }, 3)).toBeNull();
    expect(automationValueAt({ points: [{ bar: 2, v: 0.7 }] }, 0)).toBe(0.7);
  });
  it('holds with hold', () => {
    const l = lane({ points: [{ bar: 0, v: 0.2, hold: true }, { bar: 4, v: 1 }] });
    expect(automationValueAt(l, 63)).toBe(0.2);
    expect(automationValueAt(l, 64)).toBe(1);
  });
});

function withTone(): { patch: Patch; id: string } {
  const patch = createEmptyPatch();
  const m = createModule('drums', 0, 0);
  const full = { ...patch, modules: [...patch.modules, m], song: { enabled: false, parts: [createSongPart('A', 8)] } };
  return { patch: full, id: m.id };
}

describe('toEnginePatch', () => {
  it('converts bars to 16th steps', () => {
    const { patch, id } = withTone();
    const p: Patch = { ...patch, song: { ...patch.song, enabled: true, automation: [{ id: 'a1', module: id, param: 'level', points: [{ bar: 0, v: 0 }, { bar: 1.5, v: 1, hold: true }] }] } };
    expect(toEnginePatch(p).song.automation).toEqual([{ module: id, param: 'level', points: [{ step: 0, v: 0, hold: false }, { step: 24, v: 1, hold: true }] }]);
  });
  it('omits held lanes, empty lanes and everything when the song is off', () => {
    const { patch, id } = withTone();
    const auto = [{ id: 'a1', module: id, param: 'level', points: [{ bar: 0, v: 0 }] }, { id: 'a2', module: id, param: 'prob', points: [] }];
    const on = { ...patch, song: { ...patch.song, enabled: true, automation: auto } };
    expect(toEnginePatch(on, new Set(['a1'])).song).not.toHaveProperty('automation');
    expect(toEnginePatch(on).song.automation).toHaveLength(1);
    expect(toEnginePatch({ ...on, song: { ...on.song, enabled: false } }).song).not.toHaveProperty('automation');
    expect(JSON.stringify(toEnginePatch(patch))).not.toContain('automation');
  });
  it('uses loop-shifted steps', () => {
    const { patch, id } = withTone();
    const p = { ...patch, song: { ...patch.song, enabled: true, loop: { start: 2, len: 2 }, automation: [{ id: 'a1', module: id, param: 'level', points: [{ bar: 0, v: 0 }, { bar: 4, v: 1 }] }] } };
    expect(toEnginePatch(p).song.automation![0].points).toEqual([{ step: 0, v: 0.5, hold: false }, { step: 32, v: 1, hold: false }]);
  });
});

describe('actions', () => {
  let id: string;
  beforeEach(() => {
    const w = withTone();
    id = w.id;
    store.replacePatch(w.patch);
  });
  it('adds, edits, clears, removes with undo / redo', () => {
    const lid = addAutomation(id, 'level')!;
    expect(lid).toBeTruthy();
    let s = store.get().patch.song;
    expect(s.enabled).toBe(true);
    expect(s.automation![0].points).toEqual([{ bar: 0, v: store.get().patch.modules.find((m) => m.id === id)!.params.level as number }]);
    expect(addAutomation(id, 'level')).toBe(lid);
    expect(addAutomation(id, 'style')).toBeNull();
    setAutomationPoints(lid, [{ bar: 3, v: 5 }, { bar: 1, v: 0.5 }]);
    expect(store.get().patch.song.automation![0].points).toEqual([{ bar: 1, v: 0.5 }, { bar: 3, v: 1 }]);
    undo();
    expect(store.get().patch.song.automation![0].points).toHaveLength(1);
    redo();
    clearAutomation(lid);
    expect(store.get().patch.song.automation![0].points).toEqual([]);
    removeAutomation(lid);
    expect(store.get().patch.song.automation).toBeUndefined();
    undo();
    expect(store.get().patch.song.automation).toHaveLength(1);
  });
  it('survives section edits', () => {
    const lid = addAutomation(id, 'level')!;
    const before = store.get().patch.song.automation;
    addSongPart();
    setSongPartBars(store.get().patch.song.parts[0].id, 4);
    toggleSongMute(store.get().patch.song.parts[0].id, id);
    expect(store.get().patch.song.automation).toBe(before);
    expect(store.get().patch.song.automation![0].id).toBe(lid);
  });
  it('held lanes are transient', () => {
    const lid = addAutomation(id, 'level')!;
    holdAutomation(lid, true);
    expect(store.get().heldLanes.has(lid)).toBe(true);
    const past = store.canUndo();
    setGlobal({ swing: 0.4 });
    undo();
    expect(store.get().heldLanes.has(lid)).toBe(true); // still in the hand
    expect(past).toBe(true);
    undo(); // (the lane itself)
    redo();
    expect(store.get().patch.song.automation).toHaveLength(1);
    expect(store.get().heldLanes.size).toBe(0); // back, and nobody holds it
  });
  it('save / load keeps automation', () => {
    const lid = addAutomation(id, 'level')!;
    setAutomationPoints(lid, [{ bar: 0, v: 0.1 }, { bar: 2, v: 0.9, hold: true }]);
    const text = serializePatch(store.get().patch);
    expect(parsePatch(text).song.automation).toEqual(store.get().patch.song.automation);
    expect(serializePatch(createEmptyPatch())).not.toContain('automation');
  });
});
