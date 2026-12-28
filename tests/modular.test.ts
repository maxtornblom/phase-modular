import { beforeEach, describe, expect, it } from 'vitest';
import { SPECS, SOURCE_TYPES, EFFECT_TYPES, defaultParams } from '../src/core/moduleSpecs';
import { createEmptyPatch, parsePatch, serializePatch } from '../src/core/patch';
import { cableIsValid } from '../src/core/semantics';
import { addModule, connect, duplicateModule, loadPatch, removeModule, toggleDrumStep, toggleLock, randomizeModule, setParam } from '../src/state/actions';
import { patchView } from '../src/logic/view';
import { store } from '../src/state/store';
import { PARAM_HELP, PORT_HELP, paramHelp } from '../src/core/help';
import { MODULAR_NATIVE_ONLY } from '../src/engine/registry';
import type { ModuleType } from '../src/core/types';

const NEW_TYPES: ModuleType[] = ['drumseq', 'kick', 'snare', 'clap', 'hat', 'perc', 'mixer', 'acid'];
const patch = () => store.get().patch;
const find = (id: string) => patch().modules.find((m) => m.id === id)!;

describe('modular specs', () => {
  it('every new type has a spec with unique ports and params', () => {
    for (const t of NEW_TYPES) {
      const s = SPECS[t];
      expect(s, t).toBeDefined();
      const ids = s.ports.map((p) => `${p.dir}:${p.id}`);
      expect(new Set(ids).size, t).toBe(ids.length);
      expect(new Set(s.params.map((p) => p.id)).size, t).toBe(s.params.length);
      expect(SOURCE_TYPES.includes(t) || EFFECT_TYPES.includes(t), `${t} in sidebar`).toBe(true);
    }
  });

  it('uses the contract port ids, params and short codes', () => {
    const ports = (t: ModuleType, dir: 'in' | 'out') => SPECS[t].ports.filter((p) => p.dir === dir).map((p) => p.id);
    expect(ports('clock', 'out')).toEqual(['out', 's16', 's8', 's4', 'bar', 'bar2', 'bar4', 't8', 't16', 'rst']);
    expect(ports('sequencer', 'in')).toEqual(['clk', 'rst']);
    expect(ports('sequencer', 'out')).toEqual(['nout', 'cv', 'gate']);
    expect(ports('drumseq', 'in')).toEqual(['clk', 'rst']);
    expect(ports('drumseq', 'out')).toEqual(['bd', 'sd', 'cp', 'ch', 'oh', 'pc', 'acc', 'bdv', 'sdv', 'cpv', 'chv', 'ohv', 'pcv']);
    for (const t of ['kick', 'snare', 'clap', 'hat', 'perc'] as ModuleType[]) {
      expect(ports(t, 'in')).toEqual(t === 'kick' ? ['trig', 'velin', 'voct', 'acc'] : t === 'hat' ? ['trig', 'velin'] : ['trig']);
      expect(ports(t, 'out')).toEqual(['out']);
    }
    expect(ports('mixer', 'in')).toEqual(['in1', 'in2', 'in3', 'in4', 'in5', 'in6']);
    expect(ports('acid', 'in')).toEqual(['gate', 'cv', 'cut', 'acc', 'slide']);
    expect(SPECS.clock.params.map((p) => p.id)).toEqual(['rate', 'run', 'resetEvery']);
    expect(SPECS.mixer.params.map((p) => p.id)).toEqual(['level1', 'level2', 'level3', 'level4', 'level5', 'level6', 'master', 'pan1', 'pan2', 'pan3', 'pan4', 'pan5', 'pan6', 'part']);
    expect(SPECS.acid.params.map((p) => p.id)).toEqual(['wave', 'cutoff', 'res', 'envAmt', 'decay', 'drive', 'glide', 'tune', 'sub', 'accent', 'accdec', 'vcadec', 'tracking', 'filterfm', 'fsweep', 'accsweep', 'muffler', 'softatk', 'level', 'pan']);
    expect(NEW_TYPES.map((t) => SPECS[t].short)).toEqual(['DSQ', 'KCK', 'SNR', 'CLP', 'HAT', 'PRC', 'MIX', 'ACD']);
    expect(SPECS.clock.ports.filter((p) => p.aux).map((p) => p.id)).toEqual(['s16', 's8', 's4', 'bar', 'bar2', 'bar4', 't8', 't16', 'rst']);
  });

  it('keeps legacy defaults: clock resetEvery is not written to new clocks', () => {
    expect(defaultParams('clock')).toEqual({ rate: '1', run: true });
  });

  it('every new port and param has hover help', () => {
    for (const t of NEW_TYPES) {
      for (const p of SPECS[t].params) expect(PARAM_HELP[p.id], `${t}.${p.id}`).toBeTruthy();
      for (const p of SPECS[t].ports) expect(PORT_HELP[p.id], `${t}.${p.id}`).toBeTruthy();
    }
    for (const p of SPECS.clock.ports) expect(PORT_HELP[p.id], p.id).toBeTruthy();
    expect(PARAM_HELP.resetEvery).toBeTruthy();
  });
});

