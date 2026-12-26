import { beforeEach, describe, expect, it } from 'vitest';
import '../src/logic/entry';
import { REST, hasRest, soundingTracks } from '../src/core/audible';
import { channelsOf } from '../src/core/channels';
import { buildSetup } from '../src/core/generate/setup';
import { GENRES } from '../src/core/genres';
import { createEmptyPatch, createModule, parsePatch, serializePatch } from '../src/core/patch';
import { Rng } from '../src/core/rng';
import type { Cable, ModuleState, ModuleType, Patch } from '../src/core/types';
import { resolveMasterChain, toEnginePatch, type EnginePatch } from '../src/engine-client/protocol';
import { mixerRacks, mixerTracks } from '../src/logic/mixer';
import * as actions from '../src/state/actions';
import { store } from '../src/state/store';

const phase = (globalThis as any).phase;
const racks = GENRES.flatMap((g) => [actions.factoryPatch(g.id), ...[1, 2].map((s) => buildSetup(createEmptyPatch(), g.id, new Rng(s)))].map((p, i) => ({ id: `${g.id} ${i}`, p })));
const mod = (type: ModuleType, id: string, params: ModuleState['params'] = {}, rack?: string): ModuleState => {
  const m = createModule(type, 0, 0);
  return { ...m, id, params: { ...m.params, ...params }, ...(rack ? { rack } : {}) };
};
const wire = (from: string, to: string): Cable => {
  const [[fm, fp], [tm, tp]] = [from.split('.'), to.split('.')];
  return { id: `${from}>${to}`, from: { module: fm, port: fp }, to: { module: tm, port: tp } };
};
const rackOf = (modules: ModuleState[], cables: string[][], more: Partial<Patch> = {}): Patch => ({ ...createEmptyPatch(), modules, cables: cables.map(([a, b]) => wire(a, b)), ...more });
const cablesOf = (e: EnginePatch) => e.cables.map((c) => `${c.from.module}.${c.from.port}>${c.to.module}.${c.to.port}`);
const node = (e: EnginePatch, id: string) => e.modules.find((m) => m.id === id);
const exitsOf = (p: Patch) => Object.fromEntries(channelsOf(p).map((c) => [c.id, c.exits.map((e) => `${e.from.module}${e.head ? '' : '~'}`)]));
const live = (): any => JSON.parse(phase.snapshotJson());

/** A kit and a Euclid hat on one mixer, a bass, a noise nobody plays. */
const small = () =>
  rackOf(
    [mod('clock', 'clk'), mod('drumseq', 'seq'), mod('kick', 'bd'), mod('clap', 'cp'), mod('euclid', 'euc'), mod('hat', 'hh'), mod('mixer', 'mix'), mod('bass', 'bas'), mod('noise', 'nse'), mod('output', 'out')],
    [['clk.out', 'seq.clk'], ['clk.out', 'euc.clk'], ['clk.out', 'bas.clk'], ['seq.bd', 'bd.trig'], ['seq.cp', 'cp.trig'], ['euc.hit', 'hh.trig'], ['bd.out', 'mix.in1'], ['cp.out', 'mix.in2'], ['hh.out', 'mix.in3'], ['mix.out', 'out.in'], ['bas.out', 'out.in'], ['nse.out', 'out.in']],
  );

beforeEach(() => {
  store.replacePatch(createEmptyPatch(), { selected: null });
  live(); // (another rack in between: the strips used before are forgotten)
  store.replacePatch(small(), { selected: null });
});

describe('a neutral mixer', () => {
  it('gives the engine the patch it always got', () => {
    for (const { id, p } of racks) {
      const e = toEnginePatch(p);
      expect(e.modules.some((m) => m.type === 'strip'), id).toBe(false);
      expect(e.cables, id).toEqual(resolveMasterChain(p).cables);
      const { taps, ...plain } = { ...toEnginePatch(p, undefined, { taps: true }), taps: 0 };
      // live, the meters come after everything else and nothing hears them
      expect(plain.cables.slice(0, e.cables.length), id).toEqual(e.cables);
      expect(plain.modules.slice(0, e.modules.length), id).toEqual(e.modules);
      const own = new Set(e.modules.map((m) => m.id));
      for (const c of plain.cables.slice(e.cables.length)) expect(own.has(c.to.module), id).toBe(false);
      expect(plain.modules.length, id).toBeGreaterThan(e.modules.length);
      expect({ ...plain, modules: 0, cables: 0 }, id).toEqual({ ...e, modules: 0, cables: 0 });
    }
  });

  it('empty or neutral settings are no settings', () => {
    const p = small();
    expect(toEnginePatch({ ...p, mixer: { off: [], solo: [], channels: { bas: { gain: 1, lowcut: 20 } }, fx: { revSize: 8 } } })).toEqual(toEnginePatch(p));
  });
});

