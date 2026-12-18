// In-process EngineClient over the Web Audio AudioEngine. It never serializes: patches go to the engine by
// reference (module reconciliation and drum variation depend on object identity). The AudioEngine, and with it
// the AudioContext, is constructed lazily on first use, never at module load.
import type { ActivityEvent, EngineClient } from '../engine-client/EngineClient';
import type {
  EngineCommand,
  EngineEvent,
  EngineInfo,
  EnginePatch,
  EngineStats,
  ExportResult,
  ExportSpec,
  MasterTelemetry,
  ReplyMap,
  TelemetryConfig,
  TransportState,
} from '../engine-client/protocol';
import { PROTOCOL_VERSION } from '../engine-client/protocol';
import { SPECS } from '../core/moduleSpecs';
import type { ModuleType } from '../core/types';
import { AudioEngine } from './Engine';
import { MODULAR_NATIVE_ONLY } from './registry';
import { parseWavHeader } from './wav';

type Listener = (e: never) => void;

const IDLE_TRANSPORT: TransportState = { playing: false, step: 0, bar: 0, songBar: null, startTime: 0, nextBarTime: 0 };
const IDLE_MASTER: MasterTelemetry = { rms: 0, peak: 0, reductionDb: 0, centroidHz: 0 };
const IDLE_STATS: EngineStats = {
  state: 'suspended',
  playing: false,
  sampleRate: 0,
  latencyMs: 0,
  loadMs: 0,
  lateSteps: 0,
  voices: 0,
  step: 0,
  reduction: 0,
  horizonMs: 0,
};

let exportCounter = 0;

export class WebAudioEngineClient implements EngineClient {
  readonly kind = 'webaudio' as const;
  private eng?: AudioEngine;
  private infoValue: EngineInfo | null = null;
  private readyPromise?: Promise<EngineInfo>;
  private listeners = new Map<string, Set<Listener>>();
  private activityListeners = new Set<(e: ActivityEvent) => void>();
  private level = 1;
  private lookahead?: number;
  private disposed = false;

  /** The underlying engine (constructed on first access). Escape hatch for the self-test and legacy callers. */
  get engine(): AudioEngine {
    return this.ensure();
  }

  private ensure(): AudioEngine {
    if (this.eng) return this.eng;
    const eng = new AudioEngine();
    this.eng = eng;
    eng.activityTap = (e) => {
      for (const fn of this.activityListeners) fn(e);
    };
    if (this.level !== 1) eng.setOutputLevel(this.level);
    if (this.lookahead !== undefined) eng.setLookahead(this.lookahead);
    this.readyPromise = eng.ready.then(() => {
      const info: EngineInfo = {
        protocol: PROTOCOL_VERSION,
        kind: 'webaudio',
        version: '1',
        sampleRate: eng.ctx.sampleRate,
        supportedModules: (Object.keys(SPECS) as ModuleType[]).filter((t) => !MODULAR_NATIVE_ONLY.includes(t)),
        capabilities: { plugins: false, offlineExport: false, lookahead: true },
      };
      this.infoValue = info;
      this.emit({ type: 'ready', info });
      return info;
    });
    return eng;
  }

  get ready(): Promise<EngineInfo> {
    this.ensure();
    return this.readyPromise!;
  }

  info(): EngineInfo | null {
    return this.infoValue;
  }

  setPatch(p: EnginePatch): void {
    this.ensure().applyPatch(p);
  }

  async play(_resume = false): Promise<void> { // the Web Audio engine always starts from the top
    await this.ensure().play();
  }

  stop(): void {
    this.eng?.stop();
  }

  setOutputLevel(v: number): void {
    if (!Number.isFinite(v)) return;
    this.level = Math.max(0, Math.min(1, v));
    this.eng?.setOutputLevel(this.level);
  }

  setLookahead(s: number): void {
    this.lookahead = s;
    this.eng?.setLookahead(s);
  }

  setTelemetry(_c: Partial<TelemetryConfig>): void {
    // Pull-based engine: consumers read what they need each frame.
  }

  async exportAudio(spec: ExportSpec, onProgress?: (f: number) => void): Promise<ExportResult> {
    const eng = this.ensure();
    const exportId = `webaudio-${++exportCounter}`;
    const progress = (f: number) => {
      onProgress?.(f);
      this.emit({ type: 'exportProgress', exportId, fraction: f });
    };
    const wav = spec.kind === 'song' ? await eng.exportSong(progress) : await eng.exportWav(spec.bars, progress);
    const h = parseWavHeader(wav);
    return { exportId, sampleRate: h.sampleRate, channels: h.channels, frames: h.frames, data: { kind: 'memory', wav } };
  }

  cancelExport(): void {
    if (this.infoValue) this.eng?.cancelExport();
  }

  async request<T extends EngineCommand['type']>(cmd: Extract<EngineCommand, { type: T }>): Promise<ReplyMap[T]> {
    const c = cmd as EngineCommand;
    switch (c.type) {
      case 'hello':
        return (await this.ready) as ReplyMap[T];
      case 'getStats':
        return this.stats() as ReplyMap[T];
      default:
        throw new Error(`unsupported: ${c.type} is not available in the Web Audio engine`);
    }
  }

  playing(): boolean {
    return this.eng?.playing ?? false;
  }

  transport(): TransportState {
    return this.eng ? this.eng.transportState() : IDLE_TRANSPORT;
  }

  now(): number {
    return this.eng?.ctx.currentTime ?? 0;
  }

  drainActivity(): ActivityEvent[] {
    return this.eng ? this.eng.drainActivity() : [];
  }

  moduleMeter(id: string): number | undefined {
    return this.eng?.moduleMeter(id);
  }

  master(): MasterTelemetry {
    return this.eng ? this.eng.masterTelemetry() : IDLE_MASTER;
  }

  stats(): EngineStats {
    return this.eng ? this.eng.stats() : IDLE_STATS;
  }

  on<K extends EngineEvent['type']>(type: K, fn: (e: Extract<EngineEvent, { type: K }>) => void): () => void {
    let set = this.listeners.get(type);
    if (!set) this.listeners.set(type, (set = new Set()));
    set.add(fn as Listener);
    return () => set!.delete(fn as Listener);
  }

  onActivityEmitted(fn: (e: ActivityEvent) => void): () => void {
    this.activityListeners.add(fn);
    return () => this.activityListeners.delete(fn);
  }

  dispose(): void {
    if (this.disposed) return;
    this.disposed = true;
    this.listeners.clear();
    this.activityListeners.clear();
    if (this.eng) {
      this.eng.stop();
      this.eng.activityTap = undefined;
      void this.eng.ctx.close().catch(() => {});
    }
  }

  private emit(e: EngineEvent): void {
    for (const fn of this.listeners.get(e.type) ?? []) (fn as (e: EngineEvent) => void)(e);
  }
}
