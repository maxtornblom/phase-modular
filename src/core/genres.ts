// Genre presets: each one biases tempo, rhythm, sound selection and density.
import type { ModuleType } from './types';

type Range = [number, number];

export interface Genre {
  id: string;
  label: string;
  bpm: Range;
  swing: Range;
  groove: Range;
  scales: string[];
  drumStyles: string[];
  bassStyles: string[];
  leadModes: string[];
  progressions: number[][];
  barsPerChord: number[];
  /** probability that each part is included */
  parts: Partial<Record<ModuleType, number>>;
  /** probability that each effect is used somewhere */
  fx: Partial<Record<ModuleType, number>>;
  density: Range;
  bassWaves: string[];
  bassCutoff: Range;
  bassRes: Range;
  bassDrive: Range;
  leadWaves: string[];
  padMoves: string[];
  kickDecay: Range;
  /** use resonant LFO sweeps on the bass (acid) */
  sweep: number;
  /** custom styles: the built-in style whose special rules this one keeps */
  family?: string;
  /** krautrock: which of its characters this narrowed copy of the style is (generate/characters.ts) */
  character?: string;
  /** free-form styles: the rack is built from random modules wired at random, not from the usual drums/bass/lead/pad topology. 'any' also randomizes knobs across their full ranges */
  free?: 'any' | 'modular';
}

/** A style the user made: a built-in style with its own name and some ranges changed. */
export interface CustomStyle {
  id: string;
  label: string;
  base: string;
  bpm?: Range;
  swing?: Range;
  groove?: Range;
  density?: Range;
}
export interface StyleConfig {
  hidden: string[];
  custom: CustomStyle[];
}

const minorish = ['minor', 'dorian', 'phrygian', 'minorPent'];

