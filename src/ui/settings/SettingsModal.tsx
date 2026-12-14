import { useEffect, useState } from 'react';
import { GENRES } from '../../core/genres';
import { LOOKAHEAD_SECONDS, type AppSettings, type LookaheadMode } from '../../core/settings';
import type { AudioDevices } from '../../engine-client/protocol';
import { engine } from '../../state/engine';
import { resetSettings, setSettings, useSettings } from '../../state/settings';
import './settings.css';

function Row({ label, hint, children }: { label: string; hint?: string; children: React.ReactNode }) {
  return (
    <div className="row">
      <div className="lbl">
        <span>{label}</span>
        {hint && <span className="hint">{hint}</span>}
      </div>
      <div className="ctl">{children}</div>
    </div>
  );
}

function Toggle({ on, onChange, label }: { on: boolean; onChange: (v: boolean) => void; label: string }) {
  return <button type="button" role="switch" aria-checked={on} aria-label={label} className={`toggle${on ? ' on' : ''}`} onClick={() => onChange(!on)} />;
}

/** Output device, sample rate and buffer size of the native engine. The Web Audio fallback leaves this to the browser. */
function AudioDevice() {
  const [info, setInfo] = useState<AudioDevices | null>(null);
  const [busy, setBusy] = useState(false);
  const [failed, setFailed] = useState(false);
  useEffect(() => {
    if (engine.kind !== 'native') return;
    engine.request({ type: 'audio.get' }).then(setInfo, () => setFailed(true));
  }, []);
  if (engine.kind !== 'native') return <Row label="Output device" hint="The browser picks the output device, sample rate and buffer size." children={<span className="val">System default</span>} />;
  if (failed) return <Row label="Output device" hint="Could not read the audio devices." children={null} />;
  if (!info) return <Row label="Output device" children={<span className="val">Reading devices…</span>} />;
  const change = async (c: { driver?: string; device?: string; sampleRate?: number; bufferSize?: number }) => {
    setBusy(true);
    try {
      setInfo(await engine.request({ type: 'audio.set', ...c }));
    } catch {
      setFailed(true);
    }
    setBusy(false);
  };
  const devices = info.types.find((t) => t.driver === info.driver)?.devices ?? [];
  const sel = (value: string | number | undefined, opts: (string | number)[], fmt: (v: never) => string, set: (v: string) => void) => (
    <select value={value ?? ''} disabled={busy} onChange={(e) => set(e.target.value)}>
      {value === undefined && <option value="">None</option>}
      {opts.map((o) => (
        <option key={o} value={o}>
          {fmt(o as never)}
        </option>
      ))}
    </select>
  );
  return (
    <>
      {info.types.length > 1 && <Row label="Audio driver">{sel(info.driver, info.types.map((t) => t.driver), String, (v) => change({ driver: v }))}</Row>}
      <Row label="Output device">{sel(info.device, devices, String, (v) => change({ device: v }))}</Row>
      <Row label="Sample rate">{sel(info.sampleRate, info.sampleRates ?? [], (v: number) => `${v} Hz`, (v) => change({ sampleRate: Number(v) }))}</Row>
      <Row label="Buffer size" hint={info.latencyMs ? `About ${info.latencyMs.toFixed(1)} ms output latency. Raise it if the sound crackles.` : 'Raise it if the sound crackles.'}>
        {sel(info.bufferSize, info.bufferSizes ?? [], (v: number) => `${v} samples`, (v) => change({ bufferSize: Number(v) }))}
      </Row>
      {info.error && <div className="hint" role="alert">{info.error}</div>}
    </>
  );
}

const MIN_K = Math.log(0.25);
const MAX_K = Math.log(4);
const LOOKAHEADS: { id: LookaheadMode; label: string }[] = [
  { id: 'low', label: 'Low' },
  { id: 'balanced', label: 'Balanced' },
  { id: 'stable', label: 'Stable' },
];
const SCALES: AppSettings['uiScale'][] = [0.8, 0.9, 1, 1.1, 1.25, 1.5];

