// Stereo part 1: `pan` on the source modules and pan1..pan6 on the mixer are omitDefault knobs, so files, presets,
// generated racks and the golden hashes stay byte-identical; a file that sets them keeps them.
import { describe, expect, it } from 'vitest';
import { SPECS, EFFECT_TYPES, defaultParams } from '../src/core/moduleSpecs';
import { cableIsValid } from '../src/core/semantics';
import { MODULAR_NATIVE_ONLY } from '../src/engine/registry';
import { createModule, parsePatch, serializePatch } from '../src/core/patch';
import { panelLayout } from '../src/core/moduleSpecs';
import { PARAM_HELP } from '../src/core/help';
import { patchView } from '../src/logic/view';
import { toEnginePatch } from '../src/engine-client/protocol';
import type { ModuleType } from '../src/core/types';

const PAN_SOURCES: ModuleType[] = ['drums', 'bass', 'lead', 'pad', 'kick', 'snare', 'clap', 'hat', 'perc', 'acid', 'noise', 'osc', 'drone'];

describe('stereo pan params', () => {
  it('every source module has an omitDefault pan knob (-1..1, default 0)', () => {
    for (const t of PAN_SOURCES) {
      const p = SPECS[t].params.find((d) => d.id === 'pan');
      expect(p, t).toBeDefined();
      expect(p).toMatchObject({ kind: 'knob', min: -1, max: 1, def: 0, omitDefault: true });
      expect(defaultParams(t), t).not.toHaveProperty('pan');
    }
    expect(PARAM_HELP.pan).toBeTruthy();
  });

  it('the mixer has omitDefault pan1..pan6', () => {
    for (let i = 1; i <= 6; i++) {
      const p = SPECS.mixer.params.find((d) => d.id === `pan${i}`);
      expect(p).toMatchObject({ kind: 'knob', min: -1, max: 1, def: 0, omitDefault: true });
      expect(PARAM_HELP[`pan${i}`]).toBeTruthy();
    }
    expect(Object.keys(defaultParams('mixer'))).toEqual(['level1', 'level2', 'level3', 'level4', 'level5', 'level6', 'master']);
  });

  it('effects get no pan knob (their stereo is the `stereo` switch)', () => {
    for (const t of ['reverb', 'delay', 'chorus', 'lowpass', 'compressor'] as ModuleType[]) expect(SPECS[t].params.some((d) => d.id.startsWith('pan')), t).toBe(false);
  });

  it('new modules and panel heights are unchanged by the pan knob', () => {
    expect(Object.keys(createModule('bass', 0, 0).params)).not.toContain('pan');
    // estimateHeight counts only the visible knobs: perc (2 knobs, 2 columns) is still one row
    expect(SPECS.perc.params.filter((d) => !d.omitDefault).length).toBe(2);
    expect(panelLayout('perc').knobRows).toBe(1);
  });

  it('an old file without pan loads and re-serializes unchanged, and reaches the engine without pan', () => {
    const old = { version: 1, bpm: 120, modules: [{ id: 'b1', type: 'bass', x: 0, y: 0, params: defaultParams('bass'), locked: false }, { id: 'm1', type: 'mixer', x: 0, y: 0, params: defaultParams('mixer'), locked: false }], cables: [] };
    const p = parsePatch(JSON.stringify(old));
    for (const m of p.modules) expect(Object.keys(m.params).some((k) => k.startsWith('pan')), m.id).toBe(false);
    expect(JSON.parse(serializePatch(parsePatch(serializePatch(p))))).toEqual(JSON.parse(serializePatch(p)));
    const eng = toEnginePatch(p);
    for (const m of eng.modules) expect(Object.keys(m.params).some((k) => k.startsWith('pan'))).toBe(false);
  });

  it('a file with pan keeps it through load, save and the engine patch', () => {
    const f = { version: 1, bpm: 120, modules: [{ id: 'l1', type: 'lead', x: 0, y: 0, params: { ...defaultParams('lead'), pan: -0.5 }, locked: false }, { id: 'm1', type: 'mixer', x: 0, y: 0, params: { ...defaultParams('mixer'), pan3: 0.25 }, locked: false }], cables: [] };
    const p = parsePatch(JSON.stringify(f));
    expect(p.modules[0].params.pan).toBe(-0.5);
    expect(p.modules[1].params.pan3).toBe(0.25);
    const back = parsePatch(serializePatch(p));
    expect(back.modules[0].params.pan).toBe(-0.5);
    const eng = toEnginePatch(p);
    expect(eng.modules.find((m) => m.id === 'l1')!.params.pan).toBe(-0.5);
    expect(eng.modules.find((m) => m.id === 'm1')!.params.pan3).toBe(0.25);
  });

  it('the Qt rack layout does not draw pan knobs yet (no room in the panel until the stereo UI)', () => {
    const p = parsePatch(JSON.stringify({ version: 1, bpm: 120, modules: [{ id: 'k', type: 'kick', x: 0, y: 0, params: defaultParams('kick'), locked: false }, { id: 'm', type: 'mixer', x: 0, y: 0, params: defaultParams('mixer'), locked: false }], cables: [] }));
    const v = patchView(p);
    for (const l of v.layout) expect(l.params.some((d) => /^pan\d?$/.test(d.id)), l.id).toBe(false);
  });
});