export const BUILTIN_GENRES: Genre[] = [
  {
    id: 'minimal', label: 'Minimal Techno', bpm: [124, 130], swing: [0.05, 0.25], groove: [0.1, 0.3],
    scales: ['minor', 'dorian', 'minorPent'], drumStyles: ['minimal', 'four', 'rolling'], bassStyles: ['minimal', 'offbeat', 'sub'],
    leadModes: ['stab', 'riff'], progressions: [[0], [0, 0, 3, 0], [0, 6]], barsPerChord: [2, 4],
    parts: { lead: 0.6, pad: 0.25, sequencer: 0.4, lfo: 0.7 }, fx: { delay: 0.8, reverb: 0.6, lowpass: 0.3, compressor: 0.5, highpass: 0.2, duck: 0.3 },
    density: [0.35, 0.55], bassWaves: ['sine', 'triangle', 'square'], bassCutoff: [250, 900], bassRes: [1, 6], bassDrive: [0, 0.3],
    leadWaves: ['square', 'triangle', 'sine'], padMoves: ['sustain', 'pulse'], kickDecay: [0.3, 0.5], sweep: 0.2,
  },
  {
    id: 'detroit', label: 'Detroit Techno', bpm: [126, 134], swing: [0.05, 0.2], groove: [0.1, 0.25],
    scales: ['minor', 'dorian'], drumStyles: ['four', 'broken', 'rolling'], bassStyles: ['offbeat', 'house', 'rolling'],
    leadModes: ['stab', 'melody', 'arp'], progressions: [[0, 5, 3, 4], [0, 3, 0, 4], [0, 6, 5, 6], [1, 4, 0, 0]], barsPerChord: [1, 2],
    parts: { lead: 0.95, pad: 0.85, sequencer: 0.3, lfo: 0.5 }, fx: { chorus: 0.3, reverb: 0.8, delay: 0.7, compressor: 0.5, distortion: 0.2, duck: 0.4 },
    density: [0.5, 0.7], bassWaves: ['saw', 'square'], bassCutoff: [400, 1400], bassRes: [2, 8], bassDrive: [0.1, 0.4],
    leadWaves: ['saw', 'square'], padMoves: ['sustain', 'stab', 'swell'], kickDecay: [0.35, 0.6], sweep: 0.2,
  },
  {
    id: 'melodic', label: 'Melodic Techno', bpm: [120, 126], swing: [0, 0.1], groove: [0.05, 0.2],
    scales: ['minor', 'harmonicMinor', 'phrygian'], drumStyles: ['four', 'rolling'], bassStyles: ['rolling', 'pulse', 'offbeat'],
    leadModes: ['arp', 'melody', 'riff'], progressions: [[0, 5, 2, 6], [0, 3, 5, 4], [0, 5, 3, 6], [5, 6, 0, 0]], barsPerChord: [2, 4],
    parts: { lead: 1, pad: 0.9, sequencer: 0.5, lfo: 0.8 }, fx: { chorus: 0.3, reverb: 1, delay: 0.9, compressor: 0.4, lowpass: 0.2, duck: 0.5 },
    density: [0.5, 0.75], bassWaves: ['saw', 'square'], bassCutoff: [300, 900], bassRes: [1, 5], bassDrive: [0.1, 0.3],
    leadWaves: ['saw', 'square', 'triangle'], padMoves: ['swell', 'sustain', 'pulse'], kickDecay: [0.4, 0.6], sweep: 0.3,
  },
  {
    id: 'industrial', label: 'Industrial Techno', bpm: [132, 145], swing: [0, 0.08], groove: [0.05, 0.2],
    scales: ['phrygian', 'minor', 'minorPent'], drumStyles: ['industrial', 'rolling', 'four'], bassStyles: ['rolling', 'offbeat', 'pulse'],
    leadModes: ['stab', 'riff'], progressions: [[0], [0, 1], [0, 0, 0, 1]], barsPerChord: [2, 4],
    parts: { lead: 0.5, pad: 0.4, sequencer: 0.5, lfo: 0.6 }, fx: { distortion: 0.9, bitcrusher: 0.5, reverb: 0.7, compressor: 0.8, highpass: 0.3, duck: 0.25 },
    density: [0.6, 0.85], bassWaves: ['saw', 'square'], bassCutoff: [300, 1200], bassRes: [2, 10], bassDrive: [0.5, 0.95],
    leadWaves: ['saw', 'square'], padMoves: ['sustain', 'pulse'], kickDecay: [0.5, 1.0], sweep: 0.3,
  },
  {
    id: 'hardtechno', label: 'Hard Techno', bpm: [148, 158], swing: [0, 0], groove: [0, 0.05],
    scales: ['phrygian', 'minor'], drumStyles: ['hardtechno'], bassStyles: ['offbeat', 'minimal'],
    leadModes: ['stab', 'riff'], progressions: [[0], [0], [0, 1]], barsPerChord: [2, 4],
    parts: { lead: 1, pad: 0.05, sequencer: 0.05, lfo: 0.2 }, fx: { distortion: 0.5, delay: 0.25, reverb: 0.2, compressor: 0.5 },
    density: [0.55, 0.75], bassWaves: ['saw', 'square'], bassCutoff: [200, 600], bassRes: [2, 8], bassDrive: [0.4, 0.8],
    leadWaves: ['saw', 'square'], padMoves: ['pulse', 'sustain'], kickDecay: [0.25, 0.4], sweep: 0.4,
  },
  {
    id: 'techhouse', label: 'Tech House', bpm: [124, 130], swing: [0.15, 0.3], groove: [0.15, 0.3],
    scales: ['minor', 'dorian', 'minorPent'], drumStyles: ['techhouse'], bassStyles: ['house', 'offbeat', 'minimal'],
    leadModes: ['stab', 'riff'], progressions: [[0], [0], [0, 3]], barsPerChord: [2, 4],
    parts: { lead: 0.75, pad: 0.1, sequencer: 0.2, lfo: 0.5 }, fx: { delay: 0.5, reverb: 0.2, compressor: 0.6, lowpass: 0.2, duck: 0.6 },
    density: [0.5, 0.68], bassWaves: ['square', 'triangle', 'saw'], bassCutoff: [300, 900], bassRes: [2, 8], bassDrive: [0.1, 0.35],
    leadWaves: ['square', 'saw', 'triangle'], padMoves: ['stab'], kickDecay: [0.25, 0.38], sweep: 0.15,
  },
  {
    id: 'hardgroove', label: 'Hard Groove', bpm: [135, 145], swing: [0.05, 0.15], groove: [0.1, 0.25],
    scales: ['minor', 'phrygian'], drumStyles: ['hardgroove'], bassStyles: ['rolling', 'pulse'],
    leadModes: ['riff', 'stab'], progressions: [[0]], barsPerChord: [2, 4],
    parts: { lead: 0.35, pad: 0.05, sequencer: 0.1, lfo: 0.4 }, fx: { delay: 0.4, reverb: 0.25, compressor: 0.7, distortion: 0.15, duck: 0.4 },
    density: [0.55, 0.75], bassWaves: ['saw', 'square'], bassCutoff: [250, 800], bassRes: [1, 6], bassDrive: [0.2, 0.5],
    leadWaves: ['square', 'saw'], padMoves: ['pulse'], kickDecay: [0.3, 0.45], sweep: 0.15,
  },
  {
    id: 'acid', label: 'Acid Techno', bpm: [130, 140], swing: [0.05, 0.2], groove: [0.1, 0.25],
    scales: ['minor', 'phrygian', 'dorian', 'minorPent'], drumStyles: ['four', 'rolling', 'industrial'], bassStyles: ['acid'],
    leadModes: ['stab', 'riff'], progressions: [[0], [0, 0, 0, 5], [0, 3]], barsPerChord: [2, 4],
    parts: { lead: 0.35, pad: 0.25, sequencer: 0.3, lfo: 1 }, fx: { flanger: 0.3, delay: 0.8, distortion: 0.6, reverb: 0.5, compressor: 0.4, duck: 0.3 },
    density: [0.55, 0.8], bassWaves: ['saw', 'square'], bassCutoff: [250, 700], bassRes: [12, 19], bassDrive: [0.3, 0.7],
    leadWaves: ['square', 'saw'], padMoves: ['sustain'], kickDecay: [0.35, 0.6], sweep: 1,
  },
  {
    id: 'deephouse', label: 'Deep House', bpm: [118, 124], swing: [0.2, 0.45], groove: [0.2, 0.4],
    scales: ['dorian', 'minor', 'mixolydian'], drumStyles: ['house'], bassStyles: ['house', 'sub', 'offbeat'],
    leadModes: ['stab', 'melody'], progressions: [[1, 4, 0, 0], [0, 3, 6, 2], [0, 5, 3, 4], [1, 0]], barsPerChord: [1, 2],
    parts: { lead: 0.8, pad: 1, sequencer: 0.2, lfo: 0.5 }, fx: { chorus: 0.5, reverb: 0.9, delay: 0.6, compressor: 0.6, lowpass: 0.3, duck: 0.6 },
    density: [0.45, 0.65], bassWaves: ['sine', 'triangle', 'square'], bassCutoff: [300, 1000], bassRes: [0, 4], bassDrive: [0, 0.25],
    leadWaves: ['triangle', 'square', 'sine'], padMoves: ['stab', 'sustain', 'swell'], kickDecay: [0.3, 0.45], sweep: 0.1,
  },
  {
    id: 'house', label: 'House', bpm: [120, 126], swing: [0.12, 0.25], groove: [0.15, 0.3],
    scales: ['minor', 'dorian', 'mixolydian'], drumStyles: ['classichouse'], bassStyles: ['house', 'offbeat'],
    leadModes: ['stab'], progressions: [[1, 4, 0, 0], [0, 3], [0, 5, 3, 4], [0, 3, 6, 2], [0, 6, 5, 6]], barsPerChord: [1, 2],
    parts: { lead: 0.3, pad: 1, sequencer: 0, lfo: 0.5 }, fx: { chorus: 0.3, reverb: 0.8, delay: 0.4, compressor: 0.6, duck: 0.7 },
    density: [0.5, 0.68], bassWaves: ['sine', 'triangle', 'square'], bassCutoff: [300, 900], bassRes: [0, 4], bassDrive: [0, 0.25],
    leadWaves: ['triangle', 'square', 'sine'], padMoves: ['stab'], kickDecay: [0.3, 0.42], sweep: 0.1,
  },
  {
    id: 'nudisco', label: 'Nu Disco', bpm: [112, 122], swing: [0.08, 0.2], groove: [0.1, 0.25],
    scales: ['major', 'dorian', 'minor', 'mixolydian'], drumStyles: ['nudisco'], bassStyles: ['disco', 'disco', 'octave'],
    leadModes: ['melody', 'riff'], progressions: [[3, 4, 2, 5], [5, 3, 0, 4], [1, 4, 0, 5], [0, 5, 3, 4], [3, 2, 1, 4]], barsPerChord: [1, 1, 2],
    parts: { lead: 0.6, pad: 1, sequencer: 0, lfo: 0.7 }, fx: { chorus: 0.5, reverb: 0.8, delay: 0.5, compressor: 0.6, duck: 0.5 },
    density: [0.55, 0.7], bassWaves: ['saw', 'square'], bassCutoff: [350, 900], bassRes: [2, 7], bassDrive: [0.05, 0.25],
    leadWaves: ['saw', 'square', 'triangle'], padMoves: ['stab'], kickDecay: [0.28, 0.4], sweep: 0,
  },
  {
    id: 'proghouse', label: 'Progressive House', bpm: [122, 128], swing: [0.02, 0.12], groove: [0.05, 0.2],
    scales: ['minor', 'dorian', 'major'], drumStyles: ['house', 'four', 'rolling'], bassStyles: ['rolling', 'pulse', 'offbeat'],
    leadModes: ['arp', 'melody', 'riff'], progressions: [[0, 5, 2, 6], [0, 4, 5, 3], [5, 3, 0, 4]], barsPerChord: [2],
    parts: { lead: 1, pad: 0.9, sequencer: 0.5, lfo: 0.8 }, fx: { flanger: 0.3, reverb: 0.9, delay: 0.9, compressor: 0.5, highpass: 0.2, duck: 0.6 },
    density: [0.5, 0.7], bassWaves: ['saw', 'square'], bassCutoff: [400, 1200], bassRes: [1, 6], bassDrive: [0.05, 0.3],
    leadWaves: ['saw', 'square', 'triangle'], padMoves: ['swell', 'pulse', 'sustain'], kickDecay: [0.35, 0.5], sweep: 0.4,
  },
  {
    id: 'trance', label: 'Trance', bpm: [136, 142], swing: [0, 0.04], groove: [0, 0.1],
    scales: ['minor', 'harmonicMinor'], drumStyles: ['trance'], bassStyles: ['pulse', 'rolling'],
    leadModes: ['arp', 'melody'], progressions: [[0, 5, 2, 6], [5, 6, 0, 0], [0, 3, 5, 4], [0, 5, 3, 4]], barsPerChord: [2],
    parts: { lead: 1, pad: 1, sequencer: 0.6, lfo: 0.7 }, fx: { chorus: 0.4, reverb: 1, delay: 1, compressor: 0.5, duck: 0.5 },
    density: [0.65, 0.85], bassWaves: ['saw'], bassCutoff: [500, 1500], bassRes: [1, 5], bassDrive: [0.1, 0.3],
    leadWaves: ['saw', 'square'], padMoves: ['sustain', 'pulse', 'swell'], kickDecay: [0.35, 0.55], sweep: 0.4,
  },
  {
    id: 'psytrance', label: 'Psytrance', bpm: [138, 146], swing: [0, 0], groove: [0, 0.03],
    scales: ['phrygian', 'harmonicMinor', 'minor'], drumStyles: ['psytrance'], bassStyles: ['psy'],
    leadModes: ['cell', 'arp'], progressions: [[0], [0], [0], [0], [0, 1]], barsPerChord: [2, 4],
    parts: { lead: 1, pad: 0, sequencer: 0, lfo: 0.8 }, fx: { delay: 0.8, reverb: 0.35, compressor: 0.5, lowpass: 0.4, flanger: 0.25 },
    density: [0.75, 0.9], bassWaves: ['saw', 'square'], bassCutoff: [250, 650], bassRes: [1, 5], bassDrive: [0.1, 0.3],
    leadWaves: ['saw', 'square'], padMoves: ['pulse'], kickDecay: [0.18, 0.28], sweep: 0.2,
  },
  {
    id: 'hardstyle', label: 'Hardstyle', bpm: [150, 160], swing: [0, 0], groove: [0, 0.03],
    scales: ['minor', 'minor', 'harmonicMinor', 'phrygian'], drumStyles: ['hardstyle'], bassStyles: ['reverse', 'reverse', 'reverse', 'rolling'],
    leadModes: ['anthem'], progressions: [[0, 5, 2, 6], [0, 5, 6, 4], [5, 6, 0, 0], [0, 3, 5, 6], [0, 0, 5, 6], [0, 5, 3, 4], [5, 2, 6, 0]], barsPerChord: [1],
    parts: { lead: 1, pad: 0.75, sequencer: 0, lfo: 0.4 }, fx: { distortion: 1, reverb: 1, delay: 0.7, compressor: 0.5, duck: 1 },
    density: [0.75, 0.9], bassWaves: ['saw', 'square'], bassCutoff: [600, 1800], bassRes: [2, 7], bassDrive: [0.7, 1],
    leadWaves: ['saw'], padMoves: ['sustain', 'swell', 'pulse'], kickDecay: [0.5, 0.7], sweep: 0.2,
  },
  {
    id: 'ambient', label: 'Ambient', bpm: [80, 100], swing: [0, 0.2], groove: [0.2, 0.5],
    scales: ['major', 'lydian', 'majorPent', 'dorian', ...minorish.slice(0, 1)], drumStyles: ['sparse'], bassStyles: ['sub', 'minimal'],
    leadModes: ['melody', 'arp'], progressions: [[0, 5, 2, 3], [0, 3], [0, 4, 5, 3], [3, 0]], barsPerChord: [4, 8],
    parts: { lead: 0.8, pad: 1, sequencer: 0.6, lfo: 0.9, drums: 0.5 }, fx: { chorus: 0.6, reverb: 1, delay: 0.9, lowpass: 0.5 },
    density: [0.25, 0.45], bassWaves: ['sine', 'triangle'], bassCutoff: [200, 600], bassRes: [0, 3], bassDrive: [0, 0.1],
    leadWaves: ['triangle', 'sine', 'square'], padMoves: ['swell', 'sustain'], kickDecay: [0.5, 1.0], sweep: 0.2,
  },
  {
    id: 'synthpop', label: 'Synth Pop', bpm: [110, 124], swing: [0, 0.05], groove: [0, 0.1],
    scales: ['major', 'minor', 'dorian', 'mixolydian'], drumStyles: ['synthpop', 'motorik'], bassStyles: ['octave', 'eighths', 'arpbass'],
    leadModes: ['melody', 'arp', 'riff'], progressions: [[0, 5, 3, 4], [0, 3, 4, 3], [5, 3, 0, 4], [0, 4, 5, 3]], barsPerChord: [1, 2],
    parts: { lead: 1, pad: 0.8, sequencer: 0.5, lfo: 0.2 }, fx: { chorus: 0.6, delay: 0.7, reverb: 0.7, compressor: 0.4 },
    density: [0.55, 0.75], bassWaves: ['square', 'saw'], bassCutoff: [500, 1600], bassRes: [1, 6], bassDrive: [0, 0.15],
    leadWaves: ['square', 'triangle', 'saw'], padMoves: ['stab', 'sustain', 'pulse'], kickDecay: [0.25, 0.45], sweep: 0,
  },
  {
    id: 'electro', label: 'Electro', bpm: [120, 132], swing: [0.05, 0.2], groove: [0.05, 0.2],
    scales: ['minor', 'phrygian', 'dorian', 'minorPent'], drumStyles: ['electro'], bassStyles: ['arpbass', 'eighths', 'octave'],
    leadModes: ['stab', 'riff', 'arp'], progressions: [[0], [0, 0, 5, 6], [0, 3]], barsPerChord: [2, 4],
    parts: { lead: 0.8, pad: 0.4, sequencer: 0.6, lfo: 0.3 }, fx: { flanger: 0.4, delay: 0.6, reverb: 0.5, bitcrusher: 0.2, compressor: 0.5 },
    density: [0.55, 0.75], bassWaves: ['square', 'saw'], bassCutoff: [400, 1200], bassRes: [3, 10], bassDrive: [0.1, 0.4],
    leadWaves: ['square', 'saw'], padMoves: ['stab'], kickDecay: [0.5, 0.9], sweep: 0.1,
  },
  {
    id: 'motorik', label: 'Motorik', bpm: [116, 130], swing: [0, 0.05], groove: [0.05, 0.15],
    scales: ['major', 'mixolydian', 'dorian'], drumStyles: ['motorik'], bassStyles: ['eighths', 'octave'],
    leadModes: ['arp', 'melody'], progressions: [[0], [0, 3], [0, 6, 3, 0]], barsPerChord: [4, 8],
    parts: { lead: 0.9, pad: 0.7, sequencer: 0.7, lfo: 0.6 }, fx: { delay: 0.9, reverb: 0.8 },
    density: [0.6, 0.8], bassWaves: ['saw', 'square'], bassCutoff: [500, 1500], bassRes: [2, 7], bassDrive: [0.05, 0.25],
    leadWaves: ['saw', 'square', 'triangle'], padMoves: ['sustain', 'swell'], kickDecay: [0.3, 0.5], sweep: 0.3,
  },
  {
    id: 'italo', label: 'Italo Disco', bpm: [116, 126], swing: [0, 0.05], groove: [0, 0.1],
    scales: ['minor', 'harmonicMinor', 'dorian'], drumStyles: ['italo'], bassStyles: ['octave', 'arpbass'],
    leadModes: ['melody', 'arp'], progressions: [[0, 5, 3, 4], [0, 6, 5, 6], [0, 3, 6, 2]], barsPerChord: [1, 2],
    parts: { lead: 1, pad: 0.9, sequencer: 0.4, lfo: 0.2 }, fx: { chorus: 0.6, reverb: 0.9, delay: 0.8, compressor: 0.4 },
    density: [0.6, 0.8], bassWaves: ['saw', 'square'], bassCutoff: [600, 1800], bassRes: [2, 6], bassDrive: [0.05, 0.2],
    leadWaves: ['saw', 'square'], padMoves: ['sustain', 'stab'], kickDecay: [0.3, 0.45], sweep: 0.1,
  },
  {
    id: 'minimalwave', label: 'Minimal Wave', bpm: [100, 120], swing: [0, 0.08], groove: [0.05, 0.2],
    scales: ['minor', 'phrygian', 'minorPent'], drumStyles: ['motorik', 'electro', 'synthpop'], bassStyles: ['eighths', 'octave', 'minimal'],
    leadModes: ['riff', 'melody'], progressions: [[0, 5], [0, 6], [0, 3, 0, 6]], barsPerChord: [2, 4],
    parts: { lead: 0.8, pad: 0.5, sequencer: 0.6, lfo: 0.4 }, fx: { flanger: 0.3, reverb: 0.8, delay: 0.6, bitcrusher: 0.3, distortion: 0.2 },
    density: [0.45, 0.65], bassWaves: ['square', 'triangle'], bassCutoff: [300, 1000], bassRes: [2, 8], bassDrive: [0.1, 0.4],
    leadWaves: ['square', 'triangle'], padMoves: ['sustain', 'pulse'], kickDecay: [0.2, 0.4], sweep: 0.2,
  },
  {
    id: 'dnb', label: 'Drum & Bass', bpm: [165, 175], swing: [0, 0.1], groove: [0.05, 0.2],
    scales: ['minor', 'minorPent', 'dorian'], drumStyles: ['jungle', 'jungle', 'broken'], bassStyles: ['reese', 'reese', 'stepbass', 'rolling'],
    leadModes: ['stab', 'riff'], progressions: [[0], [0, 5], [0, 3, 0, 5]], barsPerChord: [2, 4],
    parts: { lead: 0.8, pad: 0.6, sequencer: 0.3, lfo: 0.5 }, fx: { reverb: 0.6, delay: 0.5, compressor: 0.8, distortion: 0.45 },
    density: [0.5, 0.75], bassWaves: ['saw', 'square'], bassCutoff: [300, 1000], bassRes: [2, 8], bassDrive: [0.2, 0.6],
    leadWaves: ['saw', 'square'], padMoves: ['sustain', 'pulse'], kickDecay: [0.4, 0.7], sweep: 0.3,
  },
  {
    id: 'ukg', label: 'UK Garage', bpm: [130, 136], swing: [0.2, 0.4], groove: [0.1, 0.3],
    scales: ['minor', 'dorian', 'mixolydian'], drumStyles: ['ukg', 'ukg', 'ukg', 'house'], bassStyles: ['stepbass', 'stepbass', 'house', 'sub'],
    leadModes: ['stab', 'melody'], progressions: [[0, 5, 3, 4], [0, 3, 6, 2], [1, 4, 0, 0]], barsPerChord: [1, 2],
    parts: { lead: 0.8, pad: 0.9, sequencer: 0.3, lfo: 0.5 }, fx: { chorus: 0.3, reverb: 0.8, delay: 0.7, compressor: 0.6, lowpass: 0.3 },
    density: [0.4, 0.6], bassWaves: ['sine', 'triangle', 'square'], bassCutoff: [300, 900], bassRes: [0, 4], bassDrive: [0, 0.2],
    leadWaves: ['triangle', 'square', 'sine'], padMoves: ['stab', 'sustain', 'swell'], kickDecay: [0.3, 0.5], sweep: 0.1,
  },
  {
    id: 'dubstep', label: 'Dubstep', bpm: [138, 142], swing: [0, 0.08], groove: [0.05, 0.15],
    scales: ['minor', 'phrygian', 'harmonicMinor'], drumStyles: ['halftime'], bassStyles: ['wobble'],
    leadModes: ['stab'], progressions: [[0], [0], [0, 5], [0, 1]], barsPerChord: [4, 8],
    parts: { lead: 0, pad: 1, sequencer: 0, lfo: 0.6 }, fx: { reverb: 1, delay: 0.9, compressor: 0.5 },
    density: [0.5, 0.65], bassWaves: ['saw', 'square'], bassCutoff: [250, 700], bassRes: [2, 7], bassDrive: [0.3, 0.6],
    leadWaves: ['square', 'triangle'], padMoves: ['stab'], kickDecay: [0.22, 0.36], sweep: 0,
  },
  {
    id: 'ebm', label: 'EBM', bpm: [125, 145], swing: [0, 0.05], groove: [0, 0.1],
    scales: ['phrygian', 'minor', 'locrian'], drumStyles: ['ebm', 'industrial', 'four'], bassStyles: ['eighths', 'octave', 'pulse'],
    leadModes: ['stab', 'riff'], progressions: [[0], [0, 1], [0, 0, 1, 0]], barsPerChord: [2, 4],
    parts: { lead: 0.7, pad: 0.3, sequencer: 0.6, lfo: 0.5 }, fx: { distortion: 0.7, reverb: 0.6, compressor: 0.9, bitcrusher: 0.3 },
    density: [0.6, 0.85], bassWaves: ['square', 'saw'], bassCutoff: [300, 1200], bassRes: [2, 8], bassDrive: [0.3, 0.8],
    leadWaves: ['square', 'saw'], padMoves: ['pulse', 'sustain'], kickDecay: [0.4, 0.8], sweep: 0.1,
  },
  {
    id: 'bigbeat', label: 'Big Beat', bpm: [110, 130], swing: [0.05, 0.2], groove: [0.1, 0.25],
    scales: ['minor', 'blues', 'minorPent', 'dorian'], drumStyles: ['bigbeat', 'broken', 'electro'], bassStyles: ['rolling', 'arpbass', 'offbeat'],
    leadModes: ['riff', 'stab', 'arp'], progressions: [[0, 0, 5, 6], [0, 3], [0, 5, 0, 3]], barsPerChord: [1, 2],
    parts: { lead: 0.9, pad: 0.6, sequencer: 0.5, lfo: 0.4 }, fx: { flanger: 0.5, distortion: 0.5, compressor: 0.7, delay: 0.6, reverb: 0.5 },
    density: [0.55, 0.75], bassWaves: ['saw', 'square'], bassCutoff: [400, 1400], bassRes: [2, 8], bassDrive: [0.2, 0.6],
    leadWaves: ['saw', 'square', 'triangle'], padMoves: ['stab', 'pulse'], kickDecay: [0.4, 0.6], sweep: 0.1,
  },
  {
    // (a rack is one of six characters, which narrow this: generate/characters.ts)
    id: 'krautrock', label: 'Krautrock', bpm: [87, 128], swing: [0, 0], groove: [0, 0],
    scales: ['minor', 'minor', 'dorian', 'major'], drumStyles: ['robot', 'orbit', 'city', 'salon', 'neon', 'wood'], bassStyles: ['figure', 'running', 'eighths', 'octave', 'robot', 'arpbass'],
    leadModes: ['cell', 'melody', 'riff'], progressions: [[0], [0, 3], [0, 5], [0, 6]], barsPerChord: [2, 4],
    parts: { lead: 1, pad: 1, sequencer: 0, lfo: 0.85, drums: 1 }, fx: { delay: 0.85, reverb: 0.2, compressor: 0.3 },
    density: [0.8, 0.9], bassWaves: ['saw', 'square'], bassCutoff: [700, 2000], bassRes: [1, 4], bassDrive: [0, 0.05],
    leadWaves: ['square', 'square', 'saw', 'triangle'], padMoves: ['sustain', 'swell'], kickDecay: [0.16, 0.28], sweep: 0,
  },
  {
    id: 'dub', label: 'Dub', bpm: [68, 82], swing: [0.1, 0.3], groove: [0.2, 0.4],
    scales: ['minor', 'dorian', 'minorPent'], drumStyles: ['onedrop', 'onedrop', 'steppers', 'steppers', 'sparse'], bassStyles: ['dub', 'dub', 'dub', 'sub'],
    leadModes: ['stab', 'riff'], progressions: [[0], [0, 3], [0, 5, 3, 4]], barsPerChord: [2, 4],
    parts: { drums: 1, lead: 0.5, pad: 0.6, sequencer: 0.15, lfo: 0.6 }, fx: { delay: 1, reverb: 0.9, lowpass: 0.4, compressor: 0.4, chorus: 0.2, duck: 0.2 },
    density: [0.2, 0.4], bassWaves: ['sine', 'triangle'], bassCutoff: [120, 450], bassRes: [0, 2], bassDrive: [0, 0.1],
    leadWaves: ['square', 'triangle'], padMoves: ['stab', 'sustain'], kickDecay: [0.4, 0.8], sweep: 0.1,
  },
  {
    id: 'dubtechno', label: 'Dub Techno', bpm: [116, 124], swing: [0.05, 0.15], groove: [0.1, 0.2],
    scales: ['minor', 'dorian'], drumStyles: ['dubtechno'], bassStyles: ['sub'],
    leadModes: ['stab'], progressions: [[0], [0], [0, 4]], barsPerChord: [4, 8],
    parts: { lead: 0, pad: 1, sequencer: 0, lfo: 0.8 }, fx: { reverb: 1, delay: 1, lowpass: 1, duck: 0.3, compressor: 0.3 },
    density: [0.35, 0.5], bassWaves: ['sine', 'sine', 'triangle'], bassCutoff: [160, 400], bassRes: [0, 2], bassDrive: [0, 0.15],
    leadWaves: ['triangle', 'sine'], padMoves: ['stab'], kickDecay: [0.35, 0.55], sweep: 0,
  },
  {
    id: 'triphop', label: 'Trip Hop', bpm: [84, 92], swing: [0.4, 0.62], groove: [0.25, 0.45],
    scales: ['minor', 'dorian'], drumStyles: ['triphop'], bassStyles: ['sub'],
    leadModes: ['melody', 'riff'], progressions: [[0], [0, 5], [0, 3], [0, 5, 3, 4]], barsPerChord: [2, 4],
    parts: { lead: 0.55, pad: 1, sequencer: 0, lfo: 0.5 }, fx: { delay: 0.7, reverb: 0.9, compressor: 0.8 },
    density: [0.45, 0.6], bassWaves: ['sine', 'triangle'], bassCutoff: [180, 480], bassRes: [0, 2], bassDrive: [0.1, 0.25],
    leadWaves: ['triangle', 'sine'], padMoves: ['sustain', 'swell'], kickDecay: [0.3, 0.45], sweep: 0,
  },
  {
    id: 'berlin', label: 'Berlin Techno', bpm: [128, 140], swing: [0, 0.08], groove: [0.05, 0.2],
    scales: ['phrygian', 'minor', 'minorPent'], drumStyles: ['rolling', 'four', 'industrial', 'minimal'], bassStyles: ['rolling', 'offbeat', 'pulse'],
    leadModes: ['stab', 'riff'], progressions: [[0], [0, 0, 6, 0], [0, 1]], barsPerChord: [4, 8],
    parts: { lead: 0.45, pad: 0.5, sequencer: 0.55, lfo: 0.8 }, fx: { reverb: 0.8, delay: 0.6, distortion: 0.5, compressor: 0.7, highpass: 0.3, bitcrusher: 0.2, duck: 0.4 },
    density: [0.4, 0.65], bassWaves: ['saw', 'square'], bassCutoff: [200, 700], bassRes: [2, 8], bassDrive: [0.2, 0.5],
    leadWaves: ['saw', 'square'], padMoves: ['sustain', 'pulse'], kickDecay: [0.35, 0.6], sweep: 0.35,
  },
  {
    id: 'chaos', label: 'Chaos', bpm: [90, 180], swing: [0, 0.4], groove: [0.3, 0.7],
    scales: ['phrygian', 'locrian', 'blues', 'minorPent', 'harmonicMinor'], drumStyles: ['broken', 'jungle', 'electronic', 'bigbeat', 'ukg', 'sparse'], bassStyles: ['stepbass', 'robot', 'reese', 'arpbass', 'acid'],
    leadModes: ['cell', 'arp', 'riff', 'melody', 'stab'], progressions: [[0, 1, 6, 3], [0, 6, 1, 5], [0, 3, 6, 2, 4], [0, 0, 1, 6, 5]], barsPerChord: [1, 2],
    parts: { drums: 0.9, lead: 0.9, pad: 0.5, sequencer: 0.8, lfo: 1 }, fx: { bitcrusher: 0.6, distortion: 0.5, delay: 0.7, reverb: 0.5, flanger: 0.5, compressor: 0.3 },
    density: [0.5, 0.9], bassWaves: ['saw', 'square', 'triangle', 'sine'], bassCutoff: [150, 3000], bassRes: [2, 10], bassDrive: [0.1, 0.7],
    leadWaves: ['saw', 'square', 'triangle', 'sine'], padMoves: ['sustain', 'swell', 'pulse', 'stab'], kickDecay: [0.2, 0.7], sweep: 0.5,
  },
  {
    id: 'any', label: 'Any (no rules)', free: 'any', bpm: [60, 200], swing: [0, 0.5], groove: [0, 0.6],
    scales: ['minor', 'dorian', 'phrygian', 'minorPent', 'harmonicMinor', 'major', 'majorPent', 'mixolydian', 'lydian', 'locrian', 'blues'],
    drumStyles: ['four', 'rolling', 'broken', 'house', 'industrial', 'minimal', 'trance', 'sparse', 'electro', 'motorik', 'synthpop', 'italo', 'jungle', 'ukg', 'ebm', 'bigbeat', 'electronic'],
    bassStyles: ['offbeat', 'rolling', 'acid', 'sub', 'house', 'pulse', 'minimal', 'octave', 'eighths', 'arpbass', 'reese', 'stepbass', 'robot'],
    leadModes: ['arp', 'melody', 'riff', 'stab', 'cell'], progressions: [[0], [0, 3], [0, 5, 3, 4], [0, 6, 5, 6], [1, 4, 0, 0], [0, 1, 6, 3], [5, 3, 0, 4]], barsPerChord: [1, 2, 4, 8],
    parts: { drums: 0.9, lead: 0.8, pad: 0.7, sequencer: 0.6, lfo: 0.7 },
    fx: { reverb: 0.7, delay: 0.7, distortion: 0.5, lowpass: 0.5, highpass: 0.4, compressor: 0.5, bitcrusher: 0.4, chorus: 0.5, flanger: 0.4, duck: 0.4 },
    density: [0.15, 0.95], bassWaves: ['saw', 'square', 'triangle', 'sine'], bassCutoff: [100, 4000], bassRes: [0, 14], bassDrive: [0, 0.8],
    leadWaves: ['saw', 'square', 'triangle', 'sine'], padMoves: ['sustain', 'swell', 'pulse', 'stab'], kickDecay: [0.15, 1.0], sweep: 0.5,
  },
  {
    id: 'modular', label: 'Modular', free: 'modular', bpm: [100, 140], swing: [0, 0.2], groove: [0, 0.3],
    scales: ['minor', 'dorian', 'phrygian', 'minorPent', 'harmonicMinor', 'mixolydian'],
    drumStyles: ['minimal', 'rolling', 'broken', 'sparse', 'electro', 'motorik', 'industrial'], bassStyles: ['sub', 'minimal', 'pulse', 'rolling', 'arpbass', 'robot', 'acid'],
    leadModes: ['arp', 'riff', 'stab', 'cell', 'melody'], progressions: [[0], [0, 3], [0, 5, 3, 4], [0, 6, 5, 6]], barsPerChord: [2, 4],
    parts: { drums: 0.8, lead: 0.7, pad: 0.6, sequencer: 0.7, lfo: 0.8 },
    fx: { reverb: 0.7, delay: 0.7, distortion: 0.3, lowpass: 0.5, highpass: 0.3, compressor: 0.4, bitcrusher: 0.2, chorus: 0.4, flanger: 0.3 },
    density: [0.3, 0.7], bassWaves: ['saw', 'square', 'triangle', 'sine'], bassCutoff: [150, 1800], bassRes: [0, 10], bassDrive: [0, 0.5],
    leadWaves: ['saw', 'square', 'triangle', 'sine'], padMoves: ['sustain', 'swell', 'pulse', 'stab'], kickDecay: [0.2, 0.8], sweep: 0.3,
  },
];

