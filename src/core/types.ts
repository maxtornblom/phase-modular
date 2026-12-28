// Serializable patch model shared by UI and engine.

export type SignalType = 'audio' | 'note' | 'mod' | 'clock' | 'gate';

export interface PortDef {
  id: string;
  label: string;
  type: SignalType;
  dir: 'in' | 'out';
  /** secondary port (clock divisions, reset, CV/gate outs): skipped by the free-form generators */
  aux?: boolean;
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
  /** left out of freshly created modules (readers fall back to `def`), keeps older patches/presets byte-identical */
  omitDefault?: boolean;
  /** integer knob */
  int?: boolean;
}

export type ModuleType =
  | 'output'
  | 'masterin'
  | 'masterout'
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
  | 'flanger'
  | 'fold'
  | 'eq'
  | 'duck'
  | 'tremolo'
  | 'ringmod'
  | 'transient'
  | 'noise'
  | 'osc'
  | 'drone'
  | 'drumseq'
  | 'kick'
  | 'snare'
  | 'clap'
  | 'hat'
  | 'perc'
  | 'mixer'
  | 'mix8'
  | 'mix16'
  | 'stereomix'
  | 'oneknob'
  | 'robottalk'
  | 'acid'
  | 'width'
  | 'hardkick'
  | 'deepkick'
  | 'asnare'
  | 'aclap'
  | 'metal'
  | 'fmdrum'
  | 'vco'
  | 'vca'
  | 'adsr'
  | 'euclid'
  | 'random'
  | 'acidseq'
  | 'chordarp'
  | 'chanceseq'
  | 'perc4'
  | 'resonator'
  | 'fracture'
  | 'rawvcf'
  | 'lpg'
  | 'multifold'
  | 'carve'
  | 'dualfilter'
  | 'morphfilter'
  | 'morphxy'
  | 'sieve'
  | 'xmod'
  | 'stepseq'
  | 'seq16'
  | 'sliderseq'
  | 'metroseq'
  | 'quantizer'
  | 'coin'
  | 'twindrum'
  | 'randmem'
  | 'harmony'
  | 'multiseq'
  | 'swarm'
  | 'waveshelf'
  | 'choir'
  | 'weather'
  | 'hertz'
  | 'ceiling'
  | 'fourheads'
  | 'graincloud'
  | 'risefall'
  | 'roamer'
  | 'funnel'
  | 'gaterule'
  | 'fourhills'
  | 'stagepath'
  | 'gargle'
  | 'foldpair'
  | 'voiceprint'
  | 'stairwell'
  | 'frost'
  | 'bigair'
  | 'howl'
  | 'chimebox'
  | 'pitchdust'
  | 'warmwash'
  | 'roundtape'
  | 'threemoons'
  | 'binder'
  | 'cloudlab'
  | 'stumble'
  | 'sendsteps';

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
  /** MULTISEQ: continues the previous note, no new gate */
  tie?: boolean;
  /** MULTISEQ: ratchet, hits in the step (1..4) */
  rat?: number;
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

/** How a section's version of a part is made from the part itself (generate/develop.ts). */
export interface Development {
  how: 'lift' | 'strip' | 'answer' | 'fill';
  seed: number;
}

/** A stored alternative state of one module, played by Arrange clips: full params and pattern, or (`from`) the module's
 *  own knobs with its pattern developed; `params` then holds only what differs. */
export interface Variant {
  id: string;
  name: string;
  from?: Development;
  params: Record<string, ParamValue>;
  pattern?: Pattern;
}

export interface ModuleState {
  id: string;
  type: ModuleType;
  x: number;
  y: number;
  params: Record<string, ParamValue>;
  pattern?: Pattern;
  locked: boolean;
  /** Which rack the module lives in: absent = the first rack, 'master' = the master chain, else a Patch.racks id */
  rack?: string;
  /** Alternative states (drums, bass, lead, pad) that Arrange clips can play instead of the module's own */
  variants?: Variant[];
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
  /** track id -> variant id for tracks whose clip plays a variant here (compiled from the lanes) */
  variants?: Record<string, string>;
  /** track id -> a glide this section lies in: from variant (null = the rack's own state), `offset` bars into a glide of `total` bars */
  glides?: Record<string, { from: string | null; offset: number; total: number }>;
  /** track id -> a fade of the track's level this section lies in: in or out, `offset` bars into a fade of `total` bars */
  fades?: Record<string, { dir: 'in' | 'out'; offset: number; total: number; curve: FadeCurve }>;
}

