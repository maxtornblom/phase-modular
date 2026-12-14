import { useEffect, useMemo, useRef } from 'react';
import { SPECS } from '../../core/moduleSpecs';
import { songTracks } from '../../core/song';
import type { ModuleState, ModuleType } from '../../core/types';
import { VARIANT_TYPES } from '../../engine-client/scenes';
import { showPanel } from '../layout';
import { addVariant, openMasterChain, removeModule, removeVariant, rollPart, setMaster, setParam, toggleTrackOff, toggleTrackSolo } from '../../state/actions';
import { Icon } from '../Icon';
import { openMenu } from '../ContextMenu';
import { goToSource } from '../goToSource';
import { engine as audio } from '../../state/engine';
import { usePatch } from '../../state/store';
import { onActivity, onFrame } from '../activity';
import './mixer.css';

// Fader travel is linear in dB: top = +0 dB (gain 1), bottom = -60 dB, and the very bottom is silence.
const FLOOR = -60;
const SCALE = [0, -6, -12, -18, -24, -36, -48];
const toPos = (gain: number) => (gain <= 0 ? 0 : Math.min(1, Math.max(0, 1 - (20 * Math.log10(gain)) / FLOOR)));
const toGain = (pos: number) => (pos <= 0.005 ? 0 : Math.pow(10, ((1 - pos) * FLOOR) / 20));
const dB = (v: number) => (v <= 0.001 ? '-inf' : (20 * Math.log10(v)).toFixed(1));

/** dB fader with a scale and a level meter beside it. Drag (Shift = fine), wheel, double-click = 0 dB. */
function Fader({ value, onChange, label, meter }: { value: number; onChange: (v: number) => void; label: string; meter: (bar: HTMLDivElement) => () => void }) {
  const track = useRef<HTMLDivElement>(null);
  const bar = useRef<HTMLDivElement>(null);
  const drag = useRef<{ y: number; pos: number } | null>(null);
  const pos = toPos(value);
  useEffect(() => (bar.current ? meter(bar.current) : undefined), [meter]);
  useEffect(() => {
    const el = track.current!;
    const wheel = (e: WheelEvent) => {
      e.preventDefault();
      onChange(Math.round(toGain(Math.min(1, Math.max(0, toPos(value) + (e.deltaY < 0 ? 1 : -1) * (e.shiftKey ? 0.005 : 0.02)))) * 1000) / 1000);
    };
    el.addEventListener('wheel', wheel, { passive: false });
    return () => el.removeEventListener('wheel', wheel);
  });
  const set = (p: number) => onChange(Math.round(toGain(Math.min(1, Math.max(0, p))) * 1000) / 1000);
  return (
    <div
      className="mx-fader"
      ref={track}
      role="slider"
      aria-label={label}
      aria-valuemin={0}
      aria-valuemax={1}
      aria-valuenow={value}
      title={`${label}: ${dB(value)} dB. Drag (Shift = fine), scroll, double-click for 0 dB`}
      onDoubleClick={() => onChange(1)}
      onPointerDown={(e) => {
        e.preventDefault();
        try {
          e.currentTarget.setPointerCapture(e.pointerId);
        } catch {
          /* synthetic pointer */
        }
        const r = e.currentTarget.getBoundingClientRect();
        const clicked = 1 - (e.clientY - r.top) / r.height;
        // a click on the track jumps there; a grab near the thumb drags from where it is
        const start = Math.abs(clicked - pos) < 0.06 ? pos : clicked;
        if (start !== pos) set(start);
        drag.current = { y: e.clientY, pos: start };
      }}
      onPointerMove={(e) => {
        const d = drag.current;
        if (!d) return;
        const h = e.currentTarget.getBoundingClientRect().height;
        set(d.pos + ((d.y - e.clientY) / h) * (e.shiftKey ? 0.2 : 1));
      }}
      onPointerUp={() => (drag.current = null)}
      onPointerCancel={() => (drag.current = null)}
    >
      <div className="mx-meter" ref={bar}>
        <i />
        <i />
      </div>
      <div className="mx-scale">
        {SCALE.map((d) => (
          <span key={d} style={{ top: `${(d / FLOOR) * 100}%` }}>
            {d === 0 ? '0' : -d}
          </span>
        ))}
      </div>
      <div className="mx-thumb" style={{ top: `${(1 - pos) * 100}%` }} />
    </div>
  );
}

