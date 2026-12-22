import { describe, expect, it } from 'vitest';
import { CATEGORIES } from '../src/core/catalog';
import { EFFECT_TYPES, SOURCE_TYPES } from '../src/core/moduleSpecs';
import { overlapping } from '../src/core/layout';
import { voiceOf, type VoicePart } from '../src/core/generate/voices';
import { randomizeAll, rollVoice } from '../src/state/actions';
import { store } from '../src/state/store';

const patch = () => store.get().patch;
const count = (v: VoicePart) => patch().modules.filter((m) => voiceOf(m.type) === v).length;
const VOICES: VoicePart[] = ['kick', 'snare', 'clap', 'hat', 'perc', 'atmos'];

describe('module browser groups', () => {
  it('holds every module of the list exactly once', () => {
    expect(CATEGORIES.flatMap((c) => c.types).sort()).toEqual([...SOURCE_TYPES, ...EFFECT_TYPES].sort());
  });
});

describe('single voice buttons', () => {
  it.each(VOICES)('%s: add puts in one more, wired to the output, covering nothing', (v) => {
    randomizeAll('minimal');
    const before = count(v);
    rollVoice(v, 'add');
    expect(count(v)).toBe(before + 1);
    const m = patch().modules.filter((x) => voiceOf(x.type) === v).pop()!;
    expect(patch().cables.some((c) => c.from.module === m.id && c.from.port === 'out')).toBe(true);
    expect(patch().modules.filter((x) => x.id !== m.id && x.rack === m.rack && overlapping([m, x]))).toEqual([]);
  });
  it('replace keeps the modules and the cables', () => {
    randomizeAll('minimal');
    rollVoice('hat', 'add');
    const ids = patch().modules.map((m) => m.id);
    const cables = patch().cables.length;
    rollVoice('hat', 'replace');
    expect(patch().modules.map((m) => m.id)).toEqual(ids);
    expect(patch().cables.length).toBe(cables);
  });
  it('replace leaves a locked voice alone', () => {
    randomizeAll('minimal');
    rollVoice('clap', 'add');
    store.updatePatch((p) => ({ ...p, modules: p.modules.map((m) => ({ ...m, locked: true })) }));
    const before = JSON.stringify(patch().modules);
    rollVoice('clap', 'replace');
    expect(JSON.stringify(patch().modules)).toBe(before);
  });
  it('solo keeps the voice, its rhythm and the output', () => {
    randomizeAll('acid');
    rollVoice('perc', 'add');
    rollVoice('perc', 'solo');
    expect(count('perc')).toBeGreaterThan(0);
    for (const v of ['kick', 'clap', 'atmos'] as VoicePart[]) expect(count(v)).toBe(0);
    expect(patch().modules.some((m) => m.type === 'output')).toBe(true);
    const ids = new Set(patch().modules.map((m) => m.id));
    expect(patch().cables.every((c) => ids.has(c.from.module) && ids.has(c.to.module))).toBe(true);
  });
});
