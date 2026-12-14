// End-to-end checks that run inside the real app (Electron `--selftest`), against the real audio engine
// and the real rendered UI.
import { regeneratePattern } from './core/generate/params';
import { shaperCurve } from './engine/synth/util';
import { MasterBus } from './engine/MasterBus';
import { createModule, parsePatch, serializePatch } from './core/patch';
import { Rng } from './core/rng';
import { createSongPart, SONG_ACTIVITY_ID } from './core/song';
import type { Cable, Clip, ModuleState, ModuleType, Patch } from './core/types';
import { lanesToSong } from './core/arrangement';
import { loadExportBytes, parseWavHeader } from './engine-client/exportSave';
import { loadFactoryPreset, loadPatch, randomizeAll, setMaster, setParam, toggleLock } from './state/actions';
import { engine as audio } from './state/engine';
import { autoArrangeSong, setSongEnabled } from './state/songActions';
import { resetSettings } from './state/settings';
import { store } from './state/store';

interface Result {
  name: string;
  ok: boolean;
  detail?: string;
}

const sleep = (ms: number) => new Promise((r) => setTimeout(r, ms));
const mean = (a: number[]) => a.reduce((s, x) => s + x, 0) / Math.max(1, a.length);

/** Sample master RMS every 50ms for `ms`. */
async function rmsSeries(ms: number): Promise<number[]> {
  const out: number[] = [];
  const end = performance.now() + ms;
  while (performance.now() < end) {
    out.push(audio.master().rms);
    await sleep(50);
  }
  return out;
}

/** Spectral centroid (Hz) of the master, averaged over `ms`. */
async function centroid(ms: number): Promise<number> {
  const vals: number[] = [];
  const end = performance.now() + ms;
  while (performance.now() < end) {
    const c = audio.master().centroidHz;
    if (c > 0) vals.push(c);
    await sleep(60);
  }
  return mean(vals);
}

const sampleRate = () => audio.info()?.sampleRate ?? audio.stats().sampleRate;

const GEN = ['drums', 'bass', 'lead', 'pad', 'sequencer'];
const AUDIO = ['bass', 'drums', 'lead', 'pad', 'reverb', 'delay', 'chorus', 'flanger', 'distortion', 'lowpass', 'highpass', 'compressor', 'bitcrusher'];

/** A small patch: a clock feeding generators, audio modules chained in order into the output. */
function testPatch(types: ModuleType[]): Patch {
  const p = store.get().patch;
  const out = p.modules.find((m) => m.type === 'output')!;
  const ms: ModuleState[] = types.map((t, i) => {
    const m = createModule(t, 100 + i * 360, 100);
    m.pattern = regeneratePattern(m, new Rng(i + 1));
    return m;
  });
  const cables: Cable[] = [];
  const clock = ms.find((m) => m.type === 'clock');
  let prev: ModuleState | undefined;
  for (const m of ms) {
    if (clock && GEN.includes(m.type)) cables.push({ id: `c-${m.id}-clk`, from: { module: clock.id, port: 'out' }, to: { module: m.id, port: 'clk' } });
    if (AUDIO.includes(m.type)) {
      if (prev) cables.push({ id: `c-${prev.id}-${m.id}`, from: { module: prev.id, port: 'out' }, to: { module: m.id, port: 'in' } });
      prev = m;
    }
  }
  if (prev) cables.push({ id: `c-${prev.id}-out`, from: { module: prev.id, port: 'out' }, to: { module: out.id, port: 'in' } });
  return { ...p, swing: 0, groove: 0, mixer: undefined, racks: undefined, modules: [{ ...out, x: 100 + types.length * 360, y: 100 }, ...ms], cables };
}

/** Key-order independent JSON for deep comparison. */
function canonical(v: unknown): string {
  return JSON.stringify(v, (_k, x) =>
    x && typeof x === 'object' && !Array.isArray(x) ? Object.fromEntries(Object.keys(x).sort().map((k) => [k, (x as Record<string, unknown>)[k]])) : x,
  );
}

// ---------- DOM interaction helpers ----------

const center = (el: Element) => {
  const r = el.getBoundingClientRect();
  return { clientX: r.left + r.width / 2, clientY: r.top + r.height / 2 };
};
const ptr = (type: string, at: { clientX: number; clientY: number }) =>
  new PointerEvent(type, { bubbles: true, cancelable: true, button: 0, pointerId: 1, isPrimary: true, ...at });

async function patchCable(from: Element, to: Element) {
  from.dispatchEvent(ptr('pointerdown', center(from)));
  window.dispatchEvent(ptr('pointermove', center(to)));
  window.dispatchEvent(ptr('pointerup', center(to)));
  await sleep(50);
}

