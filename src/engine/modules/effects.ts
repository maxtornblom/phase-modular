// Audio effect modules. Each exposes `in` and `out` audio ports (filters also a `cut` mod input).
import type { EngineModuleState as ModuleState } from '../../engine-client/protocol';
import type { ModuleType } from '../../core/types';
import { glideTo, makeImpulse, shaperCurve, type ShapeMode } from '../synth/util';
import { EngineModule, type EngineEnv } from './base';

// The Q 1 dB tone lowpass peaks at |H| = 1.2533 for any cutoff, so delay feedback above 0.798 gives loop gain > 1
// and the echoes grow. Capped for a worst-case loop gain of 0.953 (native: DelayParams::kMaxFeedback).
export const DELAY_MAX_FEEDBACK = 0.76;

const eqPower = (mix: number): [number, number] => [Math.cos((mix * Math.PI) / 2), Math.sin((mix * Math.PI) / 2)];

/** Base for dry/wet effects: in → dry → out, in → (wet chain) → wet → out */
abstract class WetDry extends EngineModule {
  protected input: GainNode;
  protected output: GainNode;
  protected dry: GainNode;
  protected wet: GainNode;
  constructor(id: string, type: ModuleType, env: EngineEnv) {
    super(id, type, env);
    const ctx = this.ctx;
    this.input = ctx.createGain();
    this.output = ctx.createGain();
    this.dry = ctx.createGain();
    this.wet = ctx.createGain();
    this.input.connect(this.dry).connect(this.output);
    this.wet.connect(this.output);
    this.inputs.in = this.input;
    this.outputs.out = this.output;
  }
  protected setMix(mix: number, wetBoost = 1) {
    const [d, w] = eqPower(mix);
    glideTo(this.dry.gain, d, this.ctx);
    glideTo(this.wet.gain, w * wetBoost, this.ctx);
  }
}

export class ReverbModule extends WetDry {
  private conv: ConvolverNode;
  private pre: DelayNode;
  private damp: BiquadFilterNode;
  private timer?: ReturnType<typeof setTimeout>;
  constructor(id: string, env: EngineEnv) {
    super(id, 'reverb', env);
    const ctx = this.ctx;
    this.pre = ctx.createDelay(1);
    this.conv = ctx.createConvolver();
    this.damp = ctx.createBiquadFilter();
    this.damp.type = 'lowpass';
    this.input.connect(this.pre).connect(this.conv).connect(this.damp).connect(this.wet);
  }
  protected apply(prev?: ModuleState) {
    if (this.changed(prev, 'size')) {
      clearTimeout(this.timer);
      const build = () => (this.conv.buffer = makeImpulse(this.ctx, this.num('size'), 0.5));
      if (!prev) build();
      else this.timer = setTimeout(build, 120); // debounce while a knob is dragged
    }
    glideTo(this.damp.frequency, 16000 * Math.pow(0.06, this.num('damp')), this.ctx);
    glideTo(this.pre.delayTime, this.num('predelay'), this.ctx);
    this.setMix(this.num('mix'), 1.4);
  }
}

