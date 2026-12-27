import { describe, expect, it } from 'vitest';
import { SPECS } from '../src/core/moduleSpecs';
import { TRY_THIS } from '../src/core/tryThis';
import type { ModuleType } from '../src/core/types';

describe('what the module list tells about a module', () => {
  const types = Object.keys(SPECS) as ModuleType[];

  it('every module has a description and something to try, short enough for the card', () => {
    for (const t of types) {
      const about = SPECS[t].description;
      expect(about.length, t).toBeGreaterThan(30);
      expect(about.length, t).toBeLessThan(260);
      expect(TRY_THIS[t]?.length ?? 0, t).toBeGreaterThan(20);
      expect(TRY_THIS[t].length, t).toBeLessThan(140);
      for (const text of [about, TRY_THIS[t]]) expect(text, t).toMatch(/[.!]$/);
    }
  });

  it('names only knobs, jacks and modules that exist', () => {
    const words = (t: ModuleType) => [SPECS[t].label, ...SPECS[t].ports.map((p) => p.label), ...SPECS[t].params.flatMap((p) => [p.label, ...('options' in p ? p.options ?? [] : []).map((o) => (typeof o === 'string' ? o : o.label))])].join(' ').split(/[^A-Za-z0-9/]+/);
    const all = new Set(types.flatMap(words));
    const wrong: string[] = [];
    for (const t of types) for (const w of TRY_THIS[t].match(/\b[A-Z][A-Z0-9/]+\b/g) ?? []) if (!all.has(w)) wrong.push(`${t}: ${w}`);
    expect(wrong).toEqual([]);
  });
});
