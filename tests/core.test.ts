import { describe, expect, it } from 'vitest';
import { generateDrums } from '../src/core/generate/drums';
import { generateBass, generateLead, generateSequence } from '../src/core/generate/melodic';
import { randomizeModule } from '../src/core/generate/params';
import { buildSetup, factoryPreset } from '../src/core/generate/setup';
import { GENRES, getGenre } from '../src/core/genres';
import { BASS_STYLES, DRUM_STYLES, SPECS, portDef } from '../src/core/moduleSpecs';
import { createEmptyPatch, createModule, parsePatch, serializePatch } from '../src/core/patch';
import { Rng } from '../src/core/rng';
import { SCALES, degreeToMidi, midiToDegree } from '../src/core/theory';
import type { Patch } from '../src/core/types';
import { stepFires } from '../src/core/semantics';
import { encodeWav, parseWavHeader } from '../src/engine/wav';

describe('theory', () => {
  it('maps degrees into the scale', () => {
    expect(degreeToMidi(9, 'minor', 0, 3)).toBe(57); // A3
    expect(degreeToMidi(9, 'minor', 2, 3)).toBe(60); // C4 (minor third)
    expect(degreeToMidi(9, 'minor', 7, 3)).toBe(69); // octave
    expect(degreeToMidi(9, 'minor', -1, 3)).toBe(55); // G below
  });
  it('every generated note is in key', () => {
    for (const scale of Object.keys(SCALES)) {
      for (let d = -10; d < 20; d++) {
        const m = degreeToMidi(2, scale, d, 3);
        const pc = (((m - 2) % 12) + 12) % 12;
        expect(SCALES[scale].steps).toContain(pc);
        expect(degreeToMidi(2, scale, midiToDegree(2, scale, m, 3), 3)).toBe(m);
      }
    }
  });
});

describe('generators', () => {
  it('are deterministic per seed and vary across seeds', () => {
    const a = JSON.stringify(generateBass(new Rng(1), 'acid'));
    expect(JSON.stringify(generateBass(new Rng(1), 'acid'))).toBe(a);
    expect(JSON.stringify(generateBass(new Rng(2), 'acid'))).not.toBe(a);
  });
  it('four-on-the-floor kick is always present', () => {
    for (let s = 0; s < 20; s++) {
      const d = generateDrums(new Rng(s), 'four');
      for (const step of [0, 4, 8, 12]) expect(d.lanes.kick.w[step]).toBe(1);
    }
  });
  it('sequencer honours length', () => {
    for (const len of [4, 8, 12, 16, 24, 32]) expect(generateSequence(new Rng(3), len, 7, 'melodic').steps).toHaveLength(len);
  });
  it('every drum and bass style in the UI produces a groove', () => {
    for (const { value } of DRUM_STYLES) expect(generateDrums(new Rng(3), value).lanes.kick.w.some((w) => w > 0) || value === 'sparse').toBe(true);
    for (const { value } of BASS_STYLES) expect(generateBass(new Rng(3), value).steps.some((st) => st.w > 0)).toBe(true);
    const oct = generateBass(new Rng(1), 'octave').steps;
    expect(oct[0].oct).toBe(0);
    expect(oct[2].oct).toBe(1);
  });
  it('lead modes all produce notes', () => {
    for (const mode of ['melody', 'arp', 'stab', 'riff']) {
      const p = generateLead(new Rng(5), mode);
      expect(p.steps.some((s) => s.w > 0)).toBe(true);
    }
  });
});

describe('density / probability', () => {
  it('important steps survive low density, weak steps need high density', () => {
    expect(stepFires(1, 0.3, 0, 0.99)).toBe(true);
    expect(stepFires(0.4, 0.3, 0, 0.0)).toBe(false);
    expect(stepFires(0.4, 0.9, 0, 0.99)).toBe(true);
    expect(stepFires(0, 1, 1, 0)).toBe(false);
  });
});

function validCables(p: Patch) {
  const ids = new Map(p.modules.map((m) => [m.id, m]));
  for (const c of p.cables) {
    const a = ids.get(c.from.module)!;
    const b = ids.get(c.to.module)!;
    expect(a && b).toBeTruthy();
    const o = portDef(a.type, c.from.port, 'out');
    const i = portDef(b.type, c.to.port, 'in');
    expect(o && i && o.type === i.type).toBe(true);
  }
}

