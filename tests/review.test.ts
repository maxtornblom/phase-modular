// What an independent review of 0.4.2 found, and the holes it found in the other tests.
import { beforeEach, describe, expect, it } from 'vitest';
import '../src/logic/entry';
import { REST, soundingTracks } from '../src/core/audible';
import { lanesOf } from '../src/core/arrangement';
import { clipPreview } from '../src/core/clipPreview';
import { createEmptyPatch, createModule, parsePatch, serializePatch } from '../src/core/patch';
import { remapSongIds, songTracks } from '../src/core/song';
import type { Cable, ModuleState, ModuleType, Patch } from '../src/core/types';
import { byWiring } from '../src/core/wiring';
import { toEnginePatch } from '../src/engine-client/protocol';
import { mixerTracks } from '../src/logic/mixer';
import * as actions from '../src/state/actions';
import { setRackView } from '../src/state/rackView';
import { addRackFileText, addSnippet, rackFileText, savePart, saveRack } from '../src/state/snippets';
import * as song from '../src/state/songActions';
import { store } from '../src/state/store';

const phase = (globalThis as any).phase;
const kept = new Map<string, string>();
(globalThis as unknown as { localStorage: unknown }).localStorage = { getItem: (k: string) => kept.get(k) ?? null, setItem: (k: string, v: string) => void kept.set(k, v), removeItem: (k: string) => void kept.delete(k) };
const patch = () => store.get().patch;
const mod = (type: ModuleType, id: string, rack?: string): ModuleState => ({ ...createModule(type, 0, 0), id, ...(rack ? { rack } : {}) });
const wire = (from: string, to: string): Cable => {
  const [[fm, fp], [tm, tp]] = [from.split('.'), to.split('.')];
  return { id: `${from}>${to}`, from: { module: fm, port: fp }, to: { module: tm, port: tp } };
};
/** What reaches an output of the engine's patch. */
const heard = (p: Patch): string[] => {
  const e = toEnginePatch(p);
  const mute = new Set(e.modules.filter((m) => m.params.level === 0).map((m) => m.id));
  const seen = new Set(e.modules.filter((m) => m.type === 'output').map((m) => m.id));
  for (const at of seen) for (const c of e.cables) if (c.to.module === at && !mute.has(c.from.module)) seen.add(c.from.module);
  return p.modules.filter((m) => seen.has(m.id) && !['output', 'clock', 'drumseq'].includes(m.type)).map((m) => m.id);
};
/** A bass, drums, a kit with a kick, and a noise. */
const rack = (): Patch => ({
  ...createEmptyPatch(),
  modules: [mod('clock', 'clk'), mod('bass', 'bas'), mod('drums', 'dr'), mod('drumseq', 'kit'), mod('kick', 'bd'), mod('noise', 'nse'), mod('output', 'out')],
  cables: [wire('clk.out', 'bas.clk'), wire('clk.out', 'dr.clk'), wire('clk.out', 'kit.clk'), wire('kit.bd', 'bd.trig'), wire('bas.out', 'out.in'), wire('dr.out', 'out.in'), wire('bd.out', 'out.in'), wire('nse.out', 'out.in')],
});

beforeEach(() => {
  setRackView('main');
  store.replacePatch(rack(), { selected: null });
});

describe('a solo ends with what it lets through', () => {
  const free = () => {
    expect(patch().mixer?.solo ?? []).toEqual([]);
    expect(heard(patch())).toContain('dr');
  };
  it('the part is deleted, alone or with others', () => {
    actions.toggleTrackSolo('bas');
    expect(heard(patch())).toEqual(['bas']);
    actions.removeModule('bas');
    free();
    actions.undo();
    expect(patch().mixer!.solo).toEqual(['bas']);
    actions.removeModules(['bas', 'nse']);
    free();
  });
  it('Random makes another track', () => {
    actions.toggleTrackSolo('bas');
    actions.randomizeAll('melodic');
    expect(patch().mixer?.solo ?? []).toEqual([]);
    expect(heard(patch()).length).toBeGreaterThan(3);
  });
  it('the last sound of the rest goes, also in a file that was saved like that', () => {
    actions.toggleTrackSolo(REST);
    const stuck = { ...patch(), modules: patch().modules.filter((m) => m.id !== 'nse'), cables: patch().cables.filter((c) => c.from.module !== 'nse') };
    expect(parsePatch(serializePatch(stuck)).mixer?.solo ?? []).toEqual([]);
    actions.removeModule('nse');
    free();
  });
  it('a kit is unplugged', () => {
    actions.toggleTrackSolo('kit');
    actions.disconnect('kit.bd>bd.trig');
    free();
  });
  it('the solo of a part that still sounds stays, and so does what is off', () => {
    actions.toggleTrackSolo('bas');
    actions.toggleTrackOff('kit');
    actions.removeModule('nse');
    actions.disconnect('kit.bd>bd.trig');
    expect(patch().mixer).toMatchObject({ off: ['kit'], solo: ['bas'] });
  });
});

