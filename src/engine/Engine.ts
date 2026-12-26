// The audio engine. Owns the AudioContext, the transport and a live graph of modules that is
// reconciled against the patch on every change, so edits never interrupt playback.
import { cableKey, createEmptyPatch } from '../core/patch';
import { toEnginePatch } from '../engine-client/protocol';
import { portDef } from '../core/moduleSpecs';
import { cableIsValid, chordRootAt, gateTargetAt, songActive, songBarAt } from '../core/semantics';
import { partAtBar, SONG_ACTIVITY_ID, SONG_TRACK_TYPES, songTotalBars } from '../core/song';
import type { Cable, NoteEvent } from '../core/types';
import type { AudioState, EnginePatch, EngineStats, MasterTelemetry, TransportState } from '../engine-client/protocol';
import { MasterBus } from './MasterBus';
import { Recorder } from './Recorder';
import { createEngineModule } from './registry';
import { holdAt, makeNoise } from './synth/util';
import { Transport } from './Transport';
import { encodeWav } from './wav';
import type { EngineEnv, EngineModule, Tick } from './modules/base';
import clockSrc from './worklets/clock.js?raw';
import crusherSrc from './worklets/bitcrusher.js?raw';
import recorderSrc from './worklets/recorder.js?raw';

export interface ActivityEvent {
  id: string;
  time: number;
  value: number;
}

export type { EngineStats };

interface Route {
  module: string;
  port: string;
}

interface AudioLink {
  src: AudioNode;
  dst: AudioNode;
}

/** Per-track mute gate inserted after a track module's `out` (song mode mutes audio only). */
interface MuteGate {
  /** the module's own output node */
  inner: AudioNode;
  gate: GainNode;
  /** last scheduled target gain (0 or 1) */
  target: number;
}

/** Gate changes start this far before the bar line so humanized notes (up to ~7 ms early) are not clipped. */
const GATE_LEAD = 0.012;
const GATE_TC = 0.002;

const workletUrl = (src: string) => URL.createObjectURL(new Blob([src], { type: 'application/javascript' }));

export class AudioEngine {
  readonly ctx: AudioContext;
  master!: MasterBus;
  transport: Transport;
  private recorder!: Recorder;
  private patch: EnginePatch = toEnginePatch(createEmptyPatch());
  private modules = new Map<string, EngineModule>();
  private links = new Map<string, AudioLink>();
  private noteRoutes = new Map<string, Route[]>();
  private clockRoutes = new Map<string, Route[]>();
  private activityQueue: ActivityEvent[] = [];
  private voiceCount = 0;
  private noteDepth = 0;
  private heartbeat?: AudioWorkletNode;
  private env!: EngineEnv;
  private gates = new Map<string, MuteGate>();
  /** last master bar handed to onBar (-1 = none since start) */
  private lastBar = -1;
  /** master bar at which song part 1 bar 0 sounds */
  private songOrigin = 0;
  /** forces song mode on (used by exportSong) */
  private songOverride = false;
  private outputLevel = 1;
  private exporting = false;
  private exportCancelled = false;
  /** optional observer of every activity event (used by the self-test) */
  activityTap?: (e: ActivityEvent) => void;
  ready: Promise<void>;

  constructor() {
    this.ctx = new AudioContext({ latencyHint: 'balanced' });
    this.transport = new Transport({
      ctx: this.ctx,
      bpm: () => this.patch.bpm,
      swing: () => this.patch.swing,
      onStep: (g, time, dur) => this.step(g, time, dur),
    });
    this.ready = this.init();
  }

