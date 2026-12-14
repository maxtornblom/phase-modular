import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import { EFFECT_TYPES, SPECS, portOffset } from '../../core/moduleSpecs';
import { estimateHeight } from '../../core/patch';
import type { ModuleState, ModuleType, Patch, PortDef } from '../../core/types';
import { addModule, closeMasterChain, connect, disconnect, moveModule, openMasterChain, select, setView, showRack } from '../../state/actions';
import { setSettings, useSettings } from '../../state/settings';
import { store, useStore } from '../../state/store';
import { Icon } from '../Icon';
import { getRackView, useRackView } from '../rackView';
import { Cables, SIGNAL_COLORS, type PendingCable } from './Cables';
import { ModulePanel } from './ModulePanel';

export const DND_TYPE = 'application/x-phase-module';
const GRID = 24;
const ZMIN = 0.3;
const ZMAX = 1.6;

const GENERATORS: ModuleType[] = ['drums', 'bass', 'lead', 'pad', 'sequencer'];

function warning(m: ModuleState, patched: string): string | null {
  const has = (k: string) => patched.includes(`|${k}|`);
  if (GENERATORS.includes(m.type) && !has('in:clk')) return 'NO CLK';
  if (SPECS[m.type].ports.some((p) => p.id === 'out' && p.dir === 'out' && p.type === 'audio') && !has('out:out')) return 'NO OUT';
  if (SPECS[m.type].category === 'effect' && !has('in:in')) return 'NO IN';
  return null;
}

/** Fit all modules into the visible area. */
export function fitView(el: HTMLElement, patch: Patch, maxZoom = 1.1) {
  const master = getRackView() === 'master';
  const ms = patch.modules.filter((m) => (m.rack === 'master') === master);
  if (!ms.length) return;
  const x0 = Math.min(...ms.map((m) => m.x)) - 60;
  const y0 = Math.min(...ms.map((m) => m.y)) - 40;
  const x1 = Math.max(...ms.map((m) => m.x + SPECS[m.type].width)) + 60;
  const y1 = Math.max(...ms.map((m) => m.y + estimateHeight(m.type))) + 40;
  const r = el.getBoundingClientRect();
  const zoom = Math.max(ZMIN, Math.min(maxZoom, Math.min(r.width / (x1 - x0), r.height / (y1 - y0))));
  setView({ zoom, x: (r.width - (x1 - x0) * zoom) / 2 - x0 * zoom, y: (r.height - (y1 - y0) * zoom) / 2 - y0 * zoom });
}

