import { useEffect, useRef, useState } from 'react';
import { SPECS } from '../../core/moduleSpecs';
import { SONG_ACTIVITY_ID, partAtBar, songTotalBars, songTracks } from '../../core/song';
import { usePatch } from '../../state/store';
import {
  addSongPart,
  autoArrangeSong,
  clearSong,
  setSongEnabled,
  toggleSongMute,
} from '../../state/songActions';
import { onActivity } from '../activity';
import { PartHeader } from './PartHeader';
import './composer.css';

const LABEL_W = 104;

function fmtTime(sec: number): string {
  const s = Math.round(sec);
  return `${Math.floor(s / 60)}:${String(s % 60).padStart(2, '0')}`;
}

export function Composer({ onClose }: { onClose: () => void }) {
  const patch = usePatch((p) => p);
  const song = patch.song;
  const tracks = songTracks(patch);
  const total = songTotalBars(song);
  const seconds = (total * 4 * 60) / Math.max(1, patch.bpm);

  // Playhead: last bar reported by the engine; cleared if no event arrives for ~2 bars.
  const [bar, setBar] = useState<number | null>(null);
  const lastEvent = useRef(0);
  const barMs = useRef(2000);
  barMs.current = (4 * 60000) / Math.max(1, patch.bpm);
  useEffect(() => {
    const off = onActivity(SONG_ACTIVITY_ID, (v) => {
      lastEvent.current = performance.now();
      setBar(v);
    });
    const t = setInterval(() => {
      if (performance.now() - lastEvent.current > barMs.current * 2.2) setBar(null);
    }, 400);
    return () => {
      off();
      clearInterval(t);
    };
  }, []);

  const on = song.enabled;
  const here = on && bar != null ? partAtBar(song, bar) : null;

  // names for tracks, suffixing duplicates of the same type
  const seen: Record<string, number> = {};
  const counts: Record<string, number> = {};
  tracks.forEach((t) => (counts[t.type] = (counts[t.type] ?? 0) + 1));
  const rowLabel = (type: string) => {
    seen[type] = (seen[type] ?? 0) + 1;
    return counts[type] > 1 ? `${SPECS[type as keyof typeof SPECS].label} ${seen[type]}` : SPECS[type as keyof typeof SPECS].label;
  };
  const labels = tracks.map((t) => rowLabel(t.type));

  const cols = `${LABEL_W}px ${song.parts.map((p) => `${Math.max(84, p.bars * 7)}px`).join(' ')}`;

  return (
    <div className="composer">
      <div className="cp-bar">
        <span className="cp-title">ARRANGE</span>
        <div className="cp-seg" role="group" aria-label="Playback mode">
          <button className={!on ? 'on' : ''} aria-pressed={!on} onClick={() => setSongEnabled(false)} title="Loop the rack; every module plays">
            LOOP
          </button>
          <button className={on ? 'on' : ''} aria-pressed={on} onClick={() => setSongEnabled(true)} title="Play the arrangement below">
            ARRANGE
          </button>
        </div>
        <button className="cp-btn" disabled={tracks.length === 0} onClick={() => autoArrangeSong()} title="Build an arrangement from the rack">
          AUTO-ARRANGE
        </button>
        <button className="cp-btn" onClick={() => addSongPart()} title="Add a part at the end">
          + PART
        </button>
        <button className="cp-btn" disabled={song.parts.length === 0} onClick={() => clearSong()} title="Remove all parts">
          CLEAR
        </button>
        <span className="cp-spacer" />
        <span className="cp-stats">
          {song.parts.length} {song.parts.length === 1 ? 'part' : 'parts'} · {total} bars · {fmtTime(seconds)}
        </span>
        <button className="cp-btn cp-close" onClick={onClose} title="Close composer" aria-label="Close composer">
          ×
        </button>
      </div>

      <div className="cp-body">
        {song.parts.length === 0 ? (
          <div className="cp-empty">No parts yet. AUTO-ARRANGE builds one from the rack, or + PART adds one.</div>
        ) : (
          <>
            {!on && <div className="cp-note">Loop mode: every module plays</div>}
            <div className={`cp-grid${on ? '' : ' off'}`} style={{ gridTemplateColumns: cols }}>
              <div className="cp-corner" />
              {song.parts.map((p, i) => (
                <PartHeader
                  key={p.id}
                  part={p}
                  index={i}
                  count={song.parts.length}
                  current={here?.index === i}
                  progress={here?.index === i ? (here.barInPart + 1) / p.bars : null}
                />
              ))}
              {tracks.map((t, r) => {
                const color = SPECS[t.type].color;
                return [
                  <div className="cp-label" key={`l${t.id}`}>
                    <i style={{ background: color }} />
                    {labels[r]}
                  </div>,
                  ...song.parts.map((p) => {
                    const muted = p.muted.includes(t.id);
                    return (
                      <div className={`cp-cell-wrap${here?.part.id === p.id ? ' current' : ''}`} key={`${t.id}:${p.id}`}>
                        <button
                          className={`cp-cell${muted ? ' muted' : ''}`}
                          style={{ ['--c' as string]: color }}
                          aria-pressed={!muted}
                          aria-label={`${labels[r]} in ${p.name}`}
                          title={`${muted ? 'Muted' : 'Playing'} in ${p.name} — click to ${muted ? 'play' : 'mute'} (takes effect at the next bar)`}
                          onClick={() => toggleSongMute(p.id, t.id)}
                        />
                      </div>
                    );
                  }),
                ];
              })}
            </div>
          </>
        )}
      </div>
    </div>
  );
}
