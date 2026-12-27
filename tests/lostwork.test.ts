// What was lost or stale before: work in a rack that is gone, takes of another character, clip colours after Random, a lane without a sound.
import { beforeEach, describe, expect, it } from 'vitest';
import { CHARACTERS } from '../src/core/generate/characters';
import { buildSetup } from '../src/core/generate/setup';
import { alongside } from '../src/core/parts';
import { createEmptyPatch, createModule, newId, parsePatch, serializePatch } from '../src/core/patch';
import { Rng } from '../src/core/rng';
import type { ModuleType, Patch } from '../src/core/types';
import { arrangeView } from '../src/logic/arrange';
import * as actions from '../src/state/actions';
import { getRackView } from '../src/state/rackView';
import * as song from '../src/state/songActions';
import { store } from '../src/state/store';

const patch = () => store.get().patch;
const reload = () => parsePatch(serializePatch(patch()));
const kit = (p: Patch, rack = 'main') => p.modules.find((m) => (m.rack ?? 'main') === rack && ['drums', 'drumseq'].includes(m.type))!;
const style = (p: Patch, rack?: string) => String(kit(p, rack).params.style);
const seeded = (genre: string, seed = 3) => store.set({ patch: buildSetup(createEmptyPatch(), genre, new Rng(seed)) });

beforeEach(() => {
  actions.showRack('main');
  store.set({ patch: createEmptyPatch() });
});

describe('a rack that is gone', () => {
  const kept = () => {
    expect(getRackView()).toBe('main');
    actions.randomizeAll('house');
    expect(patch().modules.length).toBeGreaterThan(5);
    expect(patch().modules.every((m) => !m.rack)).toBe(true);
    expect(reload().modules.length).toBe(patch().modules.length);
  };
  it('is not shown any more after undo', () => { actions.addRack(); actions.undo(); kept(); });
  it('nor after redo of its removal', () => {
    const id = actions.addRack();
    actions.removeRack(id);
    actions.undo();
    actions.showRack(id);
    actions.redo();
    kept();
  });
  it('nor in a new project', () => { actions.addRack(); actions.newPatch(); kept(); });
  it('nor in another file', () => { const file = createEmptyPatch(); actions.addRack(); actions.loadPatch(file); kept(); });
  it('the master chain too: shown only while there is one', () => {
    actions.openMasterChain();
    actions.setGlobal({ bpm: 111 });
    expect(getRackView()).toBe('master');
    actions.newPatch();
    kept();
  });
  it('a rack that is there stays on screen', () => {
    const id = actions.addRack();
    actions.addModule('bass', 0, 0);
    actions.undo();
    expect(getRackView()).toBe(id);
  });

  it('a file with modules of such a rack gets them back in the first one', () => {
    const lost = buildSetup(createEmptyPatch(), 'house', new Rng(5));
    const own = createModule('noise', 100, 100);
    const p: Patch = { ...lost, modules: [...createEmptyPatch().modules, own, ...lost.modules.map((m) => ({ ...m, rack: 'rack-gone' }))] };
    const q = parsePatch(JSON.stringify(p));
    expect(q.racks).toBeUndefined();
    expect(q.modules.every((m) => !m.rack)).toBe(true);
    expect(q.modules.filter((m) => m.type === 'output').length).toBe(1);
    expect(q.modules.length).toBe(lost.modules.length + 1);
    expect(q.cables.length).toBe(p.cables.length);
    const out = q.modules.find((m) => m.type === 'output')!.id;
    expect(q.cables.filter((c) => c.to.module === out).length).toBe(p.cables.filter((c) => lost.modules.find((m) => m.id === c.to.module)?.type === 'output').length);
    const top = Math.min(...q.modules.filter((m) => m.id !== own.id && m.type !== 'output').map((m) => m.y));
    expect(top).toBeGreaterThan(own.y);
    expect(parsePatch(serializePatch(q))).toEqual(q);
  });
  it('racks that are there and the master chain are read as before', () => {
    actions.addRack();
    actions.addModule('bass', 0, 0);
    actions.openMasterChain();
    expect(reload().modules.map((m) => [m.id, m.rack])).toEqual(patch().modules.map((m) => [m.id, m.rack]));
  });
});

