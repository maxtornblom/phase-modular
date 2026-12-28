// The words of Robot Talk are listed twice: for the window, and with their sounds in the engine.
// @ts-expect-error (the project has no types for Node; the tests run in it)
import { readFileSync } from 'node:fs';
import { expect, it } from 'vitest';
import { ROBOT_WORDS, SPECS } from '../src/core/moduleSpecs';

it('Robot Talk offers the words the engine can say, in its order', () => {
  const said = [...readFileSync('native/core/src/modules/PlugSpeech.cpp', 'utf8').matchAll(/\{ "([a-z]+)", "[^"]*" \}/g)].map((m) => m[1]);
  expect(said.length).toBeGreaterThan(30);
  expect(ROBOT_WORDS.map((o) => o.value)).toEqual(said);
  for (const p of SPECS.robottalk.params.filter((x) => /^word\d$/.test(x.id))) expect(said).toContain(p.def);
});
