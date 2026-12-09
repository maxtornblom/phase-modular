// Shared DSP helpers: noise, shaping curves, impulse responses, envelopes.

export function makeNoise(ctx: BaseAudioContext, seconds = 2): AudioBuffer {
  const len = Math.floor(ctx.sampleRate * seconds);
  const buf = ctx.createBuffer(1, len, ctx.sampleRate);
  const d = buf.getChannelData(0);
  for (let i = 0; i < len; i++) d[i] = Math.random() * 2 - 1;
  return buf;
}

export type ShapeMode = 'soft' | 'hard' | 'fold';

export function shaperCurve(drive: number, mode: ShapeMode = 'soft', n = 2048): Float32Array<ArrayBuffer> {
  const c = new Float32Array(new ArrayBuffer(n * 4));
  const k = 1 + drive * 30;
  for (let i = 0; i < n; i++) {
    const x = (i / (n - 1)) * 2 - 1;
    if (mode === 'hard') c[i] = Math.max(-1, Math.min(1, x * k * 0.5)) * 0.9;
    else if (mode === 'fold') c[i] = Math.sin(x * (1 + drive * 6) * Math.PI * 0.5) * 0.9;
    else c[i] = Math.tanh(x * k) / Math.tanh(k);
  }
  return c;
}

const irCache = new WeakMap<BaseAudioContext, Map<string, AudioBuffer>>();

/** Stereo exponentially decaying noise; damping darkens the tail over time. Cached per context. */
export function makeImpulse(ctx: BaseAudioContext, seconds: number, damp: number): AudioBuffer {
  const key = `${seconds.toFixed(1)}:${damp.toFixed(2)}`;
  if (!irCache.has(ctx)) irCache.set(ctx, new Map());
  const cache = irCache.get(ctx)!;
  const hit = cache.get(key);
  if (hit) return hit;
  const len = Math.max(1, Math.floor(ctx.sampleRate * seconds));
  const buf = ctx.createBuffer(2, len, ctx.sampleRate);
  for (let ch = 0; ch < 2; ch++) {
    const d = buf.getChannelData(ch);
    let lp = 0;
    for (let i = 0; i < len; i++) {
      const t = i / len;
      const env = Math.pow(1 - t, 2.2) * Math.exp(-t * 3);
      const a = 0.9 - damp * 0.85 * t; // one-pole coefficient falls over time → darker tail
      lp = lp + a * (Math.random() * 2 - 1 - lp);
      d[i] = lp * env;
    }
  }
  if (cache.size > 24) cache.clear();
  cache.set(key, buf);
  return buf;
}

/** Smoothly move an AudioParam to a value (no zipper noise). */
export function glideTo(p: AudioParam, v: number, ctx: BaseAudioContext, tc = 0.015) {
  if (!Number.isFinite(v)) return;
  p.cancelScheduledValues(ctx.currentTime);
  p.setTargetAtTime(v, ctx.currentTime, tc);
}

export function holdAt(p: AudioParam, t: number) {
  const anyP = p as AudioParam & { cancelAndHoldAtTime?: (t: number) => AudioParam };
  if (anyP.cancelAndHoldAtTime) anyP.cancelAndHoldAtTime(t);
  else p.cancelScheduledValues(t);
}

/** ADSR on a gain param. Returns the time the release has effectively finished. */
export function adsr(p: AudioParam, t: number, dur: number, a: number, d: number, s: number, r: number, peak: number): number {
  p.setValueAtTime(0, t);
  p.linearRampToValueAtTime(peak, t + a);
  p.setTargetAtTime(peak * s, t + a, Math.max(0.005, d / 3));
  const off = t + Math.max(dur, a);
  p.setTargetAtTime(0, off, Math.max(0.005, r / 3));
  return off + r * 1.6 + 0.05;
}

export const clamp = (v: number, lo: number, hi: number) => Math.min(hi, Math.max(lo, v));

/** Map UI wave names to Web Audio oscillator types. */
export function oscType(name: string): OscillatorType {
  if (name === 'saw' || name === 'sawtooth') return 'sawtooth';
  if (name === 'square' || name === 'triangle' || name === 'sine') return name;
  return 'sawtooth';
}
