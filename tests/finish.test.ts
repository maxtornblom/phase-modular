import { beforeEach, describe, expect, it } from 'vitest';
import { FINISH_MASTER } from '../src/core/generate/finish';
import { applyMix, balance, fader, faderKnob, mixKnobs, mixStems, MAX_ALL_DB, MAX_ROLE_DB, MIX_ROLES, trim, type StemLevel } from '../src/core/generate/mixdown';
import { addPartSetup, buildSetup } from '../src/core/generate/setup';
import { GENRES, getGenre } from '../src/core/genres';
import { SPECS, portDef } from '../src/core/moduleSpecs';
import { createEmptyPatch } from '../src/core/patch';
import { Rng } from '../src/core/rng';
import type { ModuleState, Patch } from '../src/core/types';
import * as actions from '../src/state/actions';
import { store } from '../src/state/store';

const make = (genre: string, seed: number, from: Patch = createEmptyPatch()) => buildSetup(from, genre, new Rng(seed));
const styles = GENRES.filter((g) => !g.free).map((g) => g.id);
const shape = (p: Patch) => p.modules.map((m) => [m.type, m.params, m.pattern]);
const level = (p: Patch, id: string, k = 'level') => p.modules.find((m) => m.id === id)!.params[k] as number;

describe('the finish of a generated rack', () => {
  it('keeps every knob in its range, and the same seed gives the same rack', () => {
    for (const { id } of GENRES)
      for (let s = 1; s <= 6; s++) {
        const p = make(id, s);
        for (const m of p.modules)
          for (const d of SPECS[m.type].params) {
            const v = m.params[d.id];
            if (typeof v !== 'number' || d.min === undefined || d.max === undefined) continue;
            expect(v >= d.min && v <= d.max, `${id} ${s}: ${m.type}.${d.id} = ${v}`).toBe(true);
          }
        expect(shape(make(id, s))).toEqual(shape(p));
      }
  });

  it('leaves locked modules and a master the user changed alone', () => {
    const first = make('minimal', 5);
    const locked = { ...first, master: { ...first.master, volume: 0.6 }, modules: first.modules.map((m) => (['bass', 'metal', 'pad', 'lead', 'drums', 'lfo'].includes(m.type) ? { ...m, locked: true } : m)) };
    const keep = locked.modules.filter((m) => m.locked);
    expect(keep.length).toBeGreaterThan(2);
    for (let s = 1; s <= 8; s++) {
      const next = make('melodic', s, locked);
      for (const m of keep) expect(next.modules.find((x) => x.id === m.id)!.params).toEqual(m.params);
      expect(next.master).toEqual(locked.master);
    }
    expect(make('melodic', 1, first).master).toMatchObject(FINISH_MASTER); // its own master is not a user's
  });

  it('has one room behind the dry parts, with an amount for each and no kick or bass in it', () => {
    let rooms = 0;
    for (const id of styles)
      for (let s = 1; s <= 5; s++) {
        const p = make(id, s);
        const type = new Map(p.modules.map((m) => [m.id, m.type]));
        const room = p.modules.find((m) => m.type === 'reverb' && m.params.mix === 1 && m.params.stereo === 'stereo'); // (the one of a kick rumble is mono)
        if (!room) continue;
        rooms++;
        const desk = p.cables.filter((c) => c.to.module === room.id).map((c) => c.from.module);
        expect(desk.map((d) => type.get(d))).toEqual(['mixer']);
        const sent = p.cables.filter((c) => c.to.module === desk[0]);
        expect(sent.length).toBeGreaterThan(0);
        for (const c of sent) expect(['kick', 'deepkick', 'hardkick', 'bass', 'drums']).not.toContain(type.get(c.from.module)); // (the drum machine goes in through a low cut)
      }
    expect(rooms).toBeGreaterThan(40);
  });

  it('puts the tune, the chords and the percussion off the centre; kick and bass stay in it', () => {
    for (let s = 1; s <= 12; s++)
      for (const m of make('detroit', s).modules) {
        if (['lead', 'pad', 'perc4', 'vco'].includes(m.type)) expect(m.params.pan, m.type).toBeTruthy();
        if (['bass', 'kick', 'deepkick', 'hardkick', 'drums', 'acid'].includes(m.type)) expect(m.params.pan ?? 0).toBe(0);
      }
  });

  it('a part added to a rack comes in at the level that rack runs at', () => {
    const now = { ...make('minimal', 3), genre: 'minimal' };
    const modules = now.modules.filter((m) => m.type !== 'lead' && m.type !== 'vco');
    const base = { ...now, modules, cables: now.cables.filter((c) => modules.some((m) => m.id === c.from.module) && modules.some((m) => m.id === c.to.module)) };
    // the same rack 8 dB hotter: one saved before racks were balanced
    const hot = { ...base, modules: base.modules.map((m) => (typeof m.params.level === 'number' && m.type !== 'mixer' ? { ...m, params: { ...m.params, level: (m.params.level as number) * 2.5 } } : m)) };
    const added = (p: Patch) => {
      const q = addPartSetup(p, 'lead', new Rng(9));
      const lead = fader(q, q.modules.find((m) => m.type === 'lead')!); // (its own LEVEL, or the MASTER of its mixer)
      for (const m of p.modules) expect(q.modules.find((x) => x.id === m.id)!.params).toEqual(m.params);
      expect(q.modules.length - p.modules.length).toBeLessThan(6); // no second room
      return (lead.params[faderKnob(lead)] as number) * (lead.params.part ? (lead.params.level1 as number) : 1);
    };
    expect(added(hot)).toBeGreaterThan(added(base) * 1.5);
  });
});

