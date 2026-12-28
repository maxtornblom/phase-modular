// The characters of krautrock and of drum & bass: tempo, scale, beat, bass, lead and chords that belong together. A rack is one of them, not a bit of each.
//  - drawCharacter: one of them for a new rack;
//  - characterOf: the one a rack already is, for whatever is added to it or rolled again.
// Both hand back the style with its ranges narrowed. A rack keeps no note of it: its beat says it (`drumStyles`; without them the beat has the name of the character).
import type { Genre } from '../genres';
import type { Rng } from '../rng';
import { SOURCE_TYPES } from '../moduleSpecs';
import type { ModuleState, Patch } from '../types';

type Character = { id: string } & Pick<Genre, 'bpm' | 'scales' | 'bassStyles'> & Partial<Genre>;

export const CHARACTERS: Character[] = [
  // stiff and stopping: a short bass figure, a voice that is not quite one
  { id: 'robot', bpm: [112, 118], scales: ['minor'], bassStyles: ['figure'], leadModes: ['cell', 'riff', 'riff'], progressions: [[0], [0, 6]], barsPerChord: [2, 4], padMoves: ['sustain', 'pulse'], bassWaves: ['saw', 'square'], leadWaves: ['square', 'saw'] },
  // weightless: sixteenths that never stop under a tune that glides
  { id: 'orbit', bpm: [120, 126], scales: ['minor'], bassStyles: ['running'], leadModes: ['melody'], progressions: [[0], [0, 3]], barsPerChord: [2, 4], padMoves: ['sustain', 'swell'], bassWaves: ['saw', 'square'], leadWaves: ['triangle', 'saw', 'square'] },
  // a machine hall: one pulse in eighths, a cell that turns over it
  { id: 'city', bpm: [120, 125], scales: ['minor'], bassStyles: ['eighths', 'octave'], leadModes: ['cell'], progressions: [[0, 5]], barsPerChord: [2, 4], padMoves: ['sustain', 'pulse'], bassWaves: ['saw', 'square'], leadWaves: ['square', 'saw'] },
  // dry and neat: hardly more than a beat, a bass and a tune
  { id: 'salon', bpm: [121, 126], scales: ['minor'], bassStyles: ['eighths'], leadModes: ['riff', 'melody'], progressions: [[0, 6], [0, 3]], barsPerChord: [2, 4], padMoves: ['sustain'], bassWaves: ['saw', 'square'], leadWaves: ['square', 'saw', 'triangle'] },
  // the friendly one, in major
  { id: 'neon', bpm: [101, 108], scales: ['major'], bassStyles: ['robot', 'arpbass'], leadModes: ['cell', 'melody', 'melody'], progressions: [[0, 3]], barsPerChord: [2, 4], padMoves: ['sustain', 'swell'], bassWaves: ['square', 'saw'], leadWaves: ['triangle', 'square', 'saw'] },
  // slow: a figure on wood blocks is the tune, two chords in turn
  { id: 'wood', bpm: [87, 94], scales: ['minor', 'dorian'], bassStyles: ['figure'], leadModes: ['melody', 'riff'], progressions: [[0, 3]], barsPerChord: [1], padMoves: ['stab'], bassWaves: ['saw', 'square'], leadWaves: ['square', 'saw', 'triangle'] },
];

/** Drum & bass, by how much goes on between the snares (all of them go equally fast). The first one is what a rack is taken for when nothing says it. */
export const DNB_CHARACTERS: Character[] = [
  // the great breaks: ghost strokes, sixteenths, a bass that answers, percussion beside it all
  { id: 'jungle', bpm: [165, 175], scales: ['minor', 'minorPent', 'dorian'], drumStyles: ['jungle', 'jungle', 'broken'], bassStyles: ['reese', 'reese', 'stepbass', 'rolling'] },
  // the two-step alone, long low notes, chords that lie over it
  { id: 'calm', bpm: [165, 175], scales: ['minor', 'dorian'], drumStyles: ['liquid'], bassStyles: ['sub'], leadModes: ['stab'], progressions: [[0, 5], [0, 3, 0, 5], [0, 5, 3, 4]], barsPerChord: [2, 4], padMoves: ['sustain'],
    parts: { lead: 0.4, pad: 1, lfo: 0.5 }, fx: { reverb: 1, delay: 0.7, compressor: 0.6 }, density: [0.4, 0.55], bassWaves: ['triangle', 'saw'], bassCutoff: [220, 500], bassRes: [1, 3], bassDrive: [0.05, 0.2] },
  // straight on: the same beat with a drummer who keeps it going
  { id: 'rolling', bpm: [165, 175], scales: ['minor', 'minorPent', 'dorian'], drumStyles: ['twostep'], bassStyles: ['reese'], parts: { lead: 0.5, pad: 0.8, lfo: 0.5 }, density: [0.45, 0.6] },
  // the snare once a bar: it walks at half the speed
  { id: 'half', bpm: [165, 175], scales: ['minor', 'minorPent', 'dorian'], drumStyles: ['halftime'], bassStyles: ['sub', 'reese'], parts: { lead: 0.5, pad: 0.9, lfo: 0.5 }, density: [0.4, 0.55] },
];