// Stereo part 2: the `stereo` select ('mono' | 'stereo') on the stereo-capable effects is omitDefault too, and the
// native-only `width` module.
const STEREO_FX: ModuleType[] = ['reverb', 'delay', 'chorus', 'flanger', 'tremolo', 'compressor'];

describe('stereo effects and width', () => {
  it('the stereo-capable effects have an omitDefault stereo select (mono default)', () => {
    for (const t of STEREO_FX) {
      const p = SPECS[t].params.find((d) => d.id === 'stereo');
      expect(p, t).toMatchObject({ kind: 'select', def: 'mono', omitDefault: true });
      expect(p!.options!.map((o) => o.value), t).toEqual(['mono', 'stereo']);
      expect(defaultParams(t), t).not.toHaveProperty('stereo');
      expect(Object.keys(createModule(t, 0, 0).params), t).not.toContain('stereo');
    }
    for (const t of ['lowpass', 'highpass', 'distortion', 'bitcrusher', 'fold', 'eq', 'duck', 'ringmod', 'transient', 'mixer'] as ModuleType[])
      expect(SPECS[t].params.some((d) => d.id === 'stereo'), t).toBe(false);
    expect(PARAM_HELP.stereo).toBeTruthy();
  });

  it('the width module: spec, ports, params, short code, help, native only', () => {
    const s = SPECS.width;
    expect(s).toMatchObject({ type: 'width', short: 'WID', category: 'effect' });
    expect(s.ports.map((p) => `${p.dir}:${p.id}:${p.type}`)).toEqual(['in:in:audio', 'out:out:audio', 'out:l:audio', 'out:r:audio']);
    expect(s.params.map((p) => [p.id, p.min, p.max, p.def])).toEqual([['width', 0, 2, 1], ['bassHz', 20, 500, 120], ['haas', 0, 30, 0]]);
    expect(defaultParams('width')).toEqual({ width: 1, bassHz: 120, haas: 0 });
    for (const p of s.params) expect(PARAM_HELP[p.id], p.id).toBeTruthy();
    expect(EFFECT_TYPES).toContain('width');
    expect(MODULAR_NATIVE_ONLY).toContain('width');
    expect(cableIsValid('osc', 'out', 'width', 'in')).toBe(true);
    expect(cableIsValid('width', 'out', 'output', 'in')).toBe(true);
    expect(cableIsValid('width', 'out', 'mixer', 'in2')).toBe(true);
    expect(cableIsValid('lfo', 'out', 'width', 'in')).toBe(false);
  });

  it('an old effects file loads and re-serializes unchanged, without stereo; a stereo file keeps it', () => {
    const mods = STEREO_FX.map((t, i) => ({ id: `f${i}`, type: t, x: 0, y: 0, params: defaultParams(t), locked: false }));
    const old = { version: 1, bpm: 120, modules: mods, cables: [] };
    const p = parsePatch(JSON.stringify(old));
    for (const m of p.modules) expect(m.params, m.id).not.toHaveProperty('stereo');
    expect(JSON.parse(serializePatch(parsePatch(serializePatch(p))))).toEqual(JSON.parse(serializePatch(p)));
    for (const m of toEnginePatch(p).modules) expect(m.params).not.toHaveProperty('stereo');
    const st = parsePatch(JSON.stringify({ ...old, modules: [...mods.map((m) => ({ ...m, params: { ...m.params, stereo: 'stereo' } })), { id: 'w', type: 'width', x: 0, y: 0, params: { width: 1.5, bassHz: 150, haas: 6 }, locked: false }] }));
    const back = parsePatch(serializePatch(st));
    for (const m of back.modules.filter((x) => x.id.startsWith('f'))) expect(m.params.stereo, m.id).toBe('stereo');
    const w = toEnginePatch(back).modules.find((m) => m.id === 'w')!;
    expect(w.type).toBe('width');
    expect(w.params).toMatchObject({ width: 1.5, bassHz: 150, haas: 6 });
  });

  it('panel heights and the Qt rack layout ignore the stereo switch (no UI for it yet)', () => {
    expect(panelLayout('tremolo').knobRows).toBe(1);
    const p = parsePatch(JSON.stringify({ version: 1, bpm: 120, modules: STEREO_FX.map((t, i) => ({ id: `f${i}`, type: t, x: 0, y: 0, params: { ...defaultParams(t), stereo: 'stereo' }, locked: false })), cables: [] }));
    for (const l of patchView(p).layout) expect(l.params.some((d) => d.id === 'stereo'), l.id).toBe(false);
  });
});
