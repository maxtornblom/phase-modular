// Engine-neutral patch semantics. These pure functions are the spec that every engine (Web Audio, native C++)
// must reproduce; the native core mirrors them in phase/Semantics.h. No Web Audio / DOM dependencies here.
import { portDef } from './moduleSpecs';
import { partAtBar, songTotalBars } from './song';
import type { DrumLane, ModuleType, Song } from './types';

/** Probability that a pattern step with importance w fires at the given density / randomness. */
export function stepFires(w: number, density: number, randomness: number, rnd: number): boolean {
  if (w <= 0) return false;
  const p = Math.min(1, Math.max(0, (w + density - 1) * 4));
  const det = p >= 0.5 ? 1 : 0;
  return rnd < det + (p - det) * randomness;
}

/**
 * Groove humanization: small timing jitter and velocity variation. `rnd` is called twice, in this order:
 * timing jitter first, velocity second.
 */
export function humanize(time: number, vel: number, groove: number, tight = false, rnd: () => number = Math.random): [number, number] {
  const jitter = (rnd() - 0.5) * groove * (tight ? 0.004 : 0.014);
  const v = vel * (1 - groove * 0.35 * rnd());
  return [Math.max(0, time + jitter), v];
}

/** MIDI note each drum lane responds to (and that the sequencer emits for drum targets). */
export const DRUM_MIDI: Record<DrumLane, number> = { kick: 36, snare: 38, clap: 39, chh: 42, ohh: 46, perc: 37 };

/** Chord root (scale degree) at a master 16th-note step. */
export function chordRootAt(h: { progression: number[]; barsPerChord: number }, globalStep: number): number {
  const idx = Math.floor(globalStep / (16 * Math.max(1, h.barsPerChord))) % h.progression.length;
  return h.progression[idx] ?? 0;
}

/** Song mode is active when enabled (or forced, e.g. during a song export) and the song has bars. */
export function songActive(song: Pick<Song, 'enabled' | 'parts'> | undefined, override = false): boolean {
  return !!song && (song.enabled || override) && songTotalBars(song) > 0;
}

/** Song bar (0..total-1) a master bar maps to, or null when song mode is off. `origin` = master bar where song bar 0 sounds. */
export function songBarAt(song: Pick<Song, 'enabled' | 'parts'> | undefined, bar: number, origin = 0, override = false): number | null {
  if (!song || !songActive(song, override)) return null;
  const total = songTotalBars(song);
  return (((bar - origin) % total) + total) % total;
}

/** Gate gain (1 or 0) a track should have during a master bar. */
export function gateTargetAt(song: Pick<Song, 'enabled' | 'parts'> | undefined, moduleId: string, bar: number, origin = 0, override = false): number {
  const sb = songBarAt(song, bar, origin, override);
  if (sb === null || !song) return 1;
  return partAtBar(song, sb)?.part.muted.includes(moduleId) ? 0 : 1;
}

/** Seconds per 16th-note step. */
export function stepDur(bpm: number): number {
  return 60 / bpm / 4;
}

/** Swing delay (seconds) for a step: odd steps are pushed late by swing * 0.42 of a step. */
export function swingOffset(globalStep: number, swing: number, dur: number): number {
  return globalStep % 2 === 1 ? swing * 0.42 * dur : 0;
}

/** A cable is routable when both ports exist with the right directions and the same signal type. */
export function cableIsValid(fromType: ModuleType, fromPort: string, toType: ModuleType, toPort: string): boolean {
  const out = portDef(fromType, fromPort, 'out');
  const inp = portDef(toType, toPort, 'in');
  return !!out && !!inp && out.type === inp.type;
}
