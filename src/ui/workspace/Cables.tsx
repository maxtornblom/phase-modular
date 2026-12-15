import { portDef, portOffset } from '../../core/moduleSpecs';
import type { Cable, ModuleState, SignalType } from '../../core/types';
import { disconnect } from '../../state/actions';
import { useSettings } from '../../state/settings';
import { openMenu } from '../ContextMenu';

/** Light up the jacks at both ends of a hovered cable so you can see where it goes. */
function peer(c: Cable, on: boolean) {
  for (const [end, dir] of [[c.from, 'out'], [c.to, 'in']] as const) {
    document.querySelector(`[data-module="${end.module}"][data-port="${end.port}"][data-dir="${dir}"]`)?.classList.toggle('peer', on);
  }
}

export const SIGNAL_COLORS: Record<SignalType, string> = {
  audio: '#ff9f43',
  note: '#4cc9f0',
  mod: '#c792ea',
  clock: '#7bd389',
};

export function cablePath(x1: number, y1: number, x2: number, y2: number, style: 'curved' | 'straight' | 'tidy' = 'curved'): string {
  if (style === 'straight') return `M ${x1} ${y1} L ${x2} ${y2}`;
  const dist = Math.hypot(x2 - x1, y2 - y1);
  const sag = Math.min(140, dist * 0.22) + 18;
  const dx = Math.max(30, Math.abs(x2 - x1) * 0.35);
  return `M ${x1} ${y1} C ${x1 + dx} ${y1 + sag}, ${x2 - dx} ${y2 + sag}, ${x2} ${y2}`;
}

export interface PendingCable {
  type: SignalType;
  x1: number;
  y1: number;
  x2: number;
  y2: number;
  fromOut: boolean;
}

interface Props {
  cables: Cable[];
  modules: Map<string, ModuleState>;
  pending: PendingCable | null;
}

export function Cables({ cables, modules, pending }: Props) {
  const style = useSettings((s) => s.cableStyle);
  return (
    <svg className="cables">
      {cables.map((c) => {
        const a = modules.get(c.from.module);
        const b = modules.get(c.to.module);
        if (!a || !b) return null;
        const def = portDef(a.type, c.from.port, 'out');
        if (!def) return null;
        const o1 = portOffset(a.type, c.from.port, 'out');
        const o2 = portOffset(b.type, c.to.port, 'in');
        const d = cablePath(a.x + o1.x, a.y + o1.y, b.x + o2.x, b.y + o2.y, style);
        const color = SIGNAL_COLORS[def.type];
        return (
          <g
            key={c.id}
            className={`cable sig-${def.type}`}
            onClick={() => (peer(c, false), disconnect(c.id))}
            onMouseEnter={() => peer(c, true)}
            onMouseLeave={() => peer(c, false)}
            onContextMenu={(e) => openMenu(e, [{ heading: `${def.type} cable` }, { label: 'Delete cable', danger: true, onClick: () => (peer(c, false), disconnect(c.id)) }])}
          >
            <title>{`${a.type} ${c.from.port} → ${b.type} ${c.to.port}. Click or right-click to remove`}</title>
            <path d={d} className="cable-hit" />
            <path d={d} className="cable-shadow" />
            <path d={d} className="cable-line" stroke={color} />
          </g>
        );
      })}
      {pending && (
        <g className="cable pending">
          <path
            d={pending.fromOut ? cablePath(pending.x1, pending.y1, pending.x2, pending.y2, style) : cablePath(pending.x2, pending.y2, pending.x1, pending.y1, style)}
            className="cable-line"
            stroke={SIGNAL_COLORS[pending.type]}
          />
        </g>
      )}
    </svg>
  );
}