export class DelayModule extends WetDry {
  private dl: DelayNode;
  private dr: DelayNode;
  private fbL: GainNode;
  private fbR: GainNode;
  private toneL: BiquadFilterNode;
  private toneR: BiquadFilterNode;
  private ping?: boolean;
  constructor(id: string, env: EngineEnv) {
    super(id, 'delay', env);
    const ctx = this.ctx;
    this.dl = ctx.createDelay(4);
    this.dr = ctx.createDelay(4);
    this.fbL = ctx.createGain();
    this.fbR = ctx.createGain();
    this.toneL = ctx.createBiquadFilter();
    this.toneR = ctx.createBiquadFilter();
    this.toneL.type = this.toneR.type = 'lowpass';
    const merger = ctx.createChannelMerger(2);
    this.dl.connect(this.toneL).connect(this.fbL);
    this.dr.connect(this.toneR).connect(this.fbR);
    this.toneL.connect(merger, 0, 0);
    this.toneR.connect(merger, 0, 1);
    merger.connect(this.wet);
  }
  private wire(ping: boolean) {
    this.input.disconnect();
    this.fbL.disconnect();
    this.fbR.disconnect();
    this.input.connect(this.dry);
    this.input.connect(this.dl);
    if (ping) {
      this.fbL.connect(this.dr);
      this.fbR.connect(this.dl);
    } else {
      this.input.connect(this.dr);
      this.fbL.connect(this.dl);
      this.fbR.connect(this.dr);
    }
    this.ping = ping;
  }
  protected apply() {
    const ping = this.bool('pingpong');
    if (ping !== this.ping) this.wire(ping);
    this.onGlobal();
    const fb = Math.min(this.num('feedback'), DELAY_MAX_FEEDBACK);
    glideTo(this.fbL.gain, fb, this.ctx);
    glideTo(this.fbR.gain, fb, this.ctx);
    glideTo(this.toneL.frequency, this.num('tone'), this.ctx);
    glideTo(this.toneR.frequency, this.num('tone'), this.ctx);
    this.setMix(this.num('mix'));
  }
  dispose() {
    super.dispose();
    // break the internal feedback cycle so the delay lines can be garbage-collected
    this.fbL.disconnect();
    this.fbR.disconnect();
  }
  onGlobal() {
    const t = Math.min(3.9, (60 / this.env.patch().bpm) * Number(this.str('time')));
    glideTo(this.dl.delayTime, t, this.ctx, 0.05);
    glideTo(this.dr.delayTime, t, this.ctx, 0.05);
  }
}

export class DistortionModule extends WetDry {
  private shaper: WaveShaperNode;
  private tone: BiquadFilterNode;
  constructor(id: string, env: EngineEnv) {
    super(id, 'distortion', env);
    this.shaper = this.ctx.createWaveShaper();
    this.shaper.oversample = '4x';
    this.tone = this.ctx.createBiquadFilter();
    this.tone.type = 'lowpass';
    this.input.connect(this.shaper).connect(this.tone).connect(this.wet);
  }
  protected apply(prev?: ModuleState) {
    if (this.changed(prev, 'drive', 'mode')) this.shaper.curve = shaperCurve(this.num('drive'), this.str('mode') as ShapeMode);
    glideTo(this.tone.frequency, this.num('tone'), this.ctx);
    this.setMix(this.num('mix'));
    glideTo(this.output.gain, this.num('level') * 1.3, this.ctx);
  }
}

export class FilterModule extends EngineModule {
  private f: BiquadFilterNode;
  constructor(id: string, type: 'lowpass' | 'highpass', env: EngineEnv) {
    super(id, type, env);
    this.f = this.ctx.createBiquadFilter();
    this.f.type = type;
    const cut = this.ctx.createGain();
    cut.gain.value = 2400;
    cut.connect(this.f.detune);
    this.inputs.in = this.f;
    this.inputs.cut = cut;
    this.outputs.out = this.f;
  }
  protected apply() {
    glideTo(this.f.frequency, this.num('cutoff'), this.ctx);
    glideTo(this.f.Q, this.num('res'), this.ctx);
  }
}

export class CompressorModule extends EngineModule {
  private comp: DynamicsCompressorNode;
  private makeup: GainNode;
  constructor(id: string, env: EngineEnv) {
    super(id, 'compressor', env);
    this.comp = this.ctx.createDynamicsCompressor();
    this.comp.knee.value = 6;
    this.makeup = this.ctx.createGain();
    this.comp.connect(this.makeup);
    this.inputs.in = this.comp;
    this.outputs.out = this.makeup;
  }
  protected apply() {
    const c = this.comp;
    const now = this.ctx.currentTime;
    c.threshold.setTargetAtTime(this.num('threshold'), now, 0.02);
    c.ratio.setTargetAtTime(this.num('ratio'), now, 0.02);
    c.attack.setTargetAtTime(this.num('attack'), now, 0.02);
    c.release.setTargetAtTime(this.num('release'), now, 0.02);
    glideTo(this.makeup.gain, Math.pow(10, this.num('makeup') / 20), this.ctx);
  }
  /** gain reduction in dB for the UI meter */
  meter(): number {
    return this.comp.reduction;
  }
}

