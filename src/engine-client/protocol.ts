// Engine wire protocol: JSON-serializable messages shared by every engine (Web Audio, native JUCE).
import { textSounds } from '../core/speech';
import type { Cable, MasterState, ModuleType, ParamValue, Patch, Pattern, SongPart } from '../core/types';
import { loopSong } from '../core/arrangement';
import { automationValueAt } from '../core/automation';
import { silentCables, voicesOf } from '../core/audible';
import { insertStrips, turnNodes, type StripOptions } from '../core/channels';
import { desks } from '../core/parts';
import { VARIANT_TYPES, buildScenes, fadeGain, partWithScenes, type EnginePartScenes, type EngineScene } from './scenes';

export const PROTOCOL_VERSION = 1 as const;
/** JS→native event name; payload is a JSON string of CommandEnvelope */
export const BRIDGE_CMD_EVENT = 'phase:cmd';
/** native→JS event name; payload is a JSON string of EngineEvent */
export const BRIDGE_EVT_EVENT = 'phase:evt';

export type EngineKind = 'webaudio' | 'native';

/** One automated knob: `step` is in 16ths from the start of the song as played (after loop cutting); `hold`: stay at `v` until the next point. */
export interface EngineAutomation {
  module: string;
  param: string;
  points: { step: number; v: number; hold: boolean }[];
}

export interface EngineModuleState {
  id: string;
  /** `strip`: a channel strip of the mixer (core/channels.ts), no module of the rack */
  type: ModuleType | 'strip';
  params: Record<string, ParamValue>;
  pattern?: Pattern;
}

export interface EnginePatch {
  version: 1;
  bpm: number;
  swing: number;
  groove: number;
  key: number;
  scale: string;
  harmony: { progression: number[]; barsPerChord: number };
  master: MasterState;
  song: { enabled: boolean; parts: (Omit<SongPart, 'variants' | 'glides' | 'fades'> & Partial<EnginePartScenes>)[]; automation?: EngineAutomation[] };
  /** Variation scenes (index + 1): only the modules that differ from `modules` */
  scenes?: EngineScene[];
  modules: EngineModuleState[];
  cables: Cable[];
}

/** Engine-relevant projection (drops view, genre, x/y, locked). Patch is structurally assignable to EnginePatch. */
/**
 * The master chain is routed in the patch by MASTER IN -> effects -> MASTER OUT. The engines only know Output modules,
 * so MASTER IN dissolves: whatever was cabled into the track rack's Output feeds MASTER IN's targets directly (an
 * effect's `in` sums its sources), and MASTER OUT becomes the one Output. Without a chain the patch is unchanged.
 */
export function resolveMasterChain(p: Patch): { modules: Patch['modules']; cables: Cable[] } {
  const mIn = p.modules.filter((m) => m.type === 'masterin').map((m) => m.id);
  if (!mIn.length) return { modules: p.modules, cables: p.cables };
  const feeds = new Set(mIn);
  const outs = new Set(p.modules.filter((m) => m.type === 'output').map((m) => m.id));
  const sources = p.cables.filter((c) => outs.has(c.to.module));
  // MASTER OUT takes over the Output's id so the engine's output node is the same one with or without a chain
  const outId = p.modules.find((m) => m.type === 'output')?.id;
  const mOut = new Set(p.modules.filter((m) => m.type === 'masterout').map((m) => m.id));
  const rename = (r: Cable['to']) => (outId && mOut.has(r.module) ? { ...r, module: outId } : r);
  const cables: Cable[] = p.cables
    .filter((c) => !outs.has(c.to.module) && !feeds.has(c.from.module) && !feeds.has(c.to.module))
    .map((c) => ({ ...c, to: rename(c.to) }));
  for (const t of p.cables.filter((c) => feeds.has(c.from.module)))
    for (const s of sources) cables.push({ id: `${s.id}>${t.id}`, from: s.from, to: rename(t.to) });
  return {
    modules: p.modules
      .filter((m) => !outs.has(m.id) && !feeds.has(m.id))
      .map((m) => (m.type === 'masterout' ? { ...m, type: 'output' as const, ...(outId ? { id: outId } : {}) } : m)),
    cables,
  };
}