describe('every module', () => {
  it('has a help text for every knob and jack it shows', () => {
    const missing: string[] = [];
    for (const spec of Object.values(SPECS)) {
      if (spec.type !== 'multiseq') for (const p of spec.params) if (!paramHelp(p.id, spec.type)) missing.push(`${spec.type}.${p.id}`);
      if (MODULAR_NATIVE_ONLY.includes(spec.type)) for (const p of spec.ports) if (!PORT_HELP[p.id]) missing.push(`${spec.type} jack ${p.id}`);
    }
    expect(missing).toEqual([]);
  });
});

describe('cable validity', () => {
  it('gate only connects to gate', () => {
    expect(cableIsValid('drumseq', 'bd', 'kick', 'trig')).toBe(true);
    expect(cableIsValid('sequencer', 'gate', 'acid', 'gate')).toBe(true);
    expect(cableIsValid('drumseq', 'bd', 'mixer', 'in1')).toBe(false);
    expect(cableIsValid('drumseq', 'bd', 'drums', 'trig')).toBe(false); // gate -> note
    expect(cableIsValid('sequencer', 'nout', 'kick', 'trig')).toBe(false); // note -> gate
    expect(cableIsValid('sequencer', 'cv', 'acid', 'cv')).toBe(true);
    expect(cableIsValid('sequencer', 'cv', 'acid', 'gate')).toBe(false);
    expect(cableIsValid('lfo', 'out', 'acid', 'cut')).toBe(true);
    expect(cableIsValid('clock', 's16', 'drumseq', 'clk')).toBe(true);
    expect(cableIsValid('clock', 'rst', 'drumseq', 'rst')).toBe(true);
    expect(cableIsValid('clock', 'bar', 'sequencer', 'rst')).toBe(true);
    expect(cableIsValid('clock', 'out', 'kick', 'trig')).toBe(false);
    expect(cableIsValid('kick', 'out', 'mixer', 'in3')).toBe(true);
    expect(cableIsValid('mixer', 'out', 'output', 'in')).toBe(true);
    expect(cableIsValid('acid', 'out', 'reverb', 'in')).toBe(true);
    expect(cableIsValid('mixer', 'in1', 'output', 'in')).toBe(false); // wrong directions
  });
});