export function SettingsModal({ onClose }: { onClose: () => void }) {
  const s = useSettings((x) => x);

  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if (e.key === 'Escape') {
        e.stopPropagation();
        onClose();
      }
    };
    window.addEventListener('keydown', onKey, true);
    return () => window.removeEventListener('keydown', onKey, true);
  }, [onClose]);

  const numSel = <T extends number>(v: T, set: (n: T) => void, opts: T[], fmt: (n: T) => string) => (
    <select value={v} onChange={(e) => set(Number(e.target.value) as T)}>
      {opts.map((o) => (
        <option key={o} value={o}>
          {fmt(o)}
        </option>
      ))}
    </select>
  );

  return (
    <div className="settings-overlay" onMouseDown={(e) => e.target === e.currentTarget && onClose()}>
      <div className="settings-modal" role="dialog" aria-modal="true" aria-label="Settings">
        <header>
          <h2>SETTINGS</h2>
        </header>
        <div className="settings-body">
          <h3>Audio</h3>
          <AudioDevice />
          <Row label="Output level" hint="Monitor level. Not included in exports; the patch MASTER VOLUME is.">
            <input type="range" min={0} max={1} step={0.01} value={s.outputLevel} onChange={(e) => setSettings({ outputLevel: Number(e.target.value) })} />
            <span className="val">{Math.round(s.outputLevel * 100)}%</span>
          </Row>
          <Row label="Default export length">
            <select
              value={String(s.exportBars)}
              onChange={(e) => setSettings({ exportBars: (e.target.value === 'song' ? 'song' : Number(e.target.value)) as AppSettings['exportBars'] })}
            >
              {[4, 8, 16, 32, 64].map((n) => (
                <option key={n} value={n}>
                  {n} bars
                </option>
              ))}
              <option value="song">Arrangement</option>
            </select>
          </Row>
          <Row label="Scheduler lookahead" hint="Lower reacts to edits faster; higher resists dropouts under load">
            <div className="seg">
              {LOOKAHEADS.map((l) => (
                <button key={l.id} type="button" className={s.lookahead === l.id ? 'on' : ''} title={`${LOOKAHEAD_SECONDS[l.id] * 1000} ms`} onClick={() => setSettings({ lookahead: l.id })}>
                  {l.label}
                </button>
              ))}
            </div>
          </Row>

          <h3>Generation</h3>
          <Row label="Startup genre">
            <select value={s.startupGenre} onChange={(e) => setSettings({ startupGenre: e.target.value })}>
              {GENRES.map((g) => (
                <option key={g.id} value={g.id}>
                  {g.label}
                </option>
              ))}
            </select>
          </Row>
          <Row label="Bars per new arrangement part">
            {numSel(s.partBars, (n) => setSettings({ partBars: n }), [4, 8, 16, 32], (n) => `${n} bars`)}
          </Row>
          <Row label="RANDOMIZE respects harmony lock" hint="Off: RANDOMIZE rerolls key, scale and chords even when locked">
            <Toggle label="RANDOMIZE respects harmony lock" on={s.randomizeRespectsHarmonyLock} onChange={(v) => setSettings({ randomizeRespectsHarmonyLock: v })} />
          </Row>

          <h3>Interface</h3>
          <Row label="Knob sensitivity">
            <input
              type="range"
              min={MIN_K}
              max={MAX_K}
              step={0.01}
              value={Math.log(s.knobSensitivity)}
              onChange={(e) => setSettings({ knobSensitivity: Math.round(Math.exp(Number(e.target.value)) * 100) / 100 })}
            />
            <span className="val">{s.knobSensitivity.toFixed(2)}×</span>
          </Row>
          <Row label="Cable style">
            <div className="seg">
              {(['curved', 'straight'] as const).map((c) => (
                <button key={c} type="button" className={s.cableStyle === c ? 'on' : ''} onClick={() => setSettings({ cableStyle: c })}>
                  {c === 'curved' ? 'Curved' : 'Straight'}
                </button>
              ))}
            </div>
          </Row>
          <Row label="Show activity meters">
            <Toggle label="Show activity meters" on={s.showMeters} onChange={(v) => setSettings({ showMeters: v })} />
          </Row>
          <Row label="UI scale" hint="Only works in the desktop app">
            {numSel(s.uiScale, (n) => setSettings({ uiScale: n }), SCALES, (n) => `${Math.round(n * 100)}%`)}
          </Row>

          <h3>Files</h3>
          <Row label="Autosave patch and restore it on launch">
            <Toggle label="Autosave" on={s.autosave} onChange={(v) => setSettings({ autosave: v })} />
          </Row>
        </div>
        <footer>
          <button type="button" onClick={resetSettings}>
            Reset to defaults
          </button>
          <button type="button" onClick={onClose}>
            Close
          </button>
        </footer>
      </div>
    </div>
  );
}
