// Words typed into Robot Talk: spelling to sounds, and on to the engine.
import { beforeEach, describe, expect, it } from 'vitest';
// @ts-expect-error (the project has no types for Node; the tests run in it)
import { readFileSync } from 'node:fs';
import { createEmptyPatch, parsePatch, serializePatch } from '../src/core/patch';
import { SPEECH_LIMITS, textSounds, textWords, wordSounds } from '../src/core/speech';
import { toEnginePatch } from '../src/engine-client/protocol';
import { addModule, makeVariant, randomizeKnobs, randomizeModule, randomKnobs, setParam } from '../src/state/actions';
import { store } from '../src/state/store';

const plain = (w: string) => wordSounds(w).join(' ').replace("'", '');
const known = new Set([...(readFileSync('native/core/src/modules/PlugSpeech.cpp', 'utf8') as string).matchAll(/\{ "([a-z]+)", \d+, /g)].map((m) => m[1]));

describe('spelling to sounds', () => {
  it('ordinary words by their letters', () => {
    const want: Record<string, string> = { ship: 'sh ih p', light: 'l aa iy t', make: 'm eh iy k', making: 'm eh iy k ih ng', stone: 's t oh ow n', phone: 'f oh ow n', knight: 'n aa iy t', table: 't eh iy b ax l', station: 's t eh iy sh ax n', nature: 'n eh iy ch er',
      green: 'g r iy n', cloud: 'k l aa uw d', happy: 'hh ae p iy', bottle: 'b aa t ax l', queen: 'k w iy n', jumped: 'jh ah m p t', wanted: 'w aa n t ih d', boxes: 'b aa k s ih z' };
    for (const [w, s] of Object.entries(want)) expect(plain(w), w).toBe(s);
  });
  it('words that break the rules, and what is made from them', () => {
    for (const [w, s] of Object.entries({ one: 'w ah n', people: 'p iy p ax l', love: 'l ah v', loves: 'l ah v z', loving: 'l ah v ih ng', moved: 'm uw v d', machines: 'm ax sh iy n z' })) expect(plain(w), w).toBe(s);
    expect(plain('dj')).toBe('d iy jh eh iy');
    for (const w of ['constructor', 'valueOf'.toLowerCase(), 'hasownproperty']) expect(plain(w).length).toBeGreaterThan(5); // (names every object has)
  });
  it('a text becomes words: digits, marks, capitals and other letters', () => {
    expect(textWords('Hello, WORLD! 42')).toEqual(['hello', 'world', 'four', 'two']);
    expect(textWords("don't stop")).toEqual(['dont', 'stop']);
    expect(textWords('Malmö café')).toEqual(['malmer', 'cafe']);
    expect(textSounds(' ?! ')).toBe('');
    expect(textWords('a '.repeat(60)).length).toBe(SPEECH_LIMITS.words);
  });
  it('gives only sounds the engine has, one of them held, for any letters', () => {
    expect(known.size).toBeGreaterThan(35);
    let seed = 7;
    const next = (n: number) => (seed = (seed * 48271) % 2147483647) % n;
    for (let i = 0; i < 4000; i++) {
      const w = Array.from({ length: 1 + next(11) }, () => 'aaeeiioouuybcdfghjklmnpqrstvwxz'[next(31)]).join('');
      const s = wordSounds(w);
      for (const x of s) expect(known.has(x.replace("'", '')), `${w}: ${x}`).toBe(true);
      expect(s.length).toBeLessThanOrEqual(SPEECH_LIMITS.sounds);
      expect(s.filter((x) => x[0] === "'").length, w).toBeLessThanOrEqual(1);
    }
  });
});

describe('Robot Talk with a text', () => {
  let id = '';
  const sent = () => toEnginePatch(store.get().patch).modules.find((m) => m.id === id)!.params;
  const text = () => store.get().patch.modules.find((m) => m.id === id)!.params.text;
  beforeEach(() => { store.set({ patch: createEmptyPatch() }); id = addModule('robottalk', 0, 0); });
  it('sends its sounds, none without a text, and saves the text', () => {
    expect(sent().sounds).toBeUndefined();
    setParam(id, 'text', 'Hello light');
    expect(sent().sounds).toBe("hh ax l 'oh ow/l 'aa iy t");
    expect(parsePatch(serializePatch(store.get().patch)).modules.find((m) => m.id === id)!.params.text).toBe('Hello light');
    expect(serializePatch(store.get().patch)).not.toContain('sounds');
    setParam(id, 'text', '');
    expect(sent().sounds).toBeUndefined();
  });
  it('keeps it when its knobs are rolled', () => {
    setParam(id, 'text', 'my words');
    randomizeModule(id); expect(text()).toBe('my words');
    randomizeKnobs(id); expect(text()).toBe('my words');
    randomKnobs(); expect(text()).toBe('my words');
    const p = store.get().patch;
    expect(makeVariant(p.modules.find((m) => m.id === id)!, p, 'wild', 'x').params.text ?? 'my words').toBe('my words');
  });
});
