// Engine-side module base class and shared runtime context.
import type { ModuleState, ModuleType, NoteEvent, Patch } from '../../core/types';
import { holdAt } from '../synth/util';

export interface Tick {
  /** step index in the receiving clock's resolution */
  index: number;
  /** master 16th-note step this tick belongs to */
  globalStep: number;
  time: number;
  /** seconds per step at this clock's resolution */
  dur: number;
}

export interface EngineEnv {
  ctx: AudioContext;
  noise: AudioBuffer;
  masterInput: AudioNode;
  patch(): Patch;
  /** chord root (scale degree) at a master step */
  chordRoot(globalStep: number): number;
  emitNote(from: string, port: string, ev: NoteEvent): void;
  emitClock(from: string, port: string, tick: Tick): void;
  activity(moduleId: string, time: number, value?: number): void;
  sourceStarted(node: AudioScheduledSourceNode): void;
}

export interface Voice {
  gain: GainNode;
  sources: AudioScheduledSourceNode[];
}

export abstract class EngineModule {
  inputs: Record<string, AudioNode> = {};
  outputs: Record<string, AudioNode> = {};
  /** input ports that currently have a cable */
  connected = new Set<string>();
  state!: ModuleState;
  protected voices = new Set<Voice>();

  constructor(
    public readonly id: string,
    public readonly type: ModuleType,
    protected env: EngineEnv,
  ) {}

  get ctx() {
    return this.env.ctx;
  }

  update(state: ModuleState): void {
    const prev = this.state;
    this.state = state;
    // moving or locking a module must not touch the audio graph
    if (prev && prev.params === state.params && prev.pattern === state.pattern) return;
    this.apply(prev);
  }

  /** Apply params/pattern changes (prev is undefined on first update). */
  protected abstract apply(prev?: ModuleState): void;

  num(k: string): number {
    return Number(this.state.params[k]);
  }
  str(k: string): string {
    return String(this.state.params[k]);
  }
  bool(k: string): boolean {
    return !!this.state.params[k];
  }
  changed(prev: ModuleState | undefined, ...keys: string[]): boolean {
    return !prev || keys.some((k) => prev.params[k] !== this.state.params[k]);
  }

  onStep(_tick: Tick): void {}
  onClock(_tick: Tick): void {}
  onNote(_port: string, _ev: NoteEvent): void {}
  onStart(_time: number): void {}
  /** tempo/key changed */
  onGlobal(): void {}

  /** Register a sounding voice so it can be silenced on stop. */
  protected addVoice(gain: GainNode, sources: AudioScheduledSourceNode[]) {
    const v: Voice = { gain, sources };
    this.voices.add(v);
    sources.forEach((s) => this.env.sourceStarted(s));
    const last = sources[sources.length - 1];
    if (last) last.addEventListener('ended', () => this.voices.delete(v));
    return v;
  }

  onStop(): void {
    const now = this.ctx.currentTime;
    for (const v of this.voices) {
      holdAt(v.gain.gain, now);
      v.gain.gain.setTargetAtTime(0, now, 0.02);
      for (const s of v.sources) {
        try {
          s.stop(now + 0.15);
        } catch {
          /* already stopped */
        }
      }
    }
  }

  dispose(): void {
    this.onStop();
    for (const n of [...Object.values(this.inputs), ...Object.values(this.outputs)]) {
      try {
        n.disconnect();
      } catch {
        /* noop */
      }
    }
  }
}

/** Probability that a pattern step with importance w fires at the given density / randomness. */
export function stepFires(w: number, density: number, randomness: number, rnd: number): boolean {
  if (w <= 0) return false;
  const p = Math.min(1, Math.max(0, (w + density - 1) * 4));
  const det = p >= 0.5 ? 1 : 0;
  return rnd < det + (p - det) * randomness;
}

/** Groove humanization: small timing jitter and velocity variation. */
export function humanize(time: number, vel: number, groove: number, tight = false): [number, number] {
  const jitter = (Math.random() - 0.5) * groove * (tight ? 0.004 : 0.014);
  const v = vel * (1 - groove * 0.35 * Math.random());
  return [Math.max(0, time + jitter), v];
}
