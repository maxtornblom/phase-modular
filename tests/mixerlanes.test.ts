import { beforeEach, describe, expect, it } from 'vitest';
import '../src/logic/entry';
import { createEmptyPatch, createModule, parsePatch, serializePatch } from '../src/core/patch';
import type { Cable, ModuleState, ModuleType, Patch } from '../src/core/types';
import { toEnginePatch } from '../src/engine-client/protocol';
import { arrangeView, arrangementApi } from '../src/logic/arrange';
import * as actions from '../src/state/actions';
import * as song from '../src/state/songActions';
import { store } from '../src/state/store';

const mod = (type: ModuleType, id: string, rack?: string): ModuleState => ({ ...createModule(type, 0, 0), id, ...(rack ? { rack } : {}) });
const wire = (from: string, to: string): Cable => {
  const [[fm, fp], [tm, tp]] = [from.split('.'), to.split('.')];
  return { id: `${from}>${to}`, from: { module: fm, port: fp }, to: { module: tm, port: tp } };
};
/** Two racks: a bass with a noise beside it, and a pad. */
const two = (): Patch => ({
  ...createEmptyPatch(),
  racks: [{ id: 'r2', name: 'Two' }],
  modules: [mod('clock', 'clk'), mod('bass', 'bas'), mod('noise', 'nse'), mod('output', 'out'), mod('pad', 'pad', 'r2'), mod('output', 'o2', 'r2')],
  cables: [wire('clk.out', 'bas.clk'), wire('bas.out', 'out.in'), wire('nse.out', 'out.in'), wire('pad.out', 'o2.in')],
  song: { enabled: true, parts: [{ id: 'a', name: 'A', bars: 8, muted: [] }] },
});
const patch = () => store.get().patch;
const engine = (held?: ReadonlySet<string>) => toEnginePatch(patch(), held);
const lane = (module: string, param: string, points: [number, number][]) => {
  const id = song.addAutomation(module, param)!;
  song.setAutomationPoints(id, points.map(([bar, v]) => ({ bar, v })));
  return id;
};
const got = (module: string, param: string, held?: ReadonlySet<string>) => engine(held).song.automation?.find((l) => l.module === module && l.param === param)?.points.map((q) => [q.step, Math.round(q.v * 1000) / 1000]);

beforeEach(() => store.replacePatch(two(), { selected: null }));