/** Shape of a fade: straight, slow start (quiet for longer) or fast start (loud quickly). */
export type FadeCurve = 'linear' | 'slow' | 'fast';

/** A stretch of bars where one track plays (Arrange lane clip). */
export interface Clip {
  start: number;
  len: number;
  /** Variant of the track's module this clip plays; absent = the module as it is in the rack */
  variant?: string;
  /** Bars from the clip start over which the knobs glide from the previous clip's state into this one */
  glide?: number;
  /** Whole bars over which the clip's level fades in from silence at its start / out to silence at its end */
  fadeIn?: number;
  fadeOut?: number;
  fadeCurve?: FadeCurve;
  /** "#rrggbb": a colour of its own in Arrange; absent = the colour of its track */
  color?: string;
}

/** One automation point: `bar` is a float in song bars from the start (the UI snaps to 1/16), `v` in param units; `hold`: stay at `v` until the next point instead of ramping. */
export interface AutoPoint {
  bar: number;
  v: number;
  hold?: true;
}

/** Automation of one knob over the song's timeline. At most one lane per (module, param). */
export interface AutoLane {
  id: string;
  module: string;
  param: string;
  points: AutoPoint[];
  collapsed?: true;
}

/** A named section of the arrangement, from `start` (bars) to the next marker or the end of the song. */
export interface SongMarker {
  id: string;
  name: string;
  start: number;
  color?: string;
}

/** One channel strip of the mixer. Neutral: gain 1, lowcut 20, midfreq 1000, all else 0. */
export interface ChannelState {
  /** 0..2 */
  gain: number;
  /** -1..1 */
  pan: number;
  /** 20 (off)..500 Hz */
  lowcut: number;
  /** -12..12 dB */
  low: number;
  mid: number;
  high: number;
  /** 100..8000 Hz */
  midfreq: number;
  /** 0..1: one-knob compressor */
  comp: number;
  /** 0..1: sends */
  reverb: number;
  delay: number;
}

/** The shared effects of the sends. */
export interface MixerFx {
  revSize: number;
  revDamp: number;
  revPre: number;
  revLevel: number;
  dlyTime: string;
  dlyFeedback: number;
  dlyTone: number;
  dlyLevel: number;
}

export interface Song {
  /** true: play the arrangement; false: loop the rack with every module playing */
  enabled: boolean;
  /** made by Randomize (the next Randomize may replace it); a hand edit of the sections clears it */
  auto?: boolean;
  /** Sections the engine plays: derived from `lanes` whenever lanes are edited. */
  parts: SongPart[];
  /** Arrange lanes (track id -> clips). Absent on old files: derived from the sections' mutes. */
  lanes?: Record<string, Clip[]>;
  /** Named sections; absent: derived from `parts` */
  markers?: SongMarker[];
  /** Loop region (bars from the start of the song): when set, the song plays only this stretch, over and over */
  loop?: { start: number; len: number };
  /** Knob automation lanes (absent when there are none). Survives section edits. */
  automation?: AutoLane[];
}

/** An extra rack (tab). The first rack is implicit; its modules carry no `rack`. */
export interface Rack {
  id: string;
  name: string;
}

/** A note pinned on a rack's canvas (comment). `rack` absent = the first rack. */
export interface RackNote {
  id: string;
  x: number;
  y: number;
  text: string;
  rack?: string;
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
  /** Extra racks beside the first: each its own Output and clock, all on the one transport */
  racks?: Rack[];
  /** The first rack's own name (absent = "Rack 1") */
  firstRack?: string;
  /** The user's own order of the parts in Arrange and the Mixer, by id (absent = the usual one, core/trackOrder.ts) */
  trackOrder?: string[];
  /** Notes pinned on the rack canvases */
  notes?: RackNote[];
  view: ViewState;
  /** Mixer switches: tracks (and racks, as `rack:<id>`, `rack:main` for the first) turned off, and soloed ones (when any, only those play). Not part of the sound itself. */
  mixer?: { off: string[]; solo: string[]; /** channel strips by track id, `rest` or `rack:<id>`: only what is not neutral (core/channels.ts) */ channels?: Record<string, Partial<ChannelState>>; /** the shared reverb and delay of the sends */ fx?: Partial<MixerFx> };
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
