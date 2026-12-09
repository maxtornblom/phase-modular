import { memo, useEffect, useRef } from 'react';
import { DRUM_LANES, type DrumPattern } from '../../core/types';
import { toggleDrumStep } from '../../state/actions';
import { onActivity } from '../activity';

const LANE_LABEL: Record<string, string> = { kick: 'BD', snare: 'SD', clap: 'CP', chh: 'CH', ohh: 'OH', perc: 'PC' };

/** Editable drum pattern grid with a live playhead. */
export const DrumGrid = memo(function DrumGrid({ id, pattern, color }: { id: string; pattern: DrumPattern; color: string }) {
  const cols = useRef<(HTMLDivElement | null)[]>([]);
  const last = useRef(-1);
  useEffect(
    () =>
      onActivity(id, (step) => {
        if (step < 0) return;
        cols.current[last.current]?.classList.remove('ph');
        cols.current[step]?.classList.add('ph');
        last.current = step;
      }),
    [id],
  );
  return (
    <div className="drum-grid" onPointerDown={(e) => e.stopPropagation()}>
      <div className="drum-labels">
        {DRUM_LANES.map((l) => (
          <span key={l}>{LANE_LABEL[l]}</span>
        ))}
      </div>
      {Array.from({ length: pattern.length }, (_, s) => (
        <div key={s} className={`drum-col${s % 4 === 0 ? ' beat' : ''}`} ref={(el) => (cols.current[s] = el)}>
          {DRUM_LANES.map((l) => {
            const w = pattern.lanes[l].w[s];
            return (
              <button
                key={l}
                className="drum-cell"
                style={w > 0 ? { background: color, opacity: 0.25 + w * 0.75 } : undefined}
                onClick={() => toggleDrumStep(id, l, s)}
                aria-label={`${l} step ${s + 1}`}
              />
            );
          })}
        </div>
      ))}
    </div>
  );
});
