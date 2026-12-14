// Rack tabs above the rack: the first rack, extra racks and "+". Each tab has its on/off and solo, like a mixer channel.
import { useState } from 'react';
import { addRack, duplicateRack, removeRack, renameRack, rollPart, showRack, toggleTrackOff, toggleTrackSolo } from '../../state/actions';
import { usePatch } from '../../state/store';
import { openMenu } from '../ContextMenu';
import type { ModuleType } from '../../core/types';
import { PART_DND, useRackView } from '../rackView';

function Tab({ id, name, removable }: { id: string; name: string; removable: boolean }) {
  const view = useRackView();
  const [editing, setEditing] = useState(false);
  const key = `rack:${id}`;
  const off = usePatch((p) => !!p.mixer?.off.includes(key));
  const solo = usePatch((p) => !!p.mixer?.solo.includes(key));
  const done = (v: string) => {
    setEditing(false);
    if (removable) renameRack(id, v);
  };
  return (
    <div
      className={`rack-tab${view === id ? ' on' : ''}${off ? ' off' : ''}`}
      onClick={() => showRack(id)}
      onDoubleClick={() => removable && setEditing(true)}
      onDragOver={(e) => e.dataTransfer.types.includes(PART_DND) && e.preventDefault()}
      onDrop={(e) => {
        const t = e.dataTransfer.getData(PART_DND) as ModuleType;
        if (!t) return;
        e.preventDefault();
        rollPart(t, 'replace', id);
        showRack(id);
      }}
      onContextMenu={(e) =>
        openMenu(e, [
          { heading: name },
          ...(removable ? [{ label: 'Rename', onClick: () => setEditing(true) }] : []),
          { label: 'Duplicate rack', onClick: () => duplicateRack(id) },
          ...(removable ? [{ label: 'Delete rack', danger: true, onClick: () => removeRack(id) }] : []),
        ])
      }
    >
      {editing ? (
        <input autoFocus defaultValue={name} onClick={(e) => e.stopPropagation()} onBlur={(e) => done(e.target.value)} onKeyDown={(e) => (e.key === 'Enter' || e.key === 'Escape') && (e.currentTarget.blur())} />
      ) : (
        <span className="rt-name">{name}</span>
      )}
      <button className={`rt-btn${off ? '' : ' lit'}`} title={off ? 'Switch the rack on' : 'Switch the rack off'} onClick={(e) => (e.stopPropagation(), toggleTrackOff(key))} />
      <button className={`rt-s${solo ? ' on' : ''}`} title="Solo this rack (Ctrl+click: add)" onClick={(e) => (e.stopPropagation(), toggleTrackSolo(key, e.ctrlKey || e.metaKey))}>
        S
      </button>
    </div>
  );
}

export function RackTabs() {
  const racks = usePatch((p) => p.racks);
  return (
    <div className="rack-tabs" onPointerDown={(e) => e.stopPropagation()}>
      <Tab id="main" name="Rack 1" removable={false} />
      {racks?.map((r) => (
        <Tab key={r.id} id={r.id} name={r.name} removable />
      ))}
      <button className="rack-tab-add" title="Add a rack: its own parts and Output, on the same clock and tempo" onClick={addRack}>
        +
      </button>
    </div>
  );
}
