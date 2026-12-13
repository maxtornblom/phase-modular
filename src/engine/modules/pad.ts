import { chordDegrees, degreeToMidi, midiToDegree, midiToHz, scaleLength } from '../../core/theory';
import type { EngineModuleState as ModuleState } from '../../engine-client/protocol';
import type { NoteEvent } from '../../core/types';
import { glideTo, makeImpulse, oscType } from '../synth/util';
import { EngineModule, type EngineEnv, type Tick } from './base';

const SIZES: Record<string, number> = { triad: 3, seventh: 4, ninth: 5 };

export class PadModule extends EngineModule {
  private filter: BiquadFilterNode;
  private chorusGain: GainNode;
  private chorusLfos: OscillatorNode[] = [];
  private chorusDepths: GainNode[] = [];
  private space: GainNode;
  private out: GainNode;
  private started = false;
  private lastG = -1;

  constructor(id: string, env: EngineEnv) {
    super(id, 'pad', env);
    const ctx = this.ctx;
    this.filter = ctx.createBiquadFilter();
    this.filter.type = 'lowpass';
    const mix = ctx.createGain();
    this.out = ctx.createGain();
    this.filter.connect(mix);
    // stereo chorus: two modulated short delays
    const merger = ctx.createChannelMerger(2);
    this.chorusGain = ctx.createGain();
    [0.011, 0.017].forEach((base, ch) => {
      const d = ctx.createDelay(0.05);
      d.delayTime.value = base;
      const lfo = ctx.createOscillator();
      lfo.frequency.value = 0.23 + ch * 0.17;
      const depth = ctx.createGain();
      lfo.connect(depth).connect(d.delayTime);
      lfo.start();
      this.filter.connect(d).connect(merger, 0, ch);
      this.chorusLfos.push(lfo);
      this.chorusDepths.push(depth);
    });
    merger.connect(this.chorusGain).connect(mix);
    // built-in space
    const conv = ctx.createConvolver();
    conv.buffer = makeImpulse(ctx, 4.5, 0.6);
    this.space = ctx.createGain();
    mix.connect(this.out);
    mix.connect(conv).connect(this.space).connect(this.out);
    const cut = ctx.createGain();
    cut.gain.value = 2400;
    cut.connect(this.filter.detune);
    this.inputs.cut = cut;
    this.outputs.out = this.out;
  }

  protected apply(_prev?: ModuleState) {
    const ctx = this.ctx;
    glideTo(this.filter.frequency, this.num('cutoff'), ctx, 0.05);
    this.filter.Q.setTargetAtTime(this.num('res'), ctx.currentTime, 0.05);
    const ch = this.num('chorus');
    glideTo(this.chorusGain.gain, ch * 0.8, ctx);
    this.chorusDepths.forEach((d) => glideTo(d.gain, 0.0005 + ch * 0.004, ctx));
    glideTo(this.space.gain, this.num('space') * 0.9, ctx);
    glideTo(this.out.gain, this.num('level'), ctx);
  }

  onStart() {
    this.started = false;
    this.lastG = -1;
  }

  onClock(tick: Tick) {
    if (this.connected.has('note')) return;
    const g = tick.globalStep;
    if (g === this.lastG) return; // ignore sub-ticks from fast clocks
    this.lastG = g;
    const p = this.env.patch();
    const stepDur = 60 / p.bpm / 4;
    const per = 16 * p.harmony.barsPerChord;
    const pos = g % per;
    const root = this.env.chordRoot(g);
    const mv = this.str('movement');
    if (mv === 'pulse') {
      if (g % 2 === 0) this.chord(root, tick.time, stepDur * 1.2, g % 4 === 0 ? 0.9 : 0.6, true);
    } else if (mv === 'stab') {
      if (g % 4 === 2) this.chord(root, tick.time, stepDur * 0.8, 0.9, true);
    } else if (pos === 0 || !this.started) {
      this.chord(root, tick.time, (per - pos) * stepDur, 0.8, false);
    }
    this.started = true;
  }

  onNote(_port: string, ev: NoteEvent) {
    const p = this.env.patch();
    const oct = this.num('octave');
    this.chord(midiToDegree(p.key, p.scale, ev.midi, oct), ev.time, ev.dur, ev.vel, false);
  }

  private chord(rootDeg: number, t: number, dur: number, vel: number, short: boolean) {
    const ctx = this.ctx;
    const p = this.env.patch();
    const r = rootDeg > 3 ? rootDeg - scaleLength(p.scale) : rootDeg;
    const degs = chordDegrees(r, SIZES[this.str('voicing')] ?? 4);
    const det = this.num('detune');
    const vca = ctx.createGain();
    const srcs: OscillatorNode[] = [];
    for (const d of degs) {
      const f = midiToHz(degreeToMidi(p.key, p.scale, d, this.num('octave')));
      for (const c of [-det, det]) {
        const o = ctx.createOscillator();
        o.type = oscType(this.str('wave'));
        o.frequency.value = f;
        o.detune.value = c + (Math.random() - 0.5) * 4;
        o.connect(vca);
        srcs.push(o);
      }
    }
    const a = short ? Math.min(this.num('attack'), 0.015) : this.num('attack');
    const rel = short ? Math.min(this.num('release'), 0.25) : this.num('release');
    const peak = (vel * 0.6) / Math.sqrt(srcs.length);
    vca.gain.setValueAtTime(0, t);
    vca.gain.linearRampToValueAtTime(peak, t + a);
    vca.gain.setValueAtTime(peak, t + Math.max(a, dur));
    vca.gain.setTargetAtTime(0, t + Math.max(a, dur), Math.max(0.01, rel / 3));
    const end = t + Math.max(a, dur) + rel * 1.7 + 0.05;
    vca.connect(this.filter);
    for (const o of srcs) {
      o.start(t);
      o.stop(end);
    }
    this.addVoice(vca, srcs);
    this.env.activity(this.id, t, r);
  }

  dispose() {
    super.dispose();
    this.chorusLfos.forEach((l) => l.stop());
  }
}