/** The styles on offer (built-in minus hidden, plus the user's own). Changed in place by applyStyleConfig. */
export const GENRES: Genre[] = [...BUILTIN_GENRES];
let everyGenre: Genre[] = [...BUILTIN_GENRES];

const range = (r: unknown): Range | undefined => (Array.isArray(r) && r.length === 2 && r.every((x) => typeof x === 'number' && Number.isFinite(x)) ? [Math.min(r[0], r[1]), Math.max(r[0], r[1])] : undefined);

/** Never throws; bad entries are dropped. */
export function normalizeStyleConfig(raw: unknown): StyleConfig {
  const r = (typeof raw === 'object' && raw !== null ? raw : {}) as Record<string, unknown>;
  const ids = new Set(BUILTIN_GENRES.map((b) => b.id));
  const custom: CustomStyle[] = [];
  for (const c of Array.isArray(r.custom) ? (r.custom as Record<string, unknown>[]) : []) {
    if (typeof c !== 'object' || c === null || typeof c.id !== 'string' || !c.id || ids.has(c.id) || typeof c.base !== 'string' || !BUILTIN_GENRES.some((b) => b.id === c.base)) continue;
    ids.add(c.id);
    const style: CustomStyle = { id: c.id, label: typeof c.label === 'string' && c.label.trim() ? c.label.trim().slice(0, 32) : 'My style', base: c.base };
    for (const k of ['bpm', 'swing', 'groove', 'density'] as const) {
      const v = range(c[k]);
      if (v) style[k] = v;
    }
    custom.push(style);
  }
  const hidden = Array.isArray(r.hidden) ? (r.hidden as unknown[]).filter((h): h is string => typeof h === 'string' && ids.has(h)) : [];
  return { hidden, custom };
}