/** Meter driver: note activity kicks the bar up, it falls back each frame (written straight to the DOM).
 *  The bar follows the strip's fader: `gain()` is the part's level knob, 0.8 being what the raw kick is scaled for. */
const activityMeter = (id: string, gain: () => number) => (bar: HTMLDivElement) => {
  let level = 0;
  const off = onActivity(id, (v) => (level = Math.max(level, Math.min(1, 0.3 + Math.abs(v) * 0.35))));
  const stop = onFrame(() => {
    level *= 0.9;
    bar.style.setProperty('--cover', `${(1 - toPos(Math.min(1, (level * gain()) / 0.8))) * 100}%`);
  });
  return () => (off(), stop());
};

const masterMeter = (bar: HTMLDivElement) => {
  let level = 0;
  return onFrame(() => {
    level = Math.max(level * 0.92, audio.master().peak);
    bar.style.setProperty('--cover', `${(1 - toPos(level)) * 100}%`);
  });
};

function Strip({ m, index, label, rack, off, solo }: { m: ModuleState; index: number; label: string; rack?: string; off: boolean; solo: boolean }) {
  const spec = SPECS[m.type];
  const level = Number(m.params.level ?? 0.8);
  const gain = useRef(level);
  gain.current = level;
  const meter = useMemo(() => activityMeter(m.id, () => gain.current), [m.id]);
  return (
    <div
      className={`mx-strip${off ? ' off' : ''}${solo ? ' soloed' : ''}`}
      onContextMenu={(e) =>
        openMenu(e, [
          { heading: label },
          { label: 'Go to source', onClick: () => goToSource(m.id) },
          { label: 'Add variation', onClick: () => addVariant(m.id) },
          'sep',
          { label: 'Solo', checked: solo, onClick: () => toggleTrackSolo(m.id) },
          { label: 'Off', checked: off, onClick: () => toggleTrackOff(m.id) },
          'sep',
          { label: 'Remove from the rack', danger: true, onClick: () => removeModule(m.id) },
        ])
      }
    >
      <div className="mx-head">
        <span className="mx-title" onDoubleClick={() => goToSource(m.id)} title="Double-click: go to source">
          {label}
          {rack && <small className="mx-rack">{rack}</small>}
        </span>
        <button className="mx-x" onClick={() => removeModule(m.id)} title="Remove this part from the rack (Undo brings it back)" aria-label={`Remove ${label}`}>
          ×
        </button>
      </div>
      <div className="mx-body">
        <div className="mx-left">
          <button className="mx-chip" style={{ ['--c' as string]: spec.color }} onClick={() => goToSource(m.id)} title="Go to source">
            <span>{label}</span>
            <i className="mx-dot" />
          </button>
          {(m.variants ?? []).map((v) => (
            <div
              key={v.id}
              className="mx-var"
              title={`${v.name}: play it from an Arrange clip (right-click a clip)`}
              onContextMenu={(e) => openMenu(e, [{ heading: v.name }, { label: 'Delete variation', danger: true, onClick: () => removeVariant(m.id, v.id) }])}
            >
              <span className="mx-var-name">
                <Icon name="shuffle" size={13} /> {v.name}
              </span>
              <svg className="mx-var-shape" viewBox="0 0 60 14" aria-hidden>
                <path d="M2 12 L14 3 L46 3 L58 12" />
              </svg>
            </div>
          ))}
          <button className="mx-add-var" onClick={() => addVariant(m.id)} title="Store a new variation of this part">
            + Variation
          </button>
        </div>
        <div className="mx-right">
          <div className="mx-db" title="Fader level in dB">
            {dB(level)}
          </div>
          <Fader value={level} onChange={(v) => setParam(m.id, 'level', v)} label={`${label} level`} meter={meter} />
        </div>
      </div>
      <div className="mx-foot">
        <button className={`mx-on${off ? '' : ' on'}`} onClick={() => toggleTrackOff(m.id)} title={off ? 'Switch this part on' : 'Switch this part off'} aria-pressed={!off}>
          {index + 1}
        </button>
        <button className={`mx-solo${solo ? ' on' : ''}`} onClick={(e) => toggleTrackSolo(m.id, e.ctrlKey || e.metaKey)} title="Solo: only this part plays. Ctrl+click solos several" aria-pressed={solo}>
          S
        </button>
      </div>
    </div>
  );
}