async function uiChecks(): Promise<Result> {
  const base = testPatch(['clock', 'bass']);
  loadPatch({ ...base, cables: [] });
  await sleep(400);
  const q = () => store.get().patch;
  const clock = q().modules.find((m) => m.type === 'clock')!;
  const bass = q().modules.find((m) => m.type === 'bass')!;
  const out = q().modules.find((m) => m.type === 'output')!;
  const jack = (id: string, port: string, dir: string) => document.querySelector(`[data-module="${id}"][data-port="${port}"][data-dir="${dir}"]`)!;
  const notes: string[] = [];

  // drag cables: clock -> bass CLK, bass OUT -> output IN
  await patchCable(jack(clock.id, 'out', 'out'), jack(bass.id, 'clk', 'in'));
  await patchCable(jack(bass.id, 'out', 'out'), jack(out.id, 'in', 'in'));
  // an invalid drag (audio out -> clock in) must be refused
  await patchCable(jack(bass.id, 'out', 'out'), jack(bass.id, 'clk', 'in'));
  const cablesOk = q().cables.length === 2;
  notes.push(`cables ${q().cables.length}/2`);
  await sleep(1200);
  const audible = mean(await rmsSeries(600)) > 0.003;
  notes.push(`audible ${audible}`);

  // knob drag raises cutoff
  const knob = document.querySelector(`[data-module-id="${bass.id}"] [data-param="cutoff"]`)!;
  const before = Number(q().modules.find((m) => m.id === bass.id)!.params.cutoff);
  const c = center(knob);
  knob.dispatchEvent(ptr('pointerdown', c));
  knob.dispatchEvent(ptr('pointermove', { ...c, clientY: c.clientY - 60 }));
  knob.dispatchEvent(ptr('pointerup', { ...c, clientY: c.clientY - 60 }));
  await sleep(50);
  const after = Number(q().modules.find((m) => m.id === bass.id)!.params.cutoff);
  const knobOk = after > before * 1.5;
  notes.push(`cutoff ${before.toFixed(0)}->${after.toFixed(0)}`);

  // header drag moves the module
  const header = document.querySelector(`[data-module-id="${bass.id}"] header`)!;
  const h = center(header);
  const x0 = q().modules.find((m) => m.id === bass.id)!.x;
  header.dispatchEvent(ptr('pointerdown', h));
  window.dispatchEvent(ptr('pointermove', { clientX: h.clientX + 80, clientY: h.clientY }));
  window.dispatchEvent(ptr('pointerup', { clientX: h.clientX + 80, clientY: h.clientY }));
  await sleep(50);
  const moved = q().modules.find((m) => m.id === bass.id)!.x - x0;
  const moveOk = moved > 40;
  notes.push(`moved ${moved}px`);

  // clicking a cable removes it
  document.querySelector('.cable.sig-audio')?.dispatchEvent(new MouseEvent('click', { bubbles: true }));
  await sleep(50);
  const removeOk = q().cables.length === 1;
  notes.push(`after click ${q().cables.length} cable(s)`);

  return { name: 'Workspace interactions (cables, knobs, drag)', ok: cablesOk && audible && knobOk && moveOk && removeOk, detail: notes.join(', ') };
}


// ---------- song / composer / settings ----------

const rms16 = (pcm: Int16Array, fromFrame: number, toFrame: number) => {
  let s = 0;
  for (let i = fromFrame * 2; i < toFrame * 2; i++) s += (pcm[i] / 32768) ** 2;
  return Math.sqrt(s / Math.max(1, (toFrame - fromFrame) * 2));
};

async function songMuteCheck(): Promise<Result> {
  const base = testPatch(['clock', 'drums']);
  const drumsMod = base.modules.find((m) => m.type === 'drums')!;
  const drumsId = drumsMod.id;
  // guarantee a full-velocity kick on the downbeat so the bar boundary is audible
  if (drumsMod.pattern?.kind === 'drums') {
    drumsMod.pattern.lanes.kick.w[0] = 1;
    drumsMod.pattern.lanes.kick.v[0] = 1;
  }
  loadPatch({ ...base, song: { enabled: false, parts: [createSongPart('Silent', 1, [drumsId]), createSongPart('Full', 1)] } });
  await sleep(500);
  try {
    const onsetOf = (buf: ArrayBuffer, from = 0) => {
      const q = new Int16Array(buf, 44);
      for (let i = from * 2; i < q.length; i++) if (Math.abs(q[i]) > 500) return (i / 2 - from) / sampleRate() * 1000;
      return -1;
    };
    const baseOnset = onsetOf((await loadExportBytes(await audio.exportAudio({ kind: 'bars', bars: 1 })))); // the kick's own latency after a bar line
    const wav = (await loadExportBytes(await audio.exportAudio({ kind: 'song' })));
    const info = parseWavHeader(wav);
    const sr = sampleRate();
    const bar = Math.round(16 * (60 / base.bpm / 4) * sr);
    const pcm = new Int16Array(wav, 44);
    const guard = Math.round(0.015 * sr);
    const r1 = rms16(pcm, 0, bar - guard);
    const r2 = rms16(pcm, bar, info.frames);
    let peak = 0;
    for (let i = bar * 2; i < Math.min(pcm.length, (bar + Math.round(0.03 * sr)) * 2); i++) peak = Math.max(peak, Math.abs(pcm[i]));
    const first = onsetOf(wav, bar);
    const ok = Math.abs(info.frames - 2 * bar) <= 2 && r1 < 1e-3 && r2 > 0.01 && peak > 500 && first >= 0 && Math.abs(first - baseOnset) < 1.5;
    return { name: 'Song mutes are bar-accurate', ok, detail: `${info.frames} frames (expected ${2 * bar}), bar 1 RMS ${r1.toExponential(1)}, bar 2 RMS ${r2.toFixed(3)}, peak in first 30 ms ${peak} (kick onset +${first.toFixed(1)} ms vs ${baseOnset.toFixed(1)} ms unmuted)` };
  } finally {
    store.updatePatch((q) => ({ ...q, song: { ...q.song, enabled: false } }));
  }
}

