import { useEffect, useRef, useState } from 'react';
import { GENRES } from '../core/genres';
import { SPECS } from '../core/moduleSpecs';
import { parsePatch, serializePatch } from '../core/patch';
import { NOTE_NAMES, SCALES, degreeLabel } from '../core/theory';
import type { ModuleType } from '../core/types';
import { clearRack, loadPatch, newPatch, randomizeAll, randomKnobs, rollPart, PART_TYPES, type PartMode, redo, regenerateHarmony, undo, variation, setGlobal, toggleHarmonyLock } from '../state/actions';
import { engine } from '../state/engine';
import { openTextFile, saveFile } from '../state/files';
import { store, useCanRedo, useCanUndo, usePatch } from '../state/store';
import { setTheme, useTheme } from './theme';
import { openMenu } from './ContextMenu';
import { onFrame } from './activity';
import { PART_DND, rackOf, useRackView } from './rackView';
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
  const view = useRackView();
  const here = view === 'master' ? 'main' : view;
  return (
    <div className="part-buttons">
      <span className="row-label">Parts</span>
      {PART_TYPES.map((t) => {
        const present = modules.some((m) => m.type === t && rackOf(m) === here);
        return (
          <button
            key={t}
            draggable
            onDragStart={(e) => {
              e.dataTransfer.setData(PART_DND, t);
              e.dataTransfer.effectAllowed = 'copy';
            }}
            className={`part-btn cat-${SPECS[t].category}${present ? ' present' : ''}`}
            onClick={() => rollPart(t, mode)}
            onContextMenu={(e) =>
              openMenu(e, [
                { heading: SPECS[t].label },
                { label: 'Replace this part', onClick: () => rollPart(t, 'replace') },
                { label: 'Add another one', onClick: () => rollPart(t, 'add') },
                { label: 'Only this part', onClick: () => rollPart(t, 'solo') },
              ])
            } title={`${SPECS[t].label}: ${MODES.find((x) => x.id === mode)!.tip.toLowerCase()}`}>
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

/** bar.beat.step of the playhead, read straight from the engine every frame. */
function PositionDisplay() {
  const el = useRef<HTMLSpanElement>(null);
  useEffect(
    () =>
      onFrame(() => {
        const t = engine.transport();
        const step = t.playing ? Math.max(0, t.step) : 0;
        const text = `${Math.floor(step / 16) + 1}. ${Math.floor((step % 16) / 4) + 1}. ${(step % 4) + 1}`;
        if (el.current && el.current.textContent !== text) el.current.textContent = text;
      }),
    [],
  );
  return (
    <span className="position" title="Bar. beat. step">
      <span ref={el}>1. 1. 1</span>
    </span>
  );
}

export function useTransport() {
  const [playing, setPlaying] = useState(engine.playing());
  // follow the engine (export can start playback on its own)
  useEffect(() => onFrame(() => setPlaying(engine.playing())), []);
  /** `resume` (Shift+Space): play on from where it stopped instead of from the start */
  const toggle = async (resume = false) => {
    if (engine.playing()) engine.stop();
    else await engine.play(resume);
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

export function TopBar({ transport, composerOpen, onToggleComposer, onOpenSettings, onOpenWelcome, onOpenExport }: { transport: ReturnType<typeof useTransport>; composerOpen: boolean; onToggleComposer: () => void; onOpenSettings: () => void; onOpenWelcome: () => void; onOpenExport: () => void }) {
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


  const [mode, setMode] = useState<PartMode>('replace');
  const theme = useTheme();
  const genreLabel = GENRES.find((g) => g.id === genre)?.label ?? genre;

  return (
    <div className="topbar">
      <div className="tb-row tb-main">
        <button className="brand logo-box" onClick={onOpenWelcome} title="Welcome screen: new project, random track, recent racks and demos">
          PHASE
        </button>
        <DragNumber label="BPM" value={bpm} min={80} max={180} onChange={(v) => setGlobal({ bpm: v })} />
        <div className="transport">
          <button className={`play${transport.playing ? ' on' : ''}`} onClick={() => transport.toggle()} title="Play from the start / Stop (Space). Shift+Space continues from where it stopped" aria-label={transport.playing ? 'Stop' : 'Play'}>
            <Icon name={transport.playing ? 'stop' : 'play'} size={16} />
          </button>
          <button className="stop-btn" onClick={() => transport.playing && transport.toggle()} disabled={!transport.playing} title="Stop" aria-label="Stop">
            <Icon name="stop" size={14} />
          </button>
          <button className="rec-btn" onClick={onOpenExport} title="Export the mix, stems or MIDI" aria-label="Record">
            <Icon name="record" size={16} />
          </button>
          <PositionDisplay />
        </div>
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
          <button onClick={onOpenExport} title="Export: the mix, stems or MIDI">
            <Icon name="download" /> <span className="lbl">EXPORT</span>
          </button>
          <span className="theme-switch" role="group" aria-label="Theme">
            <button className={`theme-btn${theme === 'light' ? ' on' : ''}`} onClick={() => setTheme('light')} title="Light theme" aria-pressed={theme === 'light'}>
              <Icon name="sun" size={15} />
            </button>
            <button className={`theme-btn${theme === 'dark' ? ' on' : ''}`} onClick={() => setTheme('dark')} title="Dark theme" aria-pressed={theme === 'dark'}>
              <Icon name="moon" size={15} />
            </button>
          </span>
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
        <button onClick={clearRack} title="Clear the rack (Undo brings it back)">
          Clear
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
