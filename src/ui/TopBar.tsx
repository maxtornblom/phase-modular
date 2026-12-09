import { useEffect, useRef, useState } from 'react';
import { GENRES } from '../core/genres';
import { parsePatch, serializePatch } from '../core/patch';
import { NOTE_NAMES, SCALES, degreeLabel } from '../core/theory';
import { loadPatch, newPatch, randomizeAll, regenerateHarmony, setGlobal, toggleHarmonyLock } from '../state/actions';
import { engine } from '../state/engine';
import { openTextFile, saveFile } from '../state/files';
import { store, usePatch } from '../state/store';
import { onFrame } from './activity';
import { Icon } from './Icon';

export function useTransport() {
  const [playing, setPlaying] = useState(engine.playing);
  // follow the engine (export can start playback on its own)
  useEffect(() => onFrame(() => setPlaying(engine.playing)), []);
  const toggle = async () => {
    if (engine.playing) engine.stop();
    else await engine.play();
    setPlaying(engine.playing);
  };
  return { playing, toggle };
}

/** Numeric field that can be dragged vertically, scrolled or typed into. */
function DragNumber({ value, min, max, onChange, label, fmt = (v) => String(v) }: { value: number; min: number; max: number; onChange: (v: number) => void; label: string; fmt?: (v: number) => string }) {
  const start = useRef<{ y: number; v: number } | null>(null);
  const clamp = (v: number) => Math.max(min, Math.min(max, v));
  return (
    <label className="field drag-number" title={`${label} — drag or scroll`}>
      <span className="field-label">{label}</span>
      <span
        className="field-value"
        onPointerDown={(e) => {
          (e.target as HTMLElement).setPointerCapture(e.pointerId);
          start.current = { y: e.clientY, v: value };
        }}
        onPointerMove={(e) => {
          if (!start.current) return;
          onChange(clamp(Math.round(start.current.v + (start.current.y - e.clientY) / (e.shiftKey ? 8 : 2))));
        }}
        onPointerUp={() => (start.current = null)}
        onWheel={(e) => onChange(clamp(value + (e.deltaY < 0 ? 1 : -1)))}
      >
        {fmt(value)}
      </span>
    </label>
  );
}

