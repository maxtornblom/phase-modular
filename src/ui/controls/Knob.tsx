import { useEffect, useRef, useState } from 'react';
import { paramHelp } from '../../core/help';
import { getSettings } from '../../state/settings';

interface Props {
  id?: string;
  label: string;
  value: number;
  min: number;
  max: number;
  def: number;
  curve?: 'lin' | 'exp';
  unit?: string;
  int?: boolean;
  size?: number;
  color?: string;
  onChange: (v: number) => void;
}

const toNorm = (v: number, min: number, max: number, exp: boolean) =>
  exp ? Math.log(v / min) / Math.log(max / min) : (v - min) / (max - min);
const fromNorm = (n: number, min: number, max: number, exp: boolean) => (exp ? min * Math.pow(max / min, n) : min + n * (max - min));

export function formatValue(v: number, unit?: string, int?: boolean): string {
  if (int) return String(Math.round(v));
  if (unit === 'Hz') return v >= 1000 ? `${(v / 1000).toFixed(1)}k` : `${Math.round(v)}`;
  if (unit === 's') return v < 1 ? `${Math.round(v * 1000)}ms` : `${v.toFixed(2)}s`;
  if (unit === 'dB') return `${v.toFixed(1)}`;
  if (unit === 'ct') return `${Math.round(v)}c`;
  if (Math.abs(v) <= 1) return `${Math.round(v * 100)}`;
  return v.toFixed(1);
}

const START = -135;
const SWEEP = 270;

function arc(cx: number, cy: number, r: number, a0: number, a1: number) {
  const p = (a: number) => {
    const rad = ((a - 90) * Math.PI) / 180;
    return [cx + r * Math.cos(rad), cy + r * Math.sin(rad)];
  };
  const [x0, y0] = p(a0);
  const [x1, y1] = p(a1);
  return `M ${x0} ${y0} A ${r} ${r} 0 ${a1 - a0 > 180 ? 1 : 0} 1 ${x1} ${y1}`;
}

export function Knob({ id, label, value, min, max, def, curve, unit, int, size = 34, color = '#ddd', onChange }: Props) {
  const exp = curve === 'exp';
  const n = Math.min(1, Math.max(0, toNorm(value, min, max, exp)));
  const [active, setActive] = useState(false);
  const ref = useRef<HTMLDivElement>(null);
  const state = useRef({ n, y: 0, drag: false });
  state.current.n = n;

  const emit = (nn: number) => {
    const c = Math.min(1, Math.max(0, nn));
    let v = fromNorm(c, min, max, exp);
    if (int) v = Math.round(v);
    else v = Math.round(v * 10000) / 10000;
    onChange(v);
  };

  useEffect(() => {
    const el = ref.current!;
    const wheel = (e: WheelEvent) => {
      e.preventDefault();
      e.stopPropagation();
      const step = int ? 1 / Math.max(1, max - min) : e.shiftKey ? 0.005 : 0.025;
      emit(state.current.n + (e.deltaY < 0 ? step : -step) * (int ? 1 : getSettings().knobSensitivity));
    };
    el.addEventListener('wheel', wheel, { passive: false });
    return () => el.removeEventListener('wheel', wheel);
  });

  const onPointerDown = (e: React.PointerEvent) => {
    e.stopPropagation();
    e.preventDefault();
    try {
      (e.currentTarget as HTMLElement).setPointerCapture(e.pointerId);
    } catch {
      /* synthetic pointer */
    }
    state.current.y = e.clientY;
    state.current.drag = true;
    setActive(true);
  };
  const onPointerMove = (e: React.PointerEvent) => {
    if (!state.current.drag) return;
    const dy = state.current.y - e.clientY;
    state.current.y = e.clientY;
    emit(state.current.n + (dy * getSettings().knobSensitivity) / (e.shiftKey ? 700 : 160));
  };
  const end = () => {
    state.current.drag = false;
    setActive(false);
  };

  const c = size / 2;
  const angle = START + n * SWEEP;
  return (
    <div
      ref={ref}
      className={`knob${active ? ' active' : ''}`}
      data-param={id}
      onPointerDown={onPointerDown}
      onPointerMove={onPointerMove}
      onPointerUp={end}
      onPointerCancel={end}
      onDoubleClick={() => onChange(def)}
      title={`${label}: ${formatValue(value, unit, int)}${unit && unit !== 'ct' ? ' ' + unit : ''}${id && paramHelp(id) ? `\n${paramHelp(id)}` : ''}\nDrag or scroll to change, double-click to reset`}
    >
      <svg width={size} height={size}>
        <path d={arc(c, c, c - 3, START, START + SWEEP)} className="knob-track" />
        <circle cx={c} cy={c} r={c - 7} className="knob-cap" />
        {n > 0.003 && <path d={arc(c, c, c - 3, START, angle)} className="knob-value" style={{ stroke: color }} />}
        <line
          x1={c}
          y1={c}
          x2={c + (c - 8) * Math.sin((angle * Math.PI) / 180)}
          y2={c - (c - 8) * Math.cos((angle * Math.PI) / 180)}
          className="knob-pointer"
        />
      </svg>
      <span className="knob-label">{active ? formatValue(value, unit, int) : label}</span>
    </div>
  );
}
