import { memo, useEffect, useRef } from 'react';
import type { NotePattern } from '../../core/types';
import { toggleNoteStep } from '../../state/actions';
import { onActivity } from '../activity';

/** Melodic step view: bar height = pitch, opacity = step importance. Click toggles a step. */
export const StepStrip = memo(function StepStrip({ id, pattern, color }: { id: string; pattern: NotePattern; color: string }) {
  const cells = useRef<(HTMLButtonElement | null)[]>([]);
  const last = useRef(-1);
  useEffect(
    () =>
      onActivity(id, (step) => {
        if (step < 0) return;
        cells.current[last.current]?.classList.remove('ph');
        cells.current[step]?.classList.add('ph');
        last.current = step;
      }),
    [id],
  );
  const degs = pattern.steps.map((s) => s.deg + s.oct * 7);
  const lo = Math.min(...degs, 0);
  const hi = Math.max(...degs, lo + 4);
  return (
    <div className="step-strip" onPointerDown={(e) => e.stopPropagation()}>
      {pattern.steps.map((s, i) => {
        const h = 20 + ((s.deg + s.oct * 7 - lo) / (hi - lo)) * 80;
        return (
          <button key={i} ref={(el) => (cells.current[i] = el)} className={`step${i % 4 === 0 ? ' beat' : ''}`} onClick={() => toggleNoteStep(id, i)} aria-label={`step ${i + 1}`}>
            {s.w > 0 && (
              <i
                style={{
                  height: `${h}%`,
                  background: color,
                  opacity: 0.3 + s.w * 0.7,
                  width: s.len > 1 ? `calc(${Math.min(s.len, pattern.length - i) * 100}% - 2px)` : undefined,
                  outline: s.acc ? `1px solid ${color}` : undefined,
                }}
                className={s.slide ? 'slide' : undefined}
              />
            )}
          </button>
        );
      })}
    </div>
  );
});
