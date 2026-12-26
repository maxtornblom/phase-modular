import { describe, expect, it } from 'vitest';
import { REST, hasRest, isKit, faderOfKit, silentCables, silentModules, soundingTracks, voicesOf } from '../src/core/audible';
import { buildSetup } from '../src/core/generate/setup';
import { GENRES } from '../src/core/genres';
import { SPECS, portDef } from '../src/core/moduleSpecs';
import { createEmptyPatch } from '../src/core/patch';
import { Rng } from '../src/core/rng';
import type { ModuleType, Patch } from '../src/core/types';
import { toEnginePatch, type EngineModuleState } from '../src/engine-client/protocol';

const racks = GENRES.flatMap((g) => [1, 2, 3].map((s) => ({ id: `${g.id} ${s}`, p: buildSetup(createEmptyPatch(), g.id, new Rng(s)) })));
const LEVELS = ['drums', 'bass', 'lead', 'pad'];

/** The sources the engine still sends to an output (a part turned down to 0 is silent). */
const heard = (p: Patch): string[] => {
  const e = toEnginePatch(p);
  const byId = new Map((e.modules as (EngineModuleState & { type: ModuleType })[]).map((m) => [m.id, m]));
  const seen = new Set(e.modules.filter((m) => m.type === 'output').map((m) => m.id));
  const fed = new Set<string>();
  for (const at of seen)
    for (const c of e.cables) {
      const m = c.to.module === at ? byId.get(c.from.module) : undefined;
      if (!m || portDef(m.type, c.from.port, 'out')?.type !== 'audio' || !/^(in\d*|inr|voice)$/.test(c.to.port)) continue;
      fed.add(at);
      if (m.params.master === 0 && m.type === 'mixer') continue;
      seen.add(m.id);
    }
  // an effect that nothing runs into any more is silent too
  const source = (id: string) => !SPECS[byId.get(id)!.type].ports.some((x) => x.dir === 'in' && x.type === 'audio' && x.id.startsWith('in') && !x.aux);
  return [...seen].filter((id) => !fed.has(id) && source(id) && !(LEVELS.includes(byId.get(id)!.type) && byId.get(id)!.params.level === 0)).sort();
};
const mixer = (p: Patch, off: string[], solo: string[]): Patch => ({ ...p, mixer: { off, solo } });

describe('off and solo in the mixer', () => {
  it('change nothing while neither is used', () => {
    for (const { p } of racks) expect(silentCables(p).size + silentModules(p).size).toBe(0);
  });

  it('a rack that is off is silent, with all that has no level of its own', () => {
    for (const { id, p } of racks) {
      expect(heard(p).length, id).toBeGreaterThan(0);
      expect(heard(mixer(p, ['rack:main'], [])), id).toEqual([]);
      expect(heard(mixer(p, [], ['rack:main'])), id).toEqual(heard(p));
    }
  });

  it('a soloed bass plays without the kit', () => {
    let kits = 0;
    for (const { id, p } of racks) {
      const bass = p.modules.find((m) => m.type === 'bass');
      const kit = p.modules.find(isKit);
      if (!bass || !kit) continue;
      kits++;
      const now = heard(mixer(p, [], [bass.id]));
      for (const v of voicesOf(p, kit)) expect(now, id).not.toContain(v);
    }
    expect(kits).toBeGreaterThan(10);
  });

  it('the parts and the rest are the whole mix, and no sound is in two of them', () => {
    let rests = 0;
    for (const { id, p } of racks) {
      const files = [...soundingTracks(p).map((m) => m.id), ...(hasRest(p) ? [REST] : [])].map((x) => heard(mixer(p, [], [x])));
      if (hasRest(p)) rests++;
      const all = files.flat().sort();
      expect([...new Set(all)], id).toEqual(heard(p));
      expect(all.length, id).toBe(new Set(all).size);
    }
    expect(rests).toBeGreaterThan(5);
  });

  it('a kit of separate modules can be switched off, and has a fader', () => {
    let kits = 0;
    for (const { id, p } of racks)
      for (const kit of p.modules.filter(isKit)) {
        const voices = voicesOf(p, kit);
        if (!voices.size) continue;
        kits++;
        // the fader, its own knob or the gain of its strip, has the whole kit in its hand: nothing gets to an output past it
        const f = faderOfKit(p, kit) ?? { id: `strip:${kit.id}`, param: 'gain' };
        const e = toEnginePatch({ ...p, mixer: { off: [], solo: [], channels: { [kit.id]: { gain: 0 } } } });
        const past = f.param === 'gain' ? e.cables.filter((c) => !c.from.module.startsWith(f.id)) : p.cables.filter((c) => c.from.module !== f.id);
        const seen = new Set(voices);
        for (const at of seen) for (const c of past) if (c.from.module === at && /^(in\d*|inr|voice)$/.test(c.to.port)) seen.add(c.to.module);
        expect(p.modules.filter((m) => m.type === 'output' && seen.has(m.id)).map((m) => m.id), id).toEqual([]);
        const now = heard(mixer(p, [kit.id], []));
        for (const v of voices) expect(now, id).not.toContain(v);
        expect(now.length, id).toBe(heard(p).filter((x) => !voices.has(x)).length);
      }
    expect(kits).toBeGreaterThan(5);
  });

  it('keeps clocks, gates and side chains plugged in', () => {
    for (const { p } of racks) {
      const cut = silentCables(mixer(p, ['rack:main'], ['nobody']));
      for (const c of p.cables.filter((x) => cut.has(x.id))) {
        const from = p.modules.find((m) => m.id === c.from.module)!;
        expect(portDef(from.type, c.from.port, 'out')!.type).toBe('audio');
        expect(c.to.port).not.toBe('sc');
      }
    }
  });
});