async function variationCheck(): Promise<Result> {
  const base = testPatch(['clock', 'drums']);
  const drums = base.modules.find((m) => m.type === 'drums')!;
  if (drums.pattern?.kind === 'drums') {
    drums.pattern.lanes.kick.w[0] = 1;
    drums.pattern.lanes.kick.v[0] = 1;
  }
  drums.variants = [{ id: 'quiet', name: 'Quiet', params: { ...drums.params, level: 0 } }];
  const sr = sampleRate();
  const bar = Math.round(16 * (60 / base.bpm / 4) * sr);
  const render = async (clips: Clip[], bars: number) => {
    const song = lanesToSong({ [drums.id]: clips }, [drums.id], { enabled: true, parts: [] });
    loadPatch({ ...base, modules: base.modules.map((m) => (m.id === drums.id ? drums : m)), song });
    await sleep(500);
    const wav = await loadExportBytes(await audio.exportAudio({ kind: 'song' }));
    const pcm = new Int16Array(wav, 44);
    const guard = Math.round(0.015 * sr);
    return Array.from({ length: bars }, (_, i) => rms16(pcm, i * bar + (i ? Math.round(0.5 * sr) : 0), (i + 1) * bar - guard));
  };
  try {
    const cut = await render([{ start: 0, len: 1 }, { start: 1, len: 1, variant: 'quiet' }], 2);
    const glide = await render([{ start: 0, len: 1 }, { start: 1, len: 2, variant: 'quiet', glide: 2 }], 3);
    const ok = cut[0] > 0.01 && cut[1] < cut[0] * 0.02 && glide[0] > 0.01 && glide[1] < glide[0] * 0.9 && glide[1] > glide[2] && glide[2] < glide[0] * 0.5;
    return { name: 'Variation clips change the sound on the bar line and glide', ok, detail: `cut ${cut.map((x) => x.toFixed(3)).join(' / ')}, glide ${glide.map((x) => x.toFixed(3)).join(' / ')}` };
  } finally {
    store.updatePatch((q) => ({ ...q, song: { ...q.song, enabled: false } }));
  }
}

async function masterChainCheck(): Promise<Result> {
  const base = testPatch(['clock', 'drums']);
  const min = { ...createModule('masterin', 0, 0), rack: 'master' as const };
  const lp = { ...createModule('lowpass', 0, 0), rack: 'master' as const, params: { ...createModule('lowpass', 0, 0).params, cutoff: 150, res: 1 } };
  const mout = { ...createModule('masterout', 0, 0), rack: 'master' as const };
  const cab = (id: string, a: ModuleState, ap: string, b: ModuleState, bp: string): Cable => ({ id, from: { module: a.id, port: ap }, to: { module: b.id, port: bp } });
  const chain = (patched: boolean): Patch => ({
    ...base,
    modules: [...base.modules, min, lp, mout],
    cables: [...base.cables, ...(patched ? [cab('m1', min, 'out', lp, 'in')] : []), cab('m2', lp, 'out', mout, 'in')],
  });
  loadPatch(base);
  if (!audio.playing()) await audio.play(); // the song checks stop the transport
  await sleep(1200);
  const bright = await centroid(1500);
  loadPatch(chain(true));
  await sleep(1200);
  const dark = await centroid(1500);
  const heard = mean(await rmsSeries(800));
  loadPatch(chain(false));
  await sleep(1200);
  const silent = mean(await rmsSeries(800));
  return { name: 'Master chain processes the whole mix', ok: dark < bright * 0.6 && heard > 0.003 && silent < 0.001, detail: `centroid ${bright.toFixed(0)} Hz -> ${dark.toFixed(0)} Hz through the chain, RMS ${heard.toFixed(3)}; MASTER IN unpatched RMS ${silent.toFixed(4)}` };
}

async function loopCheck(): Promise<Result> {
  const base = testPatch(['clock', 'drums']);
  const drums = base.modules.find((m) => m.type === 'drums')!;
  const sr = sampleRate();
  const bar = Math.round(16 * (60 / base.bpm / 4) * sr);
  const song = lanesToSong({ [drums.id]: [{ start: 0, len: 2 }] }, [drums.id], { enabled: true, parts: [] });
  try {
    const frames = async (loop?: { start: number; len: number }) => {
      loadPatch({ ...base, song: { ...song, ...(loop ? { loop } : {}) } });
      await sleep(400);
      const wav = await loadExportBytes(await audio.exportAudio({ kind: 'song' }));
      return (wav.byteLength - 44) / 4;
    };
    const whole = await frames();
    const looped = await frames({ start: 1, len: 1 });
    return { name: 'Loop region limits the song', ok: Math.abs(whole - 2 * bar) < 64 && Math.abs(looped - bar) < 64, detail: `whole ${whole} frames (2 bars = ${2 * bar}), looped ${looped} (1 bar = ${bar})` };
  } finally {
    store.updatePatch((q) => ({ ...q, song: { ...q.song, enabled: false } }));
  }
}

