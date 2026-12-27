import { afterAll, describe, expect, it } from 'vitest';
import { CHARACTERS, characterOf } from '../src/core/generate/characters';
import { writeBass } from '../src/core/generate/lines';
import { buildSetup } from '../src/core/generate/setup';
import { MOST_MODULES } from '../src/core/generate/slim';
import { applyStyleConfig, getGenre, normalizeStyleConfig } from '../src/core/genres';
import { SPECS } from '../src/core/moduleSpecs';
import { deskOf } from '../src/core/parts';
import { createEmptyPatch } from '../src/core/patch';
import { Rng } from '../src/core/rng';
import type { DrumPattern, ModuleType, NotePattern, Patch } from '../src/core/types';
import * as actions from '../src/state/actions';
import { store } from '../src/state/store';

const make = (seed: number, p: Patch = createEmptyPatch(), id = 'krautrock') => buildSetup(p, id, new Rng(seed));
const racks = Array.from({ length: 120 }, (_, s) => make(s + 1));
const kit = (p: Patch) => p.modules.find((m) => m.type === 'drums' || m.type === 'drumseq')!;
const of = (p: Patch, t: ModuleType) => p.modules.find((m) => m.type === t)!;
const who = (p: Patch) => CHARACTERS.find((c) => c.id === kit(p).params.style)!;

