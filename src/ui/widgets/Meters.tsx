import { useEffect, useRef } from 'react';
import { degreeLabel } from '../../core/theory';
import { engine as audio } from '../../state/engine';
import { cycleBarsPerChord, stepChord } from '../../state/actions';
import { usePatch } from '../../state/store';
import { onActivity, onFrame } from '../activity';

/** Bipolar value bar for LFOs (−1..1) or reduction meter for compressors. */
export function LiveMeter({ id, mode, color }: { id: string; mode: 'bipolar' | 'reduction'; color: string }) {
  const bar = useRef<HTMLDivElement>(null);
  useEffect(
    () =>
      onFrame(() => {
        const v = audio.moduleMeter(id) ?? 0;
        const el = bar.current;
        if (!el) return;
        if (mode === 'bipolar') {
          const c = Math.max(-1, Math.min(1, v));
          el.style.left = `${50 + Math.min(0, c) * 50}%`;
          el.style.width = `${Math.abs(c) * 50}%`;
        } else {
          el.style.left = '0';
          el.style.width = `${Math.min(100, (-v / 24) * 100)}%`;
        }
      }),
    [id, mode],
  );
  return (
    <div className="live-meter" title={mode === 'reduction' ? 'Gain reduction' : 'Modulation output'}>
      <div ref={bar} style={{ background: color }} />
    </div>
  );
}

/** Four beat dots for the clock. */
export function BeatDots({ id, color }: { id: string; color: string }) {
  const dots = useRef<(HTMLSpanElement | null)[]>([]);
  useEffect(
    () =>
      onActivity(id, (beat) => {
        dots.current.forEach((d, i) => d && (d.style.background = i === beat ? color : ''));
      }),
    [id, color],
  );
  return (
    <div className="beat-dots">
      {[0, 1, 2, 3].map((i) => (
        <span key={i} ref={(el) => (dots.current[i] = el)} />
      ))}
    </div>
  );
}

/** Chord progression with the current chord highlighted. */
export function ChordStrip({ id, color }: { id: string; color: string }) {
  const prog = usePatch((p) => p.harmony.progression);
  const bpc = usePatch((p) => p.harmony.barsPerChord);
  const locked = usePatch((p) => p.harmony.locked);
  const cells = useRef<(HTMLButtonElement | null)[]>([]);
  useEffect(
    () =>
      onActivity(id, () => {
        const idx = Math.floor(Math.max(0, audio.transport().step - 2) / (16 * bpc)) % prog.length;
        cells.current.forEach((c, i) => c && c.classList.toggle('on', i === idx));
      }),
    [id, prog, bpc],
  );
  return (
    <div className="chord-strip" style={{ ['--accent' as string]: color }} onPointerDown={(e) => e.stopPropagation()}>
      {prog.map((d, i) => (
        <button
          key={i}
          ref={(el) => (cells.current[i] = el)}
          disabled={locked}
          onClick={(e) => stepChord(i, e.shiftKey ? -1 : 1)}
          onContextMenu={(e) => {
            e.preventDefault();
            stepChord(i, -1);
          }}
          title="Click: next chord degree · Right-click / Shift: previous"
        >
          {degreeLabel(d)}
        </button>
      ))}
      <button className="bpc" disabled={locked} onClick={cycleBarsPerChord} title="Bars per chord">
        {bpc}b
      </button>
    </div>
  );
}
