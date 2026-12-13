import { describe, expect, it } from 'vitest';
import { buildSetup } from '../src/core/generate/setup';
import { createEmptyPatch } from '../src/core/patch';
import { Rng } from '../src/core/rng';
import type { EngineClient } from '../src/engine-client/EngineClient';
import {
  PROTOCOL_VERSION,
  toEnginePatch,
  type CommandEnvelope,
  type EngineCommand,
  type EngineEvent,
  type EngineFrame,
  type EnginePatch,
  type EngineStats,
} from '../src/engine-client/protocol';

function noNonFinite(v: unknown, path = '$'): void {
  if (typeof v === 'number') expect(Number.isFinite(v), `${path} = ${v}`).toBe(true);
  else if (Array.isArray(v)) v.forEach((x, i) => noNonFinite(x, `${path}[${i}]`));
  else if (v && typeof v === 'object') for (const [k, x] of Object.entries(v)) noNonFinite(x, `${path}.${k}`);
}

function roundTrips<T>(v: T) {
  const json = JSON.stringify(v);
  expect(JSON.parse(json)).toEqual(v);
  expect(JSON.stringify(JSON.parse(json))).toBe(json);
  noNonFinite(v);
}

describe('EnginePatch', () => {
  for (const genre of ['minimal', 'acid', 'industrial']) {
    it(`toEnginePatch(buildSetup(${genre})) survives JSON`, () => {
      const p = buildSetup(createEmptyPatch(), genre, new Rng(7));
      const ep = toEnginePatch(p);
      roundTrips(ep);
      expect(ep.version).toBe(1);
      expect(ep.modules.length).toBeGreaterThan(1);
      const json = JSON.stringify(ep);
      for (const stripped of ['"view"', '"genre"', '"locked"', '"x":', '"y":']) expect(json).not.toContain(stripped);
    });
  }
  it('preserves param / pattern references (no cloning)', () => {
    const p = buildSetup(createEmptyPatch(), 'minimal', new Rng(3));
    const ep = toEnginePatch(p);
    p.modules.forEach((m, i) => {
      expect(ep.modules[i].params).toBe(m.params);
      expect(ep.modules[i].pattern).toBe(m.pattern);
    });
  });
});

const patch: EnginePatch = toEnginePatch(buildSetup(createEmptyPatch(), 'minimal', new Rng(1)));
const stats: EngineStats = {
  state: 'running', playing: true, sampleRate: 48000, latencyMs: 10.5, loadMs: 0.2, lateSteps: 0, voices: 3, step: 12,
  reduction: -1.5, horizonMs: 250, dspLoad: 0.1, xruns: 0,
};
const frame: EngineFrame = {
  now: 12.5,
  transport: { playing: true, step: 3, bar: 0, songBar: null, startTime: 1, nextBarTime: 3 },
  activity: [['drums-1', 12.6, 3]],
  meters: { 'lfo-1': -0.5 },
  master: { rms: 0.1, peak: 0.4, reductionDb: -2, centroidHz: 1800, scope: Array(128).fill(0), spectrum: Array(64).fill(10) },
  droppedActivity: 0,
};

const commands: EngineCommand[] = [
  { type: 'hello', protocol: PROTOCOL_VERSION, client: 'test' },
  { type: 'setPatch', rev: 1, patch },
  { type: 'play' },
  { type: 'stop' },
  { type: 'setOutputLevel', value: 0.5 },
  { type: 'setLookahead', seconds: 0.25 },
  { type: 'setTelemetry', config: { rateHz: 30, activity: true, meters: true, scope: false, spectrum: false } },
  { type: 'getStats' },
  { type: 'exportStart', exportId: 'e1', spec: { kind: 'bars', bars: 8 } },
  { type: 'exportStart', exportId: 'e2', spec: { kind: 'song' } },
  { type: 'exportCancel', exportId: 'e1' },
  { type: 'plugin.scan', paths: ['/usr/lib/vst3'] },
  { type: 'plugin.scan' },
  { type: 'plugin.list' },
  { type: 'plugin.load', pluginId: 'p1' },
  { type: 'plugin.unload' },
  { type: 'plugin.openEditor' },
  { type: 'plugin.route', sourceModuleId: 'lead-1' },
  { type: 'plugin.route', sourceModuleId: null },
  { type: 'host.saveFile', name: 'a.wav', filters: [{ name: 'WAV', extensions: ['wav'] }], fromPath: '/tmp/a.wav' },
  { type: 'host.saveFile', name: 'a.json', filters: [], text: '{}' },
  { type: 'host.openFile', filters: [{ name: 'Patch', extensions: ['json'] }] },
  { type: 'host.audioSettings' },
  { type: 'host.selftestResult', result: { ok: true, checks: [] } },
];

const events: EngineEvent[] = [
  { type: 'ready', info: { protocol: 1, kind: 'native', version: '0.1', sampleRate: 48000, supportedModules: ['drums', 'bass'], capabilities: { plugins: true, offlineExport: true, lookahead: false } } },
  { type: 'reply', id: 1, ok: true },
  { type: 'reply', id: 2, ok: true, result: { a: 1 } },
  { type: 'reply', id: 3, ok: false, error: 'nope' },
  { type: 'frame', frame },
  { type: 'stats', stats },
  { type: 'patchAck', ack: { rev: 1, unsupported: ['x'] } },
  { type: 'exportProgress', exportId: 'e1', fraction: 0.5 },
  { type: 'log', level: 'warn', message: 'hi' },
];

describe('wire messages', () => {
  it('covers every command type', () => {
    const want: EngineCommand['type'][] = [
      'hello', 'setPatch', 'play', 'stop', 'setOutputLevel', 'setLookahead', 'setTelemetry', 'getStats', 'exportStart', 'exportCancel',
      'plugin.scan', 'plugin.list', 'plugin.load', 'plugin.unload', 'plugin.openEditor', 'plugin.route', 'host.saveFile', 'host.openFile',
      'host.audioSettings', 'host.selftestResult',
    ];
    expect(new Set(commands.map((c) => c.type))).toEqual(new Set(want));
  });
  it('covers every event type', () => {
    expect(new Set(events.map((e) => e.type))).toEqual(new Set(['ready', 'reply', 'frame', 'stats', 'patchAck', 'exportProgress', 'log']));
  });
  it.each(commands.map((c, i) => [i, c.type, c] as const))('command %i %s round-trips in an envelope', (i, _t, cmd) => {
    const env: CommandEnvelope = { id: i + 1, cmd };
    roundTrips(env);
  });
  it.each(events.map((e, i) => [i, e.type, e] as const))('event %i %s round-trips', (_i, _t, ev) => {
    roundTrips(ev);
  });
});

describe('WebAudioEngineClient (no AudioContext available)', () => {
  it('imports and constructs without touching Web Audio; accessors are idle', async () => {
    const { WebAudioEngineClient } = await import('../src/engine/WebAudioEngineClient');
    const c: EngineClient = new WebAudioEngineClient();
    expect(c.kind).toBe('webaudio');
    expect(c.info()).toBeNull();
    expect(c.playing()).toBe(false);
    expect(c.now()).toBe(0);
    expect(c.drainActivity()).toEqual([]);
    expect(c.stats().playing).toBe(false);
    expect(c.master().rms).toBe(0);
    expect(c.transport().playing).toBe(false);
    await expect(c.request({ type: 'plugin.list' })).rejects.toThrow(/unsupported/);
    c.dispose();
  });
});