describe('the character of the next krautrock rack', () => {
  /** Whatever is changed: the key stands for one character, the one that is made. */
  const honest = (change: () => void) => {
    const key = actions.auditionKey();
    const heard = style(actions.auditionPatch(77));
    change();
    if (actions.auditionKey() === key) expect(style(actions.auditionPatch(77))).toBe(heard);
    const next = style(actions.auditionPatch(78));
    actions.randomizeAll();
    expect(style(patch())).toBe(next);
  };
  it('is in the key of its takes: another beat, another scale, a rack that goes', () => {
    for (let i = 0; i < 12; i++) {
      seeded('krautrock', i + 1);
      const bass = patch().modules.find((m) => m.type === 'bass')!;
      actions.toggleLock(bass.id);
      const other = CHARACTERS.find((c) => c.id !== style(patch()))!.id;
      honest(() => actions.setParam(kit(patch()).id, 'style', other));
      seeded('krautrock', i + 1);
      const id = actions.addRack();
      actions.randomizeAll();
      actions.showRack('main');
      honest(() => actions.setGlobal({ scale: i % 2 ? 'major' : 'dorian' }));
      honest(() => actions.removeRack(id));
    }
  });
  it('is another one each time beside an empty rack', () => {
    seeded('krautrock');
    actions.addRack();
    actions.showRack('main');
    const seen = new Set<string>();
    for (let i = 0, last = ''; i < 40; i++) {
      actions.randomizeAll();
      expect(style(patch())).not.toBe(last);
      seen.add((last = style(patch())));
    }
    expect(seen.size).toBe(CHARACTERS.length);
  });
  it('never the same twice in a row either when the harmony is locked', () => {
    store.set({ patch: { ...createEmptyPatch(), genre: 'krautrock', harmony: { ...createEmptyPatch().harmony, locked: true } } });
    for (let i = 0, last = ''; i < 60; i++) {
      actions.randomizeAll();
      expect(style(patch())).not.toBe(last);
      last = style(patch());
    }
  });
  it('is that of the other racks when they play', () => {
    for (let i = 0; i < 18; i++) {
      actions.showRack('main');
      seeded('krautrock', i + 1);
      const [was, bpm] = [style(patch()), patch().bpm];
      const id = actions.addRack();
      if (i % 2) actions.addPart('drums');
      else actions.randomizeAll();
      expect([style(patch(), id), patch().bpm]).toEqual([was, bpm]);
      actions.showRack('main');
      actions.randomizeAll();
      expect([style(patch()), patch().bpm]).toEqual([was, bpm]);
    }
  });
});

it('Random leaves the clips of the user\'s own arrangement their colours and fades', () => {
  seeded('house');
  const id = actions.addRack();
  actions.randomizeAll('house');
  actions.showRack('main');
  const locked = patch().modules.find((m) => m.type === 'pad' && !m.rack)!.id;
  actions.toggleLock(locked);
  song.commitLanes(arrangeView(patch()).lanes);
  const first = (track: string) => ({ track, start: arrangeView(patch()).lanes[track][0].start });
  const drums = kit(patch()).id, far = kit(patch(), id).id;
  song.setClipsColor([first(drums)], '#ff6b6b');
  song.setClipsFade([first(drums)], { fadeIn: 2 });
  song.addVariationToClips([first(drums)], 'subtle');
  song.setClipsColor([first(locked)], '#6fcf7c');
  song.setClipsColor([first(far)], '#4db6e8');
  const before = arrangeView(patch()).lanes;
  // (the drums can come back as another type of module, which nothing stands for: roll until it is the same one)
  const type = kit(patch()).type;
  for (let i = 0; i < 60; i++) {
    actions.randomizeAll();
    if (kit(patch()).type === type) break;
    actions.undo();
  }
  const now = arrangeView(patch()).lanes;
  expect(now[locked]).toEqual(before[locked]);
  expect(now[far]).toEqual(before[far]);
  const fresh = kit(patch()).id;
  expect(fresh).not.toBe(drums);
  expect(now[fresh][0]).toMatchObject({ color: '#ff6b6b', fadeIn: 2, start: before[drums][0].start, len: before[drums][0].len });
  expect(now[fresh].some((c) => c.variant)).toBe(false);
  expect(patch().song.parts.some((x) => x.fades?.[fresh])).toBe(true);
  expect(arrangeView(reload()).lanes).toEqual(now);
});

describe('the Euclid that resets a wobble', () => {
  it('has no lane in Arrange, plays in every section after an edit, and moving parts counts without it', () => {
    seeded('dubstep');
    const along = alongside(patch());
    const eu = patch().modules.find((m) => m.type === 'euclid' && along.has(m.id))!;
    const ids = () => arrangeView(patch()).tracks.map((t) => t.id);
    expect(ids()).not.toContain(eu.id);
    const was = ids();
    song.moveTrack(was[was.length - 1], 1);
    expect(ids()).toEqual([was[0], was[was.length - 1], ...was.slice(1, -1)]);
    song.commitLanes(arrangeView(patch()).lanes);
    expect(patch().song.parts.some((x) => x.muted.includes(eu.id))).toBe(false);
  });
  it('a Euclid that plays something keeps its lane, inside a part too', () => {
    const p = createEmptyPatch();
    const at = (t: ModuleType) => createModule(t, 0, 0);
    const [bass, eu, env, gate, desk] = [at('bass'), at('euclid'), at('adsr'), at('lpg'), at('mixer')];
    desk.params.part = true;
    const cable = (a: { id: string }, ap: string, b: { id: string }, bp: string) => ({ id: newId('c'), from: { module: a.id, port: ap }, to: { module: b.id, port: bp } });
    store.replacePatch({ ...p, modules: [...p.modules, bass, eu, env, gate, desk], cables: [cable(bass, 'out', gate, 'in'), cable(gate, 'out', desk, 'in1'), cable(eu, 'hit', env, 'gate'), cable(env, 'out', gate, 'lpgcv'), cable(desk, 'out', p.modules[0], 'in')] });
    expect(alongside(patch()).has(eu.id)).toBe(true);
    expect(arrangeView(patch()).tracks.map((t) => t.id)).toContain(eu.id);
  });
});
