// Noise in a generated rack is air behind it, not hiss over it; held chords of the broken beats do not buzz.
import { describe, expect, it } from 'vitest';
import { applyMix, mixKnobs } from '../src/core/generate/mixdown';
import { buildSetup } from '../src/core/generate/setup';
import { GENRES } from '../src/core/genres';
import { createEmptyPatch } from '../src/core/patch';
import { Rng } from '../src/core/rng';
import type { ModuleState, Patch } from '../src/core/types';
import * as actions from '../src/state/actions';
import { store } from '../src/state/store';

/** The noises that play through a sieve, with that sieve. */
const airs = (p: Patch): [ModuleState, ModuleState][] => p.modules.filter((m) => m.type === 'noise' && Number(m.params.level) > 0).flatMap((m) =>
  p.cables.filter((c) => c.from.module === m.id).map((c) => p.modules.find((x) => x.id === c.to.module)!).filter((s) => s.type === 'sieve').map((s): [ModuleState, ModuleState] => [m, s]));
const soft = (p: Patch, what: string) => {
  for (const [n, s] of airs(p)) {
    expect(Number(n.params.tone), what).toBeLessThanOrEqual(4300);
    // peaks let most of the noise through: it has to be softer
    expect(Number(n.params.level), what).toBeLessThan((s.params.mode === 'peak' ? 0.15 : 0.35) * (n.params.colour === 'white' ? 0.7 : 1));
  }
  return airs(p).length;
};

describe('noise in generated racks', () => {
  it('is soft and has no top, in every style', () => {
    let n = 0;
    for (const g of GENRES.filter((x) => !x.free)) for (let s = 1; s <= 8; s++) n += soft(buildSetup(createEmptyPatch(), g.id, new Rng(s)), `${g.id} ${s}`);
    expect(n).toBeGreaterThan(20);
  });
  it('also from the Atmos button', () => {
    let n = 0;
    for (let i = 0; i < 20; i++) {
      store.set({ patch: buildSetup(createEmptyPatch(), 'house', new Rng(i + 1)) });
      actions.rollVoice('atmos', 'replace');
      n += soft(store.get().patch, `atmos ${i}`);
      actions.randomKnobs();
      soft(store.get().patch, `knobs ${i}`);
    }
    expect(n).toBeGreaterThan(0);
  });
  it('the auto-mix turns it down but never up; a drone may go up', () => {
    let noise = 0, drone = 0;
    for (const g of ['minimal', 'techno', 'house', 'ambient']) for (let s = 1; s <= 10; s++) {
      const p = buildSetup(createEmptyPatch(), g, new Rng(s));
      for (const k of mixKnobs(p).filter((x) => x.role === 'atmos' && x.param === 'level')) {
        const m = p.modules.find((x) => x.id === k.module)!;
        const at = (db: number) => Number(applyMix(p, { atmos: db }).modules.find((x) => x.id === m.id)!.params.level);
        const was = Number(m.params.level);
        if (m.type === 'noise') { noise++; expect(at(6)).toBe(was); expect(at(-6)).toBeLessThan(was); }
        if (m.type === 'drone') { drone++; expect(at(6)).toBeGreaterThan(was); }
      }
    }
    expect(noise).toBeGreaterThan(0);
    expect(drone).toBeGreaterThan(0);
  });
  it('held chords in drum & bass and garage are not opened all the way', () => {
    for (const g of ['dnb', 'ukg']) for (let s = 1; s <= 20; s++)
      for (const m of buildSetup(createEmptyPatch(), g, new Rng(s)).modules)
        if (m.type === 'pad' && ['sustain', 'swell'].includes(String(m.params.movement))) expect(Number(m.params.cutoff)).toBeLessThanOrEqual(4800);
  });
});
