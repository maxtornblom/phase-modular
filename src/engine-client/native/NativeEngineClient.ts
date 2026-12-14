// EngineClient over the JUCE web-view bridge: JSON command envelopes out, engine events in (see ../protocol.ts).
import type { ActivityEvent, EngineClient } from '../EngineClient';
import { PROTOCOL_VERSION, toEnginePatch } from '../protocol';
import type {
  EngineCommand,
  EngineEvent,
  EngineFrame,
  EngineInfo,
  EnginePatch,
  EngineStats,
  ExportResult,
  ExportSpec,
  MasterTelemetry,
  ReplyMap,
  TelemetryConfig,
  TransportState,
} from '../protocol';
import { send, subscribe } from './juceBridge';

const REQUEST_TIMEOUT_MS = 10_000;
const MAX_EXTRAPOLATION_S = 0.1;

const IDLE_TRANSPORT: TransportState = { playing: false, step: 0, bar: 0, songBar: null, startTime: 0, nextBarTime: 0 };
const IDLE_MASTER: MasterTelemetry = { rms: 0, peak: 0, reductionDb: 0, centroidHz: 0 };
const IDLE_STATS: EngineStats = {
  state: 'suspended', playing: false, sampleRate: 0, latencyMs: 0, loadMs: 0, lateSteps: 0, voices: 0, step: 0, reduction: 0, horizonMs: 0,
};

type Listener = (e: never) => void;
interface Pending {
  resolve(v: unknown): void;
  reject(e: Error): void;
  timer?: ReturnType<typeof setTimeout>;
}

const clock = (): number => (typeof performance !== 'undefined' ? performance.now() : Date.now());
let exportCounter = 0;
let shared: NativeEngineClient | null = null;

/** The live client, created on demand. The host bridge and createEngineClient() share one instance. */
export function getNativeClient(): NativeEngineClient {
  return shared ?? new NativeEngineClient();
}

export class NativeEngineClient implements EngineClient {
  readonly kind = 'native' as const;
  readonly ready!: Promise<EngineInfo>;
  private infoValue: EngineInfo | null = null;
  private resolveReady!: (i: EngineInfo) => void;
  private nextId = 1;
  private pending = new Map<number, Pending>();
  private listeners = new Map<string, Set<Listener>>();
  private activityListeners = new Set<(e: ActivityEvent) => void>();
  private unsubscribe!: () => void;
  private disposed = false;

  private rev = 0;
  private lastSent: string | null = null;
  private pendingPatch: EnginePatch | null = null;
  private flushScheduled = false;

  private frame: EngineFrame | null = null;
  private frameAt = 0;
  private statsValue: EngineStats = IDLE_STATS;
  private activity: ActivityEvent[] = [];
  private exportId: string | null = null;

  constructor() {
    if (shared) return shared; // one bridge connection per page
    shared = this;
    this.ready = new Promise<EngineInfo>((r) => (this.resolveReady = r));
    this.unsubscribe = subscribe((e) => this.onEvent(e));
    this.request({ type: 'hello', protocol: PROTOCOL_VERSION, client: 'phase-ui' }).then((info) => this.gotInfo(info), () => {});
  }

  info(): EngineInfo | null {
    return this.infoValue;
  }

  private gotInfo(info: EngineInfo): void {
    if (this.infoValue) return;
    this.infoValue = info;
    this.resolveReady(info);
    this.emit({ type: 'ready', info });
  }

  // ---- commands ----
  setPatch(p: EnginePatch): void {
    this.pendingPatch = p;
    if (this.flushScheduled) return;
    this.flushScheduled = true;
    const run = () => {
      if (!this.flushScheduled) return;
      this.flushScheduled = false;
      this.flushPatch();
    };
    if (typeof requestAnimationFrame === 'function') {
      requestAnimationFrame(run);
      setTimeout(run, 100); // rAF is throttled while the view is hidden
    } else queueMicrotask(run);
  }

  private flushPatch(): void {
    const p = this.pendingPatch;
    this.pendingPatch = null;
    if (!p || this.disposed) return;
    const patch = toEnginePatch(p as Parameters<typeof toEnginePatch>[0]);
    const json = JSON.stringify(patch);
    if (json === this.lastSent) return;
    this.lastSent = json;
    this.fire({ type: 'setPatch', rev: ++this.rev, patch });
  }

  private fire(cmd: EngineCommand): void {
    this.request(cmd).catch((err) => !this.disposed && console.warn(`[phase] ${cmd.type} failed:`, err instanceof Error ? err.message : err));
  }

  async play(resume = false): Promise<void> {
    this.flushPatch();
    await this.request(resume ? { type: 'play', resume: true } : { type: 'play' });
  }

  stop(): void {
    this.flushPatch();
    this.fire({ type: 'stop' });
    this.activity = []; // everything buffered is in the future relative to the stopped engine
  }