async function audioDeviceCheck(): Promise<Result> {
  const a = await audio.request({ type: 'audio.get' });
  if (!a.device || !a.sampleRate || !a.bufferSize) return { name: 'Audio device settings', ok: false, detail: `no device info: ${JSON.stringify(a)}` };
  loadPatch(testPatch(['clock', 'drums']));
  const sizes = a.bufferSizes ?? [];
  const other = sizes.find((b) => b >= 128 && b !== a.bufferSize);
  const b = other ? await audio.request({ type: 'audio.set', bufferSize: other }) : a;
  if (!audio.playing()) await audio.play();
  await sleep(1000);
  const rms = mean(await rmsSeries(800));
  const back = other ? await audio.request({ type: 'audio.set', bufferSize: a.bufferSize }) : b;
  return { name: 'Audio device settings', ok: !b.error && b.bufferSize === (other ?? a.bufferSize) && rms > 0.003 && back.bufferSize === a.bufferSize, detail: `${a.device} ${a.sampleRate} Hz, buffer ${a.bufferSize} -> ${b.bufferSize} (${sizes.length} sizes offered), RMS ${rms.toFixed(3)}${b.error ? `, error ${b.error}` : ''}` };
}

async function racksCheck(): Promise<Result> {
  const base = testPatch(['clock', 'drums']);
  const extra = testPatch(['clock', 'bass']);
  const rack = 'rack-test';
  const second = extra.modules.map((m) => ({ ...m, id: `r2-${m.id}`, rack }));
  const cables = extra.cables.map((c) => ({ ...c, id: `r2-${c.id}`, from: { ...c.from, module: `r2-${c.from.module}` }, to: { ...c.to, module: `r2-${c.to.module}` } }));
  const both = (mixer?: Patch['mixer']): Patch => ({ ...base, racks: [{ id: rack, name: 'Rack 2' }], modules: [...base.modules, ...second], cables: [...base.cables, ...cables], mixer });
  loadPatch(both());
  if (!audio.playing()) await audio.play(); // the song checks stop the transport
  await sleep(1200);
  const all = mean(await rmsSeries(1200));
  loadPatch(both({ off: ['rack:main'], solo: [] }));
  await sleep(900);
  const second_only = mean(await rmsSeries(1200));
  loadPatch(both({ off: ['rack:main', `rack:${rack}`], solo: [] }));
  await sleep(900);
  const none = mean(await rmsSeries(1000));
  return { name: 'Racks play together and switch off separately', ok: all > 0.01 && second_only > 0.003 && second_only < all && none < 0.001, detail: `both ${all.toFixed(3)}, only rack 2 ${second_only.toFixed(3)}, both off ${none.toFixed(4)}` };
}

async function mutedSyncCheck(): Promise<Result> {
  const base = testPatch(['clock', 'drums']);
  const drumsId = base.modules.find((m) => m.type === 'drums')!.id;
  loadPatch({ ...base, song: { enabled: true, parts: [createSongPart('Silent', 2, [drumsId]), createSongPart('Full', 2)] } });
  audio.stop();
  await audio.play();
  const events: { id: string; time: number; value: number }[] = [];
  const stopTap0 = audio.onActivityEmitted((e) => events.push(e));
  await sleep(6000);
  stopTap0();
  audio.stop();
  const p = store.get().patch;
  const stepDur = 60 / p.bpm / 4;
  const barDur = stepDur * 16;
  const start = audio.transport().startTime;
  const drum = events.filter((e) => e.id === drumsId);
  const offGrid = drum.filter((e) => {
    const k = (e.time - start) / stepDur;
    return Math.abs(k - Math.round(k)) * stepDur > 0.0005;
  }).length;
  const mismatch = drum.filter((e) => Math.round((e.time - start) / stepDur) % 16 !== e.value).length;
  const songEv = events.filter((e) => e.id === SONG_ACTIVITY_ID);
  const perBar = songEv.filter((e, i) => i === 0 || Math.abs(e.time - songEv[i - 1].time - barDur) < 0.002).length === songEv.length;
  const expectedBars = 6 / barDur;
  const ok = drum.length > 10 && offGrid === 0 && mismatch === 0 && songEv.length >= expectedBars - 1.5 && songEv.length <= expectedBars + 1.5 && perBar;
  store.updatePatch((q) => ({ ...q, song: { ...q.song, enabled: false } }));
  return { name: 'Muted modules keep sync', ok, detail: `${drum.length} drum ticks, ${offGrid} off-grid, ${mismatch} step mismatches, ${songEv.length} song events in 6 s (~${expectedBars.toFixed(1)} bars), one per bar: ${perBar}` };
}