/** The sections in which a part rests, or fades, as automation of its mixer's MASTER (the engine only silences the Bass and Lead modules
 *  themselves). `drawn`: a lane the user drew for that knob, heard in between. Undefined when there is nothing to do. */
function sectionLane(p: Patch, desk: string, tracks: string[], drawn?: EngineAutomation): EngineAutomation | undefined {
  const { parts } = p.song;
  const level = Number(p.modules.find((m) => m.id === desk)?.params.master ?? 0.8);
  const rests = (x: SongPart) => tracks.every((id) => x.muted.includes(id));
  const fadeOf = (x: SongPart) => (tracks.length === 1 ? x.fades?.[tracks[0]] : undefined);
  if (!parts.some((x) => rests(x) || fadeOf(x))) return undefined;
  const lane = drawn && { points: drawn.points.map((q) => ({ bar: q.step / 16, v: q.v, ...(q.hold ? { hold: true as const } : {}) })) };
  const base = (step: number) => (lane ? automationValueAt(lane, step) : null) ?? level;
  const points: EngineAutomation['points'] = [];
  let at = 0;
  parts.forEach((x, i) => {
    const end = at + x.bars * 16;
    const fade = fadeOf(x);
    const from = i > 0 && rests(parts[i - 1]) ? Math.max(0, at - 0.25) : at; // open a moment early, for the first note
    if (rests(x)) points.push({ step: at, v: 0, hold: true });
    else if (fade) {
      const total = Math.max(1, fade.total) * 16;
      for (let s = at; s <= end; s += 4) points.push({ step: Math.min(s, end - 0.25), v: base(s) * fadeGain(fade.dir, fade.curve, Math.min(1, (fade.offset * 16 + s - at) / total)), hold: false });
    } else {
      points.push({ step: from, v: base(at), hold: !drawn });
      if (drawn) {
        points.push(...drawn.points.filter((q) => q.step > at && q.step < end - 0.25));
        points.push({ step: end - 0.25, v: base(end - 0.25), hold: true });
      }
    }
    at = end;
  });
  return { module: desk, param: 'master', points };
}

/** Which modules the mixer silences: a part that is off, in a rack that is off, or left out of a solo. */
export function silencedBy(p: Pick<Patch, 'modules' | 'cables' | 'mixer'>): (m: { id: string; type: string }) => boolean {
  const off = new Set(p.mixer?.off);
  const solo = new Set(p.mixer?.solo);
  // (a soloed Euclid rhythm may open a gate a Bass runs through: that is its sound)
  for (const m of p.modules) if (solo.has(m.id)) for (const id of voicesOf(p, m)) solo.add(id);
  const rackOf = new Map(p.modules.map((m) => [m.id, `rack:${m.rack ?? 'main'}`]));
  return (m) => {
    if (!(VARIANT_TYPES as readonly string[]).includes(m.type)) return false;
    const r = rackOf.get(m.id) ?? 'rack:main';
    return off.has(m.id) || off.has(r) || (solo.size > 0 && !solo.has(m.id) && !solo.has(r));
  };
}

/** `held`: ids of automation lanes the user is dragging a knob of right now; they are left out so the engine does not fight the hand.
 *  `strips`: meters and glides for live playback (core/channels.ts); without it a neutral mixer adds nothing. */
