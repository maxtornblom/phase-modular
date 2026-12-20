import { describe, expect, it } from 'vitest';
import { factoryPreset } from '../src/core/generate/setup';
import { moduleNotes, patchToMidi } from '../src/core/midi';
import { createEmptyPatch } from '../src/core/patch';

describe('MIDI export', () => {
  const p = factoryPreset(createEmptyPatch(), 'acid', 53);

  it('writes a format-1 file with a tempo track and one track per part', () => {
    const bytes = patchToMidi(p, 4);
    const text = String.fromCharCode(...bytes.slice(0, 4));
    expect(text).toBe('MThd');
    const tracks = (bytes[10] << 8) | bytes[11];
    const parts = p.modules.filter((m) => m.pattern || m.type === 'pad').length;
    expect(tracks).toBe(parts + 1);
    let count = 0;
    for (let i = 0; i + 3 < bytes.length; i++) if (bytes[i] === 0x4d && bytes[i + 1] === 0x54 && bytes[i + 2] === 0x72 && bytes[i + 3] === 0x6b) count++;
    expect(count).toBe(tracks);
  });

  it('drums land on General MIDI notes and every note is inside the bars', () => {
    const drums = p.modules.find((m) => m.type === 'drums' || m.type === 'drumseq')!; // (a split kit plays from a drum sequencer)
    const notes = moduleNotes(p, drums, 4);
    expect(notes.length).toBeGreaterThan(8);
    expect(notes.every((n) => [36, 37, 38, 39, 42, 46].includes(n.note))).toBe(true);
    expect(Math.max(...notes.map((n) => n.tick))).toBeLessThan(4 * 16 * 24);
  });
});