/** Make `cfg` the style list: custom styles join the built-in ones and hidden ones leave GENRES (they still load from old patches). */
export function applyStyleConfig(cfg: StyleConfig) {
  const made = cfg.custom.map((c): Genre => {
    const base = BUILTIN_GENRES.find((b) => b.id === c.base)!;
    return { ...base, id: c.id, label: c.label, family: base.family ?? base.id, bpm: c.bpm ?? base.bpm, swing: c.swing ?? base.swing, groove: c.groove ?? base.groove, density: c.density ?? base.density };
  });
  everyGenre = [...BUILTIN_GENRES, ...made];
  const shown = everyGenre.filter((g) => !cfg.hidden.includes(g.id));
  GENRES.length = 0;
  GENRES.push(...(shown.length ? shown : [BUILTIN_GENRES[0]]));
}

export const allGenres = (): Genre[] => everyGenre;

/** The order styles are listed in on screen: by name. (GENRES keeps its own order: its first one is the fallback.) */
export function byLabel<T extends { label: string }>(list: readonly T[]): T[] {
  const name = (g: T) => g.label.toLowerCase();
  return [...list].sort((a, b) => (name(a) < name(b) ? -1 : name(a) > name(b) ? 1 : 0));
}

export function getGenre(id: string): Genre {
  return everyGenre.find((g) => g.id === id) ?? GENRES[0];
}
