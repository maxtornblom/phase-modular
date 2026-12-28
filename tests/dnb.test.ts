// Drum & bass comes in four characters; a rack is one of them and stays it, whatever is added or rolled again.
import { beforeEach, describe, expect, it } from 'vitest';
import { characterOf, DNB_CHARACTERS } from '../src/core/generate/characters';
import { buildSetup } from '../src/core/generate/setup';
import { getGenre } from '../src/core/genres';
import { createEmptyPatch, parsePatch, serializePatch } from '../src/core/patch';
import { Rng } from '../src/core/rng';
import type { ModuleType, Patch } from '../src/core/types';
import * as actions from '../src/state/actions';
import { normalizeSettings } from '../src/core/settings';
import { setSettings } from '../src/state/settings';
import { store } from '../src/state/store';

const g = getGenre('dnb');
const who = (p: Patch) => characterOf(p, g).character;
const make = (id: string, seed: number) => buildSetup(createEmptyPatch(), 'dnb', new Rng(seed), [], false, id);
const count = (p: Patch, ...types: string[]) => p.modules.filter((m) => types.includes(m.type)).length;
const EASY = ['calm', 'rolling', 'half'];

beforeEach(() => {
  actions.showRack('main');
  store.set({ patch: createEmptyPatch() });
});

describe('drum & bass', () => {
  it('all four turn up, none much more than the others', () => {
    const n: Record<string, number> = {};
    for (let s = 1; s <= 200; s++) { const c = who(buildSetup(createEmptyPatch(), 'dnb', new Rng(s)))!; n[c] = (n[c] ?? 0) + 1; }
    expect(Object.keys(n).sort()).toEqual(DNB_CHARACTERS.map((c) => c.id).sort());
    for (const c of Object.values(n)) expect(c).toBeGreaterThan(25);
  });
  it('a rack is known by its beat, also after saving, and keeps the tempo of the style', () => {
    for (const { id } of DNB_CHARACTERS)
      for (let s = 1; s <= 15; s++) {
        const p = buildSetup(createEmptyPatch(), 'dnb', new Rng(s), [], false, DNB_CHARACTERS.findIndex((c) => c.id === id) / 4 + 0.1);
        expect(who(p)).toBe(id);
        expect(who(parsePatch(serializePatch(p)))).toBe(id);
        expect(p.bpm).toBeGreaterThanOrEqual(165);
        expect(p.bpm).toBeLessThanOrEqual(175);
      }
  });
  it('nothing ticks along beside the drums of the easy ones, and calm always has chords', () => {
    for (const id of EASY)
      for (let s = 1; s <= 20; s++) {
        const p = make(id, s);
        expect(count(p, 'perc4', 'euclid', 'chordarp', 'randmem'), `${id} ${s}`).toBe(0);
        if (id === 'calm') expect(count(p, 'pad')).toBeGreaterThan(0);
      }
  });
  it('the snare of the half-time one stands alone on the third beat', () => {
    for (let s = 1; s <= 20; s++)
      for (const m of make('half', s).modules)
        if (m.pattern?.kind === 'drums') for (const at of [4, 12]) expect(m.pattern.lanes.snare.w[at]).toBeLessThan(0.5);
  });
  it('stays what it is when parts are added, rolled again and varied', () => {
    for (const { id } of DNB_CHARACTERS)
      for (let s = 1; s <= 4; s++) {
        store.set({ patch: make(id, s) });
        actions.addPart('lead');
        for (const t of ['drums', 'bass', 'lead', 'pad'] as ModuleType[]) actions.rollPart(t, 'replace');
        actions.variation();
        actions.randomKnobs();
        expect(who(store.get().patch), `${id} ${s}`).toBe(id);
      }
  });
  it('Random never gives the same one twice in a row', () => {
    let last: string | undefined;
    for (let i = 0; i < 40; i++) {
      actions.randomizeAll('dnb');
      const now = who(store.get().patch);
      expect(now).not.toBe(last);
      last = now;
    }
  });
  it('Random keeps to the kind chosen for the style, and only where it can', () => {
    try {
      setSettings({ kinds: { dnb: 'calm', krautrock: 'wood', house: 'calm' } });
      for (let i = 0; i < 6; i++) {
        actions.randomizeAll('dnb');
        expect(who(store.get().patch)).toBe('calm');
        expect(store.get().patch.bpm).toBeGreaterThanOrEqual(165);
        actions.randomizeAll('krautrock');
        expect(characterOf(store.get().patch, getGenre('krautrock')).character).toBe('wood');
        expect(store.get().patch.bpm).toBeLessThanOrEqual(94);
        actions.randomizeAll('house');
        expect(store.get().patch.genre).toBe('house');
      }
      const calm = actions.auditionKey('dnb');
      setSettings({ kinds: { dnb: 'half' } });
      expect(actions.auditionKey('dnb')).not.toBe(calm);   // (a take prepared for the other kind is not used)
      actions.randomizeAll('dnb');
      expect(who(store.get().patch)).toBe('half');
      // another rack beside it joins it, whatever is chosen
      setSettings({ kinds: { dnb: 'jungle' } });
      actions.showRack(actions.addRack());
      actions.randomizeAll('dnb');
      expect(who(store.get().patch)).toBe('half');
    } finally { setSettings({ kinds: {} }); }
  });
  it('a broken choice in the settings is left out', () => {
    expect(normalizeSettings({ kinds: { dnb: 'calm', ukg: 3, x: '' } }).kinds).toEqual({ dnb: 'calm' });
    for (const kinds of [undefined, null, 'calm', ['calm']]) expect(normalizeSettings({ kinds }).kinds).toEqual({});
  });
});
