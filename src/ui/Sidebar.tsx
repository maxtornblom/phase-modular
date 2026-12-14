import { useState } from 'react';
import { GENRES } from '../core/genres';
import { EFFECT_TYPES, SOURCE_TYPES, SPECS } from '../core/moduleSpecs';
import type { ModuleType } from '../core/types';
import { addModule, loadFactoryPreset, loadPatch } from '../state/actions';
import { deletePreset, listPresets, loadPreset, savePreset } from '../state/library';
import { store } from '../state/store';
import { Icon } from './Icon';
import { useRackView } from './rackView';
import { DND_TYPE } from './workspace/Workspace';

function addAtCenter(type: ModuleType) {
  const ws = document.querySelector('.workspace')?.getBoundingClientRect();
  const v = store.get().patch.view;
  const n = store.get().patch.modules.length;
  const cx = ws ? (ws.width / 2 - v.x) / v.zoom : 300;
  const cy = ws ? (ws.height / 2 - v.y) / v.zoom : 200;
  addModule(type, cx - SPECS[type].width / 2 + (n % 5) * 18, cy - 120 + (n % 5) * 18);
}

function ModuleItem({ type }: { type: ModuleType }) {
  const s = SPECS[type];
  return (
    <button
      className="browser-item"
      draggable
      onDragStart={(e) => {
        e.dataTransfer.setData(DND_TYPE, type);
        e.dataTransfer.effectAllowed = 'copy';
      }}
      onClick={() => addAtCenter(type)}
      title={`${s.description}\nClick or drag into the rack.`}
    >
      <i style={{ background: s.color }} />
      <span>{s.label}</span>
      <small>{s.short}</small>
    </button>
  );
}

export function Sidebar() {
  const [presets, setPresets] = useState(listPresets);
  const [name, setName] = useState('');
  const [error, setError] = useState<string | null>(null);
  const [query, setQuery] = useState('');
  const q = query.trim().toLowerCase();
  const hit = (label: string) => !q || label.toLowerCase().includes(q);
  const master = useRackView() === 'master';
  const sources = master ? [] : SOURCE_TYPES.filter((t) => hit(SPECS[t].label));
  const effects = EFFECT_TYPES.filter((t) => hit(SPECS[t].label));
  const genres = GENRES.filter((g) => hit(g.label));

  const saveCurrent = () => {
    const n = name.trim() || `Patch ${presets.length + 1}`;
    setPresets(savePreset(n, store.get().patch));
    setName('');
  };

  return (
    <aside className="sidebar">
      <label className="side-search">
        <svg width="14" height="14" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" aria-hidden>
          <circle cx="11" cy="11" r="6" />
          <path d="M20 20l-4.5-4.5" />
        </svg>
        <input value={query} placeholder="Search" onChange={(e) => setQuery(e.target.value)} onKeyDown={(e) => e.key === 'Escape' && setQuery('')} aria-label="Search modules and presets" />
      </label>
      <section hidden={sources.length === 0}>
        <h3>Generators</h3>
        {sources.map((t) => (
          <ModuleItem key={t} type={t} />
        ))}
      </section>
      <section hidden={effects.length === 0}>
        <h3>Effects</h3>
        {effects.map((t) => (
          <ModuleItem key={t} type={t} />
        ))}
      </section>
      <section hidden={genres.length === 0}>
        <h3>Genre presets</h3>
        {genres.map((g) => (
          <button key={g.id} className="preset-item" onClick={() => loadFactoryPreset(g.id)} title={`Load the ${g.label} factory machine (${g.bpm[0]}–${g.bpm[1]} BPM)`}>
            <span>{g.label}</span>
            <small>{Math.round((g.bpm[0] + g.bpm[1]) / 2)}</small>
          </button>
        ))}
      </section>
      <section>
        <h3>My presets</h3>
        <div className="preset-save">
          <input value={name} placeholder="Name…" onChange={(e) => setName(e.target.value)} onKeyDown={(e) => e.key === 'Enter' && saveCurrent()} />
          <button onClick={saveCurrent} title="Store the current rack in the library">
            <Icon name="plus" />
          </button>
        </div>
        {presets.length === 0 && <p className="muted">Nothing stored yet.</p>}
        {presets.filter((p) => hit(p.name)).map((p) => (
          <div key={p.name} className="preset-item user">
            <button
              onClick={() => {
                try {
                  loadPatch(loadPreset(p));
                  setError(null);
                } catch (e) {
                  setError((e as Error).message);
                }
              }}
            >
              {p.name}
            </button>
            <button className="mini" onClick={() => setPresets(deletePreset(p.name))} title="Delete preset">
              <Icon name="trash" size={12} />
            </button>
          </div>
        ))}
        {error && <p className="error">{error}</p>}
      </section>
    </aside>
  );
}