export function toEnginePatch(whole: Patch, held?: ReadonlySet<string>, strips?: StripOptions): EnginePatch {
  const p = whole.song.loop ? { ...whole, song: loopSong(whole.song) } : whole;
  const built = buildScenes(p);
  // Mixer off / solo: silenced tracks get level 0 on the way to the engine (their stored knobs stay untouched), and what has no level of
  // its own, such as the voices of a kit or a noise, is unplugged (core/audible.ts).
  const cut = silentCables(p);
  const mix = insertStrips(p, cut, strips);
  const chain = resolveMasterChain({ ...p, cables: mix.cables });
  const silenced = silencedBy(p);
  const quiet = <M extends EngineModuleState>(m: M): M => (silenced(m) ? { ...m, params: { ...m.params, level: 0 } } : m);
  // the mixer of a part (core/parts.ts) is silent when all that play into it are
  const owners = desks(p);
  const byId = new Map(p.modules.map((m) => [m.id, m]));
  // Robot Talk: what is typed into it goes to the engine as speech sounds
  const voiced = <M extends EngineModuleState>(m: M): M => (m.type === 'robottalk' && typeof m.params.text === 'string' && m.params.text ? { ...m, params: { ...m.params, sounds: textSounds(m.params.text) } } : m);
  const hush = <M extends EngineModuleState>(m: M): M => voiced(owners.get(m.id)?.every((id) => silenced(byId.get(id)!)) ? { ...m, params: { ...m.params, master: 0 } } : quiet(m));
  const lanes: EngineAutomation[] = !p.song.enabled
    ? []
    : (p.song.automation ?? [])
        .filter((l) => l.points.length > 0 && !held?.has(l.id))
        .map((l) => ({ module: l.module, param: l.param, points: l.points.map((pt) => ({ step: pt.bar * 16, v: pt.v, hold: pt.hold === true })) }));
  const automation = turnNodes(p, lanes, mix.turned);
  if (p.song.enabled) for (const [desk, tracks] of owners) {
    if (tracks.every((id) => silenced(byId.get(id)!))) continue;
    const own = automation.findIndex((l) => l.module === desk && l.param === 'master');
    const lane = sectionLane(p, desk, tracks, own >= 0 ? automation[own] : undefined);
    if (lane) own >= 0 ? (automation[own] = lane) : automation.push(lane);
  }
  return {
    version: 1,
    bpm: p.bpm,
    swing: p.swing,
    groove: p.groove,
    key: p.key,
    scale: p.scale,
    harmony: { progression: p.harmony.progression, barsPerChord: p.harmony.barsPerChord },
    master: p.master,
    song: { enabled: p.song.enabled, parts: p.song.parts.map((part) => partWithScenes(part, built.parts.get(part.id))), ...(automation.length ? { automation } : {}) },
    ...(built.scenes.length ? { scenes: built.scenes.map((sc) => ({ modules: sc.modules.map(hush) })) } : {}),
    cables: chain.cables,
    modules: [...chain.modules.map((m): EngineModuleState => hush({ id: m.id, type: m.type, params: m.params, ...(m.pattern ? { pattern: m.pattern } : {}) })), ...mix.nodes],
  };
}

export type ExportSpec = { kind: 'bars'; bars: number } | { kind: 'song' };
export interface TelemetryConfig {
  rateHz: number;
  activity: boolean;
  meters: boolean;
  scope: boolean;
  spectrum: boolean;
}
export type FileFilter = { name: string; extensions: string[] };

export type EngineCommand =
  | { type: 'hello'; protocol: number; client: string }
  | { type: 'setPatch'; rev: number; patch: EnginePatch }
  /** resume: continue from where the last stop left off (native); the Web Audio engine always starts from the top */
  | { type: 'play'; resume?: boolean }
  | { type: 'stop' }
  /** 0..1, monitor only (not in exports) */
  | { type: 'setOutputLevel'; value: number }
  /** native: accepted and ignored */
  | { type: 'setLookahead'; seconds: number }
  | { type: 'setTelemetry'; config: Partial<TelemetryConfig> }
  | { type: 'getStats' }
  /** reply arrives when the export has finished */
  | { type: 'exportStart'; exportId: string; spec: ExportSpec }
  | { type: 'exportCancel'; exportId: string }
  | { type: 'plugin.scan'; paths?: string[] }
  | { type: 'plugin.list' }
  | { type: 'plugin.load'; pluginId: string }
  | { type: 'plugin.unload' }
  | { type: 'plugin.openEditor' }
  | { type: 'plugin.route'; sourceModuleId: string | null }
  | { type: 'host.readExport'; path: string }
  | { type: 'host.saveFile'; name: string; filters: FileFilter[]; text?: string; fromPath?: string; dataBase64?: string }
  | { type: 'host.openFile'; filters: FileFilter[] }
  | { type: 'host.audioSettings' }
  | { type: 'audio.get' }
  | { type: 'audio.set'; driver?: string; device?: string; sampleRate?: number; bufferSize?: number }
  | { type: 'host.selftestResult'; result: unknown };