describe('files', () => {
  it('keep the slow and the fast tempos of the styles', () => {
    for (const bpm of [60, 74, 200]) expect(parsePatch(serializePatch({ ...patch(), bpm })).bpm).toBe(bpm);
    expect(parsePatch(serializePatch({ ...patch(), bpm: 5 })).bpm).toBe(60);
  });
  it('keep the strip of a kit that is unplugged, and of the rest while there is none', () => {
    actions.setParam('strip:kit', 'comp', 0.7);
    actions.setParam('strip:rest', 'high', 3);
    actions.disconnect('kit.bd>bd.trig');
    actions.disconnect('bd.out>out.in');
    actions.removeModule('nse');
    expect(parsePatch(serializePatch(patch())).mixer?.channels).toEqual({ kit: { comp: 0.7 }, rest: { high: 3 } });
  });
  it('with cables that have no id, or the same, keep all of their sound', () => {
    for (const id of [undefined, 'c']) {
      const raw = JSON.parse(serializePatch(rack()));
      for (const c of raw.cables) c.id = id;
      const p = parsePatch(JSON.stringify(raw));
      expect(new Set(p.cables.map((c) => c.id)).size).toBe(8);
      expect(heard({ ...p, mixer: { off: [REST], solo: [] } }).sort()).toEqual(['bas', 'bd', 'dr']);
    }
  });
  it('with absurd patterns do not stop the Arrange view', () => {
    const p = rack();
    const euc = { ...mod('euclid', 'euc') };
    euc.params = { ...euc.params, steps: 1e9, pulses: 5e8 };
    p.modules.push(euc);
    p.cables.push(wire('clk.out', 'euc.clk'));
    expect(clipPreview(p, 'euc')!.steps).toBeLessThanOrEqual(64);
    const dr = p.modules.find((m) => m.id === 'dr')!;
    dr.pattern = { ...(dr.pattern as object), kind: 'drums', length: 1e9 } as ModuleState['pattern'];
    expect(clipPreview(p, 'dr')).toBeNull();
  });
});

describe('a track that comes after the arrangement was drawn', () => {
  it('plays on after the next edit of a clip or a section', () => {
    store.replacePatch(createEmptyPatch());
    actions.randomizeAll('melodic');
    song.autoArrangeSong();
    const bass = patch().modules.find((m) => m.type === 'bass')!;
    const plays = (id: string) => patch().song.parts.reduce((n, x) => n + (x.muted.includes(id) ? 0 : x.bars), 0);
    song.commitLanes(lanesOf(patch().song, songTracks(patch()).map((m) => m.id)));
    expect(patch().song.lanes).toBeDefined();
    const before = plays(bass.id);
    expect(before).toBeGreaterThan(0);
    actions.duplicateModule(bass.id);
    const copy = store.get().selected!;
    const lead = actions.addModule('lead', 0, 0);
    const total = patch().song.parts.reduce((n, x) => n + x.bars, 0);
    const lanes = lanesOf(patch().song, songTracks(patch()).map((m) => m.id));
    song.commitLanes({ ...lanes, [bass.id]: lanes[bass.id].slice(1) });
    expect(plays(copy)).toBe(before);
    expect(plays(lead)).toBe(total);
    song.commitLanes({ ...lanesOf(patch().song, songTracks(patch()).map((m) => m.id)), [lead]: [] });
    expect(plays(lead)).toBe(0); // clips that were taken away stay away
  });
});