describe('the auto-mix', () => {
  it('finds the roles and the knobs that set their level', () => {
    for (const id of styles)
      for (let s = 1; s <= 5; s++) {
        const p = make(id, s);
        const knobs = mixKnobs(p);
        const roles = new Set(knobs.map((k) => k.role));
        expect(roles.has('bass')).toBe(true);
        if (p.modules.some((m) => ['drums', 'kick', 'deepkick', 'hardkick'].includes(m.type))) expect(roles.has('kick')).toBe(true);
        for (const k of knobs) expect(typeof p.modules.find((m) => m.id === k.module)!.params[k.param]).toBe('number');
      }
  });

  it('the fader of a distorted line is the distortion, its sends behind it', () => {
    let seen = 0;
    for (let s = 1; s <= 40; s++) {
      const p = make('acid', s);
      const drive = p.modules.find((m) => m.type === 'distortion' && p.cables.some((c) => c.to.module === m.id && ['bass', 'acid'].includes(p.modules.find((x) => x.id === c.from.module)!.type)));
      if (!drive) continue;
      seen++;
      expect(mixKnobs(p).filter((k) => k.role === 'bass').map((k) => k.module)).toEqual([drive.id]);
      expect(drive.params.level as number).toBeLessThan(0.45);
    }
    expect(seen).toBeGreaterThan(10);
  });

  it('a stem has everything its role needs and no other sound', () => {
    for (const id of ['minimal', 'acid', 'melodic', 'industrial', 'dub'])
      for (let s = 1; s <= 6; s++) {
        const p = make(id, s);
        const byId = new Map(p.modules.map((m) => [m.id, m]));
        for (const stem of mixStems(p)) {
          const keep = new Set(stem.keep);
          const own = mixKnobs(p).filter((k) => k.role === stem.role);
          for (const k of own) {
            expect(keep.has(k.module)).toBe(true);
            // what plays it is there too
            for (const c of p.cables) if (c.to.module === k.module && portDef(byId.get(c.from.module)!.type, c.from.port, 'out')?.type !== 'audio') expect(keep.has(c.from.module)).toBe(true);
          }
          const muted = new Set(stem.mute.map(([m, k]) => m + k));
          for (const k of mixKnobs(p)) expect(muted.has(k.module + k.param)).toBe(k.role !== stem.role);
          expect(stem.keep.length).toBeLessThan(p.modules.length);
        }
      }
  });

  it('gains follow the measured loudness, within bounds; silence and locked parts do not', () => {
    const g = getGenre('minimal');
    const at = (kick: number, hats: number): StemLevel[] => [{ role: 'kick', locked: false, lufs: kick }, { role: 'hats', locked: false, lufs: hats }];
    expect(balance(at(-16, -40), g).hats!).toBeGreaterThan(balance(at(-16, -30), g).hats!);
    expect(balance(at(-16, -10), g).hats!).toBeLessThan(0);
    for (const v of Object.values(balance(at(20, -59), g))) expect(Math.abs(v!)).toBeLessThanOrEqual(MAX_ROLE_DB);
    expect(balance([{ role: 'kick', locked: false, lufs: -120 }], g)).toEqual({});
    // a locked kick 6 dB down takes the others with it
    const by = (kick: number) => balance([{ role: 'kick', locked: true, lufs: kick }, { role: 'hats', locked: false, lufs: -27 }], g);
    expect(by(-18).kick).toBeUndefined();
    expect(by(-24).hats!).toBeLessThan(by(-18).hats!);
    expect(trim({ kick: 1 }, -20)).toEqual({ kick: 1, all: 6 });
    expect(trim({}, -59).all).toBe(MAX_ALL_DB);
    expect(trim({ kick: 1 }, -120)).toEqual({ kick: 1 });
  });

  it('turns the level knobs and nothing else, never a locked one, never past the end', () => {
    const loud = Object.fromEntries([...MIX_ROLES, 'all'].map((r) => [r, 9]));
    for (const id of styles) {
      const made = make(id, 4);
      const p = { ...made, modules: made.modules.map((m) => (m.type === 'bass' || m.type === 'acid' ? { ...m, locked: true } : m)) };
      const up = applyMix(p, loud);
      const levels = /^(level[1-6]?|(kick|snare|clap|hat|ohh|perc)Level)$/;
      p.modules.forEach((m: ModuleState, i) => {
        const q = up.modules[i];
        if (m.locked) expect(q).toBe(m);
        for (const [k, v] of Object.entries(q.params)) {
          if (k === 'bits') continue; // (the crusher follows the level: see turnKnobs)
          if (!levels.test(k) && !(k === 'master' && m.params.part)) expect(v).toEqual(m.params[k]);
          else expect(v as number).toBeLessThanOrEqual(1);
        }
      });
      expect(up.cables).toBe(p.cables);
      expect(applyMix(p, {})).toEqual(p);
    }
  });

  it('a bit crusher behind a quieter part gets finer steps', () => {
    let seen = 0;
    for (let s = 1; s <= 60 && seen < 4; s++) {
      const p = make('industrial', s);
      const crusher = p.modules.find((m) => m.type === 'bitcrusher');
      if (!crusher || (crusher.params.bits as number) > 14) continue;
      const down = applyMix(p, { all: -9, kick: -3, lead: -3 }).modules.find((m) => m.id === crusher.id)!;
      expect(down.params.bits as number).toBe((crusher.params.bits as number) + 2);
      seen++;
    }
    expect(seen).toBe(4);
  });

  it('a lane of the drum machine with no room left borrows from its LEVEL', () => {
    let seen = 0;
    for (let s = 1; s < 30 && seen < 3; s++) {
      const p = make('trance', s);
      const kit = p.modules.find((m) => m.type === 'drums');
      if (!kit) continue;
      seen++;
      const quiet = applyMix(p, { all: -6 });
      const q = applyMix(quiet, { hats: 6 });
      const ratio = (a: string, b: string, x: Patch) => level(x, kit.id, a) / level(x, kit.id, b);
      const lane = (k: string, x: Patch) => level(x, kit.id, k) * level(x, kit.id);
      expect(20 * Math.log10(ratio('hatLevel', 'clapLevel', q) / ratio('hatLevel', 'clapLevel', quiet))).toBeCloseTo(6, 0);
      expect(lane('kickLevel', q)).toBeCloseTo(lane('kickLevel', quiet), 1);
    }
    expect(seen).toBe(3);
  });
});