describe('what belongs to a channel', () => {
  it('no module is in two of them, and every part has a way out', () => {
    for (const { id, p } of racks) {
      const all = channelsOf(p);
      expect(all.map((c) => c.id), id).toEqual(expect.arrayContaining([...soundingTracks(p).map((m) => m.id), ...(hasRest(p) ? [REST] : [])]));
      const owned = all.flatMap((c) => [...c.owned]);
      expect(new Set(owned).size, id).toBe(owned.length);
      for (const c of all) expect(c.exits.some((e) => e.head), `${id} ${c.id}`).toBe(true);
      // a cable leaves a channel once
      const cables = all.flatMap((c) => c.exits.flatMap((e) => e.cables.map((x) => x.id)));
      expect(new Set(cables).size, id).toBe(cables.length);
    }
  });

  it('parts that share a mixer are caught before it', () => {
    expect(exitsOf(small())).toEqual({ bas: ['bas'], seq: ['bd', 'cp'], euc: ['hh'], rest: ['nse'] });
  });

  it('effects that only one part feeds are its own, and a side chain takes nothing along', () => {
    const p = rackOf(
      [mod('bass', 'bas'), mod('lead', 'led'), mod('lowpass', 'vcf'), mod('duck', 'dck'), mod('reverb', 'rev'), mod('output', 'out')],
      [['bas.out', 'vcf.in'], ['vcf.out', 'dck.in'], ['led.out', 'dck.sc'], ['dck.out', 'out.in'], ['vcf.out', 'rev.in'], ['led.out', 'rev.in'], ['led.out', 'out.in'], ['rev.out', 'out.in']],
    );
    expect(exitsOf(p)).toEqual({ bas: ['dck', 'vcf~'], led: ['led'] }); // (the way into the shared reverb is a send: not counted twice)
    expect([...channelsOf(p)[0].owned].sort()).toEqual(['bas', 'dck', 'vcf']);
    const e = cablesOf(toEnginePatch({ ...p, mixer: { off: [], solo: [], channels: { led: { gain: 0.5 } } } }));
    expect(e).toContain('led.out>dck.sc'); // before the fader, so the ducking stays
    expect(e).toContain('strip:led.out>rev.in');
    expect(e).toContain('strip:led.out>out.in');
    expect(e).not.toContain('led.out>out.in');
  });

  it('a voice two players share is the first one’s, a gated oscillator is behind each gate', () => {
    const p = rackOf(
      [mod('euclid', 'e1'), mod('euclid', 'e2'), mod('osc', 'osc'), mod('vca', 'v1'), mod('vca', 'v2'), mod('adsr', 'a1'), mod('adsr', 'a2'), mod('output', 'out')],
      [['e1.hit', 'a1.gate'], ['e2.hit', 'a2.gate'], ['a1.out', 'v1.amp'], ['a2.out', 'v2.amp'], ['osc.out', 'v1.in'], ['osc.out', 'v2.in'], ['v1.out', 'out.in'], ['v2.out', 'out.in']],
    );
    expect(exitsOf(p)).toEqual({ e1: ['v1'], e2: ['v2'] });
  });
});

