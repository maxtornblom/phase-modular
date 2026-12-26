// The knobs of the mixer: what they are called, how far they go and what they are when nobody touched them. (No imports but types: the
// automation, the song and the channels all build on this.)
import type { ChannelState, MasterState, MixerFx, Patch } from './types';

/** The channel of everything that belongs to no part. */
export const REST = 'rest' as const;

/** Id of a channel's knobs in `values` and setParam: `strip:<channel>`; the shared effects are `strip:fx`. */
export const STRIP = 'strip:';
export const FX = 'fx';
/** The master's knobs, for the song to turn: `strip:master`. They are kept in `Patch.master`, not in the mixer. */
export const MASTER = 'master';

export type Range = readonly [lo: number, hi: number, neutral: number];
export const CHANNEL_RANGE: Record<keyof ChannelState, Range> = {
  gain: [0, 2, 1], pan: [-1, 1, 0], lowcut: [20, 500, 20], low: [-12, 12, 0], mid: [-12, 12, 0], midfreq: [100, 8000, 1000], high: [-12, 12, 0], comp: [0, 1, 0], reverb: [0, 1, 0], delay: [0, 1, 0],
};
/** (the ranges of the Reverb and Delay modules, which make these sounds) */
export const FX_RANGE: Record<Exclude<keyof MixerFx, 'dlyTime'>, Range> = {
  revSize: [0.3, 10, 3], revDamp: [0, 1, 0.4], revPre: [0, 0.2, 0.02], revLevel: [0, 2, 1], dlyFeedback: [0, 0.76, 0.45], dlyTone: [400, 12000, 3500], dlyLevel: [0, 2, 1],
};
/** (the knobs of the bottom bar) */
export const MASTER_RANGE: Record<keyof MasterState, Range> = { volume: [0, 1, 0.8], lowcut: [10, 400, 25], highcut: [1000, 20000, 18000], drive: [0, 1, 0.1], glue: [0, 1, 0.4] };
export const DELAY_TIME = '0.75';

const keysOf = <T extends object>(o: T) => Object.keys(o) as (keyof T)[];
const neutral = <K extends string>(range: Record<K, Range>) => Object.fromEntries(keysOf(range).map((k) => [k, range[k][2]])) as Record<K, number>;
export const channelState = (p: Pick<Patch, 'mixer'>, id: string): ChannelState => ({ ...neutral(CHANNEL_RANGE), ...p.mixer?.channels?.[id] });
export const fxState = (p: Pick<Patch, 'mixer'>): MixerFx => ({ ...neutral(FX_RANGE), dlyTime: DELAY_TIME, ...p.mixer?.fx });

/** The channel whose knobs an id stands for (`strip:<channel>`), or null for a module. */
export const channelOf = (id: string): string | null => (id.startsWith(STRIP) ? id.slice(STRIP.length) : null);
/** Whether the module or the channel behind an id is (still) there. Racks count as there: they are not modules. */
export function idFits(id: string, has: (module: string) => boolean): boolean {
  const ch = channelOf(id);
  return ch === null ? has(id) : ch === FX || ch === MASTER || ch === REST || ch.startsWith('rack:') || has(ch);
}

const LABELS: Record<keyof ChannelState | Exclude<keyof MixerFx, 'dlyTime'> | keyof MasterState, string> = {
  volume: 'Volume', highcut: 'High cut', drive: 'Drive', glue: 'Glue',
  gain: 'Channel level', pan: 'Pan', lowcut: 'Low cut', low: 'EQ low', mid: 'EQ mid', midfreq: 'EQ mid Hz', high: 'EQ high', comp: 'Compressor', reverb: 'Reverb send', delay: 'Delay send',
  revSize: 'Reverb size', revDamp: 'Reverb damping', revPre: 'Reverb pre-delay', revLevel: 'Reverb level', dlyFeedback: 'Delay feedback', dlyTone: 'Delay tone', dlyLevel: 'Delay level',
};
export interface StripKnob {
  id: string;
  label: string;
  def: number;
  min: number;
  max: number;
  curve?: 'exp';
}
/** The mixer knobs that can be automated. (A new reverb size builds the whole room anew: not while it plays.) */
export function stripKnobs(channel: string): StripKnob[] {
  const range: Record<string, Range> = channel === FX ? FX_RANGE : channel === MASTER ? MASTER_RANGE : CHANNEL_RANGE;
  return Object.entries(range)
    .filter(([id]) => id !== 'revSize')
    .map(([id, [min, max, def]]) => ({ id, label: LABELS[id as keyof typeof LABELS], def, min, max, ...(['lowcut', 'highcut', 'midfreq', 'dlyTone'].includes(id) ? { curve: 'exp' as const } : {}) }));
}