describe('modular modules in the store', () => {
  beforeEach(() => loadPatch(createEmptyPatch()));

  it('add, duplicate, lock, randomize, remove for each new type', () => {
    for (const t of NEW_TYPES) {
      const id = addModule(t, 100, 100);
      const m = find(id);
      expect(m.type).toBe(t);
      expect(m.pattern?.kind === 'drums').toBe(t === 'drumseq');
      duplicateModule(id);
      expect(patch().modules.filter((x) => x.type === t)).toHaveLength(2);
      toggleLock(id);
      expect(find(id).locked).toBe(true);
      toggleLock(id);
      randomizeModule(id);
      expect(find(id).type).toBe(t);
      for (const p of SPECS[t].params) if (p.kind === 'knob' && !p.omitDefault) expect(Number(find(id).params[p.id]), `${t}.${p.id}`).toBeGreaterThanOrEqual(p.min!);
      removeModule(id);
      expect(patch().modules.find((x) => x.id === id)).toBeUndefined();
    }
  });

  it('a drumseq is auto-clocked and edits its grid', () => {
    const clk = addModule('clock', 0, 0);
    const ds = addModule('drumseq', 200, 0);
    expect(patch().cables.some((c) => c.from.module === clk && c.from.port === 'out' && c.to.module === ds && c.to.port === 'clk')).toBe(true);
    const before = JSON.stringify(find(ds).pattern);
    toggleDrumStep(ds, 'kick', 1);
    expect(JSON.stringify(find(ds).pattern)).not.toBe(before);
    setParam(ds, 'style', 'jungle');
    expect(find(ds).pattern?.kind).toBe('drums');
  });

  it('round-trips new modules and still loads patches without them', () => {
    const k = addModule('kick', 0, 0);
    const mx = addModule('mixer', 300, 0);
    expect(connect({ module: k, port: 'out', dir: 'out' }, { module: mx, port: 'in1', dir: 'in' })).toBe(true);
    const again = parsePatch(serializePatch(patch()));
    expect(again.modules.map((m) => m.type)).toEqual(patch().modules.map((m) => m.type));
    expect(again.cables).toEqual(patch().cables);
    const old = parsePatch(serializePatch(createEmptyPatch()));
    expect(old.modules.map((m) => m.type)).toEqual(['output']);
  });

  it('a hand-patched rack validates and has no audio cycle', () => {
    const clock = addModule('clock', 0, 0);
    const ds = addModule('drumseq', 200, 0);
    const kick = addModule('kick', 600, 0);
    const hat = addModule('hat', 600, 200);
    const mixer = addModule('mixer', 800, 0);
    const seq = addModule('sequencer', 0, 400);
    const acid = addModule('acid', 400, 400);
    const lfo = addModule('lfo', 0, 700);
    const out = patch().modules.find((m) => m.type === 'output')!.id;
    const I = (module: string, port: string) => ({ module, port, dir: 'in' as const });
    const O = (module: string, port: string) => ({ module, port, dir: 'out' as const });
    // addModule already clocked the drumseq/sequencer from `out`; add the aux wiring on top
    const wires: [ReturnType<typeof O>, ReturnType<typeof I>][] = [
      [O(clock, 's16'), I(ds, 'clk')],
      [O(clock, 'rst'), I(ds, 'rst')],
      [O(ds, 'bd'), I(kick, 'trig')],
      [O(ds, 'ch'), I(hat, 'trig')],
      [O(kick, 'out'), I(mixer, 'in1')],
      [O(hat, 'out'), I(mixer, 'in2')],
      [O(seq, 'cv'), I(acid, 'cv')],
      [O(seq, 'gate'), I(acid, 'gate')],
      [O(clock, 'bar'), I(seq, 'rst')],
      [O(lfo, 'out'), I(acid, 'cut')],
      [O(acid, 'out'), I(mixer, 'in3')],
      [O(mixer, 'out'), I(out, 'in')],
    ];
    for (const [a, b] of wires) expect(connect(a, b), `${a.module}.${a.port}`).toBe(true);
    // every cable is valid
    for (const c of patch().cables) {
      const f = find(c.from.module), t = find(c.to.module);
      expect(cableIsValid(f.type, c.from.port, t.type, c.to.port), `${f.type}.${c.from.port}>${t.type}.${c.to.port}`).toBe(true);
    }
    // no cycle over the whole cable graph
    const adj = new Map<string, string[]>();
    for (const c of patch().cables) adj.set(c.from.module, [...(adj.get(c.from.module) ?? []), c.to.module]);
    const state = new Map<string, number>();
    const dfs = (n: string): boolean => {
      if (state.get(n) === 1) return true;
      if (state.get(n) === 2) return false;
      state.set(n, 1);
      const cyc = (adj.get(n) ?? []).some(dfs);
      state.set(n, 2);
      return cyc;
    };
    expect(patch().modules.some((m) => dfs(m.id))).toBe(false);

    // the JSON the native engine and UI receive carries the exact names
    const v = patchView(patch());
    const jm = (id: string) => v.modules.find((m) => m.id === id)!;
    expect(jm(ds).type).toBe('drumseq');
    expect(Object.keys(jm(acid).params)).toEqual(['wave', 'cutoff', 'res', 'envAmt', 'decay', 'drive', 'glide', 'level']);
    expect(Object.keys(jm(mixer).params)).toContain('level6');
    expect(jm(ds).pattern).toBeDefined();
    expect(v.cables.some((c) => c.from.port === 'bd' && c.to.port === 'trig')).toBe(true);
    const lay = (id: string) => v.layout.find((l) => l.id === id)!;
    expect(lay(clock).ports.filter((p) => p.dir === 'out').map((p) => p.id)).toEqual(['out', 's16', 's8', 's4', 'bar', 'bar2', 'bar4', 't8', 't16', 'rst']);
    expect(lay(seq).ports.find((p) => p.id === 'gate')?.type).toBe('gate');
    expect(lay(ds).face.widget?.kind).toBe('drumgrid');
    expect(lay(clock).params.find((p) => p.id === 'resetEvery')?.def).toBe('0');
  });
});