export class BitcrusherModule extends EngineModule {
  private node: AudioWorkletNode;
  constructor(id: string, env: EngineEnv) {
    super(id, 'bitcrusher', env);
    this.node = new AudioWorkletNode(this.ctx, 'phase-bitcrusher', { outputChannelCount: [2] });
    this.inputs.in = this.node;
    this.outputs.out = this.node;
  }
  protected apply() {
    const p = this.node.parameters;
    const now = this.ctx.currentTime;
    p.get('bits')!.setValueAtTime(this.num('bits'), now);
    p.get('down')!.setValueAtTime(this.num('rate'), now);
    p.get('mix')!.setTargetAtTime(this.num('mix'), now, 0.02);
  }
}

export class ChorusModule extends WetDry {
  private delayL: DelayNode;
  private delayR: DelayNode;
  private lfoL: OscillatorNode;
  private lfoR: OscillatorNode;
  private lfoGainL: GainNode;
  private lfoGainR: GainNode;

  constructor(id: string, env: EngineEnv) {
    super(id, 'chorus', env);
    const ctx = this.ctx;
    this.delayL = ctx.createDelay(0.05);
    this.delayR = ctx.createDelay(0.05);
    this.delayL.delayTime.value = 0.008;
    this.delayR.delayTime.value = 0.008;
    this.lfoL = ctx.createOscillator();
    this.lfoR = ctx.createOscillator();
    this.lfoGainL = ctx.createGain();
    this.lfoGainR = ctx.createGain();
    this.lfoL.connect(this.lfoGainL).connect(this.delayL.delayTime);
    this.lfoR.connect(this.lfoGainR).connect(this.delayR.delayTime);
    const merger = ctx.createChannelMerger(2);
    this.input.connect(this.delayL);
    this.input.connect(this.delayR);
    this.delayL.connect(merger, 0, 0);
    this.delayR.connect(merger, 0, 1);
    merger.connect(this.wet);
    this.lfoL.start();
    this.lfoR.start();
  }

  protected apply() {
    const rate = this.num('rate');
    glideTo(this.lfoL.frequency, rate, this.ctx);
    glideTo(this.lfoR.frequency, rate * 0.98, this.ctx);
    const depth = this.num('depth') * 0.006;
    glideTo(this.lfoGainL.gain, depth, this.ctx);
    glideTo(this.lfoGainR.gain, depth, this.ctx);
    this.setMix(this.num('mix'));
  }

  dispose() {
    super.dispose();
    this.lfoL.stop();
    this.lfoR.stop();
  }
}

export class FlangerModule extends WetDry {
  private delay: DelayNode;
  private lfo: OscillatorNode;
  private lfoGain: GainNode;
  private fb: GainNode;

  constructor(id: string, env: EngineEnv) {
    super(id, 'flanger', env);
    const ctx = this.ctx;
    this.delay = ctx.createDelay(0.03);
    this.delay.delayTime.value = 0.003;
    this.lfo = ctx.createOscillator();
    this.lfoGain = ctx.createGain();
    this.fb = ctx.createGain();
    this.lfo.connect(this.lfoGain).connect(this.delay.delayTime);
    this.lfo.start();
    this.input.connect(this.delay).connect(this.wet);
    this.delay.connect(this.fb).connect(this.delay);
  }

  protected apply() {
    glideTo(this.lfo.frequency, this.num('rate'), this.ctx);
    const depth = this.num('depth') * 0.0025;
    glideTo(this.lfoGain.gain, depth, this.ctx);
    glideTo(this.fb.gain, this.num('feedback') * 0.9, this.ctx);
    this.setMix(this.num('mix'));
  }

  dispose() {
    super.dispose();
    this.lfo.stop();
    this.fb.disconnect();
  }
}
