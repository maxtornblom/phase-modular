#include "TestPages.h"

namespace phase::testpages
{
namespace
{
// Shared prelude: tiny client over window.__JUCE__.backend (what B2's juceBridge does), no JUCE index.js.
const char* kPrelude = R"JS(
  if (!window.__JUCE__ && window.__PHASE_HIDDEN_JUCE__) window.__JUCE__ = window.__PHASE_HIDDEN_JUCE__; // --webaudio-ui
  const be = window.__JUCE__ && window.__JUCE__.backend;
  const results = [];
  const check = (name, pass, detail) => {
    results.push({ name, pass: !!pass, detail: detail === undefined ? '' : String(detail).slice(0, 400) });
    try { console.log((pass ? 'PASS ' : 'FAIL ') + name + (detail !== undefined ? ' :: ' + detail : '')); } catch (e) {}
  };
  const show = (txt) => { const el = document.getElementById('phase-test-out'); if (el) el.textContent += txt + '\n'; };
  let nextId = 1;
  const pending = new Map();
  const listeners = [];
  const onEvt = (fn) => listeners.push(fn);
  const send = (cmd, timeoutMs = 5000) => new Promise((resolve) => {
    const id = nextId++;
    const timer = setTimeout(() => { pending.delete(id); resolve({ type: 'reply', id, ok: false, error: 'timeout' }); }, timeoutMs);
    pending.set(id, (e) => { clearTimeout(timer); resolve(e); });
    be.emitEvent('phase:cmd', JSON.stringify({ id, cmd }));
  });
  const report = (extra) => {
    const pass = results.length > 0 && results.every((r) => r.pass);
    const result = Object.assign({ pass, results }, extra || {});
    show(JSON.stringify(result, null, 1));
    be.emitEvent('phase:cmd', JSON.stringify({ id: 900000 + nextId++, cmd: { type: 'host.selftestResult', result } }));
  };
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  if (be) {
    be.addEventListener('phase:evt', (s) => {
      let e;
      try { e = typeof s === 'string' ? JSON.parse(s) : s; } catch (err) { check('event payload is valid JSON', false, err); return; }
      if (e.type === 'reply') { const p = pending.get(e.id); if (p) { pending.delete(e.id); p(e); } }
      for (const l of listeners) l(e, s);
    });
  }
)JS";

const char* kSelftest = R"JS(
  const PATCH = {
    version: 1, bpm: 128, swing: 0.1, groove: 0.2, key: 9, scale: 'minor',
    harmony: { progression: [0, 5, 3, 4], barsPerChord: 2 },
    master: { volume: 0.8, lowcut: 25, highcut: 18000, drive: 0.1, glue: 0.4 },
    song: { enabled: false, parts: [{ id: 'p1', name: 'Intro', bars: 8, muted: ['bass1'] }] },
    modules: [
      { id: 'clock1', type: 'clock', params: { run: true, rate: '1' } },
      { id: 'drums1', type: 'drums', params: { level: 0.9, density: 0.6, kit: '909', tight: true },
        pattern: { kind: 'drums', length: 16, lanes: {
          kick: { w: [1,0,0,0,1,0,0,0,1,0,0,0,1,0,0,0], v: [1,0,0,0,1,0,0,0,1,0,0,0,1,0,0,0] },
          snare: { w: Array(16).fill(0), v: Array(16).fill(0) }, clap: { w: Array(16).fill(0), v: Array(16).fill(0) },
          chh: { w: Array(16).fill(0.5), v: Array(16).fill(0.7) }, ohh: { w: Array(16).fill(0), v: Array(16).fill(0) },
          perc: { w: Array(16).fill(0), v: Array(16).fill(0) } } } },
      { id: 'bass1', type: 'bass', params: { cutoff: 800 },
        pattern: { kind: 'notes', length: 16, steps: Array.from({ length: 16 }, (_, i) => ({ w: i % 2 ? 0 : 1, deg: 0, oct: 0, len: 1, acc: false, slide: false })) } },
      { id: 'bogus1', type: 'not-a-module', params: {} },
      { id: 'cmp1', type: 'compressor', params: {} },
      { id: 'out1', type: 'output', params: { level: 1 } },
    ],
    cables: [
      { id: 'c1', from: { module: 'clock1', port: 'out' }, to: { module: 'drums1', port: 'clk' } },
      { id: 'c2', from: { module: 'drums1', port: 'out' }, to: { module: 'out1', port: 'in' } },
    ],
  };
  const ev = { ready: 0, frames: 0, stats: 0, acks: [], progress: [], logs: [], lastFrame: null, lastStats: null };
  onEvt((e) => {
    if (e.type === 'ready') ev.ready++;
    else if (e.type === 'frame') { ev.frames++; ev.lastFrame = e.frame; }
    else if (e.type === 'stats') { ev.stats++; ev.lastStats = e.stats; }
    else if (e.type === 'patchAck') ev.acks.push(e.ack);
    else if (e.type === 'exportProgress') ev.progress.push(e.fraction);
    else if (e.type === 'log') ev.logs.push(e);
  });
  (async () => {
    const T0 = performance.now();
    check('window.__JUCE__.backend present', !!be);
    if (!be) return;
    const h = await send({ type: 'hello', protocol: 1, client: 'bridge-selftest' });
    check('hello -> reply ok', h.ok, h.error);
    check('hello info: kind=native protocol=1', h.result && h.result.kind === 'native' && h.result.protocol === 1, JSON.stringify(h.result));
    await sleep(50);
    check('ready event received once', ev.ready === 1, ev.ready);
    const bad = await send({ type: 'hello', protocol: 99, client: 'x' });
    check('protocol mismatch rejected', !bad.ok, bad.error);

    const sp = await send({ type: 'setPatch', rev: 7, patch: PATCH });
    check('setPatch -> reply ok', sp.ok, sp.error);
    await sleep(50);
    const ack = ev.acks.find((a) => a.rev === 7);
    check('patchAck rev=7', !!ack, JSON.stringify(ev.acks));
    // expected: the PATCH modules whose type the engine does not advertise (hello info.supportedModules)
    const unsupported = PATCH.modules.filter((m) => !(h.result.supportedModules || []).includes(m.type)).map((m) => m.id);
    check('patchAck.unsupported = modules outside info.supportedModules', ack && JSON.stringify(ack.unsupported) === JSON.stringify(unsupported),
      ack && JSON.stringify(ack.unsupported) + ' vs ' + JSON.stringify(unsupported));
    const badPatch = await send({ type: 'setPatch', rev: 8, patch: { modules: 5 } });
    check('malformed patch -> error reply', !badPatch.ok, badPatch.error);

    const p = await send({ type: 'play' });
    check('play -> reply ok', p.ok, p.error);
    const f0 = ev.frames;
    await sleep(1000);
    const nPlay = ev.frames - f0;
    check('~30 Hz frames while playing', nPlay >= 24 && nPlay <= 36, nPlay + ' frames in 1000 ms');
    const lf = ev.lastFrame;
    check('frame.transport.playing = true', lf && lf.transport.playing === true, lf && JSON.stringify(lf.transport));
    check('frame.meters.cmp1 = compressor reduction (number <= 0)',
      lf && typeof lf.meters.cmp1 === 'number' && lf.meters.cmp1 <= 0, lf && JSON.stringify(lf.meters));
    check('frame shape (activity[], meters{}, master.scope[128], master.spectrum[64], songBar null)',
      lf && Array.isArray(lf.activity) && typeof lf.meters === 'object' && typeof lf.master.rms === 'number'
        && lf.master.scope.length === 128 && lf.master.spectrum.length === 64 && lf.transport.songBar === null
        && typeof lf.now === 'number' && typeof lf.droppedActivity === 'number',
      lf && JSON.stringify(lf).slice(0, 300));
    const st = await send({ type: 'getStats' });
    check('getStats -> reply with stats', st.ok && typeof st.result.state === 'string' && st.result.playing === true && st.result.lateSteps === 0, JSON.stringify(st.result));
    check('stats events at ~4 Hz', ev.stats >= 4, ev.stats + ' stats events so far');

    const tel = await send({ type: 'setTelemetry', config: { rateHz: 60 } });
    check('setTelemetry -> reply ok', tel.ok, tel.error);
    const f1 = ev.frames;
    await sleep(1000);
    const n60 = ev.frames - f1;
    check('setTelemetry rateHz 60 -> ~60 frames/s', n60 >= 45, n60 + ' frames in 1000 ms');
    await send({ type: 'setTelemetry', config: { rateHz: 30 } });

    const s = await send({ type: 'stop' });
    check('stop -> reply ok', s.ok, s.error);
    await sleep(300);
    check('frame.transport.playing = false after stop', ev.lastFrame && ev.lastFrame.transport.playing === false);
    const f2 = ev.frames;
    await sleep(1000);
    const nIdle = ev.frames - f2;
    check('idle frames throttled to ~5 Hz', nIdle >= 3 && nIdle <= 7, nIdle + ' frames in 1000 ms');

    const lvl = await send({ type: 'setOutputLevel', value: 0.5 });
    check('setOutputLevel -> reply ok', lvl.ok, lvl.error);
    const la = await send({ type: 'setLookahead', seconds: 0.1 });
    check('setLookahead accepted (ignored)', la.ok, la.error);
    const unk = await send({ type: 'nope' });
    check('unknown command -> error reply', !unk.ok && /unknown/.test(unk.error), unk.error);
    be.emitEvent('phase:cmd', '{not json');
    await sleep(150);
    check('malformed JSON -> log event', ev.logs.some((l) => /malformed/.test(l.message)), JSON.stringify(ev.logs));

    const pl = await send({ type: 'plugin.list' });
    check('plugin.list -> reply array', pl.ok && Array.isArray(pl.result), JSON.stringify(pl));
    const pld = await send({ type: 'plugin.load', pluginId: 'nope' });
    check('plugin.load bogus -> error reply', !pld.ok, pld.error);

    const ex = await send({ type: 'exportStart', exportId: 'selftest-1', spec: { kind: 'bars', bars: 1 } }, 60000);
    check('exportStart -> WireExportResult {kind:file}', ex.ok && ex.result.data.kind === 'file' && ex.result.channels === 2 && ex.result.frames > 0, JSON.stringify(ex.result || ex.error));
    check('exportProgress 0 .. 1', ev.progress.length >= 2 && ev.progress[0] === 0 && ev.progress[ev.progress.length - 1] === 1, JSON.stringify(ev.progress));
    const exBad = await send({ type: 'exportStart', exportId: 'selftest-2', spec: { kind: 'bars', bars: 0 } });
    check('exportStart invalid spec -> error reply', !exBad.ok, exBad.error);

    if (UI_CHECKS) {
      const root = document.getElementById('root');
      check('React UI mounted (#root has children)', root && root.children.length > 0, root ? root.children.length : 'no #root');
      check('page origin', true, location.href);
    }
    report({ kind: 'bridge-selftest', ms: Math.round(performance.now() - T0), frames: ev.frames, exportPath: ex.result && ex.result.data.path, url: location.href });
  })().catch((err) => { check('selftest threw', false, (err && err.stack) || err); report({ kind: 'bridge-selftest' }); });
)JS";