describe('strips in the engine’s patch', () => {
  const withMixer = (mixer: Partial<NonNullable<Patch['mixer']>>, p = small()) => ({ ...p, mixer: { off: [], solo: [], ...mixer } });

  it('sit where the sound leaves the channel, one per exit, all set alike', () => {
    const e = toEnginePatch(withMixer({ channels: { seq: { low: 3 } } }));
    expect(cablesOf(e)).toEqual(expect.arrayContaining(['bd.out>strip:seq.in', 'strip:seq.out>mix.in1', 'cp.out>strip:seq#1.in', 'strip:seq#1.out>mix.in2', 'hh.out>mix.in3']));
    expect(node(e, 'strip:seq')).toMatchObject({ type: 'strip', params: { gain: 1, low: 3, pan: 0, lowcut: 20 } });
    expect(node(e, 'strip:seq#1')!.params).toEqual(node(e, 'strip:seq')!.params);
  });

  it('a send runs through the shared effect to the first output, for all exits together', () => {
    const e = toEnginePatch(withMixer({ channels: { seq: { reverb: 0.4 } }, fx: { revSize: 6, revLevel: 0.5 } }));
    expect(cablesOf(e)).toEqual(expect.arrayContaining(['bd.out>mix.in1', 'strip:seq.out>send:reverb:seq.in', 'strip:seq#1.out>send:reverb:seq.in', 'send:reverb:seq.out>bus:reverb.in', 'bus:reverb.out>return:reverb.in', 'return:reverb.out>out.in']));
    expect(node(e, 'send:reverb:seq')!.params).toEqual({ gain: 0.4, fade: true });
    expect(node(e, 'bus:reverb')).toMatchObject({ type: 'reverb', params: { size: 6, mix: 1, stereo: 'stereo' } });
    expect(node(e, 'return:reverb')!.params.gain).toBe(0.5);
    expect(node(e, 'bus:delay')).toBeUndefined();
  });

  it('a muted channel sends nothing and its meter is still', () => {
    const e = toEnginePatch(withMixer({ off: ['seq'], channels: { seq: { reverb: 0.4 } } }), undefined, { taps: true });
    expect(node(e, 'send:reverb:seq')!.params.gain).toBe(0);
    expect(cablesOf(e).filter((c) => /^(bd|cp)\./.test(c))).toEqual([]);
  });

  it('racks: a strip before each output, and a send follows the fader of its rack', () => {
    const p = small();
    const two: Patch = { ...p, racks: [{ id: 'r2', name: 'Two' }], modules: [...p.modules, mod('pad', 'pd2', {}, 'r2'), mod('output', 'ou2', {}, 'r2')], cables: [...p.cables, wire('pd2.out', 'ou2.in')] };
    const e = toEnginePatch(withMixer({ channels: { 'rack:r2': { gain: 0.5 }, pd2: { delay: 0.6 } } }, two));
    expect(cablesOf(e)).toEqual(expect.arrayContaining(['pd2.out>strip:rack:r2.in', 'strip:rack:r2.out>ou2.in', 'return:delay.out>out.in']));
    expect(node(e, 'send:delay:pd2')!.params.gain).toBeCloseTo(0.3);
    expect(mixerRacks(two).map((r) => [r.id, r.label])).toEqual([['rack:main', 'Rack 1'], ['rack:r2', 'Two']]);
    expect(mixerRacks(p)).toEqual([]);
    // alone, a rack has no strip on screen, so nothing it was set to is heard
    expect(toEnginePatch(withMixer({ channels: { 'rack:main': { gain: 0.5 } } }))).toEqual(toEnginePatch(p));
  });

  it('with a master chain, strips and returns run into it', () => {
    const p = small();
    const chain: Patch = { ...p, modules: [...p.modules, mod('masterin', 'min', {}, 'master'), mod('chorus', 'cho', {}, 'master'), mod('masterout', 'mou', {}, 'master')], cables: [...p.cables, wire('min.out', 'cho.in'), wire('cho.out', 'mou.in')] };
    const e = cablesOf(toEnginePatch(withMixer({ channels: { bas: { gain: 0.5, reverb: 0.2 } } }, chain)));
    expect(e).toEqual(expect.arrayContaining(['bas.out>strip:bas.in', 'strip:bas.out>cho.in', 'return:reverb.out>cho.in', 'cho.out>out.in']));
    expect(channelsOf(chain).every((c) => !c.owned.has('cho'))).toBe(true);
  });

  it('the compressor hears a part as loud as its fader makes it quiet', () => {
    const p = small();
    const at = (level: number) => node(toEnginePatch(withMixer({ channels: { bas: { comp: 0.5 } } }, { ...p, modules: p.modules.map((m) => (m.id === 'bas' ? { ...m, params: { ...m.params, level } } : m)) })), 'strip:bas')!.params.sens as number;
    expect(at(0.2) / at(0.4)).toBeCloseTo(2);
  });
});

