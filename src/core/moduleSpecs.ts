// Declarative description of every module type: ports, params, look.
import type { ModuleType, ParamDef, ParamValue, PortDef } from './types';

export interface ModuleSpec {
  type: ModuleType;
  label: string;
  short: string;
  category: 'source' | 'utility' | 'effect' | 'io';
  color: string;
  width: number;
  ports: PortDef[];
  params: ParamDef[];
  /** has a regenerable pattern */
  patterned?: boolean;
  description: string;
}

const opts = (...v: string[]) => v.map((x) => ({ value: x, label: x }));
const optsL = (...v: [string, string][]) => v.map(([value, label]) => ({ value, label }));

const knob = (id: string, label: string, min: number, max: number, def: number, extra: Partial<ParamDef> = {}): ParamDef => ({
  id,
  label,
  kind: 'knob',
  min,
  max,
  def,
  ...extra,
});
const sel = (id: string, label: string, options: { value: string; label: string }[], def: string): ParamDef => ({
  id,
  label,
  kind: 'select',
  options,
  def,
});
const tog = (id: string, label: string, def: boolean): ParamDef => ({ id, label, kind: 'toggle', def });

const clkIn: PortDef = { id: 'clk', label: 'CLK', type: 'clock', dir: 'in' };
const noteIn: PortDef = { id: 'note', label: 'NOTE', type: 'note', dir: 'in' };
const noteOut: PortDef = { id: 'nout', label: 'NOTE', type: 'note', dir: 'out' };
const audioIn: PortDef = { id: 'in', label: 'IN', type: 'audio', dir: 'in' };
const audioOut: PortDef = { id: 'out', label: 'OUT', type: 'audio', dir: 'out' };
const cutMod: PortDef = { id: 'cut', label: 'CUT', type: 'mod', dir: 'in' };

const waves = optsL(['saw', 'Saw'], ['square', 'Sqr'], ['triangle', 'Tri'], ['sine', 'Sine']);
const level = knob('level', 'LEVEL', 0, 1, 0.8);
const mix = (def: number) => knob('mix', 'MIX', 0, 1, def);

export const DRUM_STYLES = optsL(
  ['four', 'Four'],
  ['rolling', 'Roll'],
  ['broken', 'Broken'],
  ['house', 'House'],
  ['industrial', 'Indus'],
  ['minimal', 'Min'],
  ['trance', 'Trance'],
  ['sparse', 'Sparse'],
  ['electro', 'Electro'],
  ['motorik', 'Motor'],
  ['synthpop', 'Pop'],
  ['italo', 'Italo'],
  ['jungle', 'Jungle'],
  ['ukg', 'UKG'],
  ['ebm', 'EBM'],
  ['bigbeat', 'BigBt'],
  ['electronic', 'Elec'],
);

export const BASS_STYLES = optsL(
  ['offbeat', 'Offbt'],
  ['rolling', 'Roll'],
  ['acid', 'Acid'],
  ['sub', 'Sub'],
  ['house', 'House'],
  ['pulse', 'Pulse'],
  ['minimal', 'Min'],
  ['octave', 'Octave'],
  ['eighths', '8ths'],
  ['arpbass', 'Arp'],
  ['reese', 'Reese'],
  ['stepbass', 'Step'],
  ['robot', 'Robot'],
);