const char* kBench = R"JS(
  (async () => {
    if (!be) return;
    const h = await send({ type: 'hello', protocol: 1, client: 'bridge-bench' });
    check('hello', h.ok, h.error);
    const gaps = []; let n = 0, bytes = 0, parseMs = 0, last = 0, activity = 0, first = 0;
    onEvt((e, raw) => {
      if (e.type !== 'frame') return;
      const t = performance.now();
      // Re-parse cost: the client gets a string and JSON.parses it once (measured separately here).
      const t0 = performance.now(); JSON.parse(raw); parseMs += performance.now() - t0;
      bytes += raw.length; activity += e.frame.activity.length; n++;
      if (last) gaps.push(t - last); else first = t;
      last = t;
    });
    let raf = 0; let rafRun = true; const rafLoop = () => { raf++; if (rafRun) requestAnimationFrame(rafLoop); }; requestAnimationFrame(rafLoop);
    const T0 = performance.now();
    await sleep(SECONDS * 1000);
    rafRun = false;
    const dur = (performance.now() - T0) / 1000;
    gaps.sort((a, b) => a - b);
    const q = (p) => gaps.length ? +gaps[Math.min(gaps.length - 1, Math.floor(p * gaps.length))].toFixed(2) : 0;
    const res = {
      kind: 'bridge-bench', seconds: +dur.toFixed(2), framesReceived: n, fps: +(n / dur).toFixed(1),
      activityPerSec: Math.round(activity / dur), avgFrameChars: n ? Math.round(bytes / n) : 0,
      jsParseMsAvg: n ? +(parseMs / n).toFixed(3) : 0, gapMsP50: q(0.5), gapMsP95: q(0.95), gapMsP99: q(0.99), gapMsMax: q(1),
      rafFps: +(raf / dur).toFixed(1), url: location.href,
    };
    check('frames received', n > 0, n);
    report(res);
  })().catch((err) => { check('bench threw', false, (err && err.stack) || err); report({ kind: 'bridge-bench' }); });
)JS";

juce::String wrap (const juce::String& body)
{
    return "(function(){\n'use strict';\nif (window.__phaseTestStarted) return; window.__phaseTestStarted = true;\n"
           + juce::String (kPrelude) + body + "\n})();\n";
}
} // namespace

juce::String selftestScript (bool uiChecks)
{
    return wrap ("const UI_CHECKS = " + juce::String (uiChecks ? "true" : "false") + ";\n" + juce::String (kSelftest));
}

juce::String benchScript (double seconds)
{
    return wrap ("const SECONDS = " + juce::String (seconds) + ";\n" + juce::String (kBench));
}

juce::String pageFor (const juce::String& title, const juce::String& script)
{
    return "<!doctype html><html><head><meta charset=\"UTF-8\"><title>" + title + "</title>"
           "<style>body{background:#0d0e10;color:#ddd;font:13px/1.4 monospace;padding:16px}</style></head>"
           "<body><h3>" + title + "</h3><pre id=\"phase-test-out\"></pre><script>" + script + "</script></body></html>";
}
} // namespace phase::testpages