describe('off and solo', () => {
  const heard = (off: string[]) => cablesOf(toEnginePatch({ ...small(), mixer: { off, solo: [] } })).filter((c) => /(mix|out)\.in/.test(c)).map((c) => c.split('.')[0]).sort();
  const toOut = (solo: string[]) => cablesOf(toEnginePatch({ ...small(), mixer: { off: [], solo } })).filter((c) => /out\.in/.test(c));
  it('take a Euclid rhythm and the rest out, too', () => {
    expect(heard([])).toEqual(['bas', 'bd', 'cp', 'hh', 'mix', 'nse']);
    expect(heard(['euc'])).toEqual(['bas', 'bd', 'cp', 'mix', 'nse']);
    expect(heard(['rest'])).toEqual(['bas', 'bd', 'cp', 'hh', 'mix']);
    expect(toOut(['rest'])).toEqual(['nse.out>out.in']);
  });
  it('a soloed gate keeps the bass that runs through it', () => {
    const p = rackOf([mod('euclid', 'euc'), mod('vca', 'vca'), mod('adsr', 'env'), mod('bass', 'bas'), mod('lead', 'led'), mod('output', 'out')], [['euc.hit', 'env.gate'], ['env.out', 'vca.amp'], ['bas.out', 'vca.in'], ['vca.out', 'out.in'], ['led.out', 'out.in']]);
    const e = toEnginePatch({ ...p, mixer: { off: [], solo: ['euc'] } });
    expect(node(e, 'bas')!.params.level).not.toBe(0);
    expect(node(e, 'led')!.params.level).toBe(0);
    // ... and that gate, switched off, silences only what comes through it
    expect(cablesOf(toEnginePatch({ ...p, mixer: { off: ['euc'], solo: [] } }))).toEqual(expect.arrayContaining(['bas.out>vca.in', 'led.out>out.in']));
  });
});