export interface CommandEnvelope {
  id: number;
  cmd: EngineCommand;
}

export type AudioState = 'running' | 'suspended' | 'closed' | 'interrupted' | 'no-device';

export interface EngineInfo {
  protocol: number;
  kind: EngineKind;
  version: string;
  sampleRate: number;
  supportedModules: ModuleType[];
  capabilities: { plugins: boolean; offlineExport: boolean; lookahead: boolean };
}

export interface EngineStats {
  state: AudioState;
  playing: boolean;
  sampleRate: number;
  latencyMs: number;
  loadMs: number;
  lateSteps: number;
  voices: number;
  step: number;
  reduction: number;
  horizonMs: number;
  dspLoad?: number;
  xruns?: number;
}

export interface TransportState {
  playing: boolean;
  step: number;
  bar: number;
  songBar: number | null;
  startTime: number;
  nextBarTime: number;
}

export type ActivityTuple = [id: string, time: number, value: number];

export interface MasterTelemetry {
  rms: number;
  peak: number;
  reductionDb: number;
  centroidHz: number;
  /** 128 ints -127..127 */
  scope?: number[];
  /** 64 log bands 30 Hz..16 kHz, ints 0..255 */
  spectrum?: number[];
}

export interface EngineFrame {
  now: number;
  transport: TransportState;
  activity: ActivityTuple[];
  meters: Record<string, number>;
  master: MasterTelemetry;
  droppedActivity: number;
}

/** unsupported: module ids the engine renders as bypass/silent */
export interface PatchAck {
  rev: number;
  unsupported: string[];
}

export interface PluginDescription {
  id: string;
  name: string;
  vendor: string;
  format: 'VST3';
  isInstrument: boolean;
  path: string;
}

export type WireExportResult = {
  exportId: string;
  sampleRate: number;
  channels: number;
  frames: number;
  data: { kind: 'file'; path: string };
};
/** 'memory' is in-process only and never crosses the wire */
export type ExportResult = WireExportResult | (Omit<WireExportResult, 'data'> & { data: { kind: 'memory'; wav: ArrayBuffer } });

export type EngineEvent =
  | { type: 'ready'; info: EngineInfo }
  | { type: 'reply'; id: number; ok: true; result?: unknown }
  | { type: 'reply'; id: number; ok: false; error: string }
  | { type: 'frame'; frame: EngineFrame }
  /** 2–5 Hz */
  | { type: 'stats'; stats: EngineStats }
  | { type: 'patchAck'; ack: PatchAck }
  | { type: 'exportProgress'; exportId: string; fraction: number }
  | { type: 'log'; level: 'info' | 'warn' | 'error'; message: string };

/** Output device choice and what the system offers (native engine). `error` is set when a change was refused. */
export interface AudioDevices {
  types: { driver: string; devices: string[] }[];
  driver: string;
  device?: string;
  sampleRate?: number;
  bufferSize?: number;
  sampleRates?: number[];
  bufferSizes?: number[];
  latencyMs?: number;
  error?: string;
}

export interface ReplyMap {
  hello: EngineInfo;
  getStats: EngineStats;
  exportStart: WireExportResult;
  'plugin.scan': PluginDescription[];
  'plugin.list': PluginDescription[];
  'plugin.load': PluginDescription;
  'host.saveFile': string | null;
  'host.readExport': string;
  'host.openFile': { path: string; text: string } | null;
  'audio.get': AudioDevices;
  'audio.set': AudioDevices;
  [k: string]: unknown;
}