async function composerSettingsUi(): Promise<Result> {
  const notes: string[] = [];
  loadFactoryPreset('trance');
  await sleep(500);
  (document.querySelector('.song-btn') as HTMLElement).click();
  await sleep(150);
  const composer = document.querySelector('.composer');
  const auto = [...document.querySelectorAll<HTMLElement>('.composer .cp-btn')].find((b) => b.textContent?.includes('AUTO-ARRANGE'));
  auto?.click();
  await sleep(150);
  const parts = store.get().patch.song.parts;
  const arrangeOk = !!composer && parts.length === 6;
  notes.push(`${parts.length} parts`);
  const snap = () => JSON.stringify(store.get().patch.song.parts.map((x) => x.muted));
  const b = snap();
  const cell = document.querySelector('.composer .cp-cell') as HTMLElement | null;
  const lane = cell?.parentElement;
  const at = cell?.getBoundingClientRect();
  const ptr = (type: string) => new PointerEvent(type, { bubbles: true, clientX: (at?.left ?? 0) + 4, clientY: (at?.top ?? 0) + 4, pointerId: 1 });
  cell?.dispatchEvent(ptr('pointerdown'));
  lane?.dispatchEvent(ptr('pointerup'));
  await sleep(50);
  document.body.dispatchEvent(new KeyboardEvent('keydown', { key: 'Delete', code: 'Delete', bubbles: true }));
  await sleep(100);
  const cellOk = snap() !== b;
  notes.push(`clip deleted ${cellOk}`);
  (document.querySelector('.song-btn') as HTMLElement).click();
  await sleep(100);
  const closedOk = !document.querySelector('.composer');

  (document.querySelector('.gear-btn') as HTMLElement).click();
  await sleep(150);
  const modal = !!document.querySelector('.settings-modal');
  const straight = [...document.querySelectorAll<HTMLElement>('.settings-modal .seg button')].find((x) => x.textContent === 'Straight');
  straight?.click();
  await sleep(150);
  const d = document.querySelector('.cable-line')?.getAttribute('d') ?? '';
  const straightOk = d.includes('L');
  notes.push(`modal ${modal}, straight path ${straightOk}`);
  resetSettings();
  document.body.dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', code: 'Escape', bubbles: true }));
  await sleep(150);
  const modalClosed = !document.querySelector('.settings-modal');
  notes.push(`modal closed ${modalClosed}`);
  return { name: 'Composer and Settings UI', ok: arrangeOk && cellOk && closedOk && modal && straightOk && modalClosed, detail: notes.join(', ') };
}