describe('setup builder', () => {
  it('builds a playable, valid machine for every genre', () => {
    for (const g of GENRES) {
      for (let s = 0; s < 10; s++) {
        const p = buildSetup(createEmptyPatch(), g.id, new Rng(s * 31 + 7));
        validCables(p);
        expect(p.bpm).toBeGreaterThanOrEqual(g.bpm[0]);
        expect(p.bpm).toBeLessThanOrEqual(g.bpm[1]);
        const out = p.modules.find((m) => m.type === 'output')!;
        expect(p.cables.some((c) => c.to.module === out.id)).toBe(true);
        // every generator is clocked
        for (const m of p.modules.filter((m) => ['drums', 'bass', 'lead', 'pad', 'sequencer'].includes(m.type))) {
          expect(p.cables.some((c) => c.to.module === m.id && c.to.port === 'clk')).toBe(true);
        }
        if (!g.free) expect(p.modules.some((m) => m.type === 'bass' || m.type === 'acid')).toBe(true); // (an acid bass may be an Acid Seq + Acid Synth)
      }
    }
  });

  it('preserves locked modules, their params, patterns and cables', () => {
    let p = factoryPreset(createEmptyPatch(), 'detroit', 23);
    const drums = p.modules.find((m) => m.type === 'drums')!;
    p = { ...p, modules: p.modules.map((m) => (m.id === drums.id ? { ...m, locked: true } : m)) };
    const before = JSON.stringify(p.modules.find((m) => m.id === drums.id));
    for (let i = 0; i < 25; i++) {
      p = buildSetup(p, GENRES[i % GENRES.length].id, new Rng(i));
      expect(JSON.stringify(p.modules.find((m) => m.id === drums.id))).toBe(before);
      expect(p.modules.filter((m) => m.type === 'drums')).toHaveLength(1);
      validCables(p);
    }
  });

  it('keeps harmony when locked', () => {
    let p = createEmptyPatch();
    p = { ...p, key: 3, scale: 'dorian', harmony: { progression: [0, 3], barsPerChord: 4, locked: true } };
    const q = buildSetup(p, 'trance', new Rng(9));
    expect(q.key).toBe(3);
    expect(q.scale).toBe('dorian');
    expect(q.harmony.progression).toEqual([0, 3]);
  });

  it('randomizeModule leaves locked modules alone', () => {
    const m = { ...createModule('bass', 0, 0), locked: true };
    expect(randomizeModule(m, getGenre('acid'), new Rng(1))).toBe(m);
  });

  it('genres steer the sound', () => {
    const mods = buildSetup(createEmptyPatch(), 'acid', new Rng(4)).modules;
    const acid = mods.find((m) => m.type === 'bass') ?? mods.find((m) => m.type === 'acid')!; // (or played by an Acid Seq + Acid Synth)
    if (acid.type === 'bass') expect(acid.params.style).toBe('acid');
    expect(Number(acid.params.res)).toBeGreaterThanOrEqual(12);
    const amb = buildSetup(createEmptyPatch(), 'ambient', new Rng(4));
    expect(amb.bpm).toBeLessThanOrEqual(100);
  });
});

describe('serialization', () => {
  it('round-trips a full patch exactly', () => {
    const p = buildSetup(createEmptyPatch(), 'melodic', new Rng(77));
    expect(JSON.parse(serializePatch(parsePatch(serializePatch(p))))).toEqual(JSON.parse(serializePatch(p)));
  });
  it('rejects garbage and repairs partial files', () => {
    expect(() => parsePatch('{"hello":1}')).toThrow();
    const p = parsePatch(JSON.stringify({ version: 1, bpm: 999, modules: [{ id: 'x', type: 'bass', x: 1, y: 2, params: { cutoff: 300 } }], cables: [{ id: 'c', from: { module: 'x', port: 'out' }, to: { module: 'nope', port: 'in' } }] }));
    expect(p.bpm).toBe(180);
    expect(p.cables).toHaveLength(0);
    expect(p.modules.some((m) => m.type === 'output')).toBe(true);
    const bass = p.modules.find((m) => m.id === 'x')!;
    expect(bass.params.cutoff).toBe(300);
    expect(Object.keys(bass.params).sort()).toEqual(SPECS.bass.params.filter((d) => !d.omitDefault).map((d) => d.id).sort()); // (omitDefault params such as pan are not written)
  });
});

describe('wav', () => {
  it('encodes a valid 16-bit stereo file', () => {
    const n = 4410;
    const l = new Float32Array(n).map((_, i) => Math.sin(i / 10));
    const buf = encodeWav([l, l], 44100);
    const info = parseWavHeader(buf);
    expect(info).toEqual({ channels: 2, sampleRate: 44100, bitsPerSample: 16, frames: n });
    expect(buf.byteLength).toBe(44 + n * 4);
  });
});

describe('euclidean sequencer rhythm', () => {
  it('spreads exactly N hits over the steps, with the classic E(3,8) and E(5,16) shapes', async () => {
    const { euclidHit, generateSequence } = await import('../src/core/generate/melodic');
    const hits = (len: number, k: number) => Array.from({ length: len }, (_, s) => (euclidHit(s, len, k) ? 'x' : '.')).join('');
    expect(hits(8, 3)).toBe('x..x..x.');
    expect(hits(16, 5).split('x').length - 1).toBe(5);
    expect(hits(12, 12)).toBe('xxxxxxxxxxxx');
    const p = generateSequence(new Rng(4), 16, 7, 'melodic', 5);
    expect(p.steps.filter((s) => s.w > 0).length).toBe(5);
    expect(p.steps.filter((s) => s.w > 0).every((s) => s.w === 1)).toBe(true);
  });
});
