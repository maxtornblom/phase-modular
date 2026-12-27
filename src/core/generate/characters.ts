// The characters of krautrock: tempo, scale, beat, bass, lead and chords that belong together. A rack is one of them, not a bit of each.
//  - drawCharacter: one of them for a new rack;
//  - characterOf: the one a rack already is, for whatever is added to it or rolled again.
// Both hand back the style with its ranges narrowed. A rack keeps no note of it: its beat has the name of the character.
import type { Genre } from '../genres';
import type { Rng } from '../rng';
import { SOURCE_TYPES } from '../moduleSpecs';
import type { ModuleState, Patch } from '../types';

type Character = { id: string } & Pick<Genre, 'bpm' | 'scales' | 'bassStyles' | 'leadModes' | 'progressions' | 'barsPerChord' | 'padMoves' | 'bassWaves' | 'leadWaves'>;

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

export const isKraut = (g: Genre): boolean => (g.family ?? g.id) === 'krautrock';

const narrowed = (g: Genre, { id, ...own }: Character, bpm: Genre['bpm']): Genre => ({ ...g, ...own, drumStyles: [id], bpm, character: id });

/** The characters a new rack can be: those that go as fast as the style, else all; of them those that are played in `scale`, if any is. */
export function charactersFor(g: Genre, scale?: string): Character[] {
  const fits = CHARACTERS.filter((c) => asFast(c, g));
  const pool = fits.length ? fits : CHARACTERS;
  const inScale = pool.filter((c) => !scale || c.scales.includes(scale));
  return inScale.length ? inScale : pool;
}
const shared = (c: Character, g: Genre): Genre['bpm'] => [Math.max(c.bpm[0], g.bpm[0]), Math.min(c.bpm[1], g.bpm[1])];
const asFast = (c: Character, g: Genre): boolean => shared(c, g)[1] - shared(c, g)[0] >= 2;

/** One of the characters for a new rack. A style of the user's own keeps to its tempo: of the characters that go as fast, else of all.
 *  `scale`: the harmony stays, so it has to be one that is played in it. `turn` (0 to 1): which one, when that is settled already. (Styles without characters come back as they are, without a draw.) */
export function drawCharacter(g: Genre, rng: Rng, scale?: string, turn = rng.next()): Genre {
  if (!isKraut(g)) return g;
  const from = charactersFor(g, scale);
  const c = from[Math.floor(turn * from.length)];
  return narrowed(g, c, asFast(c, g) ? shared(c, g) : g.bpm);
}

/** The style as this character of it, at the tempo of the patch. */
export const asCharacter = (p: Patch, g: Genre, id: string): Genre => narrowed(g, CHARACTERS.find((c) => c.id === id) ?? CHARACTERS[0], [p.bpm, p.bpm]);

/** A module a new rack is built around. */
export const isKept = (m: ModuleState): boolean => m.locked && m.type !== 'output' && m.rack !== 'master';
const plays = (m: ModuleState): boolean => SOURCE_TYPES.includes(m.type) && m.type !== 'clock' && m.type !== 'lfo';

/** The character `rack` of this patch has to be in, because something goes on playing beside what is new: a locked module in it, or
 *  another rack with something in it. undefined = it is free (or, `adding` a part, the rack itself says it). */
export function characterBeside(p: Patch, g: Genre, rack: string, adding = false): string | undefined {
  if (!isKraut(g) || p.genre !== g.id) return undefined;
  const own = p.modules.filter((m) => (m.rack ?? 'main') === rack);
  if (adding ? own.some(plays) : own.some(isKept)) return adding ? undefined : characterOf(p, g, rack).character;
  const others = p.modules.filter((m) => m.rack !== 'master' && (m.rack ?? 'main') !== rack);
  return others.some(plays) ? characterOf({ ...p, modules: others }, g).character : undefined;
}

/** The character this patch (or this rack of it) is: its beat says so, else the bass, the tempo and the scale. The tempo stays the patch's
 *  own, wherever the user took it. */
export function characterOf(p: Patch, g: Genre, rack?: string): Genre {
  if (!isKraut(g)) return g;
  const mine = p.modules.filter((m) => m.rack !== 'master' && (rack === undefined || (m.rack ?? 'main') === rack));
  const has = (types: string[], styles: string[]) => mine.some((m) => types.includes(m.type) && styles.includes(String(m.params.style)));
  const score = (c: Character) =>
    (has(['drums', 'drumseq'], [c.id]) ? 4 : 0) + (has(['bass'], c.bassStyles) ? 2 : 0) + (p.bpm >= c.bpm[0] && p.bpm <= c.bpm[1] ? 1 : 0) + (c.scales.includes(p.scale) ? 1 : 0);
  return narrowed(g, CHARACTERS.reduce((best, c) => (score(c) > score(best) ? c : best)), [p.bpm, p.bpm]);
}