  private async init() {
    const ctx = this.ctx;
    for (const src of [clockSrc, crusherSrc, recorderSrc]) await ctx.audioWorklet.addModule(workletUrl(src));
    this.master = new MasterBus(ctx);
    this.master.setMonitor(this.outputLevel);
    this.recorder = new Recorder(ctx, this.master.output);
    this.env = {
      ctx,
      noise: makeNoise(ctx),
      masterInput: this.master.input,
      patch: () => this.patch,
      chordRoot: (g) => chordRootAt(this.patch.harmony, g),
      emitNote: (from, port, ev) => this.emitNote(from, port, ev),
      emitClock: (from, port, tick) => this.emitClock(from, port, tick),
      activity: (id, time, value = 0) => {
        this.activityTap?.({ id, time, value });
        if (this.activityQueue.length < 4000) this.activityQueue.push({ id, time, value });
      },
      sourceStarted: (n) => {
        this.voiceCount++;
        n.addEventListener('ended', () => this.voiceCount--);
      },
    };
    // Audio-thread heartbeat drives the scheduler (~every 512 frames).
    this.heartbeat = new AudioWorkletNode(ctx, 'phase-clock', { processorOptions: { every: 4 } });
    const sink = ctx.createGain();
    sink.gain.value = 0;
    this.heartbeat.connect(sink).connect(ctx.destination);
    this.heartbeat.port.onmessage = () => this.transport.pump();
    this.applyPatch(this.patch);
  }

  get playing() {
    return this.transport.playing;
  }

  async play() {
    await this.ready;
    if (this.ctx.state !== 'running') await this.ctx.resume();
    if (this.transport.playing) return;
    const now = this.ctx.currentTime;
    const at = now + 0.08;
    // The song always starts at part 1; gates settle to the bar-0 mutes well before the first step.
    this.songOrigin = 0;
    this.lastBar = -1;
    for (const [id, g] of this.gates) {
      g.target = this.gateTarget(id, 0);
      holdAt(g.gate.gain, now);
      g.gate.gain.setTargetAtTime(g.target, now, 0.01);
    }
    for (const m of this.modules.values()) m.onStart(at);
    this.transport.start(at);
  }

  stop() {
    this.transport.stop();
    for (const m of this.modules.values()) m.onStop();
    // Drop bar changes scheduled past the stop point but keep the current mutes, so internal tails of
    // muted tracks (still running behind their gates) stay silent. play() re-arms the gates.
    const now = this.ctx.currentTime;
    for (const g of this.gates.values()) holdAt(g.gate.gain, now);
    this.lastBar = -1;
    this.activityQueue.length = 0;
  }

  /** App-level monitor gain (0..1). Not included in exports. */
  setOutputLevel(v: number) {
    if (!Number.isFinite(v)) return;
    this.outputLevel = Math.max(0, Math.min(1, v));
    this.master?.setMonitor(this.outputLevel);
  }

  /** Base scheduler lookahead in seconds (clamped 0.05..0.6). */
  setLookahead(seconds: number) {
    this.transport.setBaseLookahead(seconds);
  }

  // ---------- scheduling ----------

  private step(globalStep: number, time: number, dur: number) {
    // Bar changes are detected by bar number, not `% 16 === 0`: after a stall the transport skips late
    // steps without calling onStep, so the downbeat itself may never arrive here.
    const bar = Math.floor(globalStep / 16);
    if (bar !== this.lastBar) {
      this.lastBar = bar;
      // Unswung time of this step is transport.nextTime (advanced after onStep); walk back to the bar line.
      // In the stall case that bar line is already past, and the change simply lands as soon as possible.
      const barTime = this.transport.nextTime - (globalStep - bar * 16) * dur;
      this.onBar(bar, barTime);
    }
    const tick: Tick = { index: globalStep, globalStep, time, dur };
    for (const m of this.modules.values()) m.onStep(tick);
  }

  private songActive(p: EnginePatch = this.patch): boolean {
    return songActive(p.song, this.songOverride);
  }

  /** Song bar (0..total-1) a master bar maps to, or null when song mode is off. */
  private songBarAt(bar: number): number | null {
    return songBarAt(this.patch.song, bar, this.songOrigin, this.songOverride);
  }

  /** Gate gain a track should have during a master bar under the current patch. */
  private gateTarget(id: string, bar: number): number {
    return gateTargetAt(this.patch.song, id, bar, this.songOrigin, this.songOverride);
  }

