// Master chain: low cut → high cut → drive → glue compressor → limiter → volume → analyser/recorder tap
// → monitor (app output level, not part of exports) → destination.
import type { MasterState } from '../core/types';
import { glideTo, shaperCurve } from './synth/util';

export class MasterBus {
  readonly input: GainNode;
  readonly output: GainNode;
  readonly analyser: AnalyserNode;
  /** app-level monitor gain after the export/analyser tap point */
  readonly monitor: GainNode;
  private lowcut: BiquadFilterNode;
  private highcut: BiquadFilterNode;
  private shaper: WaveShaperNode;
  private driveWet: GainNode;
  private driveDry: GainNode;
  private glue: DynamicsCompressorNode;
  private limiter: DynamicsCompressorNode;
  private lastDrive = -1;

  constructor(private ctx: AudioContext) {
    this.input = ctx.createGain();
    this.lowcut = ctx.createBiquadFilter();
    this.lowcut.type = 'highpass';
    this.lowcut.Q.value = 0.7;
    this.highcut = ctx.createBiquadFilter();
    this.highcut.type = 'lowpass';
    this.highcut.Q.value = 0.5;
    this.shaper = ctx.createWaveShaper();
    this.shaper.oversample = '2x';
    this.driveWet = ctx.createGain();
    this.driveDry = ctx.createGain();
    const sum = ctx.createGain();
    this.glue = ctx.createDynamicsCompressor();
    this.glue.ratio.value = 3;
    this.glue.attack.value = 0.02;
    this.glue.release.value = 0.25;
    this.limiter = ctx.createDynamicsCompressor();
    this.limiter.threshold.value = -1.5;
    this.limiter.knee.value = 0;
    this.limiter.ratio.value = 20;
    this.limiter.attack.value = 0.001;
    this.limiter.release.value = 0.08;
    this.output = ctx.createGain();
    this.analyser = ctx.createAnalyser();
    this.analyser.fftSize = 2048;
    this.analyser.smoothingTimeConstant = 0.75;

    this.input.connect(this.lowcut).connect(this.highcut);
    this.highcut.connect(this.driveDry).connect(sum);
    this.highcut.connect(this.shaper).connect(this.driveWet).connect(sum);
    sum.connect(this.glue).connect(this.limiter).connect(this.output);
    this.output.connect(this.analyser);
    this.monitor = ctx.createGain();
    this.output.connect(this.monitor).connect(ctx.destination);
  }

  update(m: MasterState) {
    const ctx = this.ctx;
    glideTo(this.output.gain, m.volume * m.volume, ctx, 0.03);
    glideTo(this.lowcut.frequency, m.lowcut, ctx);
    glideTo(this.highcut.frequency, m.highcut, ctx);
    if (m.drive !== this.lastDrive) {
      this.shaper.curve = shaperCurve(m.drive * 0.5, 'soft');
      this.lastDrive = m.drive;
    }
    glideTo(this.driveWet.gain, m.drive * 0.8, ctx);
    glideTo(this.driveDry.gain, 1 - m.drive * 0.6, ctx);
    this.glue.threshold.setTargetAtTime(-6 - m.glue * 24, ctx.currentTime, 0.05);
    this.glue.ratio.setTargetAtTime(1.5 + m.glue * 4, ctx.currentTime, 0.05);
  }

  /** Monitor level 0..1 (squared for a perceptual taper). Does not affect exports or the analyser. */
  setMonitor(level: number) {
    if (!Number.isFinite(level)) return;
    const v = Math.max(0, Math.min(1, level));
    glideTo(this.monitor.gain, v * v, this.ctx, 0.03);
  }

  /** limiter + glue gain reduction (dB, negative) */
  reduction(): number {
    return this.glue.reduction + this.limiter.reduction;
  }
}