describe('Random with an auto-mix', () => {
  beforeEach(() => {
    store.replacePatch(createEmptyPatch());
    actions.randomizeAll('minimal');
  });

  it('plays the take with its gains on the knobs, in one undo step', () => {
    const before = store.get().patch;
    const gains = { kick: -2, hats: -3, bass: 1.5, all: -1 };
    const plain = actions.auditionPatch(42);
    const mixed = actions.auditionPatch(42, undefined, gains);
    expect(shape(mixed)).not.toEqual(shape(plain));
    expect(shape(mixed)).toEqual(shape(applyMix(plain, gains)));
    actions.setNextRoll(actions.auditionKey(), 42, gains);
    actions.randomizeAll();
    expect(shape(store.get().patch)).toEqual(shape(mixed));
    actions.undo();
    expect(store.get().patch).toEqual(before);
  });

  it('gains found for another starting point are not used', () => {
    actions.setNextRoll(actions.auditionKey(), 42, { all: -9 });
    actions.setMaster({ volume: 0.33 });
    actions.randomizeAll();
    expect(store.get().patch.master.volume).toBe(0.33);
    expect(shape(store.get().patch)).not.toEqual(shape(actions.auditionPatch(42, undefined, { all: -9 })));
  });

  it('many Variations do not wear the sound of the drums down', () => {
    for (let n = 0; n < 6; n++) {
      actions.randomizeAll('industrial');
      const was = store.get().patch.modules;
      for (let i = 0; i < 10; i++) actions.variation();
      store.get().patch.modules.forEach((m, i) => {
        if (m.type === 'metal' || m.type === 'hardkick') expect({ ...m.params, level: 0 }).toEqual({ ...was[i].params, level: 0 });
      });
    }
  });

  it('Variation, new knobs and re-rolled parts keep the balance', () => {
    const levels = () => new Map(mixKnobs(store.get().patch).map((k) => [k.module + k.param, level(store.get().patch, k.module, k.param)]));
    const near = (a: Map<string, number>) => {
      for (const [k, v] of levels()) if (a.has(k)) expect(Math.abs(20 * Math.log10(v / a.get(k)!))).toBeLessThan(1.6);
    };
    for (const change of [() => actions.variation(), () => actions.randomKnobs(), () => actions.rollPart('bass', 'replace'), () => actions.rollPart('drums', 'replace')]) {
      const was = levels();
      change();
      near(was);
    }
  });
});
