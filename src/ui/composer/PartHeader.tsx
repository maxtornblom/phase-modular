import { useEffect, useRef, useState } from 'react';
import type { SongPart } from '../../core/types';
import { moveSongPart, removeSongPart, renameSongPart, setSongPartBars } from '../../state/songActions';

export const BAR_STEPS = [1, 2, 4, 8, 16, 32, 64, 128];

function stepBars(bars: number, dir: number): number {
  if (dir > 0) return BAR_STEPS.find((b) => b > bars) ?? BAR_STEPS[BAR_STEPS.length - 1];
  return [...BAR_STEPS].reverse().find((b) => b < bars) ?? BAR_STEPS[0];
}

interface Props {
  part: SongPart;
  index: number;
  count: number;
  current: boolean;
  /** 0..1 progress within this part, or null when not playing here */
  progress: number | null;
}

export function PartHeader({ part, index, count, current, progress }: Props) {
  const [editing, setEditing] = useState(false);
  const [draft, setDraft] = useState(part.name);
  const inputRef = useRef<HTMLInputElement>(null);
  const barsRef = useRef<HTMLDivElement>(null);
  const live = useRef({ bars: part.bars, id: part.id });
  live.current = { bars: part.bars, id: part.id };

  useEffect(() => {
    if (editing) inputRef.current?.select();
  }, [editing]);

  // Non-passive wheel listener so the page does not scroll while stepping bars.
  useEffect(() => {
    const el = barsRef.current;
    if (!el) return;
    const onWheel = (e: WheelEvent) => {
      e.preventDefault();
      const { bars, id } = live.current;
      const next = stepBars(bars, e.deltaY < 0 ? 1 : -1);
      if (next !== bars) setSongPartBars(id, next);
    };
    el.addEventListener('wheel', onWheel, { passive: false });
    return () => el.removeEventListener('wheel', onWheel);
  }, []);

  const commit = () => {
    setEditing(false);
    const n = draft.trim();
    if (n && n !== part.name) renameSongPart(part.id, n);
  };

  return (
    <div className={`cp-head${current ? ' current' : ''}`}>
      <div className="cp-head-top">
        {editing ? (
          <input
            ref={inputRef}
            className="cp-name-input"
            value={draft}
            maxLength={24}
            onChange={(e) => setDraft(e.target.value)}
            onBlur={commit}
            onKeyDown={(e) => {
              if (e.key === 'Enter') commit();
              else if (e.key === 'Escape') setEditing(false);
            }}
          />
        ) : (
          <span
            className="cp-name"
            title="Double-click to rename"
            onDoubleClick={() => {
              setDraft(part.name);
              setEditing(true);
            }}
          >
            {part.name}
          </span>
        )}
        <button className="cp-x" title="Move left" disabled={index === 0} onClick={() => moveSongPart(part.id, -1)}>
          «
        </button>
        <button className="cp-x" title="Move right" disabled={index === count - 1} onClick={() => moveSongPart(part.id, 1)}>
          »
        </button>
        <button className="cp-x del" title="Delete part" onClick={() => removeSongPart(part.id)}>
          ✕
        </button>
      </div>
      <div className="cp-bars" ref={barsRef} title="Scroll or use arrows to change length">
        <button className="cp-x" onClick={() => setSongPartBars(part.id, stepBars(part.bars, -1))} disabled={part.bars <= BAR_STEPS[0]}>
          ◀
        </button>
        <span>
          {part.bars} {part.bars === 1 ? 'bar' : 'bars'}
        </span>
        <button
          className="cp-x"
          onClick={() => setSongPartBars(part.id, stepBars(part.bars, 1))}
          disabled={part.bars >= BAR_STEPS[BAR_STEPS.length - 1]}
        >
          ▶
        </button>
      </div>
      <div className="cp-progress">{progress != null && <i style={{ width: `${progress * 100}%` }} />}</div>
    </div>
  );
}
