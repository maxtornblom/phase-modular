import { useEffect, useMemo, useRef, useState } from 'react';
import { clipEnd, lanesOf, lanesTotalBars, placeClip, splitAt, type Lanes } from '../../core/arrangement';
import { SPECS } from '../../core/moduleSpecs';
import { SONG_ACTIVITY_ID, songTotalBars, songTracks } from '../../core/song';
import type { Clip } from '../../core/types';
import { usePatch } from '../../state/store';
import { addVariationToClips, autoArrangeSong, clearSong, commitLanes, setClipsGlide, setClipsVariant, setLoop, setSongEnabled } from '../../state/songActions';
import type { VariationAmount } from '../../state/actions';
import { isVariantModule } from '../../engine-client/scenes';
import { onActivity } from '../activity';
import { openMenu } from '../ContextMenu';
import { goToSource } from '../goToSource';
import { toggleTrackOff, toggleTrackSolo } from '../../state/actions';
import './composer.css';

type Tool = 'select' | 'draw' | 'cut';
type Drag =
  | { kind: 'move'; track: string; from: number; orig: Lanes; copy: boolean }
  | { kind: 'trim'; edge: 'l' | 'r'; track: string; clip: Clip; from: number; orig: Lanes }
  | { kind: 'draw'; track: string; from: number; orig: Lanes };

/** Pointer capture keeps a drag alive outside the lane; synthetic events (selftest) have no real pointer. */
const capture = (el: HTMLElement, id: number) => {
  try {
    el.setPointerCapture(id);
  } catch {
    /* no active pointer */
  }
};
const keyOf = (track: string, c: Clip) => `${track}:${c.start}`;
const cloneLanes = (l: Lanes): Lanes => Object.fromEntries(Object.entries(l).map(([k, v]) => [k, v.map((c) => ({ ...c }))]));

function fmtTime(sec: number): string {
  const s = Math.round(sec);
  return `${Math.floor(s / 60)}:${String(s % 60).padStart(2, '0')}`;
}

const isTyping = (e: KeyboardEvent) => {
  const t = e.target as HTMLElement | null;
  return !!t && (t.tagName === 'INPUT' || t.tagName === 'TEXTAREA' || t.tagName === 'SELECT' || t.isContentEditable);
};

