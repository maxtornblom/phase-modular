// The only engine API the UI and state code may use. Implemented by WebAudioEngineClient and NativeEngineClient.
import type {
  EngineCommand,
  EngineEvent,
  EngineInfo,
  EngineKind,
  EnginePatch,
  EngineStats,
  ExportResult,
  ExportSpec,
  MasterTelemetry,
  ReplyMap,
  TelemetryConfig,
  TransportState,
} from './protocol';

export interface ActivityEvent {
  id: string;
  time: number;
  value: number;
}

export interface EngineClient {
  readonly kind: EngineKind;
  readonly ready: Promise<EngineInfo>;
  info(): EngineInfo | null;

  setPatch(p: EnginePatch): void;
  play(resume?: boolean): Promise<void>;
  stop(): void;
  setOutputLevel(v: number): void;
  setLookahead(s: number): void;
  setTelemetry(c: Partial<TelemetryConfig>): void;
  exportAudio(spec: ExportSpec, onProgress?: (f: number) => void): Promise<ExportResult>;
  cancelExport(): void;
  request<T extends EngineCommand['type']>(cmd: Extract<EngineCommand, { type: T }>): Promise<ReplyMap[T]>;

  // pull accessors (cheap, for rAF loops)
  playing(): boolean;
  transport(): TransportState;
  now(): number;
  /** activity events whose time has come (time <= now()) */
  drainActivity(): ActivityEvent[];
  moduleMeter(id: string): number | undefined;
  master(): MasterTelemetry;
  stats(): EngineStats;

  on<K extends EngineEvent['type']>(type: K, fn: (e: Extract<EngineEvent, { type: K }>) => void): () => void;
  /** every activity event at emission time (replaces AudioEngine.activityTap for the selftest) */
  onActivityEmitted(fn: (e: ActivityEvent) => void): () => void;
  dispose(): void;
}