  setOutputLevel(v: number): void {
    this.fire({ type: 'setOutputLevel', value: v });
  }
  setLookahead(s: number): void {
    this.fire({ type: 'setLookahead', seconds: s });
  }
  setTelemetry(c: Partial<TelemetryConfig>): void {
    this.fire({ type: 'setTelemetry', config: c });
  }

  async exportAudio(spec: ExportSpec, onProgress?: (f: number) => void): Promise<ExportResult> {
    this.flushPatch();
    const exportId = `exp-${++exportCounter}`;
    this.exportId = exportId;
    const off = onProgress ? this.on('exportProgress', (e) => e.exportId === exportId && onProgress(e.fraction)) : () => {};
    try {
      return await this.request({ type: 'exportStart', exportId, spec });
    } finally {
      off();
      if (this.exportId === exportId) this.exportId = null;
    }
  }

  cancelExport(): void {
    if (this.exportId) this.fire({ type: 'exportCancel', exportId: this.exportId });
  }

  request<T extends EngineCommand['type']>(cmd: Extract<EngineCommand, { type: T }>): Promise<ReplyMap[T]> {
    if (this.disposed) return Promise.reject(new Error('engine client disposed'));
    const id = this.nextId++;
    return new Promise<ReplyMap[T]>((resolve, reject) => {
      const entry: Pending = { resolve: resolve as (v: unknown) => void, reject };
      if (cmd.type !== 'exportStart') {
        entry.timer = setTimeout(() => {
          this.pending.delete(id);
          reject(new Error(`engine request '${cmd.type}' timed out`));
        }, REQUEST_TIMEOUT_MS);
      }
      this.pending.set(id, entry);
      try {
        send({ id, cmd });
      } catch (err) {
        this.settle(id);
        reject(err as Error);
      }
    });
  }

  private settle(id: number): Pending | undefined {
    const p = this.pending.get(id);
    if (p) {
      this.pending.delete(id);
      if (p.timer) clearTimeout(p.timer);
    }
    return p;
  }

  // ---- events ----
  private warnedUnsupported = '';
  private warnedDropped = 0;

  private onEvent(e: EngineEvent): void {
    switch (e.type) {
      case 'ready':
        this.gotInfo(e.info);
        return;
      case 'reply': {
        const p = this.settle(e.id);
        if (!p) return;
        if (e.ok) p.resolve(e.result ?? null);
        else p.reject(new Error(e.error));
        return;
      }
      case 'frame': {
        this.frame = e.frame;
        this.frameAt = clock();
        for (const [id, time, value] of e.frame.activity) {
          const ev = { id, time, value };
          this.activity.push(ev);
          for (const fn of this.activityListeners) fn(ev);
        }
        break;
      }
      case 'stats':
        this.statsValue = e.stats;
        break;
      case 'patchAck': {
        const key = e.ack.unsupported.join(',');
        if (key !== this.warnedUnsupported) {
          this.warnedUnsupported = key;
          if (key) console.warn(`[native engine] modules not supported natively (bypassed/silent): ${key}`);
        }
        break;
      }
    }
    if (e.type === 'frame' && e.frame.droppedActivity > this.warnedDropped) {
      console.warn(`[native engine] ${e.frame.droppedActivity - this.warnedDropped} activity event(s) dropped (ring full)`);
      this.warnedDropped = e.frame.droppedActivity;
    }
    this.emit(e);
  }

  private emit(e: EngineEvent): void {
    for (const fn of this.listeners.get(e.type) ?? []) (fn as (e: EngineEvent) => void)(e);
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

  // ---- pull accessors ----
  playing(): boolean {
    return this.frame?.transport.playing ?? false;
  }
  transport(): TransportState {
    return this.frame?.transport ?? IDLE_TRANSPORT;
  }
  now(): number {
    if (!this.frame) return 0;
    return this.frame.now + Math.min(MAX_EXTRAPOLATION_S, Math.max(0, (clock() - this.frameAt) / 1000));
  }
  drainActivity(): ActivityEvent[] {
    if (!this.activity.length) return [];
    const now = this.now();
    const due: ActivityEvent[] = [];
    const rest: ActivityEvent[] = [];
    for (const a of this.activity) (a.time <= now ? due : rest).push(a);
    this.activity = rest;
    return due;
  }
  moduleMeter(id: string): number | undefined {
    return this.frame?.meters[id];
  }
  master(): MasterTelemetry {
    return this.frame?.master ?? IDLE_MASTER;
  }
  stats(): EngineStats {
    return this.statsValue;
  }

  dispose(): void {
    if (this.disposed) return;
    this.disposed = true;
    if (shared === this) shared = null;
    this.unsubscribe();
    for (const id of [...this.pending.keys()]) this.settle(id)?.reject(new Error('engine client disposed'));
    this.listeners.clear();
    this.activityListeners.clear();
  }
}