export function Composer({ onClose }: { onClose: () => void }) {
  const patch = usePatch((p) => p);
  const song = patch.song;
  const tracks = songTracks(patch);
  const trackIds = useMemo(() => tracks.map((t) => t.id), [tracks.map((t) => t.id).join('|')]); // eslint-disable-line react-hooks/exhaustive-deps
  const stored = useMemo(() => lanesOf(song, trackIds), [song, trackIds]);
  const total = songTotalBars(song);
  const seconds = (total * 4 * 60) / Math.max(1, patch.bpm);

  const [tool, setTool] = useState<Tool>('select');
  const [amount, setAmount] = useState<VariationAmount>('medium');
  const [px, setPx] = useState(14);
  const [sel, setSel] = useState<Set<string>>(new Set());
  const [draft, setDraft] = useState<Lanes | null>(null);
  const lanes = draft ?? stored;
  const drag = useRef<Drag | null>(null);
  const hoverBar = useRef(0);
  const clipboard = useRef<{ track: string; clip: Clip }[]>([]);
  const lastBar = useRef(0);
  const [loopDraft, setLoopDraft] = useState<{ start: number; len: number } | null>(null);
  const loop = loopDraft ?? song.loop;

  /** Drag on the ruler to set the loop region; a click inside the region clears it. */
  const onRulerDown = (e: React.PointerEvent<HTMLDivElement>) => {
    const el = e.currentTarget;
    lastBar.current = barAt(e, el);
    const a = barAt(e, el);
    let moved = false;
    const range = (ev: { clientX: number }) => {
      const b = barAt(ev, el);
      return { start: Math.min(a, b), len: Math.abs(b - a) + 1 };
    };
    const move = (ev: PointerEvent) => {
      if (barAt(ev, el) !== a) moved = true;
      if (moved) setLoopDraft(range(ev));
    };
    const up = (ev: PointerEvent) => {
      window.removeEventListener('pointermove', move);
      window.removeEventListener('pointerup', up);
      setLoopDraft(null);
      if (moved) setLoop(range(ev));
      else if (song.loop && a >= song.loop.start && a < song.loop.start + song.loop.len) setLoop(null);
    };
    window.addEventListener('pointermove', move);
    window.addEventListener('pointerup', up);
  };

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
  const visibleBars = Math.max(32, Math.ceil((Math.max(lanesTotalBars(lanes), total) + 8) / 8) * 8);
  const width = visibleBars * px;

  // names for tracks, suffixing duplicates of the same type
  const labels = useMemo(() => {
    const counts: Record<string, number> = {};
    tracks.forEach((t) => (counts[t.type] = (counts[t.type] ?? 0) + 1));
    const seen: Record<string, number> = {};
    return tracks.map((t) => {
      seen[t.type] = (seen[t.type] ?? 0) + 1;
      return counts[t.type] > 1 ? `${SPECS[t.type].label} ${seen[t.type]}` : SPECS[t.type].label;
    });
  }, [tracks]);

  const barAt = (e: { clientX: number }, el: HTMLElement) => Math.max(0, Math.floor((e.clientX - el.getBoundingClientRect().left) / px));

  const commit = (next: Lanes) => {
    setDraft(null);
    commitLanes(next);
  };

  // ---- pointer interaction ----
  const onLaneDown = (e: React.PointerEvent<HTMLDivElement>, track: string) => {
    const lane = e.currentTarget;
    const b = barAt(e, lane);
    lastBar.current = b;
    const clipEl = (e.target as HTMLElement).closest<HTMLElement>('[data-clip]');
    const orig = cloneLanes(stored);
    if (clipEl) {
      const clip = stored[track].find((c) => c.start === Number(clipEl.dataset.clip));
      if (!clip) return;
      const k = keyOf(track, clip);
      if (tool === 'cut') {
        commit({ ...orig, [track]: splitAt(orig[track], b) });
        return;
      }
      if (!sel.has(k)) setSel(e.shiftKey ? new Set([...sel, k]) : new Set([k]));
      else if (e.shiftKey) {
        const n = new Set(sel);
        n.delete(k);
        setSel(n);
        return;
      }
      const handle = (e.target as HTMLElement).dataset.h as 'l' | 'r' | undefined;
      drag.current = handle ? { kind: 'trim', edge: handle, track, clip, from: b, orig } : { kind: 'move', track, from: b, orig, copy: e.altKey };
      capture(lane, e.pointerId);
      return;
    }
    if (tool === 'draw') {
      drag.current = { kind: 'draw', track, from: b, orig };
      setDraft({ ...orig, [track]: placeClip(orig[track], { start: b, len: 1 }) });
      capture(lane, e.pointerId);
      return;
    }
    if (!e.shiftKey) setSel(new Set());
  };

  const onLaneMove = (e: React.PointerEvent<HTMLDivElement>) => {
    const b = barAt(e, e.currentTarget);
    hoverBar.current = b;
    const d = drag.current;
    if (!d) return;
    const delta = b - d.from;
    const next = cloneLanes(d.orig);
    if (d.kind === 'draw') {
      const lo = Math.min(d.from, b);
      next[d.track] = placeClip(d.orig[d.track], { start: lo, len: Math.abs(b - d.from) + 1 });
    } else if (d.kind === 'trim') {
      const c = d.clip;
      const rest = d.orig[d.track].filter((x) => x.start !== c.start);
      const clip: Clip = d.edge === 'l' ? { ...c, start: Math.min(c.start + delta, clipEnd(c) - 1), len: 0 } : { ...c, len: Math.max(1, c.len + delta) };
      if (d.edge === 'l') {
        clip.start = Math.max(0, clip.start);
        clip.len = clipEnd(c) - clip.start;
      }
      next[d.track] = placeClip(rest, clip);
    } else {
      const moving = new Set(sel);
      const shift = Math.max(delta, -Math.min(...[...moving].map((k) => Number(k.split(':')[1]))));
      for (const t of trackIds) {
        const mine = d.orig[t].filter((c) => moving.has(keyOf(t, c)));
        if (!mine.length) continue;
        let out = d.copy ? d.orig[t] : d.orig[t].filter((c) => !moving.has(keyOf(t, c)));
        for (const c of mine) out = placeClip(out, { ...c, start: c.start + shift });
        next[t] = out;
      }
    }
    setDraft(next);
  };

  const onLaneUp = (e: React.PointerEvent<HTMLDivElement>) => {
    const d = drag.current;
    drag.current = null;
    if (e.currentTarget.hasPointerCapture?.(e.pointerId)) e.currentTarget.releasePointerCapture(e.pointerId);
    if (!d || !draft) return setDraft(null);
    if (d.kind === 'move' || d.kind === 'trim') {
      const moved = JSON.stringify(draft) !== JSON.stringify(d.orig);
      if (!moved) return setDraft(null);
      // keep the selection on the moved clips
      if (d.kind === 'move') {
        const delta = barAt(e, e.currentTarget) - d.from;
        const shift = Math.max(delta, -Math.min(...[...sel].map((k) => Number(k.split(':')[1]))));
        setSel(new Set([...sel].map((k) => `${k.split(':')[0]}:${Number(k.split(':')[1]) + shift}`)));
      } else setSel(new Set());
    }
    commit(draft);
  };

  // ---- keyboard (capture: runs before the app-level handler so Delete / Ctrl+D hit clips, not modules) ----
  const live = useRef({ stored, sel, tool, trackIds, bar });
  live.current = { stored, sel, tool, trackIds, bar };
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if (isTyping(e)) return;
      const { stored: L, sel: S, trackIds: ids } = live.current;
      const mod = e.ctrlKey || e.metaKey;
      const k = e.key.toLowerCase();
      const eat = () => (e.preventDefault(), e.stopImmediatePropagation());
      const selected = () => ids.flatMap((t) => L[t].filter((c) => S.has(keyOf(t, c))).map((c) => ({ track: t, clip: c })));
      const apply = (fn: (t: string, clips: Clip[]) => Clip[]) => {
        const next = cloneLanes(L);
        for (const t of ids) next[t] = fn(t, next[t]);
        commitLanes(next);
      };
      if (!mod && k === 'v') (eat(), setTool('select'));
      else if (!mod && k === 'b') (eat(), setTool('draw'));
      else if (!mod && k === 'c') (eat(), setTool('cut'));
      else if (!mod && k === 's') {
        eat();
        const at = hoverBar.current;
        apply((t, clips) => (S.size === 0 || clips.some((c) => S.has(keyOf(t, c))) ? splitAt(clips, at) : clips));
      } else if (S.size && (e.key === 'Delete' || e.key === 'Backspace')) {
        eat();
        apply((t, clips) => clips.filter((c) => !S.has(keyOf(t, c))));
        setSel(new Set());
      } else if (e.key === 'Escape' && S.size) (eat(), setSel(new Set()));
      else if (mod && k === 'a') {
        eat();
        setSel(new Set(ids.flatMap((t) => L[t].map((c) => keyOf(t, c)))));
      } else if (S.size && mod && k === 'c') {
        eat();
        clipboard.current = selected();
      } else if (mod && k === 'v' && clipboard.current.length) {
        eat();
        const base = Math.min(...clipboard.current.map((x) => x.clip.start));
        const at = lastBar.current;
        apply((t, clips) => clipboard.current.filter((x) => x.track === t).reduce((acc, x) => placeClip(acc, { ...x.clip, start: at + x.clip.start - base }), clips));
      } else if (S.size && mod && k === 'd') {
        eat();
        const items = selected();
        const lo = Math.min(...items.map((x) => x.clip.start));
        const span = Math.max(...items.map((x) => clipEnd(x.clip))) - lo;
        apply((t, clips) => items.filter((x) => x.track === t).reduce((acc, x) => placeClip(acc, { ...x.clip, start: x.clip.start + span }), clips));
        setSel(new Set(items.map((x) => keyOf(x.track, { start: x.clip.start + span, len: x.clip.len }))));
      } else if (S.size && (e.key === 'ArrowLeft' || e.key === 'ArrowRight')) {
        eat();
        const d = e.key === 'ArrowLeft' ? -1 : 1;
        const items = selected();
        if (d < 0 && items.some((x) => x.clip.start === 0)) return;
        const gone = new Set(items.map((x) => keyOf(x.track, x.clip)));
        apply((t, clips) => items.filter((x) => x.track === t).reduce((acc, x) => placeClip(acc, { ...x.clip, start: x.clip.start + d }), clips.filter((c) => !gone.has(keyOf(t, c)))));
        setSel(new Set(items.map((x) => keyOf(x.track, { start: x.clip.start + d, len: x.clip.len }))));
      }
    };
    window.addEventListener('keydown', onKey, true);
    return () => window.removeEventListener('keydown', onKey, true);
  }, []);

  const selRefs = [...sel].map((k) => ({ track: k.split(':')[0], start: Number(k.split(':')[1]) }));
  const canVary = selRefs.length > 0 && selRefs.every((r) => isVariantModule(tracks.find((t) => t.id === r.track)!));
  const glideOf = (() => {
    const gs = new Set(selRefs.map((r) => lanes[r.track]?.find((c) => c.start === r.start)?.glide ?? 0));
    return gs.size === 1 ? [...gs][0] : 0;
  })();
  const variantName = (track: string, id?: string) => (id ? tracks.find((t) => t.id === track)?.variants?.find((v) => v.id === id)?.name : undefined);

  const rulerMarks = Array.from({ length: Math.floor(visibleBars / 4) }, (_, i) => i * 4);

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
        <div className="cp-tools" role="group" aria-label="Tool">
          {(
            [
              ['select', 'Select', 'V'],
              ['draw', 'Draw', 'B'],
              ['cut', 'Cut', 'C'],
            ] as const
          ).map(([t, label, key]) => (
            <button key={t} className={`cp-btn${tool === t ? ' on' : ''}`} onClick={() => setTool(t)} title={`${label} tool (${key})`}>
              {label}
            </button>
          ))}
        </div>
        <div className="cp-tools" role="group" aria-label="Variation">
          <select value={amount} onChange={(e) => setAmount(e.target.value as VariationAmount)} title="How far a new variation strays from the rack">
            <option value="subtle">Subtle</option>
            <option value="medium">Medium</option>
            <option value="wild">Wild</option>
          </select>
          <button className="cp-btn" disabled={!canVary} onClick={() => addVariationToClips(selRefs, amount)} title="Give the selected clips a new variation (drums, bass, lead, pad)">
            + VARIATION
          </button>
          <button className="cp-btn" disabled={!canVary} onClick={() => setClipsVariant(selRefs, null)} title="Selected clips play the rack as it is">
            ORIGINAL
          </button>
          <select value={glideOf} disabled={!canVary} onChange={(e) => setClipsGlide(selRefs, Number(e.target.value))} title="Glide the knobs from the previous clip into the selected clips">
            <option value={0}>Cut</option>
            <option value={1}>Glide 1 bar</option>
            <option value={2}>Glide 2 bars</option>
            <option value={4}>Glide 4 bars</option>
            <option value={8}>Glide 8 bars</option>
          </select>
        </div>
        <button className="cp-btn" disabled={tracks.length === 0} onClick={() => autoArrangeSong()} title="Build an arrangement from the rack">
          AUTO-ARRANGE
        </button>
        <button className="cp-btn" disabled={total === 0} onClick={() => clearSong()} title="Remove all clips">
          CLEAR
        </button>
        <span className="cp-spacer" />
        <input className="cp-zoom" type="range" min={6} max={40} value={px} onChange={(e) => setPx(Number(e.target.value))} title="Zoom" aria-label="Zoom" />
        <span className="cp-stats">
          {total} bars · {fmtTime(seconds)}
        </span>
        <button className="cp-btn cp-close" onClick={onClose} title="Close arrange" aria-label="Close arrange">
          ×
        </button>
      </div>

      <div className="cp-body">
        {tracks.length === 0 ? (
          <div className="cp-empty">The rack has no tracks yet. RANDOMIZE or add a part first.</div>
        ) : (
          <>
            {total === 0 && <div className="cp-note">No clips yet. AUTO-ARRANGE builds a song from the rack, or pick the Draw tool (B) and drag on a lane.</div>}
            {!on && total > 0 && <div className="cp-note">Loop mode: every module plays</div>}
            <div className={`ar${on ? '' : ' off'}`}>
              <div className="ar-corner" />
              <div className="ar-ruler" style={{ width }} onPointerDown={onRulerDown} title="Drag to set a loop region; click inside it to clear">
                {loop && <div className="ar-loop" style={{ left: loop.start * px, width: loop.len * px }} />}
                {rulerMarks.map((b) => (
                  <span key={b} style={{ left: b * px }}>
                    {b + 1}
                  </span>
                ))}
              </div>
              <div className="ar-label" />
              <div className="ar-sections" style={{ width }}>
                {(() => {
                  let at = 0;
                  return song.parts.map((p) => {
                    const left = at * px;
                    at += p.bars;
                    return (
                      <div key={p.id} className="ar-section" style={{ left, width: p.bars * px - 2 }} title={`${p.name}: ${p.bars} bars`}>
                        {p.name}
                      </div>
                    );
                  });
                })()}
              </div>
              {tracks.map((t, r) => {
                const color = SPECS[t.type].color;
                return [
                  <div
                    className="ar-label"
                    key={`l${t.id}`}
                    style={{ ['--c' as string]: color }}
                    onContextMenu={(e) =>
                      openMenu(e, [
                        { heading: labels[r] },
                        { label: 'Go to source', onClick: () => goToSource(t.id) },
                        { label: 'Solo', checked: !!patch.mixer?.solo.includes(t.id), onClick: () => toggleTrackSolo(t.id) },
                        { label: 'Off', checked: !!patch.mixer?.off.includes(t.id), onClick: () => toggleTrackOff(t.id) },
                      ])
                    }
                  >
                    <i />
                    {labels[r]}
                  </div>,
                  <div
                    key={t.id}
                    className={`ar-lane${tool === 'draw' ? ' draw' : ''}`}
                    style={{ width, backgroundSize: `${px * 4}px 100%`, ['--c' as string]: color }}
                    onPointerDown={(e) => onLaneDown(e, t.id)}
                    onPointerMove={onLaneMove}
                    onPointerUp={onLaneUp}
                  >
                    {lanes[t.id].map((c) => (
                      <div
                        key={c.start}
                        data-clip={c.start}
                        className={`cp-cell${sel.has(keyOf(t.id, c)) ? ' sel' : ''}${tool === 'cut' ? ' cut' : ''}${c.variant ? ' var' : ''}`}
                        style={{ left: c.start * px, width: c.len * px - 1 }}
                        title={`${labels[r]}: bar ${c.start + 1}, ${c.len} bar${c.len === 1 ? '' : 's'}`}
                        onContextMenu={(e) => {
                          const k = keyOf(t.id, c);
                          const refs = sel.has(k) ? selRefs : [{ track: t.id, start: c.start }];
                          if (!sel.has(k)) setSel(new Set([k]));
                          const vary = isVariantModule(t);
                          openMenu(e, [
                            { heading: `${labels[r]} · bar ${c.start + 1}` },
                            { label: 'Add variation: subtle', disabled: !vary, onClick: () => addVariationToClips(refs, 'subtle') },
                            { label: 'Add variation: medium', disabled: !vary, onClick: () => addVariationToClips(refs, 'medium') },
                            { label: 'Add variation: wild', disabled: !vary, onClick: () => addVariationToClips(refs, 'wild') },
                            ...(t.variants ?? []).map((v) => ({ label: `Play ${v.name}`, checked: c.variant === v.id, onClick: () => setClipsVariant(refs, v.id) })),
                            { label: 'Back to original', checked: !c.variant, disabled: !c.variant, onClick: () => setClipsVariant(refs, null) },
                            'sep',
                            ...[0, 1, 2, 4, 8].map((b) => ({ label: b ? `Glide in over ${b} bar${b === 1 ? '' : 's'}` : 'No glide (cut)', checked: (c.glide ?? 0) === b, disabled: !vary, onClick: () => setClipsGlide(refs, b) })),
                            'sep',
                            { label: 'Go to source', onClick: () => goToSource(t.id) },
                            { label: 'Delete', hint: 'Del', danger: true, onClick: () => (commitLanes(Object.fromEntries(Object.entries(stored).map(([tr, clips]) => [tr, clips.filter((x) => !refs.some((rf) => rf.track === tr && rf.start === x.start))]))), setSel(new Set())) },
                          ]);
                        }}
                      >
                        <span className="h l" data-h="l" />
                        {c.glide ? <span className="glide" style={{ width: Math.min(c.glide, c.len) * px }} title={`Glide ${c.glide} bar${c.glide === 1 ? '' : 's'}`} /> : null}
                        {c.variant ? `⤮ ${variantName(t.id, c.variant) ?? 'Var'} · ` : ''}
                        {labels[r]}
                        <span className="h r" data-h="r" />
                      </div>
                    ))}
                  </div>,
                ];
              })}
              {loop && total > 0 && (
                <div style={{ position: 'absolute', left: 112, top: 0, bottom: 0, width, pointerEvents: 'none' }}>
                  <div className="ar-loop-band" style={{ left: loop.start * px, width: loop.len * px }} />
                </div>
              )}
              {bar != null && on && total > 0 && (
                <div className="ar-playhead-wrap" style={{ position: 'absolute', left: 112, top: 0, bottom: 0, width }}>
                  <div className="ar-playhead" style={{ left: ((song.loop ? song.loop.start + (bar % Math.max(1, song.loop.len)) : bar % total)) * px }} />
                </div>
              )}
            </div>
          </>
        )}
      </div>
    </div>
  );
}
