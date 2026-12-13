import { chordDegrees, degreeToMidi, midiToHz, scaleLength } from '../../core/theory';
import type { EngineModuleState as ModuleState } from '../../engine-client/protocol';
import type { NoteEvent } from '../../core/types';
import { adsr, glideTo, holdAt, oscType } from '../synth/util';
import { humanize, stepFires } from '../../core/semantics';
import { EngineModule, type EngineEnv, type Tick } from './base';
import { NoteRuntime } from './noteRuntime';

interface Mono {
  vca: GainNode;
  srcs: OscillatorNode[];
  end: number;
}

export class LeadModule extends EngineModule {
  private filter: BiquadFilterNode;
  private amp: GainNode;
  private pitchBus: GainNode;
  private lfo: OscillatorNode;
  private lfoGain: GainNode;
  private lfoDest?: string;
  private rt = new NoteRuntime();
  private arpIdx = 0;
  private mono?: Mono;

  constructor(id: string, env: EngineEnv) {
    super(id, 'lead', env);
    const ctx = this.ctx;
    this.filter = ctx.createBiquadFilter();
    this.filter.type = 'lowpass';
    this.amp = ctx.createGain();
    this.filter.connect(this.amp);
    this.pitchBus = ctx.createGain();
    const cut = ctx.createGain();
    cut.gain.value = 2400;
    cut.connect(this.filter.detune);
    const pitch = ctx.createGain();
    pitch.gain.value = 1200;
    pitch.connect(this.pitchBus);
    this.lfo = ctx.createOscillator();
    this.lfoGain = ctx.createGain();
    this.lfo.connect(this.lfoGain);
    this.lfo.start();
    this.inputs.cut = cut;
    this.inputs.pitch = pitch;
    this.outputs.out = this.amp;
  }

  protected apply(prev?: ModuleState) {
    const ctx = this.ctx;
    this.filter.Q.setTargetAtTime(this.num('res'), ctx.currentTime, 0.02);
    if (this.changed(prev, 'cutoff')) glideTo(this.filter.frequency, this.num('cutoff'), ctx);
    glideTo(this.amp.gain, this.num('level'), ctx);
    glideTo(this.lfo.frequency, this.num('modRate'), ctx);
    const dest = this.str('modDest');
    if (dest !== this.lfoDest) {
      this.lfoGain.disconnect();
      if (dest === 'pitch') this.lfoGain.connect(this.pitchBus);
      else this.lfoGain.connect(this.filter.detune);
      this.lfoDest = dest;
    }
    glideTo(this.lfoGain.gain, this.num('modDepth') * (dest === 'pitch' ? 50 : 2400), ctx);
    this.rt.sync(this.state.pattern);
  }

  onClock(tick: Tick) {
    if (this.connected.has('note')) return;
    const len = this.rt.length;
    if (!len) return;
    const s = tick.index % len;
    if (s === 0) this.rt.evolve(this.num('variation'));
    const st = this.rt.step(s)!;
    if (!stepFires(st.w, this.num('density'), this.num('prob'), Math.random())) return;
    const p = this.env.patch();
    const root = this.env.chordRoot(tick.globalStep);
    const r = root > 4 ? root - scaleLength(p.scale) : root;
    const oct = this.num('octave');
    const [t, vel] = humanize(tick.time, st.acc ? 1 : 0.8, p.groove);
    const mode = this.str('mode');
    const notes: number[] = [];
    let dur = st.len * tick.dur * 0.9;
    if (mode === 'stab') {
      for (const d of chordDegrees(r + st.deg, 3)) notes.push(degreeToMidi(p.key, p.scale, d, oct + st.oct));
      dur = st.len * tick.dur * 0.7;
    } else if (mode === 'arp') {
      const tones = chordDegrees(r, 4);
      const up = [...tones, ...tones.map((d) => d + scaleLength(p.scale))];
      const dir = this.str('arpDir');
      const seq = dir === 'down' ? [...up].reverse() : dir === 'updown' ? [...up, ...up.slice(1, -1).reverse()] : up;
      const deg = dir === 'random' ? up[Math.floor(Math.random() * up.length)] : seq[this.arpIdx++ % seq.length];
      notes.push(degreeToMidi(p.key, p.scale, deg, oct + st.oct));
      dur = tick.dur * 0.9;
    } else {
      notes.push(degreeToMidi(p.key, p.scale, r + st.deg, oct + st.oct));
    }
    this.filterEnv(t, st.acc);
    for (const midi of notes) {
      const ev: NoteEvent = { time: t, midi, vel, dur, accent: st.acc };
      this.voice(ev, notes.length === 1);
      this.env.emitNote(this.id, 'nout', ev);
    }
    this.env.activity(this.id, t, s);
  }

