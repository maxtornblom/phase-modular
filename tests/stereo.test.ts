// Stereo part 1: `pan` on the source modules and pan1..pan6 on the mixer are omitDefault knobs, so files, presets,
// generated racks and the golden hashes stay byte-identical; a file that sets them keeps them.
import { describe, expect, it } from 'vitest';
import { SPECS, defaultParams } from '../src/core/moduleSpecs';
import { createModule, parsePatch, serializePatch, estimateHeight } from '../src/core/patch';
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

  it('effects get no pan (not stereo-aware yet)', () => {
    for (const t of ['reverb', 'delay', 'chorus', 'lowpass', 'compressor'] as ModuleType[]) expect(SPECS[t].params.some((d) => d.id.startsWith('pan')), t).toBe(false);
  });

  it('new modules and panel heights are unchanged by the pan knob', () => {
    expect(Object.keys(createModule('bass', 0, 0).params)).not.toContain('pan');
    // estimateHeight counts only the visible knobs: perc (2 knobs, 2 columns) is still one row
    expect(SPECS.perc.params.filter((d) => !d.omitDefault).length).toBe(2);
    expect(estimateHeight('perc')).toBe(40 + 1 * 66 + 12);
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
