import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import { SPECS, portOffset } from '../../core/moduleSpecs';
import { estimateHeight } from '../../core/patch';
import type { ModuleState, ModuleType, Patch, PortDef } from '../../core/types';
import { addModule, connect, disconnect, moveModule, select, setView } from '../../state/actions';
import { store, useStore } from '../../state/store';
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
export function fitView(el: HTMLElement, patch: Patch) {
  const ms = patch.modules;
  if (!ms.length) return;
  const x0 = Math.min(...ms.map((m) => m.x)) - 60;
  const y0 = Math.min(...ms.map((m) => m.y)) - 40;
  const x1 = Math.max(...ms.map((m) => m.x + SPECS[m.type].width)) + 60;
  const y1 = Math.max(...ms.map((m) => m.y + estimateHeight(m.type))) + 40;
  const r = el.getBoundingClientRect();
  const zoom = Math.max(ZMIN, Math.min(1.1, Math.min(r.width / (x1 - x0), r.height / (y1 - y0))));
  setView({ zoom, x: (r.width - (x1 - x0) * zoom) / 2 - x0 * zoom, y: (r.height - (y1 - y0) * zoom) / 2 - y0 * zoom });
}

export function Workspace() {
  const modules = useStore((s) => s.patch.modules);
  const cables = useStore((s) => s.patch.cables);
  const view = useStore((s) => s.patch.view);
  const selected = useStore((s) => s.selected);
  const fitTick = useStore((s) => s.fitTick);
  const root = useRef<HTMLDivElement>(null);
  const [pending, setPending] = useState<PendingCable | null>(null);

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

  const drag = (onMove: (e: PointerEvent) => void, onUp?: (e: PointerEvent) => void) => {
    const up = (e: PointerEvent) => {
      window.removeEventListener('pointermove', onMove);
      window.removeEventListener('pointerup', up);
      onUp?.(e);
    };
    window.addEventListener('pointermove', onMove);
    window.addEventListener('pointerup', up);
  };

  const onBackgroundDown = (e: React.PointerEvent) => {
    if (e.target !== root.current && !(e.target as HTMLElement).classList.contains('world')) return;
    select(null);
    const v = store.get().patch.view;
    const sx = e.clientX;
    const sy = e.clientY;
    root.current!.classList.add('panning');
    drag(
      (ev) => setView({ ...v, x: v.x + ev.clientX - sx, y: v.y + ev.clientY - sy }),
      () => root.current?.classList.remove('panning'),
    );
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
      );
    },
    [toWorld],
  );

  const onDrop = (e: React.DragEvent) => {
    const type = e.dataTransfer.getData(DND_TYPE) as ModuleType;
    if (!type || !(type in SPECS)) return;
    e.preventDefault();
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
      className="workspace"
      ref={root}
      onPointerDown={onBackgroundDown}
      onDragOver={(e) => e.dataTransfer.types.includes(DND_TYPE) && e.preventDefault()}
      onDrop={onDrop}
      style={{ backgroundPosition: `${view.x}px ${view.y}px`, backgroundSize: `${GRID * view.zoom}px ${GRID * view.zoom}px` }}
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
      {modules.length <= 1 && (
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
      <div className="zoom-ctrl">
        <button onClick={() => zoomBy(1 / 1.2)} title="Zoom out">
          −
        </button>
        <span>{Math.round(view.zoom * 100)}%</span>
        <button onClick={() => zoomBy(1.2)} title="Zoom in">
          +
        </button>
        <button onClick={() => root.current && fitView(root.current, store.get().patch)} title="Fit all modules">
          FIT
        </button>
      </div>
    </div>
  );
}