export const isKraut = (g: Genre): boolean => (g.family ?? g.id) === 'krautrock';
/** The characters of this style ([] = it has none). */
export const charactersOf = (g: Genre): Character[] => (isKraut(g) ? CHARACTERS : (g.family ?? g.id) === 'dnb' ? DNB_CHARACTERS : []);
export const hasCharacters = (g: Genre): boolean => charactersOf(g).length > 0;
/** Drum & bass with room in it: nothing ticks along beside the drums. */
export const isEasyDnb = (g: Genre): boolean => (g.family ?? g.id) === 'dnb' && !!g.character && g.character !== 'jungle';

// (a style of the user's own keeps its density, as it keeps its tempo)
const narrowed = (g: Genre, { id, ...own }: Character, bpm: Genre['bpm']): Genre => ({ ...g, ...own, drumStyles: beats({ id, ...own }), density: g.family ? g.density : own.density ?? g.density, bpm, character: id });
const beats = (c: { id: string; drumStyles?: string[] }): string[] => c.drumStyles ?? [c.id];

/** The characters a new rack can be: those that go as fast as the style, else all; of them those that are played in `scale`, if any is. */
export function charactersFor(g: Genre, scale?: string): Character[] {
  const all = charactersOf(g);
  const fits = all.filter((c) => asFast(c, g));
  const pool = fits.length ? fits : all;
  const inScale = pool.filter((c) => !scale || c.scales.includes(scale));
  return inScale.length ? inScale : pool;
}
const shared = (c: Character, g: Genre): Genre['bpm'] => [Math.max(c.bpm[0], g.bpm[0]), Math.min(c.bpm[1], g.bpm[1])];
const asFast = (c: Character, g: Genre): boolean => shared(c, g)[1] - shared(c, g)[0] >= 2;

/** Which character: how far along the row (0 to 1), its name (it joins what is there, tempo and all), or the one the user chose for a new rack. */
export type Turn = number | string | { pick: string };

/** One of the characters for a new rack. A style of the user's own keeps to its tempo: of the characters that go as fast, else of all.
 *  `scale`: the harmony stays, so it has to be one that is played in it. `turn` (0 to 1): which one, when that is settled already. (Styles without characters come back as they are, without a draw.) */
export function drawCharacter(g: Genre, rng: Rng, scale?: string, turn: number | { pick: string } = rng.next()): Genre {
  if (!hasCharacters(g)) return g;
  const from = charactersFor(g, scale);
  const c = typeof turn === 'number' ? from[Math.floor(turn * from.length)] : charactersOf(g).find((x) => x.id === turn.pick) ?? from[0];
  return narrowed(g, c, asFast(c, g) ? shared(c, g) : g.bpm);
}

/** The style as this character of it, at the tempo of the patch. */
export const asCharacter = (p: Patch, g: Genre, id: string): Genre => narrowed(g, charactersOf(g).find((c) => c.id === id) ?? charactersOf(g)[0], [p.bpm, p.bpm]);

/** A module a new rack is built around. */
export const isKept = (m: ModuleState): boolean => m.locked && m.type !== 'output' && m.rack !== 'master';
const plays = (m: ModuleState): boolean => SOURCE_TYPES.includes(m.type) && m.type !== 'clock' && m.type !== 'lfo';

/** The character `rack` of this patch has to be in, because something goes on playing beside what is new: a locked module in it, or
 *  another rack with something in it. undefined = it is free (or, `adding` a part, the rack itself says it). */
export function characterBeside(p: Patch, g: Genre, rack: string, adding = false): string | undefined {
  if (!hasCharacters(g) || p.genre !== g.id) return undefined;
  const own = p.modules.filter((m) => (m.rack ?? 'main') === rack);
  if (adding ? own.some(plays) : own.some(isKept)) return adding ? undefined : characterOf(p, g, rack).character;
  const others = p.modules.filter((m) => m.rack !== 'master' && (m.rack ?? 'main') !== rack);
  return others.some(plays) ? characterOf({ ...p, modules: others }, g).character : undefined;
}

/** The character this patch (or this rack of it) is: its beat says so, else the bass, the tempo and the scale. The tempo stays the patch's
 *  own, wherever the user took it. */
export function characterOf(p: Patch, g: Genre, rack?: string): Genre {
  if (!hasCharacters(g)) return g;
  const mine = p.modules.filter((m) => m.rack !== 'master' && (rack === undefined || (m.rack ?? 'main') === rack));
  const has = (types: string[], styles: string[]) => mine.some((m) => types.includes(m.type) && styles.includes(String(m.params.style)));
  const score = (c: Character) =>
    (has(['drums', 'drumseq'], beats(c)) ? 4 : 0) + (has(['bass'], c.bassStyles) ? 2 : 0) + (p.bpm >= c.bpm[0] && p.bpm <= c.bpm[1] ? 1 : 0) + (c.scales.includes(p.scale) ? 1 : 0);
  return narrowed(g, charactersOf(g).reduce((best, c) => (score(c) > score(best) ? c : best)), [p.bpm, p.bpm]);
}