export const SPECS: Record<ModuleType, ModuleSpec> = {
  output: {
    type: 'output',
    label: 'Output',
    short: 'OUT',
    category: 'io',
    color: '#e8e8e8',
    width: 120,
    ports: [audioIn],
    params: [],
    description: 'Master output. Everything patched here is heard.',
  },
  masterin: {
    type: 'masterin',
    label: 'Master In',
    short: 'M.IN',
    category: 'io',
    color: '#e8e8e8',
    width: 120,
    ports: [audioOut],
    params: [],
    description: 'Everything the track rack sends to its Output arrives here. Patch it through effects to Master Out.',
  },
  masterout: {
    type: 'masterout',
    label: 'Master Out',
    short: 'M.OUT',
    category: 'io',
    color: '#e8e8e8',
    width: 120,
    ports: [audioIn],
    params: [],
    description: 'The end of the master chain. What arrives here is the final mix.',
  },
  clock: {
    type: 'clock',
    label: 'Clock',
    short: 'CLK',
    category: 'utility',
    color: '#7bd389',
    width: 150,
    ports: [{ id: 'out', label: 'CLK', type: 'clock', dir: 'out' }],
    params: [
      sel('rate', 'RATE', optsL(['0.25', '¼×'], ['0.5', '½×'], ['1', '1×'], ['2', '2×']), '1'),
      tog('run', 'RUN', true),
    ],
    description: 'Distributes the master clock. Generators only play when clocked.',
  },
  drums: {
    type: 'drums',
    label: 'Drum Machine',
    short: 'DRM',
    category: 'source',
    color: '#ff6b6b',
    width: 330,
    patterned: true,
    ports: [clkIn, { id: 'trig', label: 'TRIG', type: 'note', dir: 'in' }, audioOut],
    params: [
      sel('style', 'STYLE', DRUM_STYLES, 'four'),
      knob('density', 'DENS', 0, 1, 0.6),
      knob('prob', 'PROB', 0, 1, 0.2),
      knob('variation', 'VAR', 0, 1, 0.3),
      knob('level', 'LEVEL', 0, 1, 0.85),
      knob('kickLevel', 'KICK', 0, 1, 0.9),
      knob('kickTune', 'K.TUNE', 35, 80, 50, { curve: 'exp', unit: 'Hz' }),
      knob('kickDecay', 'K.DCY', 0.1, 1.2, 0.45, { unit: 's' }),
      knob('kickDrive', 'K.DRV', 0, 1, 0.2),
      knob('snareLevel', 'SNARE', 0, 1, 0.6),
      knob('snareTone', 'S.TONE', 0, 1, 0.5),
      knob('clapLevel', 'CLAP', 0, 1, 0.55),
      knob('hatLevel', 'HAT', 0, 1, 0.5),
      knob('hatDecay', 'H.DCY', 0, 1, 0.3),
      knob('hatTone', 'H.TONE', 0, 1, 0.5),
      knob('ohhLevel', 'OPEN', 0, 1, 0.45),
      knob('percLevel', 'PERC', 0, 1, 0.45),
      knob('percTune', 'P.TUNE', 0, 1, 0.5),
    ],
    description: 'Synthesized kick, snare, clap, hats and percussion with generative patterns.',
  },
  bass: {
    type: 'bass',
    label: 'Bass',
    short: 'BAS',
    category: 'source',
    color: '#ffb347',
    width: 300,
    patterned: true,
    ports: [clkIn, noteIn, cutMod, audioOut, noteOut],
    params: [
      sel('style', 'STYLE', BASS_STYLES, 'offbeat'),
      sel('wave', 'WAVE', waves, 'saw'),
      knob('density', 'DENS', 0, 1, 0.6),
      knob('prob', 'PROB', 0, 1, 0.15),
      knob('variation', 'VAR', 0, 1, 0.2),
      knob('octave', 'OCT', 0, 3, 1, { int: true }),
      knob('sub', 'SUB', 0, 1, 0.4),
      knob('cutoff', 'CUTOFF', 40, 8000, 600, { curve: 'exp', unit: 'Hz' }),
      knob('res', 'RES', 0, 20, 4),
      knob('envAmt', 'ENV', 0, 1, 0.5),
      knob('decay', 'DECAY', 0.03, 1, 0.2, { unit: 's' }),
      knob('drive', 'DRIVE', 0, 1, 0.3),
      knob('glide', 'GLIDE', 0, 0.2, 0.04, { unit: 's' }),
      level,
    ],
    description: 'Scale-aware bassline generator with filter, drive and slides.',
  },
  lead: {
    type: 'lead',
    label: 'Lead Synth',
    short: 'LED',
    category: 'source',
    color: '#4cc9f0',
    width: 330,
    patterned: true,
    ports: [clkIn, noteIn, cutMod, { id: 'pitch', label: 'PITCH', type: 'mod', dir: 'in' }, audioOut, noteOut],
    params: [
      sel('mode', 'MODE', optsL(['melody', 'Melo'], ['arp', 'Arp'], ['stab', 'Stab'], ['riff', 'Riff'], ['cell', 'Cell']), 'melody'),
      sel('arpDir', 'ARP', optsL(['up', 'Up'], ['down', 'Down'], ['updown', 'Up/Dn'], ['random', 'Rand']), 'up'),
      sel('wave', 'OSC A', waves, 'saw'),
      sel('wave2', 'OSC B', optsL(['none', 'Off'], ['saw', 'Saw'], ['square', 'Sqr'], ['triangle', 'Tri'], ['sine', 'Sine']), 'square'),
      knob('density', 'DENS', 0, 1, 0.5),
      knob('prob', 'PROB', 0, 1, 0.2),
      knob('variation', 'VAR', 0, 1, 0.25),
      knob('octave', 'OCT', 2, 6, 4, { int: true }),
      knob('detune', 'DETUNE', 0, 50, 8, { unit: 'ct' }),
      knob('attack', 'ATK', 0.001, 1, 0.005, { curve: 'exp', unit: 's' }),
      knob('decay', 'DCY', 0.02, 1.5, 0.25, { curve: 'exp', unit: 's' }),
      knob('sustain', 'SUS', 0, 1, 0.4),
      knob('release', 'REL', 0.01, 2, 0.2, { curve: 'exp', unit: 's' }),
      knob('cutoff', 'CUTOFF', 100, 12000, 2400, { curve: 'exp', unit: 'Hz' }),
      knob('res', 'RES', 0, 20, 3),
      knob('envAmt', 'ENV', 0, 1, 0.4),
      knob('modRate', 'M.RATE', 0.1, 12, 4, { curve: 'exp', unit: 'Hz' }),
      knob('modDepth', 'M.DPTH', 0, 1, 0.1),
      sel('modDest', 'M.DEST', optsL(['cutoff', 'Cutoff'], ['pitch', 'Pitch']), 'cutoff'),
      knob('fmAmt', 'FM', 0, 1, 0),
      knob('fmRatio', 'FM.RT', 0.5, 8, 2),
      knob('level', 'LEVEL', 0, 1, 0.55),
    ],
    description: 'Melodies, riffs, stabs and arpeggios with dual oscillators and ADSR.',
  },
  pad: {
    type: 'pad',
    label: 'Pad',
    short: 'PAD',
    category: 'source',
    color: '#b388ff',
    width: 300,
    ports: [clkIn, noteIn, cutMod, audioOut],
    params: [
      sel('movement', 'MOVE', optsL(['sustain', 'Hold'], ['swell', 'Swell'], ['pulse', 'Pulse'], ['stab', 'Stab']), 'sustain'),
      sel('voicing', 'VOICE', optsL(['triad', 'Triad'], ['seventh', '7th'], ['ninth', '9th']), 'seventh'),
      sel('wave', 'WAVE', waves, 'saw'),
      knob('octave', 'OCT', 2, 5, 3, { int: true }),
      knob('detune', 'DETUNE', 0, 40, 12, { unit: 'ct' }),
      knob('attack', 'ATK', 0.01, 4, 0.8, { curve: 'exp', unit: 's' }),
      knob('release', 'REL', 0.05, 6, 1.5, { curve: 'exp', unit: 's' }),
      knob('cutoff', 'CUTOFF', 100, 10000, 1400, { curve: 'exp', unit: 'Hz' }),
      knob('res', 'RES', 0, 15, 1),
      knob('chorus', 'CHORUS', 0, 1, 0.5),
      knob('space', 'SPACE', 0, 1, 0.5),
      knob('level', 'LEVEL', 0, 1, 0.45),
    ],
    description: 'Atmospheric chords that follow the global progression.',
  },
  sequencer: {
    type: 'sequencer',
    label: 'Sequencer',
    short: 'SEQ',
    category: 'utility',
    color: '#ffd166',
    width: 300,
    patterned: true,
    ports: [clkIn, noteOut],
    params: [
      sel('length', 'LEN', opts('4', '8', '12', '16', '24', '32'), '16'),
      sel('mode', 'MODE', optsL(['melodic', 'Melo'], ['rhythmic', 'Rhyth'], ['drums', 'Drum']), 'melodic'),
      sel('rhythm', 'RHYTHM', optsL(['free', 'Free'], ['euclid', 'Euclid']), 'free'),
      knob('pulses', 'PULSES', 1, 16, 5, { int: true }),
      knob('density', 'DENS', 0, 1, 0.55),
      knob('prob', 'PROB', 0, 1, 0.25),
      knob('evolve', 'EVOLVE', 0, 1, 0.3),
      knob('range', 'RANGE', 1, 14, 7, { int: true }),
      knob('octave', 'OCT', 1, 5, 3, { int: true }),
      knob('gate', 'GATE', 0.1, 2, 0.6),
    ],
    description: 'Evolving step sequencer. Patch NOTE out into a synth or drum TRIG. RHYTHM Euclid spreads PULSES notes evenly over the steps.',
  },
  lfo: {
    type: 'lfo',
    label: 'LFO',
    short: 'LFO',
    category: 'utility',
    color: '#b388ff',
    width: 170,
    ports: [{ id: 'out', label: 'MOD', type: 'mod', dir: 'out' }],
    params: [
      sel('shape', 'SHAPE', optsL(['sine', 'Sine'], ['triangle', 'Tri'], ['sawtooth', 'Saw'], ['square', 'Sqr'], ['random', 'S&H']), 'sine'),
      sel('rate', 'RATE', optsL(['0.25', '1/16'], ['0.5', '1/8'], ['1', '1/4'], ['2', '1/2'], ['4', '1 bar'], ['8', '2 bar'], ['16', '4 bar'], ['32', '8 bar']), '4'),
      knob('depth', 'DEPTH', 0, 1, 0.4),
    ],
    description: 'Tempo-synced modulation. Patch into CUT or PITCH inputs.',
  },
  reverb: {
    type: 'reverb',
    label: 'Reverb',
    short: 'REV',
    category: 'effect',
    color: '#8ecae6',
    width: 190,
    ports: [audioIn, audioOut],
    params: [knob('size', 'SIZE', 0.3, 10, 3, { curve: 'exp', unit: 's' }), knob('damp', 'DAMP', 0, 1, 0.4), knob('predelay', 'PRE', 0, 0.2, 0.02, { unit: 's' }), mix(0.35)],
    description: 'Algorithmic convolution reverb.',
  },
  delay: {
    type: 'delay',
    label: 'Delay',
    short: 'DLY',
    category: 'effect',
    color: '#8ecae6',
    width: 190,
    ports: [audioIn, audioOut],
    params: [
      sel('time', 'TIME', optsL(['0.25', '1/16'], ['0.5', '1/8'], ['0.75', '3/16'], ['1', '1/4'], ['1.5', '3/8'], ['2', '1/2']), '0.75'),
      knob('feedback', 'FDBK', 0, 0.76, 0.45), // max = DELAY_MAX_FEEDBACK (engine/modules/effects.ts): above it the tone filter's resonance makes the loop grow
      knob('tone', 'TONE', 400, 12000, 3500, { curve: 'exp', unit: 'Hz' }),
      tog('pingpong', 'PING', true),
      mix(0.3),
    ],
    description: 'Tempo-synced stereo delay.',
  },
  distortion: {
    type: 'distortion',
    label: 'Distortion',
    short: 'DST',
    category: 'effect',
    color: '#8ecae6',
    width: 190,
    ports: [audioIn, audioOut],
    params: [
      sel('mode', 'MODE', optsL(['soft', 'Soft'], ['hard', 'Hard'], ['fold', 'Fold']), 'soft'),
      knob('drive', 'DRIVE', 0, 1, 0.4),
      knob('tone', 'TONE', 300, 12000, 5000, { curve: 'exp', unit: 'Hz' }),
      mix(0.7),
      knob('level', 'LEVEL', 0, 1, 0.7),
    ],
    description: 'Waveshaping saturation.',
  },
  lowpass: {
    type: 'lowpass',
    label: 'Low-pass',
    short: 'LPF',
    category: 'effect',
    color: '#8ecae6',
    width: 170,
    ports: [audioIn, cutMod, audioOut],
    params: [knob('cutoff', 'CUTOFF', 40, 18000, 4000, { curve: 'exp', unit: 'Hz' }), knob('res', 'RES', 0, 20, 2)],
    description: 'Resonant low-pass filter with cutoff modulation.',
  },
  highpass: {
    type: 'highpass',
    label: 'High-pass',
    short: 'HPF',
    category: 'effect',
    color: '#8ecae6',
    width: 170,
    ports: [audioIn, cutMod, audioOut],
    params: [knob('cutoff', 'CUTOFF', 20, 8000, 200, { curve: 'exp', unit: 'Hz' }), knob('res', 'RES', 0, 20, 1)],
    description: 'Resonant high-pass filter with cutoff modulation.',
  },
  compressor: {
    type: 'compressor',
    label: 'Compressor',
    short: 'CMP',
    category: 'effect',
    color: '#8ecae6',
    width: 230,
    ports: [audioIn, audioOut],
    params: [
      knob('threshold', 'THRESH', -60, 0, -18, { unit: 'dB' }),
      knob('ratio', 'RATIO', 1, 20, 4),
      knob('attack', 'ATK', 0.001, 0.3, 0.01, { curve: 'exp', unit: 's' }),
      knob('release', 'REL', 0.02, 1, 0.2, { curve: 'exp', unit: 's' }),
      knob('makeup', 'GAIN', 0, 24, 4, { unit: 'dB' }),
    ],
    description: 'Dynamics compressor.',
  },
  bitcrusher: {
    type: 'bitcrusher',
    label: 'Bitcrusher',
    short: 'BIT',
    category: 'effect',
    color: '#8ecae6',
    width: 190,
    ports: [audioIn, audioOut],
    params: [knob('bits', 'BITS', 1, 16, 8, { int: true }), knob('rate', 'DOWN', 1, 40, 4, { int: true }), mix(0.5)],
    description: 'Bit depth and sample-rate reduction (AudioWorklet).',
  },
  chorus: {
    type: 'chorus',
    label: 'Chorus',
    short: 'CHO',
    category: 'effect',
    color: '#8ecae6',
    width: 190,
    ports: [audioIn, audioOut],
    params: [
      knob('rate', 'RATE', 0.1, 5, 0.8, { curve: 'exp', unit: 'Hz' }),
      knob('depth', 'DEPTH', 0, 1, 0.5),
      mix(0.5),
    ],
    description: 'Stereo chorus with LFO-modulated delay lines.',
  },
  fold: {
    type: 'fold',
    label: 'Wavefolder',
    short: 'FLD',
    category: 'effect',
    color: '#8ecae6',
    width: 150,
    ports: [audioIn, audioOut],
    params: [knob('drive', 'DRIVE', 1, 12, 3), mix(0.7)],
    description: 'Folds the signal back on itself: harmonics that grow with the drive, from warm to metallic.',
  },
  eq: {
    type: 'eq',
    label: 'EQ',
    short: 'EQ',
    category: 'effect',
    color: '#8ecae6',
    width: 190,
    ports: [audioIn, audioOut],
    params: [
      knob('low', 'LOW', -12, 12, 0, { unit: 'dB' }),
      knob('mid', 'MID', -12, 12, 0, { unit: 'dB' }),
      knob('freq', 'FREQ', 100, 8000, 1000, { curve: 'exp', unit: 'Hz' }),
      knob('high', 'HIGH', -12, 12, 0, { unit: 'dB' }),
    ],
    description: 'Three-band tone control: low shelf, a sweepable mid and a high shelf.',
  },
  duck: {
    type: 'duck',
    label: 'Duck',
    short: 'DCK',
    category: 'effect',
    color: '#8ecae6',
    width: 190,
    ports: [audioIn, audioOut],
    params: [
      knob('depth', 'DEPTH', 0, 1, 0.8),
      knob('release', 'REL', 0.05, 1, 0.25, { curve: 'exp', unit: 's' }),
      sel('every', 'EVERY', optsL(['0.5', '1/8'], ['1', '1/4'], ['2', '1/2'], ['4', '1 bar']), '1'),
      knob('shape', 'SHAPE', 0, 1, 0.5),
    ],
    description: 'Pumps the level in time with the beat, like a sidechain from the kick. Put it after the bass or pad.',
  },
  tremolo: {
    type: 'tremolo',
    label: 'Tremolo',
    short: 'TRM',
    category: 'effect',
    color: '#8ecae6',
    width: 150,
    ports: [audioIn, audioOut],
    params: [knob('rate', 'RATE', 0.5, 20, 5, { curve: 'exp', unit: 'Hz' }), knob('depth', 'DEPTH', 0, 1, 0.5)],
    description: 'Wobbles the level up and down.',
  },
  ringmod: {
    type: 'ringmod',
    label: 'Ring Mod',
    short: 'RNG',
    category: 'effect',
    color: '#8ecae6',
    width: 150,
    ports: [audioIn, audioOut],
    params: [knob('freq', 'FREQ', 20, 2000, 200, { curve: 'exp', unit: 'Hz' }), mix(0.5)],
    description: 'Multiplies the sound with a sine: bell-like, metallic and robotic tones.',
  },
  transient: {
    type: 'transient',
    label: 'Transient',
    short: 'TRN',
    category: 'effect',
    color: '#8ecae6',
    width: 150,
    ports: [audioIn, audioOut],
    params: [knob('attack', 'ATTACK', -1, 1, 0.5), knob('sustain', 'SUSTAIN', -1, 1, 0)],
    description: 'Shapes the hit and the tail separately: punchier drums or a softer, tighter sound.',
  },
  noise: {
    type: 'noise',
    label: 'Noise',
    short: 'NSE',
    category: 'source',
    color: '#9aa7b4',
    width: 150,
    ports: [cutMod, audioOut],
    params: [sel('colour', 'COLOUR', optsL(['white', 'White'], ['pink', 'Pink'], ['brown', 'Brown']), 'white'), knob('tone', 'TONE', 200, 16000, 12000, { curve: 'exp', unit: 'Hz' }), knob('level', 'LEVEL', 0, 1, 0.5)],
    description: 'Free-running noise, white, pink or brown. Patch an LFO into CUT for sweeps and risers. Not clocked: it sounds as long as it is cabled.',
  },
  osc: {
    type: 'osc',
    label: 'Oscillator',
    short: 'OSC',
    category: 'source',
    color: '#e0a458',
    width: 190,
    ports: [{ id: 'pitch', label: 'PITCH', type: 'mod', dir: 'in' }, audioOut],
    params: [
      sel('wave', 'WAVE', waves, 'sine'),
      knob('freq', 'FREQ', 20, 2000, 110, { curve: 'exp', unit: 'Hz' }),
      knob('fine', 'FINE', -100, 100, 0, { unit: 'ct' }),
      knob('level', 'LEVEL', 0, 1, 0.5),
    ],
    description: 'A plain oscillator at a fixed pitch. Patch an LFO into PITCH for vibrato or sirens. Not clocked.',
  },
  drone: {
    type: 'drone',
    label: 'Drone',
    short: 'DRN',
    category: 'source',
    color: '#7a8fd6',
    width: 190,
    ports: [cutMod, audioOut],
    params: [
      sel('wave', 'WAVE', waves, 'saw'),
      sel('interval', 'NOTE', optsL(['root', 'Root'], ['third', 'Min 3rd'], ['fifth', 'Fifth'], ['octave', 'Octave']), 'root'),
      knob('octave', 'OCT', -2, 2, 0, { int: true }),
      knob('detune', 'DETUNE', 0, 30, 8, { unit: 'ct' }),
      knob('cutoff', 'CUTOFF', 100, 6000, 900, { curve: 'exp', unit: 'Hz' }),
      knob('level', 'LEVEL', 0, 1, 0.5),
    ],
    description: 'Holds one note of the patch key with three slightly detuned oscillators and a filter. Follows the KEY setting. Not clocked.',
  },
  flanger: {
    type: 'flanger',
    label: 'Flanger',
    short: 'FLG',
    category: 'effect',
    color: '#8ecae6',
    width: 190,
    ports: [audioIn, audioOut],
    params: [
      knob('rate', 'RATE', 0.05, 3, 0.3, { curve: 'exp', unit: 'Hz' }),
      knob('depth', 'DEPTH', 0, 1, 0.5),
      knob('feedback', 'FDBK', 0, 0.95, 0.6),
      mix(0.5),
    ],
    description: 'Flanger with LFO-modulated comb filter and feedback.',
  },
};

