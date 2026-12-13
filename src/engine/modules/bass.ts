import { degreeToMidi, midiToHz, scaleLength } from '../../core/theory';
import type { EngineModuleState as ModuleState } from '../../engine-client/protocol';
import type { NoteEvent } from '../../core/types';
import { glideTo, holdAt, shaperCurve, oscType } from '../synth/util';
import { humanize, stepFires } from '../../core/semantics';
import { EngineModule, type EngineEnv, type Tick } from './base';
import { NoteRuntime } from './noteRuntime';

interface BassVoice {
  osc: OscillatorNode;
  sub: OscillatorNode;
  vca: GainNode;
  end: number;
}

export class BassModule extends EngineModule {
  private filter: BiquadFilterNode;
  private shaper: WaveShaperNode;
  private post: GainNode;
  private slide?: BassVoice;
  private last?: BassVoice;
  private rt = new NoteRuntime();

  constructor(id: string, env: EngineEnv) {
    super(id, 'bass', env);
    const ctx = this.ctx;
    this.filter = ctx.createBiquadFilter();
    this.filter.type = 'lowpass';
    this.shaper = ctx.createWaveShaper();
    this.shaper.oversample = '2x';
    this.post = ctx.createGain();
    this.filter.connect(this.shaper).connect(this.post);
    const cut = ctx.createGain();
    cut.gain.value = 2400; // ±2 octaves in cents at full LFO depth
    cut.connect(this.filter.detune);
    this.inputs.cut = cut;
    this.outputs.out = this.post;
  }

  protected apply(prev?: ModuleState) {
    const ctx = this.ctx;
    this.filter.Q.setTargetAtTime(this.num('res'), ctx.currentTime, 0.02);
    if (this.changed(prev, 'cutoff')) glideTo(this.filter.frequency, this.num('cutoff'), ctx);
    if (this.changed(prev, 'drive')) this.shaper.curve = shaperCurve(this.num('drive'), 'soft');
    glideTo(this.post.gain, this.num('level') * (1 - this.num('drive') * 0.45), ctx);
    this.rt.sync(this.state.pattern);
  }

  onClock(tick: Tick) {
    if (this.connected.has('note')) return;
    const len = this.rt.length;
    if (!len) return;
    const s = tick.index % len;
    if (s === 0) this.rt.evolve(this.num('variation'));
    const st = this.rt.step(s)!;
    if (!stepFires(st.w, this.num('density'), this.num('prob'), Math.random())) {
      if (this.slide && this.slide.end <= tick.time + 0.08) this.release(this.slide, this.slide.end);
      return;
    }
    const p = this.env.patch();
    const root = this.env.chordRoot(tick.globalStep);
    const r = root > 3 ? root - scaleLength(p.scale) : root;
    const midi = degreeToMidi(p.key, p.scale, r + st.deg, this.num('octave') + 1 + st.oct);
    const [t, vel] = humanize(tick.time, st.acc ? 1 : 0.72, p.groove, true);
    const ev: NoteEvent = { time: t, midi, vel, dur: st.len * tick.dur * (st.slide ? 1 : 0.85), slide: st.slide, accent: st.acc };
    this.play(ev);
    this.env.emitNote(this.id, 'nout', ev);
    this.env.activity(this.id, t, s);
  }

  onNote(_port: string, ev: NoteEvent) {
    const shifted = { ...ev, midi: ev.midi + 12 * (this.num('octave') - 1) };
    this.play(shifted);
    this.env.emitNote(this.id, 'nout', shifted);
    this.env.activity(this.id, ev.time, -1);
  }

  private release(v: BassVoice, t: number) {
    holdAt(v.vca.gain, t);
    v.vca.gain.setTargetAtTime(0, t, 0.012);
    v.osc.stop(t + 0.15);
    v.sub.stop(t + 0.15);
    if (this.slide === v) this.slide = undefined;
  }

  private play(ev: NoteEvent) {
    const ctx = this.ctx;
    const t = Math.max(ev.time, ctx.currentTime);
    const freq = midiToHz(ev.midi);
    const cut = this.num('cutoff');
    const amt = this.num('envAmt') * (ev.accent ? 1.5 : 1);
    const f = this.filter.frequency;
    holdAt(f, t);
    f.setValueAtTime(Math.min(18000, cut * (1 + amt * 10)), t);
    f.setTargetAtTime(cut, t + 0.002, Math.max(0.01, this.num('decay') / 3));

    // continue a sliding note (303-style glide)
    const sl = this.slide;
    if (sl && Math.abs(sl.end - t) < 0.08) {
      const g = Math.max(0.004, this.num('glide') / 3);
      sl.osc.frequency.setTargetAtTime(freq, t, g);
      sl.sub.frequency.setTargetAtTime(freq / 2, t, g);
      holdAt(sl.vca.gain, t);
      sl.vca.gain.setTargetAtTime(ev.vel * 0.5, t, 0.01);
      sl.end = t + ev.dur;
      if (!ev.slide) this.release(sl, t + ev.dur);
      return;
    }
    if (sl) this.release(sl, Math.min(sl.end, t));
    if (this.last && this.last.end > t) {
      holdAt(this.last.vca.gain, t);
      this.last.vca.gain.setTargetAtTime(0, t, 0.004);
      this.last.osc.stop(t + 0.05);
      this.last.sub.stop(t + 0.05);
    }
    const osc = ctx.createOscillator();
    osc.type = oscType(this.str('wave'));
    osc.frequency.value = freq;
    const sub = ctx.createOscillator();
    sub.type = 'sine';
    sub.frequency.value = freq / 2;
    const subG = ctx.createGain();
    subG.gain.value = this.num('sub');
    const vca = ctx.createGain();
    vca.gain.setValueAtTime(0, t);
    vca.gain.linearRampToValueAtTime(ev.vel * 0.5, t + 0.004);
    osc.connect(vca);
    sub.connect(subG).connect(vca);
    vca.connect(this.filter);
    osc.start(t);
    sub.start(t);
    const v: BassVoice = { osc, sub, vca, end: t + ev.dur };
    if (ev.slide) this.slide = v;
    else this.release(v, t + ev.dur);
    this.last = v;
    this.addVoice(vca, [sub, osc]);
  }

  onStop() {
    super.onStop();
    this.slide = undefined;
    this.last = undefined;
  }
}