export async function runSelfTest(): Promise<{ results: Result[]; wav?: ArrayBuffer }> {
  const results: Result[] = [];
  const longTasks: number[] = [];
  const allLong: number[] = [];
  new PerformanceObserver((l) => l.getEntries().forEach((e) => longTasks.push(Math.round(e.duration)))).observe({ entryTypes: ['longtask'] });
  let lastLate = 0;
  const stalls: string[] = [];
  const check = (name: string, ok: boolean, detail?: string) => {
    results.push({ name, ok, detail });
    const late = audio.stats().lateSteps;
    if (late > lastLate) stalls.push(`${late - lastLate} during "${name}" (long tasks: ${longTasks.join('/')}ms)`);
    lastLate = late;
    allLong.push(...longTasks);
    longTasks.length = 0;
  };
  let wav: ArrayBuffer | undefined;
  const storedBefore = ['phase.settings.v1', 'phase.autosave.v1'].map((k) => localStorage.getItem(k));
  await audio.ready;

  // 1. PLAY generates continuous music
  loadFactoryPreset('minimal');
  await audio.play();
  const series = await rmsSeries(4000);
  const audible = series.filter((r) => r > 0.003).length / series.length;
  check('PLAY generates continuous music', audible > 0.9 && audio.stats().state === 'running', `${(audible * 100).toFixed(0)}% of 50ms windows audible, mean RMS ${mean(series).toFixed(3)}`);

  // 2. Modules stay synchronized to the master grid
  store.updatePatch((p) => ({ ...p, swing: 0, groove: 0 }));
  const clockMod = store.get().patch.modules.find((m) => m.type === 'clock')!;
  setParam(clockMod.id, 'rate', '1');
  await sleep(300);
  const events: { id: string; time: number; value: number }[] = [];
  const stopTap1 = audio.onActivityEmitted((e) => events.push(e));
  await sleep(2500);
  stopTap1();
  const p = store.get().patch;
  const drums = p.modules.find((m) => m.type === 'drums')!;
  const bass = p.modules.find((m) => m.type === 'bass')!;
  const stepDur = 60 / p.bpm / 4;
  const start = audio.transport().startTime;
  const offGrid = events
    .filter((e) => e.id === drums.id || e.id === bass.id)
    .filter((e) => {
      const k = (e.time - start) / stepDur;
      return Math.abs(k - Math.round(k)) * stepDur > 0.0005;
    });
  const drumSteps = events.filter((e) => e.id === drums.id);
  const stepMismatch = drumSteps.filter((e) => Math.round((e.time - start) / stepDur) % 16 !== e.value).length;
  check('Modules stay synchronized', drumSteps.length > 10 && offGrid.length === 0 && stepMismatch === 0, `${drumSteps.length} drum ticks, ${offGrid.length} off-grid events, ${stepMismatch} step mismatches`);

  // 3. Randomization produces different results
  const sig = (q: Patch) => JSON.stringify(q.modules.filter((m) => m.type !== 'output').map((m) => [m.type, m.params, m.pattern]));
  const sigs = new Set<string>();
  for (let i = 0; i < 4; i++) {
    randomizeAll();
    sigs.add(sig(store.get().patch));
  }
  await sleep(1200);
  const stillPlaying = mean(await rmsSeries(800)) > 0.003;
  check('RANDOMIZE produces different machines', sigs.size === 4 && stillPlaying, `${sigs.size}/4 unique setups, audio after randomize: ${stillPlaying}`);

  // 4. Locked modules remain unchanged
  loadFactoryPreset('detroit');
  const target = store.get().patch.modules.find((m) => m.type === 'drums')!;
  toggleLock(target.id);
  const before = JSON.stringify(store.get().patch.modules.find((m) => m.id === target.id));
  for (let i = 0; i < 5; i++) randomizeAll();
  const after = store.get().patch.modules.find((m) => m.id === target.id);
  const stillClocked = store.get().patch.cables.some((c) => c.to.module === target.id && c.to.port === 'clk');
  const routed = store.get().patch.cables.some((c) => c.from.module === target.id);
  check('Locked modules survive RANDOMIZE', !!after && JSON.stringify(after) === before && stillClocked && routed, `identical: ${!!after && JSON.stringify(after) === before}, clocked: ${stillClocked}, routed: ${routed}`);

  // 5. Cables affect routing
  loadPatch(testPatch(['clock', 'drums']));
  await sleep(1200);
  const withCable = mean(await rmsSeries(1000));
  const outCable = store.get().patch.cables.find((c) => c.to.port === 'in')!;
  store.updatePatch((q) => ({ ...q, cables: q.cables.filter((c) => c.id !== outCable.id) }));
  await sleep(300);
  const withoutCable = mean(await rmsSeries(800));
  store.updatePatch((q) => ({ ...q, cables: [...q.cables, outCable] }));
  const clkCable = store.get().patch.cables.find((c) => c.to.port === 'clk')!;
  store.updatePatch((q) => ({ ...q, cables: q.cables.filter((c) => c.id !== clkCable.id) }));
  await sleep(250); // let activity already in flight from before the cable removal drain
  const ev2: string[] = [];
  const stopTap2 = audio.onActivityEmitted((e) => ev2.push(e.id));
  await sleep(800);
  stopTap2();
  const drumId = store.get().patch.modules.find((m) => m.type === 'drums')!.id;
  check(
    'Cables control audio & clock routing',
    withCable > 0.01 && withoutCable < withCable * 0.05 && !ev2.includes(drumId),
    `RMS patched ${withCable.toFixed(3)} vs unpatched ${withoutCable.toFixed(4)}; drum ticks without clock: ${ev2.filter((x) => x === drumId).length}`,
  );

  // 6. Parameters update the sound in real time
  loadPatch(testPatch(['clock', 'bass']));
  const bassId = store.get().patch.modules.find((m) => m.type === 'bass')!.id;
  setParam(bassId, 'envAmt', 0);
  setParam(bassId, 'density', 1);
  setParam(bassId, 'cutoff', 150);
  await sleep(700);
  const dark = await centroid(1500);
  setParam(bassId, 'cutoff', 5000);
  await sleep(300);
  const bright = await centroid(1500);
  setMaster({ volume: 0 });
  await sleep(300);
  const muted = mean(await rmsSeries(500));
  setMaster({ volume: 0.8 });
  check('Parameters change sound live', bright > dark * 1.5 && muted < 0.001, `centroid ${dark.toFixed(0)} Hz -> ${bright.toFixed(0)} Hz; master volume 0 RMS ${muted.toFixed(4)}`);

  // 7. Every effect passes and processes audio
  const fxTypes: ModuleType[] = ['reverb', 'delay', 'chorus', 'flanger', 'distortion', 'lowpass', 'highpass', 'compressor', 'bitcrusher'];
  const fxRes: string[] = [];
  let fxOk = true;
  for (const fx of fxTypes) {
    loadPatch(testPatch(['clock', 'drums', fx]));
    await sleep(600);
    const r = mean(await rmsSeries(500));
    fxRes.push(`${fx}:${r.toFixed(3)}`);
    if (!(r > 0.003)) fxOk = false;
  }
  check('All effects route audio', fxOk, fxRes.join(' '));

  // 8. Save/load restores the complete setup
  loadFactoryPreset('melodic');
  randomizeAll();
  const orig = store.get().patch;
  const restored = parsePatch(serializePatch(orig));
  loadPatch(parsePatch('{"version":1,"modules":[],"cables":[]}'));
  loadPatch(restored);
  const same = canonical(restored) === canonical(orig) && canonical(store.get().patch) === canonical(orig);
  await sleep(1000);
  const playsAfterLoad = mean(await rmsSeries(800)) > 0.003;
  check('Save/load restores the full setup', same && playsAfterLoad, `round-trip identical: ${same}, ${orig.modules.length} modules / ${orig.cables.length} cables, plays: ${playsAfterLoad}`);

  // 9. WAV export
  try {
    const bars = 2;
    const bpm = store.get().patch.bpm;
    wav = (await loadExportBytes(await audio.exportAudio({ kind: 'bars', bars })));
    const info = parseWavHeader(wav);
    const expected = Math.round(bars * 16 * (60 / bpm / 4) * sampleRate());
    const pcm = new Int16Array(wav, 44);
    let peak = 0;
    for (let i = 0; i < pcm.length; i += 7) peak = Math.max(peak, Math.abs(pcm[i]));
    check(
      'WAV export is valid',
      info.channels === 2 && info.bitsPerSample === 16 && Math.abs(info.frames - expected) <= 2 && peak > 500,
      `${info.channels}ch ${info.sampleRate}Hz ${info.bitsPerSample}bit, ${info.frames} frames (expected ${expected}), peak ${peak}`,
    );
  } catch (e) {
    check('WAV export is valid', false, String(e));
  }

  // 10. Workspace interactions, driven through real DOM pointer events
  try {
    const r = await uiChecks();
    check(r.name, r.ok, r.detail);
  } catch (e) {
    check('Workspace interactions (cables, knobs, drag)', false, String(e));
  }

  // 10b. Song, composer, settings
  for (const [name, fn] of [
    ['Song mutes are bar-accurate', songMuteCheck],
    ['Muted modules keep sync', mutedSyncCheck],
    ['Variation clips change the sound on the bar line and glide', variationCheck],
    ['Master chain processes the whole mix', masterChainCheck],
    ['Racks play together and switch off separately', racksCheck],
    ['Audio device settings', audioDeviceCheck],
    ['Loop region limits the song', loopCheck],
    ['Composer and Settings UI', composerSettingsUi],
  ] as const) {
    try {
      const r = await fn();
      check(r.name, r.ok, r.detail);
    } catch (e) {
      check(name, false, String(e));
    }
  }
  const storedAfter = ['phase.settings.v1', 'phase.autosave.v1'].map((k) => localStorage.getItem(k));
  const eph = (window as unknown as { phase?: { ephemeral?: boolean } }).phase?.ephemeral === true;
  check('Ephemeral run leaves storage untouched', eph && storedBefore.every((v, i) => v === storedAfter[i]), `ephemeral ${eph}, storage unchanged ${storedBefore.every((v, i) => v === storedAfter[i])}`);

  if (!audio.playing()) await audio.play(); // the song checks stop the transport

  // 11. Steady-state stability: a full machine playing for 20 s with the UI animating must not drop a step.
  const swapDrops = audio.stats().lateSteps;
  loadFactoryPreset('trance');
  await sleep(1500);
  const lateBefore = audio.stats().lateSteps;
  const steady = await rmsSeries(20000);
  const steadyDrops = audio.stats().lateSteps - lateBefore;
  const st = audio.stats();
  check(
    'Steady playback without dropouts (20 s)',
    steadyDrops === 0 && steady.filter((r) => r > 0.003).length / steady.length > 0.9,
    `audible ${(steady.filter((r) => r > 0.003).length / steady.length * 100).toFixed(0)}%, ctx ${st.state}, dropped steps: ${steadyDrops}; avg scheduler ${st.loadMs.toFixed(3)} ms; horizon ${st.horizonMs.toFixed(0)} ms; ` +
      `during full-rack swaps earlier: ${swapDrops} dropped ${stalls.join(', ')}; long tasks: ${allLong.sort((a, b) => b - a).slice(0, 5).join(', ') || 'none'}`,
  );
  audio.stop();
  return { results, wav };
}