describe('batch of ten plug modules', () => {
  // the order Semantics.cpp numbers them in: inputs, then outputs
  const ORDER: Partial<Record<ModuleType, [string, string]>> = {
    funnel: ['note note2 note3', 'out nout hit'],
    gaterule: ['ga gb', 'out yes no'],
    fourhills: ['trig voct leancv bendcv softcv apartcv', 'out b c d'],
    stagepath: ['trig amt1cv amt2cv amt3cv amt4cv', 'out place stageout eoc'],
    gargle: ['note gate wobcv vowelcv', 'out'],
    foldpair: ['note note2 fmcv foldcv', 'out aout bout'],
    voiceprint: ['in voice', 'out'],
    stairwell: ['in timecv stepcv fbcv', 'out l r'],
    frost: ['in amtcv frz', 'out'],
    bigair: ['in frz', 'out l r'],
  };

  it('keeps the documented port order', () => {
    for (const [type, [ins, outs]] of Object.entries(ORDER)) {
      const ids = (dir: 'in' | 'out') => SPECS[type as ModuleType].ports.filter((p) => p.dir === dir).map((p) => p.id).join(' ');
      expect([ids('in'), ids('out')], type).toEqual([ins, outs]);
    }
  });

  it('lets the new gate outputs trigger a drum', () => {
    expect(cableIsValid('risefall', 'eoc', 'kick', 'trig')).toBe(true);
    for (const [type, port] of [['funnel', 'hit'], ['gaterule', 'yes'], ['gaterule', 'no'], ['stagepath', 'eoc']] as const) expect(cableIsValid(type, port, 'kick', 'trig'), `${type}.${port}`).toBe(true);
  });
});

describe('second batch of ten plug modules', () => {
  // the order Semantics.cpp numbers them in: inputs, then outputs
  const ORDER: Partial<Record<ModuleType, [string, string]>> = {
    howl: ['note gate acc cutcv', 'out'],
    robottalk: ['note say wordcv headcv', 'out done'],
    chimebox: ['in strum note fmcv structcv brightcv dampcv poscv', 'out aux'],
    pitchdust: ['in voct chaoscv sizecv', 'out'],
    warmwash: ['in', 'out l r'],
    roundtape: ['in recg sizecv speedcv poscv', 'out l r'],
    threemoons: ['speedcv rst', 'out y1 x2 y2 near hit cross'],
    binder: ['in', 'out l r'],
    cloudlab: ['in trig frz voct poscv sizecv denscv texcv mixcv', 'out l r'],
    stumble: ['in clk', 'out'],
    sendsteps: ['in clk rst', 'out fx1 fx2 fx3 fx4'],
  };

  it('keeps the documented port order', () => {
    for (const [type, [ins, outs]] of Object.entries(ORDER)) {
      const ids = (dir: 'in' | 'out') => SPECS[type as ModuleType].ports.filter((p) => p.dir === dir).map((p) => p.id).join(' ');
      expect([ids('in'), ids('out')], type).toEqual([ins, outs]);
    }
  });

  it('lets a clock cable into the clock input', () => {
    expect(cableIsValid('clock', 's16', 'stumble', 'clk')).toBe(true);
  });
});