  onNote(_port: string, ev: NoteEvent) {
    const e = { ...ev, midi: ev.midi + 12 * (this.num('octave') - 4) };
    this.filterEnv(e.time, !!e.accent);
    this.voice(e, true);
    this.env.emitNote(this.id, 'nout', e);
    this.env.activity(this.id, e.time, -1);
  }

  private filterEnv(t: number, accent: boolean) {
    const cut = this.num('cutoff');
    const f = this.filter.frequency;
    holdAt(f, t);
    f.setValueAtTime(Math.min(18000, cut * (1 + this.num('envAmt') * (accent ? 9 : 6))), t);
    f.setTargetAtTime(cut, t + 0.003, Math.max(0.01, this.num('decay') / 2.5));
  }

  private voice(ev: NoteEvent, mono: boolean) {
    const ctx = this.ctx;
    const t = Math.max(ev.time, ctx.currentTime);
    if (mono && this.mono && this.mono.end > t) {
      holdAt(this.mono.vca.gain, t);
      this.mono.vca.gain.setTargetAtTime(0, t, 0.006);
      this.mono.srcs.forEach((o) => o.stop(t + 0.06));
    }
    const freq = midiToHz(ev.midi);
    const det = this.num('detune');
    const vca = ctx.createGain();
    const srcs: OscillatorNode[] = [];
    const carriers: OscillatorNode[] = [];
    const mk = (type: string, cents: number, gain: number) => {
      const o = ctx.createOscillator();
      o.type = oscType(type);
      o.frequency.value = freq;
      o.detune.value = cents;
      this.pitchBus.connect(o.detune);
      const g = ctx.createGain();
      g.gain.value = gain;
      o.connect(g).connect(vca);
      srcs.push(o);
      carriers.push(o);
    };
    const w2 = this.str('wave2');
    mk(this.str('wave'), -det / 2, w2 === 'none' ? 1 : 0.6);
    if (w2 !== 'none') mk(w2, det / 2, 0.5);
    const fmAmt = this.num('fmAmt');
    if (fmAmt > 0.001) {
      const mod = ctx.createOscillator();
      mod.type = 'sine';
      mod.frequency.value = freq * this.num('fmRatio');
      this.pitchBus.connect(mod.detune);
      const fmGain = ctx.createGain();
      fmGain.gain.value = fmAmt * freq * 3;
      mod.connect(fmGain);
      for (const carrier of carriers) fmGain.connect(carrier.frequency);
      srcs.push(mod);
    }
    vca.connect(this.filter);
    const end = adsr(vca.gain, t, ev.dur, this.num('attack'), this.num('decay'), this.num('sustain'), this.num('release'), ev.vel * 0.35);
    for (const o of srcs) {
      o.start(t);
      o.stop(end);
      o.addEventListener('ended', () => {
        try {
          this.pitchBus.disconnect(o.detune);
        } catch {
          /* already gone */
        }
      });
    }
    if (mono) this.mono = { vca, srcs, end: t + ev.dur };
    this.addVoice(vca, srcs);
  }

  onStop() {
    super.onStop();
    this.mono = undefined;
    this.arpIdx = 0;
  }

  dispose() {
    super.dispose();
    this.lfo.stop();
  }
}
