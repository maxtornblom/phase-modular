import { DRUM_LANES, type DrumLane, type DrumPattern, type NoteEvent } from '../../core/types';
import type { EngineModuleState as ModuleState } from '../../engine-client/protocol';
import { clap, hat, kick, perc, snare, type Hit } from '../synth/drumVoices';
import { glideTo, holdAt, shaperCurve } from '../synth/util';
import { DRUM_MIDI, humanize, stepFires } from '../../core/semantics';
import { EngineModule, type Tick } from './base';

export { DRUM_MIDI };

const LEVEL_PARAM: Record<DrumLane, string> = {
  kick: 'kickLevel',
  snare: 'snareLevel',
  clap: 'clapLevel',
  chh: 'hatLevel',
  ohh: 'ohhLevel',
  perc: 'percLevel',
};

function clonePattern(p: DrumPattern): DrumPattern {
  const lanes = {} as DrumPattern['lanes'];
  for (const l of DRUM_LANES) lanes[l] = { w: [...p.lanes[l].w], v: [...p.lanes[l].v] };
  return { ...p, lanes };
}

export class DrumsModule extends EngineModule {
  private out: GainNode;
  private bus = {} as Record<DrumLane, GainNode>;
  private kickShaper: WaveShaperNode;
  private openHat?: Hit;
  private runtime?: DrumPattern;

  constructor(id: string, env: ConstructorParameters<typeof EngineModule>[2]) {
    super(id, 'drums', env);
    const ctx = this.ctx;
    this.out = ctx.createGain();
    this.kickShaper = ctx.createWaveShaper();
    this.kickShaper.oversample = '2x';
    for (const l of DRUM_LANES) {
      const g = ctx.createGain();
      this.bus[l] = g;
      if (l === 'kick') g.connect(this.kickShaper).connect(this.out);
      else g.connect(this.out);
    }
    this.outputs.out = this.out;
  }

  protected apply(prev?: ModuleState) {
    for (const l of DRUM_LANES) glideTo(this.bus[l].gain, this.num(LEVEL_PARAM[l]), this.ctx);
    glideTo(this.out.gain, this.num('level'), this.ctx);
    if (this.changed(prev, 'kickDrive')) this.kickShaper.curve = shaperCurve(this.num('kickDrive') * 0.6, 'soft');
    if (!prev || prev.pattern !== this.state.pattern) this.runtime = undefined;
  }

  private base(): DrumPattern | undefined {
    const p = this.state.pattern;
    return p && p.kind === 'drums' ? p : undefined;
  }

  /** Per-bar variation: ghost notes, dropped hits and fills, derived from the saved base pattern. */
  private vary(bar: number) {
    const base = this.base();
    if (!base) return;
    const v = this.num('variation');
    const rt = clonePattern(base);
    const len = rt.length;
    for (const l of ['chh', 'perc', 'snare', 'ohh'] as DrumLane[]) {
      if (Math.random() < v * 0.6) {
        const s = Math.floor(Math.random() * len);
        rt.lanes[l].w[s] = Math.max(rt.lanes[l].w[s], 0.85);
        rt.lanes[l].v[s] = 0.45 + Math.random() * 0.3;
      }
      if (Math.random() < v * 0.3) {
        const s = Math.floor(Math.random() * len);
        if (s % 4 !== 0) rt.lanes[l].w[s] = 0;
      }
    }
    if (bar % 8 === 7 && Math.random() < v * 1.6) {
      const lane: DrumLane = Math.random() < 0.5 ? 'snare' : 'clap';
      for (let s = len - 4; s < len; s++) {
        if (Math.random() < 0.8) {
          rt.lanes[lane].w[s] = 1;
          rt.lanes[lane].v[s] = 0.5 + (s - (len - 4)) * 0.12;
        }
      }
    }
    if (bar % 4 === 3 && Math.random() < v) {
      rt.lanes.ohh.w[len - 2] = 1;
      rt.lanes.ohh.v[len - 2] = 0.8;
    }
    this.runtime = rt;
  }

  onClock(tick: Tick) {
    const base = this.base();
    if (!base) return;
    const step = tick.index % base.length;
    if (step === 0 || !this.runtime) this.vary(Math.floor(tick.index / base.length));
    const pat = this.runtime!;
    const dens = this.num('density');
    const prob = this.num('prob');
    const groove = this.env.patch().groove;
    for (const lane of DRUM_LANES) {
      const w = pat.lanes[lane].w[step];
      if (!stepFires(w, dens, prob, Math.random())) continue;
      const [t, vel] = humanize(tick.time, pat.lanes[lane].v[step] || 0.8, groove, lane === 'kick');
      this.trigger(lane, t, vel);
    }
    this.env.activity(this.id, tick.time, step);
  }

  onNote(_port: string, ev: NoteEvent) {
    const lane = (Object.keys(DRUM_MIDI) as DrumLane[]).find((l) => DRUM_MIDI[l] === ev.midi) ?? 'perc';
    this.trigger(lane, ev.time, ev.vel);
    this.env.activity(this.id, ev.time, -1);
  }

  trigger(lane: DrumLane, t: number, vel: number) {
    const ctx = this.ctx;
    const dest = this.bus[lane];
    const noise = this.env.noise;
    let hit: Hit;
    switch (lane) {
      case 'kick':
        hit = kick(ctx, noise, dest, t, vel, this.num('kickTune'), this.num('kickDecay'));
        break;
      case 'snare':
        hit = snare(ctx, noise, dest, t, vel, this.num('snareTone'));
        break;
      case 'clap':
        hit = clap(ctx, noise, dest, t, vel);
        break;
      case 'chh':
        if (this.openHat) {
          holdAt(this.openHat.gain.gain, t);
          this.openHat.gain.gain.setTargetAtTime(0, t, 0.008);
          this.openHat = undefined;
        }
        hit = hat(ctx, noise, dest, t, vel * 0.8, 0.025 + this.num('hatDecay') * 0.12, this.num('hatTone'));
        break;
      case 'ohh':
        hit = hat(ctx, noise, dest, t, vel * 0.7, 0.15 + this.num('hatDecay') * 0.6, this.num('hatTone'));
        this.openHat = hit;
        break;
      default:
        hit = perc(ctx, dest, t, vel, this.num('percTune'));
    }
    this.addVoice(hit.gain, hit.sources);
  }
}
