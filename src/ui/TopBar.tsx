import { useEffect, useRef, useState } from 'react';
import { GENRES } from '../core/genres';
import { SPECS } from '../core/moduleSpecs';
import { parsePatch, serializePatch } from '../core/patch';
import { NOTE_NAMES, SCALES, degreeLabel } from '../core/theory';
import type { ModuleType } from '../core/types';
import { loadPatch, newPatch, randomizeAll, randomKnobs, rollPart, PART_TYPES, type PartMode, redo, regenerateHarmony, undo, variation, setGlobal, toggleHarmonyLock } from '../state/actions';
import { engine } from '../state/engine';
import { saveExport } from '../engine-client/exportSave';
import { openTextFile, saveFile } from '../state/files';
import { getSettings } from '../state/settings';
import { store, useCanRedo, useCanUndo, usePatch } from '../state/store';
import { songTotalBars } from '../core/song';
import { toggleTheme } from './theme';
import { onFrame } from './activity';
import { Icon } from './Icon';

/** Stable dot colour per genre, spread around the hue wheel. */
const genreColor = (id: string) => {
  const i = GENRES.findIndex((g) => g.id === id);
  return `hsl(${Math.round((i * 360) / GENRES.length + 12)} 75% 58%)`;
};

const PART_LABEL: Partial<Record<ModuleType, string>> = { drums: 'KICK', bass: 'BASS', lead: 'LEAD', pad: 'PAD', sequencer: 'SEQ' };
const MODES: { id: PartMode; tip: string }[] = [
  { id: 'replace', tip: 'Part buttons re-roll that part' },
  { id: 'add', tip: 'Part buttons layer another copy of the part' },
  { id: 'solo', tip: 'Part buttons clear the rack and keep only that part' },
];

function PartButtons({ mode }: { mode: PartMode }) {
  const modules = usePatch((p) => p.modules);
  return (
    <div className="part-buttons">
      <span className="row-label">Parts</span>
      {PART_TYPES.map((t) => {
        const present = modules.some((m) => m.type === t);
        return (
          <button key={t} className={`part-btn cat-${SPECS[t].category}${present ? ' present' : ''}`} onClick={() => rollPart(t, mode)} title={`${SPECS[t].label}: ${MODES.find((x) => x.id === mode)!.tip.toLowerCase()}`}>
            <i className="dot" />
            {PART_LABEL[t]}
          </button>
        );
      })}
    </div>
  );
}

function ModeSwitch({ mode, onChange }: { mode: PartMode; onChange: (m: PartMode) => void }) {
  return (
    <span className="mode-switch" role="group" aria-label="Part mode">
      <span className="row-label">Mode</span>
      {MODES.map((x) => (
        <button key={x.id} className={mode === x.id ? 'on' : ''} onClick={() => onChange(x.id)} title={x.tip}>
          {x.id[0].toUpperCase() + x.id.slice(1)}
        </button>
      ))}
    </span>
  );
}

