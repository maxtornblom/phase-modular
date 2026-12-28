// App-level settings (not stored in patches).
import { GENRES } from './genres';
export type LookaheadMode = 'low' | 'balanced' | 'stable';
export const LOOKAHEAD_SECONDS: Record<LookaheadMode, number> = { low: 0.12, balanced: 0.25, stable: 0.4 };

export interface AppSettings {
  version: 1;
  /** 0..1 monitor gain after the master bus; not in exports */
  outputLevel: number;
  exportBars: 4 | 8 | 16 | 32 | 64 | 'song';
  lookahead: LookaheadMode;
  startupGenre: string;
  partBars: 4 | 8 | 16 | 32;
  randomizeRespectsHarmonyLock: boolean;
  /** 0.25..4 */
  knobSensitivity: number;
  cableStyle: 'curved' | 'straight' | 'tidy';
  /** 'each': every cable its own colour; 'signal': by what it carries (audio, notes, clock ...) */
  cableColors: 'each' | 'signal';
  /** a click on every beat, in the speakers only */
  metronome: boolean;
  showMeters: boolean;
  /** the sound display (scope and spectrum) in the bottom bar */
  showScope: boolean;
  uiScale: 0.8 | 0.9 | 1 | 1.1 | 1.25 | 1.5;
  autosave: boolean;
  /** ask GitHub for a new version at start */
  checkUpdates: boolean;
  /** styles that come in kinds (generate/characters.ts): the one Random keeps to, by style; none = any of them */
  kinds: Record<string, string>;
}

export const DEFAULT_SETTINGS: AppSettings = {
  version: 1,
  outputLevel: 1,
  exportBars: 16,
  lookahead: 'balanced',
  startupGenre: 'minimal',
  partBars: 8,
  randomizeRespectsHarmonyLock: true,
  knobSensitivity: 1,
  cableStyle: 'curved',
  cableColors: 'each',
  metronome: false,
  showMeters: true,
  showScope: true,
  uiScale: 1,
  autosave: true,
  checkUpdates: true,
  kinds: {},
};

function num(v: unknown, lo: number, hi: number, def: number): number {
  const n = typeof v === 'number' ? v : NaN;
  return Number.isFinite(n) ? Math.min(hi, Math.max(lo, n)) : def;
}
function oneOf<T>(v: unknown, allowed: readonly T[], def: T): T {
  return allowed.includes(v as T) ? (v as T) : def;
}
function bool(v: unknown, def: boolean): boolean {
  return typeof v === 'boolean' ? v : def;
}

/** Never throws; fills gaps from defaults and snaps everything to valid values. */
export function normalizeSettings(raw: unknown): AppSettings {
  const d = DEFAULT_SETTINGS;
  const r: Record<string, unknown> = raw && typeof raw === 'object' && !Array.isArray(raw) ? (raw as Record<string, unknown>) : {};
  return {
    version: 1,
    outputLevel: num(r.outputLevel, 0, 1, d.outputLevel),
    exportBars: oneOf<AppSettings['exportBars']>(r.exportBars, [4, 8, 16, 32, 64, 'song'], d.exportBars),
    lookahead: oneOf<LookaheadMode>(r.lookahead, ['low', 'balanced', 'stable'], d.lookahead),
    startupGenre: typeof r.startupGenre === 'string' && GENRES.some((g) => g.id === r.startupGenre) ? r.startupGenre : d.startupGenre,
    partBars: oneOf<AppSettings['partBars']>(r.partBars, [4, 8, 16, 32], d.partBars),
    randomizeRespectsHarmonyLock: bool(r.randomizeRespectsHarmonyLock, d.randomizeRespectsHarmonyLock),
    knobSensitivity: num(r.knobSensitivity, 0.25, 4, d.knobSensitivity),
    cableStyle: oneOf<AppSettings['cableStyle']>(r.cableStyle, ['curved', 'straight', 'tidy'], d.cableStyle),
    cableColors: oneOf<AppSettings['cableColors']>(r.cableColors, ['each', 'signal'], d.cableColors),
    metronome: bool(r.metronome, d.metronome),
    showMeters: bool(r.showMeters, d.showMeters),
    showScope: bool(r.showScope, d.showScope),
    uiScale: oneOf<AppSettings['uiScale']>(r.uiScale, [0.8, 0.9, 1, 1.1, 1.25, 1.5], d.uiScale),
    autosave: bool(r.autosave, d.autosave),
    checkUpdates: bool(r.checkUpdates, d.checkUpdates),
    kinds: r.kinds && typeof r.kinds === 'object' && !Array.isArray(r.kinds) ? Object.fromEntries(Object.entries(r.kinds).filter(([, v]) => typeof v === 'string' && v !== '')) : {},
  };
}