  /** Called once per master bar at schedule time; `time` is when the bar line sounds. */
  private onBar(bar: number, time: number) {
    const sb = this.songBarAt(bar);
    const part = sb === null ? null : partAtBar(this.patch.song, sb);
    const muted = new Set(part?.part.muted ?? []);
    for (const [id, g] of this.gates) {
      const target = muted.has(id) ? 0 : 1;
      if (target === g.target) continue;
      g.target = target;
      g.gate.gain.setTargetAtTime(target, Math.max(this.ctx.currentTime, time - GATE_LEAD), GATE_TC);
    }
    if (sb !== null) this.env.activity(SONG_ACTIVITY_ID, time, sb);
  }

  private emitClock(from: string, port: string, tick: Tick) {
    for (const r of this.clockRoutes.get(`${from}:${port}`) ?? []) this.modules.get(r.module)?.onClock(tick);
  }

  private emitNote(from: string, port: string, ev: NoteEvent) {
    if (this.noteDepth > 6) return; // guard against note feedback loops
    this.noteDepth++;
    try {
      for (const r of this.noteRoutes.get(`${from}:${port}`) ?? []) this.modules.get(r.module)?.onNote(r.port, ev);
    } finally {
      this.noteDepth--;
    }
  }

  // ---------- reconciliation ----------

  applyPatch(patch: EnginePatch) {
    const prev = this.patch;
    this.patch = patch;
    if (!this.env) return; // init() applies once ready
    // Song switched on mid-playback: part 1 starts on the next bar that has not been scheduled yet.
    // Other song edits (mutes, parts) take effect at that bar too, via onBar.
    if (this.transport.playing && !this.songActive(prev) && this.songActive(patch)) {
      this.songOrigin = Math.ceil(this.transport.globalStep / 16);
    }
    this.master.update(patch.master);
    const seen = new Set<string>();
    for (const ms of patch.modules) {
      if (ms.type === 'strip') continue; // (the mixer's channel strips are native only)
      seen.add(ms.id);
      let m = this.modules.get(ms.id);
      if (m && m.type !== ms.type) {
        this.disposeModule(ms.id, m);
        m = undefined;
      }
      if (!m) {
        m = createEngineModule(ms.type, ms.id, this.env);
        this.modules.set(ms.id, m);
        this.addGate(ms.id, m);
        m.update(ms);
        if (this.transport.playing) m.onStart(this.ctx.currentTime);
      } else if (m.state !== ms) m.update(ms);
    }
    for (const [id, m] of this.modules) {
      if (!seen.has(id)) {
        this.disposeModule(id, m);
        this.modules.delete(id);
      }
    }
    if (prev.bpm !== patch.bpm) for (const m of this.modules.values()) m.onGlobal();
    this.routeCables(patch.cables);
  }

  /** Insert a mute gate after a track module's output; cables then route from the gate. */
  private addGate(id: string, m: EngineModule) {
    const inner = m.outputs.out;
    if (!inner || !SONG_TRACK_TYPES.includes(m.type)) return;
    const gate = this.ctx.createGain();
    // Match the most recently scheduled bar; play() sets the bar-0 mutes on every gate anyway.
    const target = this.transport.playing && this.lastBar >= 0 ? this.gateTarget(id, this.lastBar) : 1;
    gate.gain.value = target;
    inner.connect(gate);
    m.outputs.out = gate;
    this.gates.set(id, { inner, gate, target });
  }

  private disposeModule(id: string, m: EngineModule) {
    m.dispose(); // disconnects m.outputs.out, i.e. the gate
    const g = this.gates.get(id);
    if (g) {
      try {
        g.inner.disconnect();
      } catch {
        /* already disconnected */
      }
      this.gates.delete(id);
    }
  }