export function useTransport() {
  const [playing, setPlaying] = useState(engine.playing());
  // follow the engine (export can start playback on its own)
  useEffect(() => onFrame(() => setPlaying(engine.playing())), []);
  const toggle = async () => {
    if (engine.playing()) engine.stop();
    else await engine.play();
    setPlaying(engine.playing());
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

export function TopBar({ transport, composerOpen, onToggleComposer, onOpenSettings }: { transport: ReturnType<typeof useTransport>; composerOpen: boolean; onToggleComposer: () => void; onOpenSettings: () => void }) {
  const bpm = usePatch((p) => p.bpm);
  const swing = usePatch((p) => p.swing);
  const groove = usePatch((p) => p.groove);
  const key = usePatch((p) => p.key);
  const scale = usePatch((p) => p.scale);
  const genre = usePatch((p) => p.genre);
  const harmony = usePatch((p) => p.harmony);
  const song = usePatch((p) => p.song);
  const canUndo = useCanUndo();
  const canRedo = useCanRedo();
  const songBars = songTotalBars(song);
  const [exporting, setExporting] = useState<number | null>(null);
  const [bars, setBars] = useState<number | 'song'>(getSettings().exportBars);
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
      const mode = bars === 'song' && songBars === 0 ? 16 : bars;
      const result = await engine.exportAudio(mode === 'song' ? { kind: 'song' } : { kind: 'bars', bars: mode }, (f) => setExporting(f));
      const path = await saveExport(result, `phase-${genre}-${bpm}bpm-${mode === 'song' ? 'arrangement' : `${mode}bars`}.wav`);
      if (path) setMsg('Recording saved');
    } catch (e) {
      setMsg((e as Error).message);
    } finally {
      setExporting(null);
    }
  };

  const [mode, setMode] = useState<PartMode>('replace');
  const genreLabel = GENRES.find((g) => g.id === genre)?.label ?? genre;

  return (
    <div className="topbar">
      <div className="tb-row tb-main">
        <div className="brand">
          <svg viewBox="0 0 64 64" width="22" height="22" aria-hidden="true" className="brand-icon">
            <path d="M 4,32 C 9,32 13,20 18,20 C 23,20 27,32 32,32 C 37,32 41,44 46,44 C 51,44 55,32 60,32" fill="none" stroke="#ff9f43" strokeWidth="4" strokeLinecap="round" className="brand-wave-o" />
            <path d="M 4,20 C 9,20 13,32 18,32 C 23,32 27,44 32,44 C 37,44 41,32 46,32 C 51,32 55,20 60,20" fill="none" stroke="#4cc9f0" strokeWidth="4" strokeLinecap="round" className="brand-wave-c" />
          </svg>
          PHASE<span>modular</span>
        </div>
        <DragNumber label="BPM" value={bpm} min={80} max={180} onChange={(v) => setGlobal({ bpm: v })} />
        <button className={`play${transport.playing ? ' on' : ''}`} onClick={transport.toggle} title="Play / Stop (Space)">
          <Icon name={transport.playing ? 'stop' : 'play'} size={16} />
          {transport.playing ? 'STOP' : 'PLAY'}
        </button>
        <div className="group">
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
            <select value={bars === 'song' && songBars === 0 ? 16 : bars} onChange={(e) => setBars(e.target.value === 'song' ? 'song' : Number(e.target.value))} title="Bars to record" disabled={exporting !== null}>
              {[4, 8, 16, 32, 64].map((b) => (
                <option key={b} value={b}>
                  {b} bars
                </option>
              ))}
              {songBars > 0 && <option value="song">Arrange ({songBars})</option>}
            </select>
            <button onClick={exportWav} className={exporting !== null ? 'rec' : ''} title="Record bars from the next downbeat to a WAV file">
              <Icon name="wave" />
              {exporting !== null ? `REC ${Math.round(exporting * 100)}%` : 'RECORD'}
            </button>
          </span>
          <button className="theme-btn" onClick={toggleTheme} title="Light / dark theme" aria-label="Toggle theme">
            ◐
          </button>
          <button className="gear-btn" onClick={onOpenSettings} title="Settings" aria-label="Settings">
            <Icon name="settings" size={15} />
          </button>
        </div>
      </div>

      <div className="tb-row tb-styles" role="tablist" aria-label="Genre">
        {GENRES.map((g) => (
          <button key={g.id} role="tab" aria-selected={g.id === genre} className={`style-tab${g.id === genre ? ' on' : ''}`} onClick={() => randomizeAll(g.id)} title="Generate a new machine in this style (locked modules are kept)">
            <i className="dot" style={{ background: genreColor(g.id) }} />
            {g.label}
          </button>
        ))}
      </div>

      <div className="tb-row tb-actions">
        <button className="randomize" onClick={() => randomizeAll()} title="Generate a new machine. Locked modules are kept. (R)">
          <Icon name="dice" size={15} /> Random {genreLabel.toLowerCase()}
        </button>
        <button onClick={variation} title="Keep the patch, change the rhythm and a few knobs. Locked modules are kept. (N)">
          Variation
        </button>
        <button onClick={randomKnobs} title="New values for every knob, cables and patterns stay. (K)">
          Random knobs
        </button>
        <button onClick={undo} disabled={!canUndo} title="Undo (Ctrl+Z)">
          Undo
        </button>
        <button onClick={redo} disabled={!canRedo} title="Redo (Ctrl+Shift+Z)">
          Redo
        </button>
        <div className="spacer" />
        <button className={`song-btn${composerOpen ? ' on' : ''}`} onClick={onToggleComposer} aria-pressed={composerOpen} title="Arrange: build a track from parts with per-part mutes">
          ARRANGE
          {song.enabled && <i className="song-dot" />}
        </button>
        <ModeSwitch mode={mode} onChange={setMode} />
      </div>

      <div className="tb-row tb-parts">
        <PartButtons mode={mode} />
      </div>
    </div>
  );
}
