// Procedural drum voices. Each returns the gain node and sources it created.

export interface Hit {
  gain: GainNode;
  sources: AudioScheduledSourceNode[];
}

const EPS = 0.0001;

function noiseSrc(ctx: BaseAudioContext, noise: AudioBuffer, t: number, len: number): AudioBufferSourceNode {
  const s = ctx.createBufferSource();
  s.buffer = noise;
  s.loop = true;
  s.loopEnd = noise.duration;
  s.start(t, Math.random() * (noise.duration - 0.5));
  s.stop(t + len);
  return s;
}

export function kick(ctx: BaseAudioContext, noise: AudioBuffer, dest: AudioNode, t: number, vel: number, tune: number, decay: number): Hit {
  const o = ctx.createOscillator();
  o.type = 'sine';
  o.frequency.setValueAtTime(tune * 6, t);
  o.frequency.exponentialRampToValueAtTime(tune * 1.7, t + 0.025);
  o.frequency.exponentialRampToValueAtTime(tune, t + 0.11);
  const g = ctx.createGain();
  g.gain.setValueAtTime(EPS, t);
  g.gain.exponentialRampToValueAtTime(vel, t + 0.003);
  g.gain.setValueAtTime(vel, t + 0.02);
  g.gain.exponentialRampToValueAtTime(EPS, t + decay);
  o.connect(g).connect(dest);
  o.start(t);
  o.stop(t + decay + 0.02);
  // transient click
  const c = noiseSrc(ctx, noise, t, 0.02);
  const hp = ctx.createBiquadFilter();
  hp.type = 'highpass';
  hp.frequency.value = 2500;
  const cg = ctx.createGain();
  cg.gain.setValueAtTime(vel * 0.35, t);
  cg.gain.exponentialRampToValueAtTime(EPS, t + 0.012);
  c.connect(hp).connect(cg).connect(dest);
  return { gain: g, sources: [c, o] };
}

export function snare(ctx: BaseAudioContext, noise: AudioBuffer, dest: AudioNode, t: number, vel: number, tone: number): Hit {
  const out = ctx.createGain();
  out.gain.value = 1;
  out.connect(dest);
  const o = ctx.createOscillator();
  o.type = 'triangle';
  o.frequency.setValueAtTime(190 + tone * 90, t);
  o.frequency.exponentialRampToValueAtTime(150 + tone * 40, t + 0.05);
  const og = ctx.createGain();
  og.gain.setValueAtTime(vel * 0.7, t);
  og.gain.exponentialRampToValueAtTime(EPS, t + 0.09);
  o.connect(og).connect(out);
  const nlen = 0.12 + tone * 0.14;
  const n = noiseSrc(ctx, noise, t, nlen + 0.02);
  const hp = ctx.createBiquadFilter();
  hp.type = 'highpass';
  hp.frequency.value = 900 + tone * 2200;
  const ng = ctx.createGain();
  ng.gain.setValueAtTime(vel * 0.8, t);
  ng.gain.exponentialRampToValueAtTime(EPS, t + nlen);
  n.connect(hp).connect(ng).connect(out);
  o.start(t);
  o.stop(t + 0.1);
  return { gain: out, sources: [o, n] };
}

export function clap(ctx: BaseAudioContext, noise: AudioBuffer, dest: AudioNode, t: number, vel: number): Hit {
  const n = noiseSrc(ctx, noise, t, 0.35);
  const bp = ctx.createBiquadFilter();
  bp.type = 'bandpass';
  bp.frequency.value = 1150;
  bp.Q.value = 1.2;
  const g = ctx.createGain();
  g.gain.setValueAtTime(EPS, t);
  for (let i = 0; i < 3; i++) {
    const s = t + i * 0.011;
    g.gain.setValueAtTime(vel, s);
    g.gain.exponentialRampToValueAtTime(vel * 0.15, s + 0.009);
  }
  g.gain.setValueAtTime(vel * 0.9, t + 0.034);
  g.gain.exponentialRampToValueAtTime(EPS, t + 0.3);
  n.connect(bp).connect(g).connect(dest);
  return { gain: g, sources: [n] };
}

const HAT_RATIOS = [2, 3, 4.16, 5.43, 6.79, 8.21];

export function hat(ctx: BaseAudioContext, noise: AudioBuffer, dest: AudioNode, t: number, vel: number, decay: number, tone: number): Hit {
  const base = 40 * (0.8 + tone * 0.6);
  const bp = ctx.createBiquadFilter();
  bp.type = 'bandpass';
  bp.frequency.value = 9000 + tone * 3000;
  bp.Q.value = 0.8;
  const hp = ctx.createBiquadFilter();
  hp.type = 'highpass';
  hp.frequency.value = 6500;
  const g = ctx.createGain();
  g.gain.setValueAtTime(EPS, t);
  g.gain.exponentialRampToValueAtTime(vel, t + 0.002);
  g.gain.exponentialRampToValueAtTime(EPS, t + decay);
  const metal = ctx.createGain();
  metal.gain.value = 0.25;
  const sources: AudioScheduledSourceNode[] = [];
  for (const r of HAT_RATIOS) {
    const o = ctx.createOscillator();
    o.type = 'square';
    o.frequency.value = base * r;
    o.connect(metal);
    o.start(t);
    o.stop(t + decay + 0.02);
    sources.push(o);
  }
  const n = noiseSrc(ctx, noise, t, decay + 0.02);
  const ng = ctx.createGain();
  ng.gain.value = 0.5;
  n.connect(ng).connect(bp);
  metal.connect(bp);
  bp.connect(hp).connect(g).connect(dest);
  sources.push(n);
  return { gain: g, sources };
}

export function perc(ctx: BaseAudioContext, dest: AudioNode, t: number, vel: number, tune: number): Hit {
  const f = 160 + tune * 700;
  const car = ctx.createOscillator();
  car.type = 'sine';
  car.frequency.setValueAtTime(f * 1.5, t);
  car.frequency.exponentialRampToValueAtTime(f, t + 0.03);
  const mod = ctx.createOscillator();
  mod.type = 'sine';
  mod.frequency.value = f * 1.41;
  const mg = ctx.createGain();
  mg.gain.setValueAtTime(f * 2.5, t);
  mg.gain.exponentialRampToValueAtTime(1, t + 0.06);
  mod.connect(mg).connect(car.frequency);
  const g = ctx.createGain();
  const dec = 0.08 + (1 - tune) * 0.15;
  g.gain.setValueAtTime(EPS, t);
  g.gain.exponentialRampToValueAtTime(vel * 0.8, t + 0.002);
  g.gain.exponentialRampToValueAtTime(EPS, t + dec);
  car.connect(g).connect(dest);
  mod.start(t);
  car.start(t);
  mod.stop(t + dec + 0.02);
  car.stop(t + dec + 0.02);
  return { gain: g, sources: [mod, car] };
}