/** Live peak of the master in dB, held for a moment (the box under the master's fader value). */
function PeakBox() {
  const el = useRef<HTMLDivElement>(null);
  useEffect(() => {
    let hold = 0;
    let at = 0;
    return onFrame(() => {
      const p = audio.master().peak;
      const now = performance.now();
      if (p >= hold || now - at > 1500) {
        hold = p;
        at = now;
      }
      if (el.current) {
        el.current.textContent = hold <= 0.0001 ? '-inf' : (20 * Math.log10(hold)).toFixed(1);
        el.current.classList.toggle('clip', hold >= 0.99);
      }
    });
  }, []);
  return <div className="mx-db mx-peak" ref={el} title="Output peak (dB), held for 1.5 s" />;
}

const ADDABLE: ModuleType[] = ['drums', 'bass', 'lead', 'pad'];

export function Mixer() {
  const patch = usePatch((p) => p);
  const rackIndex = (m: ModuleState) => (m.rack ? 1 + (patch.racks?.findIndex((r) => r.id === m.rack) ?? -1) : 0);
  const tracks = songTracks(patch).filter((m) => (VARIANT_TYPES as readonly string[]).includes(m.type)).sort((a, b) => rackIndex(a) - rackIndex(b));
  const off = new Set(patch.mixer?.off);
  const solo = new Set(patch.mixer?.solo);
  const counts: Record<string, number> = {};
  tracks.forEach((t) => (counts[t.type] = (counts[t.type] ?? 0) + 1));
  const seen: Record<string, number> = {};
  const label = (t: ModuleState) => {
    seen[t.type] = (seen[t.type] ?? 0) + 1;
    return counts[t.type] > 1 ? `${SPECS[t.type].label} ${seen[t.type]}` : SPECS[t.type].label;
  };
  const master = patch.master;
  const rackLabel = (m: ModuleState) => (patch.racks?.length ? (m.rack ? patch.racks.find((r) => r.id === m.rack)?.name : 'Rack 1') : undefined);

  return (
    <div className="mixer">
      {tracks.map((m, i) => (
        <Strip key={m.id} m={m} index={i} label={label(m)} rack={rackLabel(m)} off={off.has(m.id)} solo={solo.has(m.id)} />
      ))}
      <button
        className="mx-add"
        title="Add a part"
        onClick={(e) => openMenu(e, [{ heading: 'Add a part' }, ...ADDABLE.map((t) => ({ label: SPECS[t].label, onClick: () => rollPart(t, 'add') }))])}
      >
        +
      </button>
      <div className="mx-strip mx-master">
        <div className="mx-head">
          <span className="mx-title">Master</span>
        </div>
        <div className="mx-body">
          <div className="mx-right">
            <div className="mx-db" title="Master volume in dB">
              {dB(master.volume)}
            </div>
            <PeakBox />
            <Fader value={master.volume} onChange={(v) => setMaster({ volume: v })} label="Master volume" meter={masterMeter} />
          </div>
        </div>
        <div className="mx-foot">
          <button className="mx-chain" onClick={() => (openMasterChain(), showPanel('racks', true))} title="Open the master chain as a rack: add any effect to the whole mix">
            Chain
          </button>
        </div>
      </div>
    </div>
  );
}