export function Workspace() {
  const rackView = useRackView();
  const allModules = useStore((s) => s.patch.modules);
  const allCables = useStore((s) => s.patch.cables);
  const hasChain = useMemo(() => allModules.some((m) => m.type === 'masterin'), [allModules]);
  const modules = useMemo(() => allModules.filter((m) => (m.rack === 'master') === (rackView === 'master')), [allModules, rackView]);
  const cables = useMemo(() => {
    const ids = new Set(modules.map((m) => m.id));
    return allCables.filter((c) => ids.has(c.from.module) && ids.has(c.to.module));
  }, [allCables, modules]);
  const view = useStore((s) => s.patch.view);
  const selected = useStore((s) => s.selected);
  const fitTick = useStore((s) => s.fitTick);
  const root = useRef<HTMLDivElement>(null);
  const [pending, setPending] = useState<PendingCable | null>(null);
  const [tool, setTool] = useState<'select' | 'hand'>('select');
  const [altHeld, setAltHeld] = useState(false);
  const [cableAlpha, setCableAlpha] = useState(0.9);
  const cableStyle = useSettings((s) => s.cableStyle);
  const zoomBack = useRef<{ x: number; y: number; zoom: number } | null>(null);
  const abortDrag = useRef<(() => void) | null>(null);
  const hand = tool === 'hand' || altHeld;

  // V / H tools, hold Alt for the hand, F fits, Esc drops a held cable (rack shortcuts; ignored while typing)
  useEffect(() => {
    const typing = (e: KeyboardEvent) => {
      const t = e.target as HTMLElement | null;
      return !!t && (t.tagName === 'INPUT' || t.tagName === 'TEXTAREA' || t.tagName === 'SELECT');
    };
    const down = (e: KeyboardEvent) => {
      if (e.key === 'Alt') setAltHeld(true);
      if (typing(e) || e.ctrlKey || e.metaKey) return;
      const k = e.key.toLowerCase();
      if (k === 'v') setTool('select');
      else if (k === 'h') setTool('hand');
      else if (k === 'f' && root.current) fitSelection(root.current);
      else if (e.key === 'Escape' && abortDrag.current) abortDrag.current();
    };
    const up = (e: KeyboardEvent) => e.key === 'Alt' && setAltHeld(false);
    const blur = () => setAltHeld(false);
    window.addEventListener('keydown', down);
    window.addEventListener('keyup', up);
    window.addEventListener('blur', blur);
    return () => {
      window.removeEventListener('keydown', down);
      window.removeEventListener('keyup', up);
      window.removeEventListener('blur', blur);
    };
  }, []);

  const toWorld = useCallback((cx: number, cy: number) => {
    const r = root.current!.getBoundingClientRect();
    const v = store.get().patch.view;
    return { x: (cx - r.left - v.x) / v.zoom, y: (cy - r.top - v.y) / v.zoom };
  }, []);

  useEffect(() => {
    if (fitTick > 0 && root.current) fitView(root.current, store.get().patch);
  }, [fitTick]);

  // wheel zoom around the cursor
  useEffect(() => {
    const el = root.current!;
    const wheel = (e: WheelEvent) => {
      e.preventDefault();
      const v = store.get().patch.view;
      const r = el.getBoundingClientRect();
      const mx = e.clientX - r.left;
      const my = e.clientY - r.top;
      if (!e.ctrlKey && Math.abs(e.deltaX) > Math.abs(e.deltaY)) {
        setView({ ...v, x: v.x - e.deltaX });
        return;
      }
      const z = Math.max(ZMIN, Math.min(ZMAX, v.zoom * Math.exp(-e.deltaY * 0.0012)));
      const wx = (mx - v.x) / v.zoom;
      const wy = (my - v.y) / v.zoom;
      setView({ zoom: z, x: mx - wx * z, y: my - wy * z });
    };
    el.addEventListener('wheel', wheel, { passive: false });
    return () => el.removeEventListener('wheel', wheel);
  }, []);

  const drag = (onMove: (e: PointerEvent) => void, onUp?: (e: PointerEvent) => void, onAbort?: () => void) => {
    const stop = () => {
      window.removeEventListener('pointermove', onMove);
      window.removeEventListener('pointerup', up);
      abortDrag.current = null;
    };
    const up = (e: PointerEvent) => {
      stop();
      onUp?.(e);
    };
    abortDrag.current = onAbort
      ? () => {
          stop();
          onAbort();
        }
      : null;
    window.addEventListener('pointermove', onMove);
    window.addEventListener('pointerup', up);
  };

  const pan = (e: React.PointerEvent) => {
    const v = store.get().patch.view;
    const sx = e.clientX;
    const sy = e.clientY;
    root.current!.classList.add('panning');
    drag(
      (ev) => setView({ ...v, x: v.x + ev.clientX - sx, y: v.y + ev.clientY - sy }),
      () => root.current?.classList.remove('panning'),
    );
  };

  // hand tool / Alt / middle mouse: drag anywhere (also over modules) to move the rack
  const onCaptureDown = (e: React.PointerEvent) => {
    if (!(hand || e.button === 1)) return;
    e.preventDefault();
    e.stopPropagation();
    pan(e);
  };

  /** F: zoom to the selected module, or to the whole rack when nothing is selected. */
  const fitSelection = (el: HTMLElement) => {
    const p = store.get().patch;
    const sel = store.get().selected;
    const m = sel ? p.modules.find((x) => x.id === sel) : undefined;
    fitView(el, m ? { ...p, modules: [m] } : p);
  };

  // double-click a module (not a control) zooms to it; double-click again returns
  const onDoubleClick = (e: React.MouseEvent) => {
    const t = e.target as HTMLElement;
    if (t.closest('.knob, [data-port], button, select, input, .drum-grid, .step-strip')) return;
    const mod = t.closest<HTMLElement>('[data-module-id]');
    if (zoomBack.current) {
      setView(zoomBack.current);
      zoomBack.current = null;
      return;
    }
    if (!mod || !root.current) return;
    const m = store.get().patch.modules.find((x) => x.id === mod.dataset.moduleId);
    if (!m) return;
    zoomBack.current = store.get().patch.view;
    fitView(root.current, { ...store.get().patch, modules: [m] }, 1.6);
  };

  const onBackgroundDown = (e: React.PointerEvent) => {
    if (e.target !== root.current && !(e.target as HTMLElement).classList.contains('world')) return;
    select(null);
    pan(e);
  };

  const onDragStart = useCallback((e: React.PointerEvent, m: ModuleState) => {
    if (e.button !== 0) return;
    e.stopPropagation();
    select(m.id);
    const z = store.get().patch.view.zoom;
    const sx = e.clientX;
    const sy = e.clientY;
    drag((ev) => moveModule(m.id, m.x + (ev.clientX - sx) / z, m.y + (ev.clientY - sy) / z));
  }, []);

  const onPortDown = useCallback(
    (e: React.PointerEvent, m: ModuleState, port: PortDef) => {
      e.stopPropagation();
      e.preventDefault();
      const patch = store.get().patch;
      let anchor = { module: m.id, port: port.id, dir: port.dir };
      if (port.dir === 'in') {
        // grabbing a patched input picks up its most recent cable
        const existing = [...patch.cables].reverse().find((c) => c.to.module === m.id && c.to.port === port.id);
        if (existing) {
          disconnect(existing.id);
          anchor = { module: existing.from.module, port: existing.from.port, dir: 'out' };
        }
      }
      const am = patch.modules.find((x) => x.id === anchor.module)!;
      const off = portOffset(am.type, anchor.port, anchor.dir);
      const w = toWorld(e.clientX, e.clientY);
      const base = { type: port.type, x1: am.x + off.x, y1: am.y + off.y, fromOut: anchor.dir === 'out' };
      setPending({ ...base, x2: w.x, y2: w.y });
      const el = root.current!;
      el.dataset.drag = port.type;
      el.dataset.dragFrom = anchor.dir;
      drag(
        (ev) => {
          const p = toWorld(ev.clientX, ev.clientY);
          setPending({ ...base, x2: p.x, y2: p.y });
        },
        (ev) => {
          setPending(null);
          delete el.dataset.drag;
          delete el.dataset.dragFrom;
          const target = (document.elementFromPoint(ev.clientX, ev.clientY) as HTMLElement | null)?.closest<HTMLElement>('[data-port]');
          if (target) {
            connect(anchor, { module: target.dataset.module!, port: target.dataset.port!, dir: target.dataset.dir as 'in' | 'out' });
          }
        },
        () => {
          setPending(null);
          delete el.dataset.drag;
          delete el.dataset.dragFrom;
        },
      );
    },
    [toWorld],
  );

  const onDrop = (e: React.DragEvent) => {
    const type = e.dataTransfer.getData(DND_TYPE) as ModuleType;
    if (!type || !(type in SPECS)) return;
    e.preventDefault();
    if (rackView === 'master' && !EFFECT_TYPES.includes(type)) return;
    const w = toWorld(e.clientX, e.clientY);
    addModule(type, w.x - SPECS[type].width / 2, w.y - 14);
  };

  const moduleMap = useMemo(() => new Map(modules.map((m) => [m.id, m])), [modules]);
  const patchedPorts = useMemo(() => {
    const map = new Map<string, string>();
    const add = (id: string, k: string) => map.set(id, (map.get(id) ?? '|') + k + '|');
    for (const c of cables) {
      add(c.from.module, `out:${c.from.port}`);
      add(c.to.module, `in:${c.to.port}`);
    }
    return map;
  }, [cables]);

  const zoomBy = (f: number) => {
    const r = root.current!.getBoundingClientRect();
    const v = store.get().patch.view;
    const z = Math.max(ZMIN, Math.min(ZMAX, v.zoom * f));
    const cx = r.width / 2;
    const cy = r.height / 2;
    setView({ zoom: z, x: cx - ((cx - v.x) / v.zoom) * z, y: cy - ((cy - v.y) / v.zoom) * z });
  };

  return (
    <div
      className={`workspace${hand ? ' hand' : ''}`}
      ref={root}
      onPointerDownCapture={onCaptureDown}
      onPointerDown={onBackgroundDown}
      onDoubleClick={onDoubleClick}
      onDragOver={(e) => e.dataTransfer.types.includes(DND_TYPE) && e.preventDefault()}
      onDrop={onDrop}
      style={{ backgroundPosition: `${view.x}px ${view.y}px`, backgroundSize: `${GRID * view.zoom}px ${GRID * view.zoom}px`, ['--cable-alpha' as string]: cableAlpha }}
    >
      <div className="world" style={{ transform: `translate(${view.x}px, ${view.y}px) scale(${view.zoom})` }}>
        {modules.map((m) => {
          const patched = patchedPorts.get(m.id) ?? '|';
          return (
            <ModulePanel key={m.id} m={m} selected={selected === m.id} warn={warning(m, patched)} patched={patched} onDragStart={onDragStart} onPortDown={onPortDown} />
          );
        })}
        <Cables cables={cables} modules={moduleMap} pending={pending} />
      </div>
      {rackView === 'main' && modules.length <= 1 && (
        <div className="empty-hint">
          <div className="big">Empty rack</div>
          <div>Drag modules in from the left and patch them with cables,</div>
          <div>
            or press <b>RANDOMIZE</b> to generate a whole machine.
          </div>
        </div>
      )}
      <div className="legend">
        {Object.entries(SIGNAL_COLORS).map(([k, c]) => (
          <span key={k}>
            <i style={{ background: c }} />
            {k}
          </span>
        ))}
      </div>
      <div className="rack-toolbar" onPointerDown={(e) => e.stopPropagation()}>
        <button className={rackView === 'main' ? 'on' : ''} onClick={() => showRack('main')} title="The track rack">
          Rack
        </button>
        <button className={rackView === 'master' ? 'on' : ''} onClick={openMasterChain} title="The master chain: MASTER IN, any effects, MASTER OUT">
          Master
        </button>
        {rackView === 'master' && hasChain && (
          <button onClick={closeMasterChain} title="Remove the master chain (the mix goes straight to the Output again)">
            Remove
          </button>
        )}
        <span className="tb-sep" />
        <button className={tool === 'select' && !altHeld ? 'on' : ''} onClick={() => setTool('select')} title="Select and move (V)">
          <svg width="16" height="16" viewBox="0 0 24 24" fill="currentColor" aria-hidden>
            <path d="M5 3l14 8-6 2-3 6z" />
          </svg>
        </button>
        <button className={hand ? 'on' : ''} onClick={() => setTool('hand')} title="Hand: drag the rack around (H, or hold Alt / middle mouse)">
          <svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="round" aria-hidden>
            <path d="M8 13V5a1.5 1.5 0 013 0v6 M11 10V4a1.5 1.5 0 013 0v6 M14 10V5a1.5 1.5 0 013 0v7 M17 12V8a1.5 1.5 0 013 0v6a7 7 0 01-7 7h-1a7 7 0 01-6-3.5L4 14a1.5 1.5 0 012.5-1.6L8 14" />
          </svg>
        </button>
        <span className="tb-sep" />
        <button onClick={() => zoomBy(1 / 1.2)} title="Zoom out (Ctrl+scroll)">
          −
        </button>
        <span className="tb-zoom">{Math.round(view.zoom * 100)}%</span>
        <button onClick={() => zoomBy(1.2)} title="Zoom in (Ctrl+scroll)">
          +
        </button>
        <button onClick={() => root.current && fitSelection(root.current)} title="Fit the selected module, or the whole rack (F)">
          <Icon name="fit" size={15} />
        </button>
        <span className="tb-sep" />
        <button
          className={cableStyle === 'straight' ? 'on' : ''}
          onClick={() => setSettings({ cableStyle: cableStyle === 'straight' ? 'curved' : 'straight' })}
          title={cableStyle === 'straight' ? 'Cables: straight. Click for hanging cables' : 'Cables: hanging. Click for straight cables'}
        >
          <svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="round" aria-hidden>
            {cableStyle === 'straight' ? <path d="M4 7l16 10" /> : <path d="M4 6c2 12 14 12 16 0" />}
          </svg>
        </button>
        <input className="tb-alpha" type="range" min={0.1} max={1} step={0.05} value={cableAlpha} onChange={(e) => setCableAlpha(Number(e.target.value))} title="Cable opacity: turn down to see the modules behind the cables" aria-label="Cable opacity" />
        <span className="tb-zoom">{Math.round(cableAlpha * 100)}%</span>
      </div>
    </div>
  );
}