/** Parity export: the factory preset of each genre as a WAV (selftest-output/parity-<genre>.wav) for the native comparison. */
async function runParityExport(genres: string[], bars: number) {
  const parity: Record<string, ArrayBuffer> = {};
  for (const spec of genres) {
    // "genre" or "genre/drums+bass": keep only those source modules (others and their cables are dropped), to find which one differs
    // optional "!k=v;k=v" overrides the kept sources' params, e.g. bigbeat/bass!density=1;prob=0 for a deterministic pattern
    const [specBody, overrides] = spec.split('!');
    const [g, only] = specBody.split('/');
    loadFactoryPreset(g);
    if (only) {
      const keep = new Set(only.split('+'));
      store.updatePatch((p) => {
        const drop = new Set(p.modules.filter((m) => ['drums', 'bass', 'lead', 'pad'].includes(m.type) && !keep.has(m.type)).map((m) => m.id));
        // "type.param=v" targets that module type; a bare "param=v" targets the kept sources
        const sets = (overrides ?? '').split(';').filter(Boolean).map((kv) => ({ key: kv.split('=')[0], v: Number(kv.split('=')[1]) }));
        const patchParams = (type: string, params: Record<string, unknown>) => {
          const out = { ...params };
          for (const { key, v } of sets) {
            const [t, k] = key.includes('.') ? key.split('.') : [undefined, key];
            if (t ? t === type : ['drums', 'bass', 'lead', 'pad'].includes(type)) out[k] = v;
          }
          return out;
        };
        return { ...p, modules: p.modules.filter((m) => !drop.has(m.id)).map((m) => ({ ...m, params: patchParams(m.type, m.params) } as typeof m)), cables: p.cables.filter((c) => !drop.has(c.from.module) && !drop.has(c.to.module)) };
      });
    }
    parity[specBody.replace('/', '_').replace('+', '-')] = (await loadExportBytes(await audio.exportAudio({ kind: 'bars', bars })));
  }
  return { results: [{ name: `parity export ${genres.join(',')} x${bars} bars`, ok: true }], parity };
}

