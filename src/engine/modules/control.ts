// Control modules: clock distributor, sequencer, LFO and the output terminal.
import { degreeToMidi, scaleLength } from '../../core/theory';
import { DRUM_LANES } from '../../core/types';
import type { EngineModuleState as ModuleState } from '../../engine-client/protocol';
import { glideTo, oscType } from '../synth/util';
import { DRUM_MIDI, humanize, stepFires } from '../../core/semantics';
import { EngineModule, type EngineEnv, type Tick } from './base';
import { NoteRuntime } from './noteRuntime';

export class ClockModule extends EngineModule {
  constructor(id: string, env: EngineEnv) {
    super(id, 'clock', env);
  }
  protected apply() {}

  onStep(tick: Tick) {
    if (!this.bool('run')) return;
    const g = tick.globalStep;
    const rate = Number(this.str('rate'));
    const emit = (index: number, time: number, dur: number) => this.env.emitClock(this.id, 'out', { index, globalStep: g, time, dur });
    if (rate === 2) {
      emit(g * 2, tick.time, tick.dur / 2);
      emit(g * 2 + 1, tick.time + tick.dur / 2, tick.dur / 2);
    } else if (rate >= 1) {
      emit(g, tick.time, tick.dur);
    } else {
      const every = Math.round(1 / rate);
      if (g % every === 0) emit(g / every, tick.time, tick.dur * every);
    }
    if (g % 4 === 0) this.env.activity(this.id, tick.time, (g / 4) % 4);
  }
}

export class SequencerModule extends EngineModule {
  private rt = new NoteRuntime();
  constructor(id: string, env: EngineEnv) {
    super(id, 'sequencer', env);
  }
  protected apply() {
    this.rt.sync(this.state.pattern);
  }

  onClock(tick: Tick) {
    const len = this.rt.length;
    if (!len) return;
    const s = tick.index % len;
    if (s === 0) this.rt.evolve(this.num('evolve'));
    const st = this.rt.step(s)!;
    if (!stepFires(st.w, this.num('density'), this.num('prob'), Math.random())) return;
    const p = this.env.patch();
    let midi: number;
    if (this.str('mode') === 'drums') {
      midi = DRUM_MIDI[DRUM_LANES[((st.deg % 6) + 6) % 6]];
    } else {
      const root = this.env.chordRoot(tick.globalStep);
      const r = root > 4 ? root - scaleLength(p.scale) : root;
      midi = degreeToMidi(p.key, p.scale, r + st.deg, this.num('octave') + st.oct);
    }
    const [t, vel] = humanize(tick.time, st.acc ? 1 : 0.7, p.groove);
    this.env.emitNote(this.id, 'nout', { time: t, midi, vel, dur: st.len * tick.dur * this.num('gate'), slide: st.slide, accent: st.acc });
    this.env.activity(this.id, t, s);
  }
}

export class LfoModule extends EngineModule {
  private out: GainNode;
  private src?: OscillatorNode | ConstantSourceNode;
  private analyser: AnalyserNode;
  private buf = new Float32Array(32);

  constructor(id: string, env: EngineEnv) {
    super(id, 'lfo', env);
    this.out = this.ctx.createGain();
    this.analyser = this.ctx.createAnalyser();
    this.analyser.fftSize = 32;
    this.out.connect(this.analyser);
    this.outputs.out = this.out;
  }

  private freq(): number {
    return this.env.patch().bpm / 60 / Number(this.str('rate'));
  }

  private build(at = this.ctx.currentTime) {
    if (this.src) {
      this.src.stop(at);
      const old = this.src;
      setTimeout(() => old.disconnect(), Math.max(0, (at - this.ctx.currentTime) * 1000) + 100);
    }
    const shape = this.str('shape');
    if (shape === 'random') {
      const c = this.ctx.createConstantSource();
      c.offset.value = 0;
      this.src = c;
    } else {
      const o = this.ctx.createOscillator();
      o.type = oscType(shape);
      o.frequency.value = this.freq();
      this.src = o;
    }
    this.src.connect(this.out);
    this.src.start(at);
  }

  protected apply(prev?: ModuleState) {
    if (this.changed(prev, 'shape')) this.build();
    else if (this.changed(prev, 'rate')) this.onGlobal();
    glideTo(this.out.gain, this.num('depth'), this.ctx, 0.03);
  }

  onGlobal() {
    if (this.src instanceof OscillatorNode) glideTo(this.src.frequency, this.freq(), this.ctx, 0.05);
  }

  onStart(time: number) {
    this.build(time); // phase-align to the downbeat
  }

  onStep(tick: Tick) {
    const per = Math.max(1, Math.round(Number(this.str('rate')) * 4));
    if (tick.globalStep % per !== 0) return;
    if (this.src instanceof ConstantSourceNode) this.src.offset.setTargetAtTime(Math.random() * 2 - 1, tick.time, 0.004);
    this.env.activity(this.id, tick.time, 0);
  }

  /** current modulation value (-1..1) for the UI */
  meter(): number {
    this.analyser.getFloatTimeDomainData(this.buf);
    return this.buf[this.buf.length - 1] / Math.max(0.001, this.num('depth'));
  }

  dispose() {
    super.dispose();
    this.src?.stop();
  }
}

export class OutputModule extends EngineModule {
  constructor(id: string, env: EngineEnv) {
    super(id, 'output', env);
    const g = this.ctx.createGain();
    g.connect(env.masterInput);
    this.inputs.in = g;
  }
  protected apply() {}
}