  private routeCables(cables: Cable[]) {
    this.noteRoutes.clear();
    this.clockRoutes.clear();
    for (const m of this.modules.values()) m.connected.clear();
    const want = new Map<string, AudioLink>();
    for (const c of cables) {
      const a = this.modules.get(c.from.module);
      const b = this.modules.get(c.to.module);
      if (!a || !b) continue;
      if (!cableIsValid(a.type, c.from.port, b.type, c.to.port)) continue;
      const out = portDef(a.type, c.from.port, 'out')!;
      b.connected.add(c.to.port);
      const key = `${c.from.module}:${c.from.port}`;
      if (out.type === 'note' || out.type === 'clock') {
        const table = out.type === 'note' ? this.noteRoutes : this.clockRoutes;
        if (!table.has(key)) table.set(key, []);
        table.get(key)!.push({ module: c.to.module, port: c.to.port });
      } else {
        const src = a.outputs[c.from.port];
        const dst = b.inputs[c.to.port];
        if (src && dst) want.set(cableKey(c), { src, dst });
      }
    }
    for (const [k, l] of this.links) {
      const w = want.get(k);
      if (!w || w.src !== l.src || w.dst !== l.dst) {
        try {
          l.src.disconnect(l.dst);
        } catch {
          /* node already disposed */
        }
        this.links.delete(k);
      }
    }
    for (const [k, l] of want) {
      if (this.links.has(k)) continue;
      l.src.connect(l.dst);
      this.links.set(k, l);
    }
  }

  // ---------- UI facing ----------

  drainActivity(): ActivityEvent[] {
    const now = this.ctx.currentTime;
    const q = this.activityQueue;
    const due: ActivityEvent[] = [];
    const rest: ActivityEvent[] = [];
    for (const e of q) (e.time <= now ? due : rest).push(e);
    this.activityQueue = rest;
    return due;
  }

  moduleMeter(id: string): number | undefined {
    const m = this.modules.get(id) as (EngineModule & { meter?: () => number }) | undefined;
    return m?.meter?.();
  }

  stats(): EngineStats {
    return {
      state: this.ctx.state as AudioState,
      playing: this.transport.playing,
      sampleRate: this.ctx.sampleRate,
      latencyMs: ((this.ctx.baseLatency || 0) + ((this.ctx as AudioContext & { outputLatency?: number }).outputLatency || 0)) * 1000,
      loadMs: this.transport.loadMs,
      lateSteps: this.transport.lateSteps,
      voices: this.voiceCount,
      step: this.transport.globalStep,
      reduction: this.master ? this.master.reduction() : 0,
      horizonMs: this.transport.lookahead * 1000,
    };
  }

  transportState(): TransportState {
    const t = this.transport;
    const bar = Math.floor(t.globalStep / 16);
    return {
      playing: t.playing,
      step: t.globalStep,
      bar,
      songBar: this.songBarAt(bar),
      startTime: t.startTime,
      nextBarTime: t.nextBarTime(),
    };
  }

  /** Master level / spectrum snapshot from the analyser tap (post-limiter, pre-monitor). */
  masterTelemetry(): MasterTelemetry {
    const a = this.master?.analyser;
    if (!a) return { rms: 0, peak: 0, reductionDb: 0, centroidHz: 0, scope: new Array(128).fill(0), spectrum: new Array(64).fill(0) };
    const td = new Float32Array(a.fftSize);
    a.getFloatTimeDomainData(td);
    let sum = 0;
    let peak = 0;
    for (let i = 0; i < td.length; i++) {
      sum += td[i] * td[i];
      peak = Math.max(peak, Math.abs(td[i]));
    }
    const scope: number[] = [];
    const stride = td.length / 128;
    for (let i = 0; i < 128; i++) scope.push(Math.round(Math.max(-1, Math.min(1, td[Math.floor(i * stride)])) * 127));
    const fd = new Uint8Array(a.frequencyBinCount);
    a.getByteFrequencyData(fd);
    const binHz = this.ctx.sampleRate / a.fftSize;
    const spectrum: number[] = [];
    const lo = Math.log(30);
    const hi = Math.log(16000);
    for (let b = 0; b < 64; b++) {
      const f0 = Math.exp(lo + ((hi - lo) * b) / 64);
      const f1 = Math.exp(lo + ((hi - lo) * (b + 1)) / 64);
      const i0 = Math.min(fd.length - 1, Math.floor(f0 / binHz));
      const i1 = Math.min(fd.length - 1, Math.max(i0, Math.ceil(f1 / binHz) - 1));
      let m = 0;
      for (let i = i0; i <= i1; i++) m = Math.max(m, fd[i]);
      spectrum.push(m);
    }
    let wsum = 0;
    let msum = 0;
    for (let i = 1; i < fd.length; i++) {
      wsum += fd[i] * i * binHz;
      msum += fd[i];
    }
    return {
      rms: Math.sqrt(sum / td.length),
      peak,
      reductionDb: this.master.reduction(),
      centroidHz: msum > 0 ? wsum / msum : 0,
      scope,
      spectrum,
    };
  }

