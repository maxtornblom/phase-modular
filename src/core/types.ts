// Serializable patch model shared by UI and engine.

export type SignalType = 'audio' | 'note' | 'mod' | 'clock';

export interface PortDef {
  id: string;
  label: string;
  type: SignalType;
  dir: 'in' | 'out';
}

export type ParamValue = number | string | boolean;

export interface ParamDef {
  id: string;
  label: string;
  kind: 'knob' | 'select' | 'toggle';
  def: ParamValue;
  min?: number;
  max?: number;
  curve?: 'lin' | 'exp';
  unit?: string;
  options?: { value: string; label: string }[];
  /** integer knob */
  int?: boolean;
}

export type ModuleType =
  | 'output'
  | 'clock'
  | 'drums'
  | 'bass'
  | 'lead'
  | 'pad'
  | 'sequencer'
  | 'lfo'
  | 'reverb'
  | 'delay'
  | 'distortion'
  | 'lowpass'
  | 'highpass'
  | 'compressor'
  | 'bitcrusher'
  | 'chorus'
  | 'flanger';

/** One step of a melodic pattern. Degrees are relative to the current chord root. */
export interface Step {
  /** importance 0..1 (0 = never plays). Combined with density at runtime. */
  w: number;
  deg: number;
  oct: number;
  /** length in steps */
  len: number;
  acc: boolean;
  slide: boolean;
}

export interface NotePattern {
  kind: 'notes';
  length: number;
  steps: Step[];
}

export const DRUM_LANES = ['kick', 'snare', 'clap', 'chh', 'ohh', 'perc'] as const;
export type DrumLane = (typeof DRUM_LANES)[number];

export interface DrumLanePattern {
  /** importance per step 0..1 */
  w: number[];
  /** velocity per step 0..1 */
  v: number[];
}

export interface DrumPattern {
  kind: 'drums';
  length: number;
  lanes: Record<DrumLane, DrumLanePattern>;
}

export type Pattern = NotePattern | DrumPattern;

export interface ModuleState {
  id: string;
  type: ModuleType;
  x: number;
  y: number;
  params: Record<string, ParamValue>;
  pattern?: Pattern;
  locked: boolean;
}

export interface PortRef {
  module: string;
  port: string;
}

export interface Cable {
  id: string;
  from: PortRef;
  to: PortRef;
}

export interface Harmony {
  /** chord roots as scale degrees */
  progression: number[];
  barsPerChord: number;
  locked: boolean;
}

export interface MasterState {
  volume: number;
  lowcut: number;
  highcut: number;
  drive: number;
  glue: number;
}

export interface ViewState {
  x: number;
  y: number;
  zoom: number;
}

export interface SongPart {
  id: string;
  name: string;
  /** whole bars, 1..128 */
  bars: number;
  /** module ids silenced in this part; any module not listed plays */
  muted: string[];
}

/** A stretch of bars where one track plays (Arrange lane clip). */
export interface Clip {
  start: number;
  len: number;
}

export interface Song {
  /** true: play the arrangement; false: loop the rack with every module playing */
  enabled: boolean;
  /** Sections the engine plays: derived from `lanes` whenever lanes are edited. */
  parts: SongPart[];
  /** Arrange lanes (track id -> clips). Absent on old files: derived from the sections' mutes. */
  lanes?: Record<string, Clip[]>;
}

export interface Patch {
  version: 1;
  song: Song;
  bpm: number;
  swing: number;
  groove: number;
  key: number;
  scale: string;
  genre: string;
  harmony: Harmony;
  master: MasterState;
  modules: ModuleState[];
  cables: Cable[];
  view: ViewState;
}

export interface NoteEvent {
  time: number;
  midi: number;
  vel: number;
  /** duration in seconds */
  dur: number;
  slide?: boolean;
  accent?: boolean;
}