describe('automation of the mixer', () => {
  it('turns the strip of a channel, which is in the signal although its knobs are neutral', () => {
    expect(engine().modules.some((m) => m.id === 'strip:bas')).toBe(false);
    lane('strip:bas', 'lowcut', [[0, 20], [4, 400]]);
    expect(engine().modules.find((m) => m.id === 'strip:bas')?.params.lowcut).toBe(20);
    expect(got('strip:bas', 'lowcut')).toEqual([[0, 20], [64, 400]]);
    expect(engine().cables.some((c) => c.from.module === 'strip:bas' && c.to.module === 'out')).toBe(true);
    song.setSongEnabled(false);
    expect(engine().modules.some((m) => m.id === 'strip:bas')).toBe(false); // lanes play in the song only
  });

  it('opens a send that is closed, and the shared effects have lanes of their own', () => {
    lane('strip:bas', 'reverb', [[0, 0], [4, 1]]);
    lane('strip:fx', 'revLevel', [[0, 1], [8, 2]]);
    lane('strip:fx', 'dlyTone', [[0, 400]]);
    expect(got('send:reverb:bas', 'gain')).toEqual([[0, 0], [64, 1]]);
    expect(got('return:reverb', 'gain')).toEqual([[0, 1], [128, 2]]);
    expect(engine().modules.some((m) => m.id === 'bus:reverb')).toBe(true);
    expect(got('strip:bas', 'reverb')).toBeUndefined();
    expect(song.addAutomation('strip:fx', 'revSize')).toBeNull();
  });

  it('a send follows the level of its rack', () => {
    actions.setParam('strip:bas', 'reverb', 0.5);
    lane('strip:rack:main', 'gain', [[0, 1], [4, 0]]);
    expect(got('strip:rack:main', 'gain')).toEqual([[0, 1], [64, 0]]);
    expect(got('send:reverb:bas', 'gain')).toEqual([[0, 0.5], [64, 0]]);
    lane('strip:bas', 'reverb', [[0, 0], [4, 1]]);
    const both = got('send:reverb:bas', 'gain')!;
    expect(both.find(([s]) => s === 32)![1]).toBe(0.25);
    expect(both[both.length - 1]).toEqual([64, 0]);
    actions.setParam('strip:rack:r2', 'gain', 0.5);
    lane('strip:pad', 'delay', [[0, 0], [4, 1]]);
    expect(got('send:delay:pad', 'gain')).toEqual([[0, 0], [64, 0.5]]);
  });

  it('while a knob is held its lane is left out, the strip stays', () => {
    const id = lane('strip:bas', 'mid', [[0, 0], [4, 6]]);
    expect(got('strip:bas', 'mid', new Set([id]))).toBeUndefined();
    expect(toEnginePatch(patch(), new Set([id])).modules.some((m) => m.id === 'strip:bas')).toBe(true);
  });

  it('starts at the value the knob has, stays within its range, and is saved', () => {
    actions.setParam('strip:rest', 'high', -4);
    const id = song.addAutomation('strip:rest', 'high')!;
    expect(patch().song.automation![0].points).toEqual([{ bar: 0, v: -4 }]);
    song.setAutomationPoints(id, [{ bar: 0, v: -99 }, { bar: 2, v: 99 }]);
    lane('strip:rack:r2', 'pan', [[0, -1]]);
    lane('strip:fx', 'dlyFeedback', [[0, 0.3]]);
    const back = parsePatch(serializePatch(patch())).song.automation!;
    expect(back).toEqual(patch().song.automation);
    expect(back[0].points.map((q) => q.v)).toEqual([-12, 12]);
    const bad = JSON.parse(serializePatch(patch()));
    bad.song.automation.push({ id: 'x', module: 'strip:gone', param: 'pan', points: [] }, { id: 'y', module: 'strip:bas', param: 'nope', points: [] });
    expect(parsePatch(JSON.stringify(bad)).song.automation).toHaveLength(3);
  });

  it('turns the master', () => {
    actions.setMaster({ lowcut: 40 });
    const id = song.addAutomation('strip:master', 'lowcut')!;
    expect(patch().song.automation![0].points).toEqual([{ bar: 0, v: 40 }]);
    song.setAutomationPoints(id, [{ bar: 0, v: 1 }, { bar: 4, v: 900 }]);
    expect(got('strip:master', 'lowcut')).toEqual([[0, 10], [64, 400]]);
    expect(engine().modules.some((m) => m.id.startsWith('strip:'))).toBe(false); // no node of its own
    expect(got('strip:master', 'lowcut', new Set([id]))).toBeUndefined();
    expect(parsePatch(serializePatch(patch())).song.automation).toEqual(patch().song.automation);
    expect(arrangeView(patch()).automation[0]).toMatchObject({ label: 'Master · LOW CUT', min: 10, max: 400, exp: true });
    actions.removeModule('bas');
    expect(patch().song.automation).toHaveLength(1);
    expect(arrangementApi.automatable().filter((k) => k.module === 'strip:master').map((k) => k.param)).toEqual(['volume', 'lowcut', 'highcut', 'drive', 'glue']);
  });

  it('goes with its part and its rack', () => {
    lane('strip:bas', 'comp', [[0, 1]]);
    lane('strip:rack:r2', 'gain', [[0, 1]]);
    lane('strip:rack:main', 'gain', [[0, 1]]);
    lane('strip:fx', 'dlyLevel', [[0, 1]]);
    actions.removeModule('bas');
    expect(patch().song.automation!.map((l) => l.module)).toEqual(['strip:rack:r2', 'strip:rack:main', 'strip:fx']);
    actions.removeRack('r2');
    expect(patch().song.automation!.map((l) => l.module)).toEqual(['strip:fx']);
  });

  it('is found and named in Arrange', () => {
    const all = arrangementApi.automatable();
    const of = (m: string) => all.filter((k) => k.module === m).map((k) => k.param);
    expect(of('strip:bas')).toEqual(['lowcut', 'low', 'mid', 'midfreq', 'high', 'comp', 'reverb', 'delay']);
    expect(of('bas')).toEqual(expect.arrayContaining(['level', 'pan'])); // (its level and pan are its own knobs)
    expect(of('strip:rest')).toContain('gain');
    expect(of('strip:fx')).not.toContain('revSize');
    for (const k of [['strip:bas', 'reverb'], ['strip:rack:main', 'gain'], ['strip:fx', 'revDamp'], ['strip:rest', 'pan']]) song.addAutomation(k[0], k[1]);
    expect(arrangeView(patch()).automation.map((l) => l.label)).toEqual(['Bass · REVERB SEND', 'Rack 1 · CHANNEL LEVEL', 'Sends · REVERB DAMPING', 'Rest · PAN']);
  });
});