describe('krautrock', () => {
  const before = store.get();
  afterAll(() => {
    store.set(before);
    applyStyleConfig(normalizeStyleConfig(null));
  });

  it('is one of six characters, each of them soon', () => {
    expect(new Set(racks.slice(0, 40).map((p) => kit(p).params.style))).toEqual(new Set(CHARACTERS.map((c) => c.id)));
  });

  it('keeps tempo, scale, beat, bass, lead and chords of a character together', () => {
    for (const p of racks) {
      const c = who(p);
      expect(p.bpm).toBeGreaterThanOrEqual(c.bpm[0]);
      expect(p.bpm).toBeLessThanOrEqual(c.bpm[1]);
      expect(c.scales).toContain(p.scale);
      expect(c.bassStyles).toContain(of(p, 'bass').params.style);
      expect(c.leadModes).toContain(of(p, 'lead').params.mode);
      expect(c.progressions).toContainEqual(p.harmony.progression);
      expect(c.barsPerChord).toContain(p.harmony.barsPerChord);
      expect(characterOf(p, getGenre('krautrock')).character).toBe(c.id);
    }
  });

  it('is a machine: no swing, nothing dropped or varied by chance, every hit in full', () => {
    for (const p of racks) {
      expect([p.swing, p.groove]).toEqual([0, 0]);
      for (const m of [kit(p), of(p, 'bass'), of(p, 'lead')]) expect([m.params.prob, m.params.variation]).toEqual([0, 0]);
      for (const l of Object.values((kit(p).pattern as DrumPattern).lanes)) for (const w of l.w) expect([0, 1]).toContain(w);
    }
  });

  it('is clean and small: a lead and chords in every rack, no hiss, no riser, nothing that drifts', () => {
    for (const p of racks) {
      expect(p.modules.length).toBeLessThanOrEqual(MOST_MODULES);
      expect(of(p, 'lead')).toBeDefined();
      expect(of(p, 'pad')).toBeDefined();
      expect(p.modules.some((m) => ['noise', 'sieve', 'drone', 'weather', 'perc4', 'duck'].includes(m.type))).toBe(false);
      // (the second wood block: sixteen steps, the same in every bar)
      const euclids = p.modules.filter((m) => m.type === 'euclid');
      expect(euclids).toHaveLength(who(p).id === 'wood' ? 1 : 0);
      for (const e of euclids) expect([e.params.steps, e.params.prob]).toEqual([16, 1]);
      if (who(p).id === 'wood') {
        const hook = (kit(p).pattern as DrumPattern).lanes.perc.w.filter((w) => w > 0).length;
        expect(hook).toBeGreaterThanOrEqual(6);
        expect(hook).toBeLessThanOrEqual(8);
      }
    }
  });

  it('is wired with ports that exist and fit, and every part is heard', () => {
    for (const p of racks) {
      const port = (id: string, name: string, dir: string) => SPECS[p.modules.find((m) => m.id === id)!.type].ports.find((x) => x.id === name && x.dir === dir);
      for (const c of p.cables) expect(port(c.from.module, c.from.port, 'out')!.type, `${c.from.port} ${c.to.port}`).toBe(port(c.to.module, c.to.port, 'in')!.type);
      for (const m of [kit(p), of(p, 'bass'), of(p, 'lead'), of(p, 'pad')]) {
        const seen = [m.id];
        for (let i = 0; i < seen.length; i++) for (const c of p.cables) if (c.from.module === seen[i] && !seen.includes(c.to.module)) seen.push(c.to.module);
        expect(seen.map((id) => p.modules.find((x) => x.id === id)!.type)).toContain('output');
      }
      for (const m of p.modules) for (const d of SPECS[m.type].params) if (d.options && m.params[d.id] !== undefined) expect(d.options.map((o) => o.value), `${m.type} ${d.id}`).toContain(m.params[d.id]);
    }
    // the sliding and the speaking voice both turn up, behind the mixer of the lead
    for (const t of ['vco', 'gargle'] as ModuleType[]) {
      const some = racks.filter((p) => of(p, t));
      expect(some.length, t).toBeGreaterThan(5);
      for (const p of some) expect(deskOf(p, of(p, 'lead'))).toBeDefined();
    }
  });

  it('its bass figures come round and turn at the end of the phrase', () => {
    for (const style of ['figure', 'running'])
      for (let s = 0; s < 80; s++) {
        const p: NotePattern = writeBass(new Rng(s), style);
        const bars = Array.from({ length: p.length / 16 }, (_, b) => JSON.stringify(p.steps.slice(b * 16, b * 16 + 16)));
        expect([2, 4]).toContain(bars.length);
        expect(bars[bars.length - 1], `${style} ${s}`).not.toBe(bars[0]);
        const notes = p.steps.slice(0, 16).filter((x) => x.w > 0).length;
        if (style === 'running') expect(notes).toBeGreaterThanOrEqual(14);
        else expect(notes).toBeLessThanOrEqual(6);
      }
  });

  it('a style of the user keeps its own tempo, with the characters that go as fast', () => {
    const custom = (id: string, bpm: [number, number]) => ({ id, label: id, base: 'krautrock', bpm });
    applyStyleConfig(normalizeStyleConfig({ hidden: [], custom: [custom('slowly', [100, 114]), custom('fast', [140, 150]), custom('one', [120, 120])] }));
    const seen: Record<string, Set<unknown>> = { slowly: new Set(), fast: new Set(), one: new Set() };
    for (const [id, [lo, hi]] of [['slowly', [100, 114]], ['fast', [140, 150]], ['one', [120, 120]]] as [string, [number, number]][])
      for (let s = 1; s <= 40; s++) {
        const p = make(s, createEmptyPatch(), id);
        expect(p.bpm).toBeGreaterThanOrEqual(lo);
        expect(p.bpm).toBeLessThanOrEqual(hi);
        seen[id].add(kit(p).params.style);
      }
    expect(seen.slowly).toEqual(new Set(['robot', 'neon']));
    expect(seen.fast.size).toBe(CHARACTERS.length);
  });

  it('stays what it is, at the tempo the user set, when a part is added or rolled again', () => {
    for (let s = 0; s < 24; s++) {
      const p = racks[s];
      const c = who(p);
      for (const bpm of [p.bpm, 76, 104, 150]) {
        store.set({ patch: { ...p, bpm } });
        actions.addPart('lead');
        for (const t of ['drums', 'bass', 'lead', 'pad'] as ModuleType[]) actions.rollPart(t, 'replace');
        actions.variation();
        actions.randomKnobs();
        actions.regenerateHarmony();
        const now = store.get().patch;
        expect(now.bpm).toBe(bpm);
        expect(kit(now).params.style).toBe(c.id);
        expect(characterOf(now, getGenre('krautrock')).character).toBe(c.id);
        for (const m of now.modules.filter((x) => x.type === 'bass')) expect(c.bassStyles).toContain(m.params.style);
        expect(c.barsPerChord).toContain(now.harmony.barsPerChord);
        for (const m of now.modules.filter((x) => x.type === 'bass' || x.type === 'lead')) expect(m.params.prob).toBe(0);
      }
      // the rest is new around a locked bass: the same character at the same tempo
      const locked = make(s + 500, { ...p, bpm: 99, modules: p.modules.map((m) => (m.type === 'bass' || m === kit(p) ? { ...m, locked: true } : m)) });
      expect([locked.bpm, kit(locked).params.style]).toEqual([99, c.id]);
    }
  });

  it('the first part of an empty rack leaves the tempo alone', () => {
    store.set({ patch: { ...createEmptyPatch(), genre: 'krautrock', bpm: 97 } });
    actions.addPart('drums');
    expect(store.get().patch.bpm).toBe(97);
    expect(CHARACTERS.map((c) => c.id)).toContain(kit(store.get().patch).params.style);
  });

  it('a new rack is another character sooner or later, whatever the one before was', () => {
    store.set({ patch: createEmptyPatch() });
    const seen = new Set<unknown>();
    let last: unknown;
    for (let i = 0; i < 60; i++) {
      actions.randomizeAll('krautrock');
      const now = kit(store.get().patch).params.style;
      expect(now).not.toBe(last);
      seen.add((last = now));
    }
    expect(seen.size).toBe(CHARACTERS.length);
  });

  it('all takes the app compares for one press are the same character, and the press gives that one', () => {
    store.set({ patch: createEmptyPatch() });
    for (let i = 0; i < 12; i++) {
      const key = actions.auditionKey('krautrock');
      const takes = [1, 2, 3, 4, 5, 6].map((s) => kit(actions.auditionPatch(s * 7919 + i, 'krautrock')).params.style);
      expect(new Set(takes).size).toBe(1);
      expect(actions.auditionKey('krautrock')).toBe(key);
      actions.setNextRoll(key, 7919 + i);
      actions.randomizeAll('krautrock');
      expect(kit(store.get().patch).params.style).toBe(takes[0]);
      expect(actions.auditionKey('krautrock')).not.toBe(key);
    }
  });

  it('knows a rack from before it had characters by its bass, its tempo and its scale', () => {
    const old = (bpm: number, scale: string, bass: string): Patch => {
      const p = racks[0];
      return { ...p, bpm, scale, modules: p.modules.map((m) => (m === kit(p) ? { ...m, params: { ...m.params, style: 'electronic' } } : m.type === 'bass' ? { ...m, params: { ...m.params, style: bass } } : m)) };
    };
    expect(characterOf(old(123, 'minor', 'octave'), getGenre('krautrock')).character).toBe('city');
    expect(characterOf(old(104, 'major', 'robot'), getGenre('krautrock')).character).toBe('neon');
    // (and no other style has any)
    expect(characterOf(racks[0], getGenre('electro'))).toBe(getGenre('electro'));
  });
});
