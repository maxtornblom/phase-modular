import type { ParamDef, ParamValue } from '../../core/types';
import { paramHelp } from '../../core/help';
import { Knob } from './Knob';

interface Props {
  def: ParamDef;
  value: ParamValue;
  color: string;
  onChange: (v: ParamValue) => void;
}

/** Renders the right control for a parameter definition. */
export function Param({ def, value, color, onChange }: Props) {
  if (def.kind === 'select') {
    return (
      <label className="param-select" title={paramHelp(def.id) ? `${def.label}: ${paramHelp(def.id)}` : def.label}>
        <select value={String(value)} onChange={(e) => onChange(e.target.value)} onPointerDown={(e) => e.stopPropagation()}>
          {def.options!.map((o) => (
            <option key={o.value} value={o.value}>
              {o.label}
            </option>
          ))}
        </select>
        <span className="knob-label">{def.label}</span>
      </label>
    );
  }
  if (def.kind === 'toggle') {
    return (
      <label className="param-toggle" title={paramHelp(def.id) ? `${def.label}: ${paramHelp(def.id)}` : def.label}>
        <button
          className={`toggle${value ? ' on' : ''}`}
          style={value ? { background: color } : undefined}
          onPointerDown={(e) => e.stopPropagation()}
          onClick={() => onChange(!value)}
          aria-pressed={!!value}
        />
        <span className="knob-label">{def.label}</span>
      </label>
    );
  }
  return (
    <Knob
      id={def.id}
      label={def.label}
      value={Number(value)}
      min={def.min!}
      max={def.max!}
      def={Number(def.def)}
      curve={def.curve}
      unit={def.unit}
      int={def.int}
      color={color}
      onChange={onChange}
    />
  );
}
