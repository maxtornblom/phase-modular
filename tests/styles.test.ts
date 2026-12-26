import { afterEach, describe, expect, it } from 'vitest';
import { applyStyleConfig, BUILTIN_GENRES, GENRES, getGenre, normalizeStyleConfig } from '../src/core/genres';
import { buildSetup } from '../src/core/generate/setup';
import { SPECS, portDef } from '../src/core/moduleSpecs';
import { cableKey, createEmptyPatch } from '../src/core/patch';
import { Rng } from '../src/core/rng';

afterEach(() => applyStyleConfig({ hidden: [], custom: [] }));

describe('style manager', () => {
  it('hides styles from the list but still resolves them', () => {
    applyStyleConfig({ hidden: ['trance'], custom: [] });
    expect(GENRES.some((g) => g.id === 'trance')).toBe(false);
    expect(getGenre('trance').id).toBe('trance');
    expect(GENRES).toHaveLength(BUILTIN_GENRES.length - 1);
  });

  it('a custom style is a built-in one with its own name and ranges, and generates within them', () => {
    applyStyleConfig({ hidden: [], custom: [{ id: 'mine', label: 'Mine', base: 'acid', bpm: [141, 143] }] });
    const g = getGenre('mine');
    expect(g.label).toBe('Mine');
    expect(g.family).toBe('acid');
    expect(g.drumStyles).toEqual(getGenre('acid').drumStyles);
    for (let i = 0; i < 5; i++) {
      const p = buildSetup(createEmptyPatch(), 'mine', new Rng(i));
      expect(p.bpm).toBeGreaterThanOrEqual(141);
      expect(p.bpm).toBeLessThanOrEqual(143);
    }
  });

  it('drops bad entries and never hides everything', () => {
    const cfg = normalizeStyleConfig({ hidden: ['nope', 'ambient'], custom: [{ id: 'minimal', base: 'acid' }, { id: 'x', base: 'missing' }, { id: 'ok', base: 'trance', bpm: [150, 140] }, 5] });
    expect(cfg.hidden).toEqual(['ambient']);
    expect(cfg.custom).toEqual([{ id: 'ok', label: 'My style', base: 'trance', bpm: [140, 150] }]);
    applyStyleConfig({ hidden: BUILTIN_GENRES.map((g) => g.id), custom: [] });
    expect(GENRES.length).toBe(1);
  });
});

describe('new effects in generation', () => {
  it('styles with a duck place it on the bass or the held parts; other styles never get one', () => {
    let ducks = 0;
    for (let i = 0; i < 40; i++) {
      const p = buildSetup(createEmptyPatch(), 'deephouse', new Rng(i));
      const type = (id: string) => p.modules.find((m) => m.id === id)?.type;
      for (const duck of p.modules.filter((m) => m.type === 'duck')) {
        if (p.cables.some((c) => c.to.module === duck.id && ['bass', 'distortion', 'mixer'].includes(type(c.from.module)!))) ducks++;
        // the others hold back what sustains: chords and drones, never the drums
        expect(p.cables.some((c) => c.to.module === duck.id && ['bass', 'distortion', 'mixer', 'pad', 'chorus', 'drone'].includes(type(c.from.module)!))).toBe(true);
        expect(p.cables.some((c) => c.from.module === duck.id)).toBe(true);
      }
    }
    expect(ducks).toBeGreaterThan(5);
    for (let i = 0; i < 40; i++) expect(buildSetup(createEmptyPatch(), 'dnb', new Rng(i)).modules.some((m) => m.type === 'duck')).toBe(false);
  });
});

describe('new styles', () => {
  const ids = ['dub', 'berlin', 'hardstyle', 'chaos', 'any', 'modular'];
  const audioCycle = (p: ReturnType<typeof buildSetup>) => {
    const adj = new Map<string, string[]>();
    for (const c of p.cables) {
      const from = p.modules.find((m) => m.id === c.from.module)!;
      if (portDef(from.type, c.from.port, 'out')?.type !== 'audio') continue;
      adj.set(c.from.module, [...(adj.get(c.from.module) ?? []), c.to.module]);
    }
    const state = new Map<string, number>();
    const visit = (id: string): boolean => {
      if (state.get(id) === 1) return true;
      if (state.get(id) === 2) return false;
      state.set(id, 1);
      for (const n of adj.get(id) ?? []) if (visit(n)) return true;
      state.set(id, 2);
      return false;
    };
    return p.modules.some((m) => visit(m.id));
  };

  it('are listed', () => {
    expect(BUILTIN_GENRES).toHaveLength(31);
    for (const id of ids) expect(GENRES.some((g) => g.id === id)).toBe(true);
  });

  for (const id of ids) {
    it(`${id} builds valid, audible, loop-free racks`, () => {
      const g = getGenre(id);
      for (let s = 0; s <= 30; s++) {
        const p = buildSetup(createEmptyPatch(), id, new Rng(s));
        expect(p.bpm).toBeGreaterThanOrEqual(g.bpm[0]);
        expect(p.bpm).toBeLessThanOrEqual(g.bpm[1]);
        const ids2 = new Set(p.modules.map((m) => m.id));
        const keys = new Set<string>();
        for (const c of p.cables) {
          expect(ids2.has(c.from.module) && ids2.has(c.to.module)).toBe(true);
          const a = p.modules.find((m) => m.id === c.from.module)!;
          const b = p.modules.find((m) => m.id === c.to.module)!;
          const o = portDef(a.type, c.from.port, 'out');
          const i = portDef(b.type, c.to.port, 'in');
          expect(o && i && o.type === i.type).toBe(true);
          const k = cableKey(c);
          expect(keys.has(k)).toBe(false);
          keys.add(k);
        }
        const out = p.modules.find((m) => m.type === 'output')!;
        expect(p.cables.some((c) => c.to.module === out.id)).toBe(true);
        expect(audioCycle(p)).toBe(false);
        for (const m of p.modules.filter((m) => ['drums', 'bass', 'lead', 'pad', 'sequencer'].includes(m.type))) {
          expect(p.cables.some((c) => c.to.module === m.id && c.to.port === 'clk')).toBe(true);
        }
      }
    });
  }

  it('any uses many kinds of module', () => {
    const types = new Set<string>();
    for (let s = 0; s < 20; s++) for (const m of buildSetup(createEmptyPatch(), 'any', new Rng(s)).modules) types.add(m.type);
    expect(types.size).toBeGreaterThanOrEqual(8);
  });

  it('modular always has a clock and a source', () => {
    for (let s = 0; s < 20; s++) {
      const p = buildSetup(createEmptyPatch(), 'modular', new Rng(s));
      expect(p.modules.some((m) => m.type === 'clock')).toBe(true);
      expect(p.modules.some((m) => SPECS[m.type].category === 'source')).toBe(true);
    }
  });

  it('custom styles built on any stay free-form', () => {
    applyStyleConfig({ hidden: [], custom: [{ id: 'mine', label: 'Mine', base: 'any', bpm: [100, 110] }] });
    expect(getGenre('mine').free).toBe('any');
  });
});
