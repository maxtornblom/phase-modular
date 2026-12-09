// Music theory helpers: keys, scales, degrees, chords.

export const NOTE_NAMES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];

export const SCALES: Record<string, { label: string; steps: number[] }> = {
  minor: { label: 'Minor', steps: [0, 2, 3, 5, 7, 8, 10] },
  dorian: { label: 'Dorian', steps: [0, 2, 3, 5, 7, 9, 10] },
  phrygian: { label: 'Phrygian', steps: [0, 1, 3, 5, 7, 8, 10] },
  harmonicMinor: { label: 'Harm. Minor', steps: [0, 2, 3, 5, 7, 8, 11] },
  major: { label: 'Major', steps: [0, 2, 4, 5, 7, 9, 11] },
  mixolydian: { label: 'Mixolydian', steps: [0, 2, 4, 5, 7, 9, 10] },
  lydian: { label: 'Lydian', steps: [0, 2, 4, 6, 7, 9, 11] },
  minorPent: { label: 'Minor Pent.', steps: [0, 3, 5, 7, 10] },
  majorPent: { label: 'Major Pent.', steps: [0, 2, 4, 7, 9] },
  locrian: { label: 'Locrian', steps: [0, 1, 3, 5, 6, 8, 10] },
  blues: { label: 'Blues', steps: [0, 3, 5, 6, 7, 10] },
};

export type ScaleId = keyof typeof SCALES;

function scaleSteps(scale: string): number[] {
  return (SCALES[scale] ?? SCALES.minor).steps;
}

/** Semitone offset (from key root) of a scale degree. Degrees may be negative or exceed the scale. */
export function degreeToSemis(scale: string, degree: number): number {
  const s = scaleSteps(scale);
  const n = s.length;
  const oct = Math.floor(degree / n);
  const idx = ((degree % n) + n) % n;
  return s[idx] + 12 * oct;
}

/** MIDI note for a scale degree. octave uses C4 = 60 convention (octave 4 → base 60). */
export function degreeToMidi(key: number, scale: string, degree: number, octave: number): number {
  return 12 * (octave + 1) + key + degreeToSemis(scale, degree);
}

/** Nearest scale degree for a MIDI note relative to octave base. */
export function midiToDegree(key: number, scale: string, midi: number, octave: number): number {
  const s = scaleSteps(scale);
  const rel = midi - (12 * (octave + 1) + key);
  const oct = Math.floor(rel / 12);
  const pc = ((rel % 12) + 12) % 12;
  let best = 0;
  let bestDist = 99;
  s.forEach((st, i) => {
    const d = Math.abs(st - pc);
    if (d < bestDist) {
      bestDist = d;
      best = i;
    }
  });
  return best + oct * s.length;
}

export function scaleLength(scale: string): number {
  return scaleSteps(scale).length;
}

/** Chord tones as scale degrees, built by stacking thirds inside the scale. */
export function chordDegrees(root: number, size: number): number[] {
  const out: number[] = [];
  for (let i = 0; i < size; i++) out.push(root + i * 2);
  return out;
}

export function midiToHz(m: number): number {
  return 440 * Math.pow(2, (m - 69) / 12);
}

const ROMAN = ['i', 'ii', 'iii', 'iv', 'v', 'vi', 'vii'];

export function degreeLabel(deg: number): string {
  const d = ((deg % 7) + 7) % 7;
  return ROMAN[d];
}