export const SOURCE_TYPES: ModuleType[] = ['clock', 'drums', 'bass', 'lead', 'pad', 'sequencer', 'lfo', 'noise', 'osc', 'drone'];
export const EFFECT_TYPES: ModuleType[] = ['reverb', 'delay', 'chorus', 'flanger', 'distortion', 'lowpass', 'highpass', 'compressor', 'bitcrusher', 'fold', 'eq', 'duck', 'tremolo', 'ringmod', 'transient'];

export function defaultParams(type: ModuleType): Record<string, ParamValue> {
  const out: Record<string, ParamValue> = {};
  for (const p of SPECS[type].params) out[p.id] = p.def;
  return out;
}

export function portDef(type: ModuleType, portId: string, dir: 'in' | 'out'): PortDef | undefined {
  return SPECS[type].ports.find((p) => p.id === portId && p.dir === dir);
}

/** Geometry shared by UI (drawing) and nothing else; kept here so it's deterministic. */
export const PORT_TOP = 46;
export const PORT_GAP = 26;

export function portOffset(type: ModuleType, portId: string, dir: 'in' | 'out'): { x: number; y: number } {
  const list = SPECS[type].ports.filter((p) => p.dir === dir);
  const i = Math.max(0, list.findIndex((p) => p.id === portId));
  return { x: dir === 'in' ? 0 : SPECS[type].width, y: PORT_TOP + i * PORT_GAP };
}
