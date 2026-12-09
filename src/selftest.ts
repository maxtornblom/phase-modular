// End-to-end checks that run inside the real app (Electron `--selftest`), against the real audio engine
// and the real rendered UI.
import { regeneratePattern } from './core/generate/params';
import { createModule, parsePatch, serializePatch } from './core/patch';
import { Rng } from './core/rng';
import { createSongPart, SONG_ACTIVITY_ID } from './core/song';
import type { Cable, ModuleState, ModuleType, Patch } from './core/types';
import { parseWavHeader } from './engine/wav';
import { loadFactoryPreset, loadPatch, randomizeAll, setMaster, setParam, toggleLock } from './state/actions';
import { engine } from './state/engine';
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
  const a = engine.master.analyser;
  const buf = new Float32Array(a.fftSize);
  const out: number[] = [];
  const end = performance.now() + ms;
  while (performance.now() < end) {
    a.getFloatTimeDomainData(buf);
    let s = 0;
    for (const x of buf) s += x * x;
    out.push(Math.sqrt(s / buf.length));
    await sleep(50);
  }
  return out;
}

/** Spectral centroid (Hz) of the master, averaged over `ms`. */
async function centroid(ms: number): Promise<number> {
  const a = engine.master.analyser;
  const bins = new Float32Array(a.frequencyBinCount);
  const vals: number[] = [];
  const end = performance.now() + ms;
  while (performance.now() < end) {
    a.getFloatFrequencyData(bins);
    let num = 0;
    let den = 0;
    bins.forEach((db, i) => {
      const mag = Math.pow(10, db / 20);
      num += mag * ((i * engine.ctx.sampleRate) / 2 / bins.length);
      den += mag;
    });
    if (den > 0) vals.push(num / den);
    await sleep(60);
  }
  return mean(vals);
}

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
  return { ...p, swing: 0, groove: 0, modules: [{ ...out, x: 100 + types.length * 360, y: 100 }, ...ms], cables };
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
      for (let i = from * 2; i < q.length; i++) if (Math.abs(q[i]) > 500) return (i / 2 - from) / engine.ctx.sampleRate * 1000;
      return -1;
    };
    const baseOnset = onsetOf(await engine.exportWav(1)); // the kick's own latency after a bar line
    const wav = await engine.exportSong();
    const info = parseWavHeader(wav);
    const sr = engine.ctx.sampleRate;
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

async function mutedSyncCheck(): Promise<Result> {
  const base = testPatch(['clock', 'drums']);
  const drumsId = base.modules.find((m) => m.type === 'drums')!.id;
  loadPatch({ ...base, song: { enabled: true, parts: [createSongPart('Silent', 2, [drumsId]), createSongPart('Full', 2)] } });
  engine.stop();
  await engine.play();
  const events: { id: string; time: number; value: number }[] = [];
  engine.activityTap = (e) => events.push(e);
  await sleep(6000);
  engine.activityTap = undefined;
  engine.stop();
  const p = store.get().patch;
  const stepDur = 60 / p.bpm / 4;
  const barDur = stepDur * 16;
  const start = engine.transport.startTime;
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
  (document.querySelector('.composer .cp-cell') as HTMLElement | null)?.click();
  await sleep(100);
  const cellOk = snap() !== b;
  notes.push(`cell toggled ${cellOk}`);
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
    const late = engine.transport.lateSteps;
    if (late > lastLate) stalls.push(`${late - lastLate} during "${name}" (long tasks: ${longTasks.join('/')}ms)`);
    lastLate = late;
    allLong.push(...longTasks);
    longTasks.length = 0;
  };
  let wav: ArrayBuffer | undefined;
  const storedBefore = ['phase.settings.v1', 'phase.autosave.v1'].map((k) => localStorage.getItem(k));
  await engine.ready;

  // 1. PLAY generates continuous music
  loadFactoryPreset('minimal');
  await engine.play();
  const series = await rmsSeries(4000);
  const audible = series.filter((r) => r > 0.003).length / series.length;
  check('PLAY generates continuous music', audible > 0.9 && engine.ctx.state === 'running', `${(audible * 100).toFixed(0)}% of 50ms windows audible, mean RMS ${mean(series).toFixed(3)}`);

  // 2. Modules stay synchronized to the master grid
  store.updatePatch((p) => ({ ...p, swing: 0, groove: 0 }));
  const clockMod = store.get().patch.modules.find((m) => m.type === 'clock')!;
  setParam(clockMod.id, 'rate', '1');
  await sleep(300);
  const events: { id: string; time: number; value: number }[] = [];
  engine.activityTap = (e) => events.push(e);
  await sleep(2500);
  engine.activityTap = undefined;
  const p = store.get().patch;
  const drums = p.modules.find((m) => m.type === 'drums')!;
  const bass = p.modules.find((m) => m.type === 'bass')!;
  const stepDur = 60 / p.bpm / 4;
  const start = engine.transport.startTime;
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
  const ev2: string[] = [];
  engine.activityTap = (e) => ev2.push(e.id);
  await sleep(800);
  engine.activityTap = undefined;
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
    wav = await engine.exportWav(bars);
    const info = parseWavHeader(wav);
    const expected = Math.round(bars * 16 * (60 / bpm / 4) * engine.ctx.sampleRate);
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

  if (!engine.playing) await engine.play(); // the song checks stop the transport

  // 11. Steady-state stability: a full machine playing for 20 s with the UI animating must not drop a step.
  const swapDrops = engine.transport.lateSteps;
  loadFactoryPreset('trance');
  await sleep(1500);
  const lateBefore = engine.transport.lateSteps;
  const steady = await rmsSeries(20000);
  const steadyDrops = engine.transport.lateSteps - lateBefore;
  const st = engine.stats();
  check(
    'Steady playback without dropouts (20 s)',
    steadyDrops === 0 && steady.filter((r) => r > 0.003).length / steady.length > 0.9,
    `audible ${(steady.filter((r) => r > 0.003).length / steady.length * 100).toFixed(0)}%, ctx ${engine.ctx.state}, dropped steps: ${steadyDrops}; avg scheduler ${st.loadMs.toFixed(3)} ms; horizon ${(engine.transport.lookahead * 1000).toFixed(0)} ms; ` +
      `during full-rack swaps earlier: ${swapDrops} dropped ${stalls.join(', ')}; long tasks: ${allLong.sort((a, b) => b - a).slice(0, 5).join(', ') || 'none'}`,
  );
  engine.stop();
  return { results, wav };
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
    await engine.play();
    if (zoom > 0) {
      await sleep(100);
      store.updatePatch((p) => ({ ...p, view: { x: 20, y: 20, zoom } }));
    }
  };
}