describe('the knobs of a strip', () => {
  it('are always complete in values, stored without the neutral ones, and clamped', () => {
    expect(live().values['strip:bas']).toEqual({ gain: 1, pan: 0, lowcut: 20, low: 0, mid: 0, midfreq: 1000, high: 0, comp: 0, reverb: 0, delay: 0 });
    expect(live().values['strip:fx']).toEqual({ revSize: 3, revDamp: 0.4, revPre: 0.02, revLevel: 1, dlyTime: '0.75', dlyFeedback: 0.45, dlyTone: 3500, dlyLevel: 1 });
    for (const id of ['rest', 'rack:main', 'euc', 'seq']) expect(live().values[`strip:${id}`], id).toBeDefined();
    actions.setParam('strip:bas', 'low', 40);
    actions.setParam('strip:rest', 'gain', 0.5);
    actions.setParam('strip:fx', 'dlyTime', '1');
    actions.setParam('strip:fx', 'dlyTime2', 'x');
    actions.setParam('strip:nobody', 'low', 4);
    expect(store.get().patch.mixer).toEqual({ off: [], solo: [], channels: { bas: { low: 12 }, rest: { gain: 0.5 } }, fx: { dlyTime: '1' } });
    expect(live().values['strip:bas'].low).toBe(12);
    actions.setParam('strip:bas', 'low', 0);
    expect(store.get().patch.mixer!.channels).toEqual({ rest: { gain: 0.5 } });
    actions.resetChannel('rest');
    actions.resetChannel('fx');
    expect(store.get().patch.mixer).toEqual({ off: [], solo: [] });
  });

  it('one drag is one undo, and never touches engine.mixer', () => {
    const before = live().mixer;
    for (const v of [0.9, 0.7, 0.5]) actions.setParam('strip:bas', 'gain', v);
    expect(live().mixer).toEqual(before);
    actions.undo();
    expect(store.get().patch.mixer).toBeUndefined();
  });

  it('a strip that was used stays in the signal, so a reset or an undo glides; an export has none', () => {
    expect(cablesOf(live())).toContain('bas.out>out.in');
    actions.setParam('strip:bas', 'gain', 0.5);
    actions.setParam('strip:bas', 'reverb', 0.5);
    live();
    actions.resetChannel('bas');
    const now = live();
    expect(cablesOf(now)).toContain('strip:bas.out>out.in');
    expect(node(now, 'strip:bas')!.params.gain).toBe(1);
    expect(node(now, 'send:reverb:bas')!.params.gain).toBe(0);
    expect(node(now, 'bus:reverb')).toBeDefined();
    actions.removeModule('bas');
    expect(cablesOf(live())).toContain('return:reverb.out>out.in'); // the tail rings out
    actions.undo();
    const file = JSON.parse(phase.snapshotJson(undefined, true));
    expect(file.modules).toEqual(toEnginePatch(store.get().patch).modules);
    expect(file.modules.some((m: any) => m.type === 'strip')).toBe(false);
    store.replacePatch(rackOf([mod('bass', 'bas9'), mod('output', 'ou9')], [['bas9.out', 'ou9.in']]), { selected: null });
    expect(live().modules.some((m: any) => /^(send|bus)/.test(m.id))).toBe(false); // another rack starts afresh
  });

  it('survive off, solo, the export of one part, and saving', () => {
    actions.setParam('strip:bas', 'pan', -0.5);
    actions.setParam('strip:fx', 'revSize', 8);
    actions.toggleTrackOff('rest');
    actions.toggleTrackSolo('bas');
    actions.toggleTrackSolo('rack:main', true);
    const { mixer } = store.get().patch;
    expect(mixer).toEqual({ off: ['rest'], solo: ['bas', 'rack:main'], channels: { bas: { pan: -0.5 } }, fx: { revSize: 8 } });
    expect(JSON.parse(phase.snapshotJson('bas')).modules.find((m: any) => m.id === 'strip:bas').params.pan).toBe(-0.5);
    expect(parsePatch(serializePatch(store.get().patch)).mixer).toEqual(mixer);
  });

  it('files: old ones load as they were, broken and orphaned settings fall away', () => {
    const load = (mixer: unknown) => parsePatch(JSON.stringify({ ...small(), mixer })).mixer;
    expect(load(undefined)).toBeUndefined();
    expect(load({ off: ['bas'], solo: [] })).toEqual({ off: ['bas'], solo: [] });
    expect(load({ off: [], solo: [], channels: { bas: { gain: 9, mid: 'x', high: null, low: 0 }, gone: { gain: 0.2 }, clk: { gain: 0.2 }, 'rack:main': { comp: 0.3 } }, fx: { dlyTime: '7', dlyTone: 1 } })).toEqual({ off: [], solo: [], channels: { bas: { gain: 2 }, 'rack:main': { comp: 0.3 } }, fx: { dlyTone: 400 } });
    expect(load({ off: 3, solo: null, channels: [1], fx: 'no' })).toBeUndefined();
  });

  it('go with their part when it is replaced, and come along when it is copied', () => {
    store.updatePatch((p) => ({ ...p, modules: p.modules.map((m) => (m.id === 'bas' ? { ...m, locked: true } : m)) }));
    for (const id of ['bas', 'seq', 'rest', 'fx']) actions.setParam(`strip:${id}`, id === 'fx' ? 'revDamp' : 'gain', 0.5);
    actions.duplicateModule('bas');
    const copy = store.get().patch.modules.find((m) => m.type === 'bass' && m.id !== 'bas')!.id;
    expect(store.get().patch.mixer!.channels![copy]).toEqual({ gain: 0.5 });
    actions.randomizeAll('minimal');
    expect(store.get().patch.mixer).toMatchObject({ channels: { bas: { gain: 0.5 } }, fx: { revDamp: 0.5 } });
    expect(Object.keys(store.get().patch.mixer!.channels!)).toEqual(['bas']);
  });
});

describe('the mixer view', () => {
  it('has a strip for every part that sounds, with its level', () => {
    const tracks = mixerTracks(small());
    expect(tracks.map((t) => [t.id, t.type, t.label, t.rackId])).toEqual([['seq', 'drumseq', 'Drum kit', 'main'], ['euc', 'euclid', 'Hats', 'main'], ['bas', 'bass', 'Bass', 'main'], ['rest', 'rest', 'Rest', '']]);
    expect(tracks.map((t) => t.fader)).toEqual([{ id: 'strip:seq', param: 'gain' }, { id: 'strip:euc', param: 'gain' }, { id: 'bas', param: 'level' }, { id: 'strip:rest', param: 'gain' }]);
    expect(tracks.map((t) => t.hasPan)).toEqual([false, false, true, false]);
  });
});