  get recording() {
    return this.exporting || (this.recorder?.busy ?? false);
  }

  /** Record `bars` bars of the live master output, starting on the next bar line, and return a WAV file. */
  async exportWav(bars: number, onProgress?: (fraction: number) => void): Promise<ArrayBuffer> {
    if (this.exporting) throw new Error('Recording already in progress');
    await this.play();
    const start = this.transport.nextBarTime();
    const end = start + bars * 16 * this.transport.stepDur();
    return this.recordWav(start, end, onProgress);
  }

  /**
   * Render the whole song once, from part 1 bar 0, by recording the live master in real time.
   * Restarts the transport; if it was stopped before, it is stopped again afterwards.
   */
  async exportSong(onProgress?: (fraction: number) => void): Promise<ArrayBuffer> {
    if (songTotalBars(this.patch.song ?? { enabled: false, parts: [] }) <= 0) throw new Error('The song has no parts');
    if (this.exporting || this.recorder?.busy) throw new Error('Recording already in progress');
    this.exporting = true;
    this.exportCancelled = false;
    const wasPlaying = this.transport.playing;
    // cancelExport() before the recording starts has nothing to reject, so it is checked here instead
    const checkCancel = () => {
      if (this.exportCancelled) throw new Error('Export cancelled');
    };
    try {
      await this.ready;
      this.stop();
      this.songOverride = true;
      await this.waitForSilence(3);
      checkCancel();
      if (this.transport.playing) this.stop(); // started by the user during the wait
      await this.play();
      checkCancel();
      // Read after the wait: the song may have been edited meanwhile.
      const total = songTotalBars(this.patch.song);
      if (total <= 0) throw new Error('The song has no parts');
      // Steps are scheduled from transport.startTime onward, and nothing has been scheduled yet.
      const start = this.transport.startTime;
      const end = start + total * 16 * this.transport.stepDur();
      return await this.recordWav(start, end, onProgress);
    } finally {
      this.exporting = false;
      this.songOverride = false;
      if (!wasPlaying) this.stop();
    }
  }

  /** Resolve once the master is (near) silent, so the previous tails don't bleed into an export. */
  private async waitForSilence(maxSeconds: number) {
    const a = this.master.analyser;
    const buf = new Float32Array(a.fftSize);
    const deadline = performance.now() + maxSeconds * 1000;
    while (performance.now() < deadline) {
      if (this.ctx.state !== 'running') return;
      a.getFloatTimeDomainData(buf);
      let sum = 0;
      for (let i = 0; i < buf.length; i++) sum += buf[i] * buf[i];
      if (Math.sqrt(sum / buf.length) < 1e-4) return;
      await new Promise((r) => setTimeout(r, 50));
    }
  }

  private async recordWav(start: number, end: number, onProgress?: (fraction: number) => void): Promise<ArrayBuffer> {
    let raf = 0;
    const tickProgress = () => {
      onProgress?.(Math.max(0, Math.min(1, (this.ctx.currentTime - start) / (end - start))));
      raf = requestAnimationFrame(tickProgress);
    };
    if (onProgress) tickProgress();
    try {
      const channels = await this.recorder.record(start, end);
      return encodeWav(channels, this.ctx.sampleRate);
    } finally {
      cancelAnimationFrame(raf);
    }
  }

  cancelExport() {
    this.exportCancelled = true;
    this.recorder.cancel();
  }
}
