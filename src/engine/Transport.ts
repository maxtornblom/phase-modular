// Lookahead step scheduler. It is pumped by an AudioWorklet heartbeat (audio thread), never by setInterval,
// and schedules each 16th-note step at an exact AudioContext time slightly ahead of playback.
import { stepDur, swingOffset } from '../core/semantics';

/** Base scheduling horizon. Grows adaptively (up to MAX_LOOKAHEAD) after a main-thread stall. */
export const LOOKAHEAD = 0.25;
export const MAX_LOOKAHEAD = 0.5;

export interface TransportHost {
  ctx: BaseAudioContext;
  bpm(): number;
  swing(): number;
  onStep(globalStep: number, time: number, dur: number): void;
}

export class Transport {
  playing = false;
  globalStep = 0;
  nextTime = 0;
  startTime = 0;
  /** steps that had to be dropped because the main thread stalled */
  lateSteps = 0;
  /** rolling average of scheduler callback time (ms) */
  loadMs = 0;
  /** current scheduling horizon in seconds */
  lookahead = LOOKAHEAD;
  /** user-chosen base horizon (seconds); the adaptive horizon relaxes back to this */
  baseLookahead = LOOKAHEAD;
  private lastPump = 0;

  constructor(private host: TransportHost) {}

  /** Set the base scheduling horizon (clamped to 0.05..0.6 s). Takes effect on the next pump. */
  setBaseLookahead(seconds: number) {
    if (!Number.isFinite(seconds)) return;
    this.baseLookahead = Math.max(0.05, Math.min(0.6, seconds));
    this.lookahead = this.baseLookahead;
  }

  stepDur(): number {
    return stepDur(this.host.bpm());
  }

  start(at: number) {
    this.lastPump = 0;
    this.playing = true;
    this.globalStep = 0;
    this.startTime = at;
    this.nextTime = at;
  }

  stop() {
    this.playing = false;
  }

  /** Time of the next bar line that has not yet been scheduled. */
  nextBarTime(): number {
    const rem = (16 - (this.globalStep % 16)) % 16;
    return this.nextTime + rem * this.stepDur();
  }

  pump() {
    if (!this.playing) return;
    const t0 = performance.now();
    const now = this.host.ctx.currentTime;
    // Adaptive safety margin: a long gap between heartbeats means the UI thread stalled; widen the
    // horizon so a repeat stall cannot starve the audio, then relax slowly back to the base value.
    if (this.lastPump) {
      const gap = (t0 - this.lastPump) / 1000;
      const max = Math.max(MAX_LOOKAHEAD, this.baseLookahead * 2);
      if (gap > this.lookahead * 0.5) this.lookahead = Math.min(max, Math.max(this.lookahead, gap * 1.6));
      else this.lookahead = Math.max(this.baseLookahead, this.lookahead - 0.0005);
    }
    this.lastPump = t0;
    // Recover from a stall: skip steps that are already in the past instead of bursting them.
    while (this.nextTime < now - 0.02) {
      this.nextTime += this.stepDur();
      this.globalStep++;
      this.lateSteps++;
    }
    const horizon = now + this.lookahead;
    while (this.nextTime < horizon) {
      const dur = this.stepDur();
      const swing = swingOffset(this.globalStep, this.host.swing(), dur);
      this.host.onStep(this.globalStep, this.nextTime + swing, dur);
      this.nextTime += dur;
      this.globalStep++;
    }
    this.loadMs = this.loadMs * 0.95 + (performance.now() - t0) * 0.05;
  }
}
