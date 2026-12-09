// The audio engine. Owns the AudioContext, the transport and a live graph of modules that is
// reconciled against the patch on every change, so edits never interrupt playback.
import { portDef } from '../core/moduleSpecs';
import { cableKey, createEmptyPatch } from '../core/patch';
import type { Cable, NoteEvent, Patch } from '../core/types';
import { MasterBus } from './MasterBus';
import { Recorder } from './Recorder';
import { createEngineModule } from './registry';
import { makeNoise } from './synth/util';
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

export interface EngineStats {
  state: AudioContextState;
  playing: boolean;
  sampleRate: number;
  latencyMs: number;
  loadMs: number;
  lateSteps: number;
  voices: number;
  step: number;
  reduction: number;
}

interface Route {
  module: string;
  port: string;
}

interface AudioLink {
  src: AudioNode;
  dst: AudioNode;
}

const workletUrl = (src: string) => URL.createObjectURL(new Blob([src], { type: 'application/javascript' }));

export class AudioEngine {
  readonly ctx: AudioContext;
  master!: MasterBus;
  transport: Transport;
  private recorder!: Recorder;
  private patch: Patch = createEmptyPatch();
  private modules = new Map<string, EngineModule>();
  private links = new Map<string, AudioLink>();
  private noteRoutes = new Map<string, Route[]>();
  private clockRoutes = new Map<string, Route[]>();
  private activityQueue: ActivityEvent[] = [];
  private voiceCount = 0;
  private noteDepth = 0;
  private heartbeat?: AudioWorkletNode;
  private env!: EngineEnv;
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
    this.recorder = new Recorder(ctx, this.master.output);
    this.env = {
      ctx,
      noise: makeNoise(ctx),
      masterInput: this.master.input,
      patch: () => this.patch,
      chordRoot: (g) => {
        const h = this.patch.harmony;
        const idx = Math.floor(g / (16 * Math.max(1, h.barsPerChord))) % h.progression.length;
        return h.progression[idx] ?? 0;
      },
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
    const at = this.ctx.currentTime + 0.08;
    for (const m of this.modules.values()) m.onStart(at);
    this.transport.start(at);
  }

  stop() {
    this.transport.stop();
    for (const m of this.modules.values()) m.onStop();
    this.activityQueue.length = 0;
  }

  // ---------- scheduling ----------

  private step(globalStep: number, time: number, dur: number) {
    const tick: Tick = { index: globalStep, globalStep, time, dur };
    for (const m of this.modules.values()) m.onStep(tick);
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

  applyPatch(patch: Patch) {
    const prev = this.patch;
    this.patch = patch;
    if (!this.env) return; // init() applies once ready
    this.master.update(patch.master);
    const seen = new Set<string>();
    for (const ms of patch.modules) {
      seen.add(ms.id);
      let m = this.modules.get(ms.id);
      if (m && m.type !== ms.type) {
        m.dispose();
        m = undefined;
      }
      if (!m) {
        m = createEngineModule(ms.type, ms.id, this.env);
        this.modules.set(ms.id, m);
        m.update(ms);
        if (this.transport.playing) m.onStart(this.ctx.currentTime);
      } else if (m.state !== ms) m.update(ms);
    }
    for (const [id, m] of this.modules) {
      if (!seen.has(id)) {
        m.dispose();
        this.modules.delete(id);
      }
    }
    if (prev.bpm !== patch.bpm) for (const m of this.modules.values()) m.onGlobal();
    this.routeCables(patch.cables);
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
      const out = portDef(a.type, c.from.port, 'out');
      const inp = portDef(b.type, c.to.port, 'in');
      if (!out || !inp || out.type !== inp.type) continue;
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
      state: this.ctx.state,
      playing: this.transport.playing,
      sampleRate: this.ctx.sampleRate,
      latencyMs: ((this.ctx.baseLatency || 0) + ((this.ctx as AudioContext & { outputLatency?: number }).outputLatency || 0)) * 1000,
      loadMs: this.transport.loadMs,
      lateSteps: this.transport.lateSteps,
      voices: this.voiceCount,
      step: this.transport.globalStep,
      reduction: this.master ? this.master.reduction() : 0,
    };
  }

  get recording() {
    return this.recorder?.busy ?? false;
  }

  /** Record `bars` bars of the live master output, starting on the next bar line, and return a WAV file. */
  async exportWav(bars: number, onProgress?: (fraction: number) => void): Promise<ArrayBuffer> {
    await this.play();
    const start = this.transport.nextBarTime();
    const end = start + bars * 16 * this.transport.stepDur();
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
    this.recorder.cancel();
  }
}