/** MasterBus on steady 150 Hz tones in an OfflineAudioContext: reference levels for the native master bus tests. */
async function runMasterProbe() {
  const results: Result[] = [];
  for (const [glue, drive] of [[0.4, 0.1], [0, 0], [1, 0], [0.4, 0.8], [0, 0.1], [0.4, 0], [0.4, 0.4]]) {
    const row: string[] = [];
    for (const amp of [0.05, 0.1, 0.24, 0.5, 1]) {
      const ctx = new OfflineAudioContext(1, 48000 * 2, 48000);
      const bus = new MasterBus(ctx as unknown as AudioContext);
      bus.update({ volume: 1, lowcut: 25, highcut: 18000, drive, glue });
      const osc = ctx.createOscillator();
      osc.frequency.value = 150;
      const g = ctx.createGain();
      g.gain.value = amp;
      osc.connect(g).connect(bus.input);
      bus.output.disconnect();
      bus.output.connect(ctx.destination);
      osc.start();
      const d = (await ctx.startRendering()).getChannelData(0);
      let s = 0;
      for (let i = 48000; i < d.length; i++) s += d[i] * d[i];
      row.push(`${amp}:${Math.sqrt(s / (d.length - 48000)).toFixed(4)}`);
    }
    results.push({ name: `master probe glue ${glue} drive ${drive}`, ok: true, detail: row.join(' ') });
  }
  // WaveShaper latency: an impulse through an identity-ish curve, peak position
  for (const over of ['none', '2x', '4x'] as const) {
    const ctx = new OfflineAudioContext(1, 4096, 48000);
    const buf = ctx.createBuffer(1, 4096, 48000);
    buf.getChannelData(0)[1000] = 0.5;
    const src = ctx.createBufferSource();
    src.buffer = buf;
    const sh = ctx.createWaveShaper();
    sh.curve = new Float32Array([-1, 0, 1]);
    sh.oversample = over;
    src.connect(sh).connect(ctx.destination);
    src.start();
    const d = (await ctx.startRendering()).getChannelData(0);
    let pk = 0;
    for (let i = 0; i < d.length; i++) if (Math.abs(d[i]) > Math.abs(d[pk])) pk = i;
    results.push({ name: `shaper latency oversample ${over}`, ok: true, detail: `peak at ${pk} (${pk - 1000} after the impulse), value ${d[pk].toFixed(4)}` });
  }
  // the drive stage alone: 150 Hz tone -> WaveShaper(shaperCurve(0.05, soft), 2x) vs the tone: gain and sign
  for (const over of ['none', '2x', '4x'] as const) {
    const ctx = new OfflineAudioContext(1, 48000, 48000);
    const osc = ctx.createOscillator();
    osc.frequency.value = 150;
    const g = ctx.createGain();
    g.gain.value = 0.05;
    const sh = ctx.createWaveShaper();
    sh.curve = shaperCurve(0.05, 'soft');
    sh.oversample = over;
    osc.connect(g).connect(sh).connect(ctx.destination);
    osc.start();
    const d = (await ctx.startRendering()).getChannelData(0);
    let dot = 0, ee = 0;
    for (let i = 24000; i < 48000; i++) {
      const x = 0.05 * Math.sin(2 * Math.PI * 150 * (i / 48000));
      dot += d[i] * x;
      ee += x * x;
    }
    results.push({ name: `shaper probe oversample ${over}`, ok: true, detail: `gain along tone ${(dot / ee).toFixed(3)}` });
  }
  return { results };
}

export function registerSelfTest() {
  const w = window as unknown as Record<string, unknown> & { phase?: { reportSelfTest?: (r: unknown) => Promise<void> } };
  w.__phaseSelfTest = async () => {
    try {
      const r = await runSelfTest();
      await w.phase?.reportSelfTest?.(r);
    } catch (e) {
      await w.phase?.reportSelfTest?.({ results: [{ name: 'self-test crashed', ok: false, detail: String((e as Error).stack ?? e) }] });
    }
  };
  w.__phaseParity = async (genres: string, bars: number) => {
    try {
      await w.phase?.reportSelfTest?.(await runParityExport(genres.split(','), bars));
    } catch (e) {
      await w.phase?.reportSelfTest?.({ results: [{ name: 'parity export crashed', ok: false, detail: String((e as Error).stack ?? e) }] });
    }
  };
  w.__phaseMasterProbe = async () => {
    await w.phase?.reportSelfTest?.(await runMasterProbe());
  };
  w.__phaseDemo = async (spec = 'melodic', zoom = 0) => {
    // screenshot mode: --genre=krautrock+composer+settings also opens the composer (with an arrangement) and/or settings
    const [genre, ...ui] = spec.split('+');
    loadFactoryPreset(genre);
    if (ui.includes('composer')) {
      autoArrangeSong();
      setSongEnabled(true);
      await sleep(100);
      (document.querySelector('.song-btn') as HTMLElement | null)?.click();
    }
    if (ui.includes('settings')) (document.querySelector('.gear-btn') as HTMLElement | null)?.click();
    await audio.play();
    if (zoom > 0) {
      await sleep(100);
      store.updatePatch((p) => ({ ...p, view: { x: 20, y: 20, zoom } }));
    }
  };
}
