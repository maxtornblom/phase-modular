import { memo, useEffect, useRef } from 'react';
import { PORT_GAP, PORT_TOP, SPECS } from '../../core/moduleSpecs';
import type { ModuleState, PortDef } from '../../core/types';
import { duplicateModule, newPattern, randomizeModule, removeModule, select, setParam, toggleLock } from '../../state/actions';
import { flash, onActivity } from '../activity';
import { Param } from '../controls/Param';
import { DrumGrid } from '../widgets/DrumGrid';
import { BeatDots, ChordStrip, LiveMeter } from '../widgets/Meters';
import { StepStrip } from '../widgets/StepStrip';
import { Icon } from '../Icon';

interface Props {
  m: ModuleState;
  selected: boolean;
  warn: string | null;
  /** ports that have at least one cable */
  patched: string;
  onDragStart: (e: React.PointerEvent, m: ModuleState) => void;
  onPortDown: (e: React.PointerEvent, m: ModuleState, port: PortDef) => void;
}

function Jacks({ m, patched, onPortDown }: Pick<Props, 'm' | 'patched' | 'onPortDown'>) {
  const spec = SPECS[m.type];
  const list = (dir: 'in' | 'out') => spec.ports.filter((p) => p.dir === dir);
  return (
    <>
      {(['in', 'out'] as const).map((dir) =>
        list(dir).map((p, i) => {
          const on = patched.includes(`|${dir}:${p.id}|`);
          return (
            <div
              key={dir + p.id}
              className={`jack jack-${dir} sig-${p.type}${on ? ' patched' : ''}`}
              style={{ top: PORT_TOP + i * PORT_GAP - 9 }}
              data-port={p.id}
              data-dir={dir}
              data-module={m.id}
              data-type={p.type}
              onPointerDown={(e) => onPortDown(e, m, p)}
              title={`${p.label} (${p.type} ${dir === 'in' ? 'input' : 'output'})`}
            >
              <span className="hole" />
              <span className="jack-label">{p.label}</span>
            </div>
          );
        }),
      )}
    </>
  );
}

function Widget({ m, color }: { m: ModuleState; color: string }) {
  if (m.pattern?.kind === 'drums') return <DrumGrid id={m.id} pattern={m.pattern} color={color} />;
  if (m.pattern?.kind === 'notes') return <StepStrip id={m.id} pattern={m.pattern} color={color} />;
  if (m.type === 'pad') return <ChordStrip id={m.id} color={color} />;
  if (m.type === 'lfo') return <LiveMeter id={m.id} mode="bipolar" color={color} />;
  if (m.type === 'compressor') return <LiveMeter id={m.id} mode="reduction" color={color} />;
  if (m.type === 'clock') return <BeatDots id={m.id} color={color} />;
  return null;
}

export const ModulePanel = memo(function ModulePanel({ m, selected, warn, patched, onDragStart, onPortDown }: Props) {
  const spec = SPECS[m.type];
  const led = useRef<HTMLSpanElement>(null);
  useEffect(() => onActivity(m.id, () => flash(led.current, spec.color)), [m.id, spec.color]);
  const isOut = m.type === 'output';
  const btn = (title: string, icon: Parameters<typeof Icon>[0]['name'], fn: () => void, extra = '') => (
    <button className={`mod-btn ${extra}`} title={title} onPointerDown={(e) => e.stopPropagation()} onClick={fn}>
      <Icon name={icon} />
    </button>
  );
  return (
    <div
      className={`module cat-${spec.category}${selected ? ' selected' : ''}${m.locked ? ' locked' : ''}`}
      style={{ left: m.x, top: m.y, width: spec.width, ['--accent' as string]: spec.color }}
      onPointerDown={() => select(m.id)}
      data-module-id={m.id}
    >
      <header onPointerDown={(e) => onDragStart(e, m)}>
        <span className="led" ref={led} />
        <span className="title">{spec.label}</span>
        {warn && <span className="warn">{warn}</span>}
        <span className="actions">
          {spec.patterned && !m.locked && btn('New pattern (keeps sound)', 'pattern', () => newPattern(m.id))}
          {!isOut && !m.locked && spec.params.length > 0 && btn('Randomize this module', 'dice', () => randomizeModule(m.id))}
          {!isOut && btn(m.locked ? 'Unlock' : 'Lock (survives RANDOMIZE)', m.locked ? 'lock' : 'unlock', () => toggleLock(m.id), m.locked ? 'on' : '')}
          {!isOut && btn('Duplicate', 'copy', () => duplicateModule(m.id))}
          {!isOut && btn('Delete', 'x', () => removeModule(m.id))}
        </span>
      </header>
      <Jacks m={m} patched={patched} onPortDown={onPortDown} />
      <div className="body">
        <Widget m={m} color={spec.color} />
        {spec.params.length > 0 && (
          <div className="params">
            {spec.params.map((p) => (
              <Param key={p.id} def={p} value={m.params[p.id]} color={spec.color} onChange={(v) => setParam(m.id, p.id, v)} />
            ))}
          </div>
        )}
        {isOut && <div className="out-note">MASTER</div>}
      </div>
    </div>
  );
});