export function TopBar({ transport }: { transport: ReturnType<typeof useTransport> }) {
  const bpm = usePatch((p) => p.bpm);
  const swing = usePatch((p) => p.swing);
  const groove = usePatch((p) => p.groove);
  const key = usePatch((p) => p.key);
  const scale = usePatch((p) => p.scale);
  const genre = usePatch((p) => p.genre);
  const harmony = usePatch((p) => p.harmony);
  const [exporting, setExporting] = useState<number | null>(null);
  const [bars, setBars] = useState(16);
  const [msg, setMsg] = useState<string | null>(null);

  useEffect(() => {
    if (!msg) return;
    const t = setTimeout(() => setMsg(null), 3500);
    return () => clearTimeout(t);
  }, [msg]);

  const save = async () => {
    const path = await saveFile(`phase-${genre}-${bpm}bpm.phase.json`, serializePatch(store.get().patch), 'json', 'PHASE patch');
    if (path) setMsg('Saved');
  };
  const load = async () => {
    const text = await openTextFile('json', 'PHASE patch');
    if (!text) return;
    try {
      loadPatch(parsePatch(text));
      setMsg('Loaded');
    } catch (e) {
      setMsg(`Load failed: ${(e as Error).message}`);
    }
  };
  const exportWav = async () => {
    if (exporting !== null) {
      engine.cancelExport();
      return;
    }
    setExporting(0);
    try {
      const wav = await engine.exportWav(bars, (f) => setExporting(f));
      const path = await saveFile(`phase-${genre}-${bpm}bpm-${bars}bars.wav`, wav, 'wav', 'WAV audio');
      if (path) setMsg('WAV exported');
    } catch (e) {
      setMsg((e as Error).message);
    } finally {
      setExporting(null);
    }
  };

  return (
    <div className="topbar">
      <div className="brand">
        PHASE<span>modular</span>
      </div>
      <button className={`play${transport.playing ? ' on' : ''}`} onClick={transport.toggle} title="Play / Stop (Space)">
        <Icon name={transport.playing ? 'stop' : 'play'} size={16} />
        {transport.playing ? 'STOP' : 'PLAY'}
      </button>
      <div className="group">
        <DragNumber label="BPM" value={bpm} min={80} max={180} onChange={(v) => setGlobal({ bpm: v })} />
        <DragNumber label="SWING" value={Math.round(swing * 100)} min={0} max={100} onChange={(v) => setGlobal({ swing: v / 100 })} fmt={(v) => `${v}%`} />
        <DragNumber label="GROOVE" value={Math.round(groove * 100)} min={0} max={100} onChange={(v) => setGlobal({ groove: v / 100 })} fmt={(v) => `${v}%`} />
      </div>
      <div className="group">
        <label className="field">
          <span className="field-label">KEY</span>
          <select value={key} onChange={(e) => setGlobal({ key: Number(e.target.value) })}>
            {NOTE_NAMES.map((n, i) => (
              <option key={n} value={i}>
                {n}
              </option>
            ))}
          </select>
        </label>
        <label className="field">
          <span className="field-label">SCALE</span>
          <select value={scale} onChange={(e) => setGlobal({ scale: e.target.value })}>
            {Object.entries(SCALES).map(([id, s]) => (
              <option key={id} value={id}>
                {s.label}
              </option>
            ))}
          </select>
        </label>
        <div className="field chords">
          <span className="field-label">CHORDS</span>
          <span className="chord-chip">
            <button onClick={regenerateHarmony} disabled={harmony.locked} title="New progression">
              {harmony.progression.map(degreeLabel).join(' · ')}
              <small> /{harmony.barsPerChord}bar</small>
            </button>
            <button className={`mini${harmony.locked ? ' on' : ''}`} onClick={toggleHarmonyLock} title={harmony.locked ? 'Unlock key, scale & chords' : 'Lock key, scale & chords during RANDOMIZE'}>
              <Icon name={harmony.locked ? 'lock' : 'unlock'} size={12} />
            </button>
          </span>
        </div>
      </div>
      <div className="group">
        <label className="field">
          <span className="field-label">GENRE</span>
          <select value={genre} onChange={(e) => randomizeAll(e.target.value)} title="Choosing a genre generates a new machine in that style (locked modules are kept)">
            {GENRES.map((g) => (
              <option key={g.id} value={g.id}>
                {g.label}
              </option>
            ))}
          </select>
        </label>
        <button className="randomize" onClick={() => randomizeAll()} title="Generate a new machine. Locked modules are kept. (R)">
          <Icon name="dice" size={15} /> RANDOMIZE
        </button>
      </div>
      <div className="spacer" />
      {msg && <div className="toast">{msg}</div>}
      <div className="group files">
        <button onClick={newPatch} title="New empty rack">
          <Icon name="file" /> <span className="lbl">NEW</span>
        </button>
        <button onClick={save} title="Save patch (Ctrl+S)">
          <Icon name="save" /> <span className="lbl">SAVE</span>
        </button>
        <button onClick={load} title="Load patch (Ctrl+O)">
          <Icon name="open" /> <span className="lbl">LOAD</span>
        </button>
        <span className="export">
          <select value={bars} onChange={(e) => setBars(Number(e.target.value))} title="Bars to record" disabled={exporting !== null}>
            {[4, 8, 16, 32, 64].map((b) => (
              <option key={b} value={b}>
                {b} bars
              </option>
            ))}
          </select>
          <button onClick={exportWav} className={exporting !== null ? 'rec' : ''} title="Record bars from the next downbeat to a WAV file">
            <Icon name="wave" />
            {exporting !== null ? `REC ${Math.round(exporting * 100)}%` : 'WAV'}
          </button>
        </span>
      </div>
    </div>
  );
}
