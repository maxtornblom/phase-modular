// Welcome screen (as in Modurand): start something new, open a file, or pick a recent rack or a demo.
import { useMemo, useState } from 'react';
import { GENRES } from '../core/genres';
import { SPECS, portOffset } from '../core/moduleSpecs';
import { estimateHeight, parsePatch } from '../core/patch';
import type { Patch } from '../core/types';
import { factoryPatch, loadPatch, newPatch, randomizeAll } from '../state/actions';
import { openTextFile } from '../state/files';
import { listPresets, loadPreset } from '../state/library';
import { Icon } from './Icon';

const KEY = 'phase.welcome';

export function welcomeAtStartup(): boolean {
  try {
    return localStorage.getItem(KEY) !== 'off';
  } catch {
    return false;
  }
}

/** A tiny drawing of a rack: modules as coloured boxes and cables as lines. */
export function RackThumb({ patch }: { patch: Patch }) {
  const ms = patch.modules;
  if (!ms.length) return <svg className="thumb" />;
  const x0 = Math.min(...ms.map((m) => m.x)) - 20;
  const y0 = Math.min(...ms.map((m) => m.y)) - 20;
  const x1 = Math.max(...ms.map((m) => m.x + SPECS[m.type].width)) + 20;
  const y1 = Math.max(...ms.map((m) => m.y + estimateHeight(m.type))) + 20;
  const byId = new Map(ms.map((m) => [m.id, m]));
  return (
    <svg className="thumb" viewBox={`${x0} ${y0} ${x1 - x0} ${y1 - y0}`} preserveAspectRatio="xMidYMid meet">
      {ms.map((m) => (
        <g key={m.id}>
          <rect x={m.x} y={m.y} width={SPECS[m.type].width} height={estimateHeight(m.type)} rx={8} className="thumb-mod" />
          <rect x={m.x + 10} y={m.y} width={SPECS[m.type].width - 20} height={6} fill={SPECS[m.type].color} />
        </g>
      ))}
      {patch.cables.map((c) => {
        const a = byId.get(c.from.module);
        const b = byId.get(c.to.module);
        if (!a || !b) return null;
        const o1 = portOffset(a.type, c.from.port, 'out');
        const o2 = portOffset(b.type, c.to.port, 'in');
        const ax = a.x + o1.x;
        const ay = a.y + o1.y;
        const bx = b.x + o2.x;
        const by = b.y + o2.y;
        return <path key={c.id} d={`M ${ax} ${ay} C ${ax + 60} ${ay + 80}, ${bx - 60} ${by + 80}, ${bx} ${by}`} className="thumb-cable" />;
      })}
    </svg>
  );
}

export function Welcome({ onClose }: { onClose: () => void }) {
  const [tab, setTab] = useState<'recent' | 'demos'>(() => (listPresets().length ? 'recent' : 'demos'));
  const [startup, setStartup] = useState(welcomeAtStartup);
  const recent = useMemo(
    () =>
      listPresets().flatMap((e) => {
        try {
          return [{ name: e.name, patch: loadPreset(e), entry: e }];
        } catch {
          return [];
        }
      }),
    [],
  );
  const demos = useMemo(() => GENRES.map((g) => ({ name: g.label, patch: factoryPatch(g.id) })), []);
  const items = tab === 'recent' ? recent : demos;
  const go = (fn: () => void) => {
    fn();
    onClose();
  };
  const toggleStartup = (on: boolean) => {
    setStartup(on);
    try {
      localStorage.setItem(KEY, on ? 'on' : 'off');
    } catch {
      /* ignore */
    }
  };

  return (
    <div className="welcome-backdrop" onPointerDown={(e) => e.target === e.currentTarget && onClose()}>
      <div className="welcome" role="dialog" aria-label="Welcome">
        <aside className="welcome-news">
          <div className="welcome-news-title">What's new</div>
          <p>Mixer with variations, Arrange lanes with variation clips and glides, right-click menus everywhere, hover help on every knob and a dark mode.</p>
          <p className="muted">Tip: pick a style, press Random, then use the part buttons to change one part at a time.</p>
        </aside>
        <section className="welcome-main">
          <header className="welcome-head">
            <span className="logo-box">PHASE</span>
            <span className="muted">v0.2</span>
            <button className="welcome-x" onClick={onClose} aria-label="Close">
              ×
            </button>
          </header>
          <div className="welcome-actions">
            <button className="wa primary" onClick={() => go(newPatch)}>
              <span className="wa-icon">
                <Icon name="plus" size={18} />
              </span>
              <span>
                <b>New project</b>
                <small>An empty rack</small>
              </span>
            </button>
            <button className="wa" onClick={() => go(() => randomizeAll())}>
              <span className="wa-icon">
                <Icon name="dice" size={18} />
              </span>
              <span>
                <b>Random track</b>
                <small>A whole track in one style</small>
              </span>
            </button>
            <button
              className="wa"
              onClick={async () => {
                const text = await openTextFile('json', 'PHASE patch');
                if (text) go(() => loadPatch(parsePatch(text)));
              }}
            >
              <span className="wa-icon">
                <Icon name="open" size={18} />
              </span>
              <span>
                <b>Open file</b>
                <small>Project or rack</small>
              </span>
            </button>
          </div>
          <div className="welcome-tabs" role="tablist">
            <button role="tab" aria-selected={tab === 'recent'} className={tab === 'recent' ? 'on' : ''} onClick={() => setTab('recent')}>
              Recent
            </button>
            <button role="tab" aria-selected={tab === 'demos'} className={tab === 'demos' ? 'on' : ''} onClick={() => setTab('demos')}>
              Demos
            </button>
          </div>
          <div className="welcome-grid">
            {items.length === 0 && <p className="muted">Nothing saved yet. Store a rack from the side bar (My presets) and it shows up here.</p>}
            {items.map((it) => (
              <button key={it.name} className="welcome-card" onClick={() => go(() => loadPatch(it.patch))}>
                <RackThumb patch={it.patch} />
                <b>{it.name}</b>
                <small>
                  {GENRES.find((g) => g.id === it.patch.genre)?.label ?? it.patch.genre} · {it.patch.bpm} BPM · {it.patch.modules.length} modules
                </small>
              </button>
            ))}
          </div>
          <footer className="welcome-foot">
            <label>
              <input type="checkbox" checked={startup} onChange={(e) => toggleStartup(e.target.checked)} /> Show at startup
            </label>
            <button className="wa-continue" onClick={onClose}>
              Continue
            </button>
          </footer>
        </section>
      </div>
    </div>
  );
}
