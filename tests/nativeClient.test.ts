import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { NativeEngineClient } from '../src/engine-client/native/NativeEngineClient';
import type { CommandEnvelope, EngineEvent, EngineFrame } from '../src/engine-client/protocol';
import { createEmptyPatch, createModule } from '../src/core/patch';

type Fn = (s: string) => void;
let sent: CommandEnvelope[];
let listener: Fn | undefined;
let client: NativeEngineClient;
const info = { protocol: 1, kind: 'native', version: 't', sampleRate: 48000, supportedModules: [], capabilities: { plugins: false, offlineExport: true, lookahead: false } };

const emit = (e: EngineEvent) => listener!(JSON.stringify(e));
const reply = (id: number, result?: unknown) => emit({ type: 'reply', id, ok: true, result });
const last = () => sent[sent.length - 1];
const mkFrame = (now: number, activity: EngineFrame['activity'] = [], playing = true): EngineFrame => ({
  now,
  transport: { playing, step: 3, bar: 1, songBar: null, startTime: 0, nextBarTime: 1 },
  activity,
  meters: {},
  master: { rms: 0.5, peak: 0.8, reductionDb: 0, centroidHz: 100 },
  droppedActivity: 0,
});

beforeEach(() => {
  sent = [];
  listener = undefined;
  (globalThis as { window?: unknown }).window = {
    __JUCE__: {
      backend: {
        emitEvent: (_n: string, p: string) => sent.push(JSON.parse(p)),
        addEventListener: (_n: string, f: Fn) => ((listener = f), 1),
      },
    },
  };
  client = new NativeEngineClient();
});
afterEach(() => {
  client.dispose();
  vi.useRealTimers();
  delete (globalThis as { window?: unknown }).window;
});

describe('NativeEngineClient', () => {
  it('sends hello first and resolves ready from the reply', async () => {
    expect(sent[0].cmd.type).toBe('hello');
    reply(sent[0].id, info);
    await expect(client.ready).resolves.toMatchObject({ sampleRate: 48000 });
    expect(client.info()?.version).toBe('t');
  });

  it('request resolves, rejects on error and times out', async () => {
    vi.useFakeTimers();
    const p = client.request({ type: 'getStats' });
    reply(last().id, { ok: 1 });
    await expect(p).resolves.toEqual({ ok: 1 });
    const bad = client.request({ type: 'getStats' });
    emit({ type: 'reply', id: last().id, ok: false, error: 'nope' });
    await expect(bad).rejects.toThrow('nope');
    const slow = client.request({ type: 'getStats' });
    const assertion = expect(slow).rejects.toThrow(/timed out/);
    await vi.advanceTimersByTimeAsync(10_001);
    await assertion;
  });

  it('feeds pull accessors from frames and extrapolates now() up to 100 ms', () => {
    let t = 1000;
    vi.spyOn(performance, 'now').mockImplementation(() => t);
    emit({ type: 'frame', frame: mkFrame(5) });
    expect(client.playing()).toBe(true);
    expect(client.transport().step).toBe(3);
    expect(client.master().peak).toBe(0.8);
    t += 50;
    expect(client.now()).toBeCloseTo(5.05);
    t += 500;
    expect(client.now()).toBeCloseTo(5.1);
    emit({ type: 'stats', stats: { ...client.stats(), dspLoad: 0.25 } });
    expect(client.stats().dspLoad).toBe(0.25);
  });

  it('releases activity only when due and notifies on arrival', () => {
    const seen: string[] = [];
    client.onActivityEmitted((e) => seen.push(e.id));
    emit({ type: 'frame', frame: mkFrame(5, [['a', 4.9, 1], ['b', 6, 1]]) });
    expect(seen).toEqual(['a', 'b']);
    expect(client.drainActivity().map((e) => e.id)).toEqual(['a']);
    expect(client.drainActivity()).toEqual([]);
    emit({ type: 'frame', frame: mkFrame(6.5) });
    expect(client.drainActivity().map((e) => e.id)).toEqual(['b']);
  });

  it('stop drops buffered future activity', () => {
    emit({ type: 'frame', frame: mkFrame(5, [['b', 6, 1]]) });
    client.stop();
    expect(last().cmd.type).toBe('stop');
    emit({ type: 'frame', frame: mkFrame(7, [], false) });
    expect(client.drainActivity()).toEqual([]);
  });

  it('coalesces setPatch and skips x/y-only changes', async () => {
    const p = createEmptyPatch();
    p.modules.push(createModule('drums', 10, 10));
    client.setPatch(p);
    client.setPatch({ ...p, bpm: 100 });
    await Promise.resolve();
    const sets = () => sent.filter((s) => s.cmd.type === 'setPatch');
    expect(sets()).toHaveLength(1);
    expect((sets()[0].cmd as { rev: number; patch: { bpm: number } }).patch.bpm).toBe(100);
    const moved = { ...p, bpm: 100, modules: p.modules.map((m) => ({ ...m, x: m.x + 50, y: m.y + 5 })) };
    client.setPatch(moved);
    await Promise.resolve();
    expect(sets()).toHaveLength(1);
    client.setPatch({ ...moved, bpm: 101 });
    await Promise.resolve();
    expect(sets()).toHaveLength(2);
    expect((sets()[1].cmd as { rev: number }).rev).toBe(2);
  });

  it('exportAudio returns the file result and reports progress', async () => {
    const prog: number[] = [];
    const p = client.exportAudio({ kind: 'bars', bars: 1 }, (f) => prog.push(f));
    const env = last();
    expect(env.cmd.type).toBe('exportStart');
    const exportId = (env.cmd as { exportId: string }).exportId;
    emit({ type: 'exportProgress', exportId, fraction: 0.5 });
    const result = { exportId, sampleRate: 48000, channels: 2, frames: 10, data: { kind: 'file', path: '/tmp/x.wav' } };
    reply(env.id, result);
    await expect(p).resolves.toEqual(result);
    expect(prog).toEqual([0.5]);
    const p2 = client.exportAudio({ kind: 'song' });
    client.cancelExport();
    expect(last().cmd.type).toBe('exportCancel');
    reply(sent[sent.length - 2].id, result);
    await p2;
  });
});
