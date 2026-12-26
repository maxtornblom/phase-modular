import { describe, expect, it } from 'vitest';
import { getGenre } from '../src/core/genres';
import { buildSetup } from '../src/core/generate/setup';
import { MOST_MODULES } from '../src/core/generate/slim';
import { createEmptyPatch } from '../src/core/patch';
import { Rng } from '../src/core/rng';
import type { DrumPattern, NotePattern, Patch } from '../src/core/types';

const racks = Array.from({ length: 40 }, (_, s) => buildSetup(createEmptyPatch(), 'dubtechno', new Rng(s + 1)));
const drums = (p: Patch) => p.modules.find((m) => (m.type === 'drums' || m.type === 'drumseq') && m.params.style === 'dubtechno')!.pattern as DrumPattern;
const byId = (p: Patch, id: string) => p.modules.find((m) => m.id === id)!;
/** Where the audio of a module goes, following its main way. */
const downstream = (p: Patch, id: string): string[] => {
  const seen = new Set<string>();
  const todo = [id];
  while (todo.length) {
    const at = todo.pop()!;
    for (const c of p.cables) if (c.from.module === at && c.from.port === 'out' && !seen.has(c.to.module)) { seen.add(c.to.module); todo.push(c.to.module); }
  }
  return [...seen].map((x) => byId(p, x).type);
};

describe('dub techno', () => {
  const g = getGenre('dubtechno');

  it('has a soft kick on every beat and very little on top of it', () => {
    for (const p of racks) {
      const { lanes } = drums(p);
      for (const s of [0, 4, 8, 12]) expect(lanes.kick.w[s]).toBe(1);
      expect(lanes.chh.w.filter((w) => w > 0).length).toBeLessThanOrEqual(4);
      expect(lanes.ohh.w.every((w) => w === 0)).toBe(true);
      const kit = p.modules.find((m) => m.type === 'drumseq' && m.params.style === 'dubtechno');
      const kick = kit ? byId(p, p.cables.find((c) => c.from.module === kit.id && c.from.port === 'bd')!.to.module) : p.modules.find((m) => m.type === 'drums')!;
      const decay = (kit ? kick.params.decay : kick.params.kickDecay) as number;
      expect(decay).toBeGreaterThanOrEqual(g.kickDecay[0]);
      expect(decay).toBeLessThanOrEqual(g.kickDecay[1]);
    }
  });

  it('keeps its tempo, its size and one or two long chords', () => {
    for (const p of racks) {
      expect(p.bpm).toBeGreaterThanOrEqual(116);
      expect(p.bpm).toBeLessThanOrEqual(124);
      expect(p.modules.length).toBeLessThanOrEqual(MOST_MODULES);
      expect(new Set(p.harmony.progression).size).toBeLessThanOrEqual(2);
      expect([4, 8]).toContain(p.harmony.barsPerChord);
    }
  });

  it('plays one chord stab every bar or two, dark, into an echo and a big room', () => {
    for (const p of racks) {
      const pads = p.modules.filter((m) => m.type === 'pad');
      expect(pads).toHaveLength(1);
      const cable = p.cables.find((c) => c.to.module === pads[0].id && c.to.port === 'note')!;
      const line = byId(p, cable.from.module).pattern as NotePattern;
      expect([16, 32]).toContain(line.length);
      expect(line.steps.filter((x) => x.w > 0)).toHaveLength(1);
      expect(pads[0].params.cutoff as number).toBeLessThanOrEqual(2600);
      expect(downstream(p, pads[0].id)).toEqual(expect.arrayContaining(['lowpass', 'delay', 'reverb']));
      expect(p.modules.some((m) => m.type === 'lead' || m.type === 'chordarp' || m.type === 'randmem')).toBe(false);
    }
  });

  it('plays its own bass style', () => {
    for (const p of racks) for (const m of p.modules) if (m.type === 'bass') expect(g.bassStyles).toContain(m.params.style);
  });
});