describe('strips go along', () => {
  it('into saved parts, saved racks and rack files', () => {
    actions.setParam('strip:bas', 'low', 6);
    const strips = () => Object.entries(patch().mixer?.channels ?? {}).map(([id, c]) => [patch().modules.find((m) => m.id === id)?.type, c]);
    const text = rackFileText()!;
    savePart('bas', 'b');
    saveRack('r');
    for (const add of [() => addSnippet('b', 0, 0), () => addSnippet('r', 0, 0), () => addRackFileText(text, 0, 0)]) {
      store.replacePatch(createEmptyPatch());
      add();
      expect(strips()).toEqual([['bass', { low: 6 }]]);
    }
    const odd = JSON.parse(text);
    odd.channels = { bas: { low: 'x', pan: 99 }, gone: { low: 1 }, nse: 5 };
    store.replacePatch(createEmptyPatch());
    addRackFileText(JSON.stringify(odd), 0, 0);
    expect(strips()).toEqual([['bass', { pan: 1 }]]);
  });
  it('with a copy of several modules', () => {
    actions.setParam('strip:bas', 'comp', 0.5);
    actions.duplicateModules(['bas', 'dr']);
    expect(Object.values(patch().mixer!.channels!)).toEqual([{ comp: 0.5 }, { comp: 0.5 }]);
  });
  it('with the automation of a part that another one replaces', () => {
    const [a, b] = [mod('bass', 'a'), mod('bass', 'b')];
    const lanes = [{ id: 'x', module: 'strip:a', param: 'low', points: [] }, { id: 'y', module: 'strip:fx', param: 'dlyTone', points: [] }];
    expect(remapSongIds({ enabled: true, parts: [], automation: lanes }, [a], [b]).automation!.map((l) => l.module)).toEqual(['strip:b', 'strip:fx']);
  });
  it('and leave the first rack when it is the only one again', () => {
    const two = actions.addRack();
    actions.setParam('strip:rack:main', 'gain', 0.5);
    actions.removeRack(two);
    expect(patch().mixer?.channels ?? {}).toEqual({});
  });
});

it('the export lists the rest, or its files would not add up to the mix', () => {
  expect(phase.exportInfo().tracks.map((t: { id: string }) => t.id)).toEqual(expect.arrayContaining(['bas', 'dr', 'kit', REST]));
  actions.removeModule('nse');
  expect(phase.exportInfo().tracks.map((t: { id: string }) => t.id)).not.toContain(REST);
});

it('the running app hears of a lock', () => {
  const have = JSON.parse(phase.liveJson(0)).rev;
  actions.toggleLock('bas');
  const next = JSON.parse(phase.liveJson(have));
  expect(next.same).not.toContain('layout');
  expect(next.layout.find((m: { id: string }) => m.id === 'bas').locked).toBe(true);
});

it('what is remembered about the cables is asked again when a mixer becomes the mixer of a part', () => {
  let asked = 0;
  const ask = byWiring(() => ++asked);
  const p = { modules: [mod('mixer', 'm')], cables: [] };
  ask(p);
  ask({ ...p, modules: p.modules.map((m) => ({ ...m, params: { ...m.params, master: 0.3 } })) });
  expect(asked).toBe(1);
  ask({ ...p, modules: p.modules.map((m) => ({ ...m, params: { ...m.params, part: true } })) });
  expect(asked).toBe(2);
});

it('a rack that is off is silent in the racks it is cabled to as well', () => {
  const p = rack();
  p.racks = [{ id: 'r2', name: 'Two' }];
  p.modules.push(mod('lead', 'ld', 'r2'), mod('lowpass', 'lp'), mod('output', 'o2', 'r2'));
  p.cables.push(wire('ld.out', 'lp.in'), wire('lp.out', 'out.in'));
  expect(heard(p)).toContain('ld');
  expect(heard({ ...p, mixer: { off: ['rack:r2'], solo: [] } })).not.toContain('ld');
});

it('every strip that can be seen can be soloed and heard', () => {
  for (const t of mixerTracks(patch())) expect(heard({ ...patch(), mixer: { off: [], solo: [t.id] } }).length, t.id).toBeGreaterThan(0);
  expect(soundingTracks(patch()).map((m) => m.id)).toEqual(['bas', 'dr', 'kit']);
});

it('two developments of one pattern are two patterns', () => {
  const made = patch().modules.find((m) => m.id === actions.addModule('drums', 0, 0)) ?? store.get().patch.modules[store.get().patch.modules.length - 1];
  const p = rack();
  p.modules = p.modules.map((m) => (m.id === 'dr' ? { ...m, variants: [{ id: 'v1', name: 'a', params: {}, from: { how: 'strip', seed: 1 } }, { id: 'v2', name: 'b', params: {}, from: { how: 'fill', seed: 1 } }] } : m)) as ModuleState[];
  p.modules.find((m) => m.id === 'dr')!.pattern = made.pattern;
  p.song = { enabled: true, parts: [{ id: '1', name: '1', bars: 2, muted: [], variants: { dr: 'v1' } }, { id: '2', name: '2', bars: 2, muted: [], variants: { dr: 'v2' } }] };
  const seen = toEnginePatch(p).scenes!.map((x) => JSON.stringify(x.modules.find((m) => m.id === 'dr')!.pattern));
  expect(new Set(seen).size).toBe(2);
});
