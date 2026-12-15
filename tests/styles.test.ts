import { afterEach, describe, expect, it } from 'vitest';
import { applyStyleConfig, BUILTIN_GENRES, GENRES, getGenre, normalizeStyleConfig } from '../src/core/genres';
import { buildSetup } from '../src/core/generate/setup';
import { createEmptyPatch } from '../src/core/patch';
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
