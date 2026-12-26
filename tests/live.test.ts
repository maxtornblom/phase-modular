// @ts-expect-error (the project has no types for Node; the tests run in it)
import { readFileSync, readdirSync } from 'node:fs';
import { beforeAll, describe, expect, it } from 'vitest';

// The running app asks for `liveJson` after every change: put together with what it already has, it must be the whole snapshot.
let phase: any;
beforeAll(async () => {
  const kept = new Map<string, string>();
  (globalThis as any).localStorage ??= { getItem: (k: string) => kept.get(k) ?? null, setItem: (k: string, v: string) => void kept.set(k, v), removeItem: (k: string) => void kept.delete(k) };
  await import('../src/logic/entry');
  phase = (globalThis as any).phase;
});

describe('liveJson', () => {
  let shown: any = { rev: 0 };
  const PIECES = ['layout', 'rackCables', 'patterns', 'arrange', 'mixer', 'quiet', 'notes'];
  const step = () => {
    const now = JSON.parse(phase.liveJson(shown.rev));
    for (const key of now.same) now[key] = shown[key];
    const same: string[] = now.same;
    shown = now;
    const { rev: _r, same: _s, ...rest } = now;
    expect(rest).toEqual(JSON.parse(phase.snapshotJson()));
    return same;
  };
  const snap = () => JSON.parse(phase.snapshotJson());

  it('gives everything the first time, and a knob leaves out all but the knob', () => {
    phase.actions.randomizeAll('melodic');
    expect(step()).toEqual([]);
    const m = snap().layout.find((x: any) => x.type === 'mixer' || x.type === 'bass');
    phase.actions.setParam(m.id, m.type === 'mixer' ? 'level1' : 'cutoff', m.type === 'mixer' ? 0.33 : 333);
    expect(step().sort()).toEqual([...PIECES].sort());
  });

  it('is whole again after every kind of change', () => {
    const bass = () => snap().layout.find((x: any) => x.type === 'bass' || x.type === 'lead')?.id;
    const changes: (() => void)[] = [
      () => phase.actions.setParam('strip:rest', 'gain', 0.5),
      () => phase.actions.moveModule?.(bass(), 1200, 900),
      () => phase.actions.toggleTrackSolo(bass()),
      () => phase.actions.undo(),
      () => phase.actions.toggleTrackOff(bass()),
      () => phase.actions.regenerateHarmony(),
      () => phase.song.autoArrangeSong(),
      () => phase.actions.addRack(),
      () => phase.actions.randomizeAll('dnb'),
      () => phase.actions.undo(),
      () => phase.actions.redo(),
      () => phase.actions.newPatch(),
    ];
    for (const change of changes) {
      change();
      step();
      step(); // (nothing happened in between)
    }
  });

  it('starts over when the app does not have the text before', () => {
    phase.actions.randomizeAll('trance');
    step();
    phase.liveJson(shown.rev); // lost on the way
    expect(JSON.parse(phase.liveJson(shown.rev)).same).toEqual([]);
    expect(JSON.parse(phase.liveJson(0)).same).toEqual([]);
  });
});

it('the logic uses no weak references: they crash the JavaScript engine of the app', () => {
  const files = ['core', 'core/generate', 'engine-client', 'logic', 'state'].flatMap((d) => (readdirSync(`src/${d}`) as string[]).filter((f) => f.endsWith('.ts')).map((f) => `src/${d}/${f}`));
  expect(files.length).toBeGreaterThan(40);
  for (const f of files) expect(readFileSync(f, 'utf8'), f).not.toMatch(/new Weak(Map|Set|Ref)/);
});
