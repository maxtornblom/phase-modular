import { useEffect, useRef, useState } from 'react';
import { setMaster } from '../state/actions';
import { engine as audio } from '../state/engine';
import { bridge } from '../state/files';
import { usePatch } from '../state/store';
import { onFrame } from './activity';
import { Knob } from './controls/Knob';
import { useTheme } from './theme';

function Visualizer() {
  const canvas = useRef<HTMLCanvasElement>(null);
  const theme = useTheme();
  const ink = useRef('');
  ink.current = theme === 'dark' ? 'rgba(240,240,240,0.85)' : 'rgba(28,30,34,0.8)';
  useEffect(() => {
    return onFrame(() => {
      const c = canvas.current;
      const m = audio.master();
      const freq = m.spectrum;
      const time = m.scope;
      if (!c || !freq || !time) return;
      const dpr = window.devicePixelRatio || 1;
      const w = c.clientWidth * dpr;
      const h = c.clientHeight * dpr;
      if (c.width !== w || c.height !== h) {
        c.width = w;
        c.height = h;
      }
      const g = c.getContext('2d')!;
      g.clearRect(0, 0, w, h);
      // spectrum (64 precomputed log-frequency bands, 0..255)
      const bars = freq.length;
      const bw = w / bars;
      for (let i = 0; i < bars; i++) {
        const bh = (freq[i] / 255) * h * 0.95;
        g.fillStyle = `hsla(${28 + i * 2.6}, 85%, 60%, 0.55)`;
        g.fillRect(i * bw + 1, h - bh, bw - 2, bh);
      }
      // oscilloscope (ints -127..127)
      g.strokeStyle = ink.current;
      g.lineWidth = 1.2 * dpr;
      g.beginPath();
      const n = time.length;
      for (let i = 0; i < n; i++) {
        const y = h / 2 - (time[i] / 127) * h * 0.45;
        const x = (i / (n - 1)) * w;
        if (i) g.lineTo(x, y);
        else g.moveTo(x, y);
      }
      g.stroke();
    });
  }, []);
  return <canvas ref={canvas} className="visualizer" />;
}

function Status() {
  const [s, setS] = useState(audio.stats());
  const [cpu, setCpu] = useState<number | null>(null);
  useEffect(() => {
    let last = 0;
    return onFrame(() => {
      const now = performance.now();
      if (now - last < 400) return;
      last = now;
      setS(audio.stats());
      const b = bridge();
      if (b) setCpu(b.cpuUsage());
    });
  }, []);
  const ok = s.state === 'running';
  return (
    <div className="status">
      <div>
        <span className={`dot ${ok ? (s.playing ? 'play' : 'ok') : 'off'}`} />
        {ok ? (s.playing ? 'RUNNING' : 'READY') : s.state.toUpperCase()}
      </div>
      <div title="Sample rate">{(s.sampleRate / 1000).toFixed(1)} kHz</div>
      <div title="Output latency">{s.latencyMs.toFixed(0)} ms</div>
      <div title="Scheduler time per heartbeat">SCHED {s.loadMs.toFixed(2)} ms</div>
      <div title="Active sound sources">VOICES {s.voices}</div>
      {cpu !== null && <div title="Renderer process CPU">CPU {cpu.toFixed(0)}%</div>}
      <div title="Steps dropped because the UI thread stalled" className={s.lateSteps ? 'bad' : ''}>
        DROP {s.lateSteps}
      </div>
      <div title="Master glue + limiter gain reduction">GR {s.reduction.toFixed(1)} dB</div>
    </div>
  );
}

export function BottomBar() {
  const m = usePatch((p) => p.master);
  const c = '#e8e8e8';
  return (
    <div className="bottombar">
      <div className="master">
        <span className="section-label">MASTER</span>
        <Knob label="VOLUME" value={m.volume} min={0} max={1} def={0.8} color={c} onChange={(v) => setMaster({ volume: v })} />
        <Knob label="LOW CUT" value={m.lowcut} min={10} max={400} def={25} curve="exp" unit="Hz" color={c} onChange={(v) => setMaster({ lowcut: v })} />
        <Knob label="HIGH CUT" value={m.highcut} min={1000} max={20000} def={18000} curve="exp" unit="Hz" color={c} onChange={(v) => setMaster({ highcut: v })} />
        <Knob label="DRIVE" value={m.drive} min={0} max={1} def={0.1} color={c} onChange={(v) => setMaster({ drive: v })} />
        <Knob label="GLUE" value={m.glue} min={0} max={1} def={0.4} color={c} onChange={(v) => setMaster({ glue: v })} />
      </div>
      <Visualizer />
      <Status />
    </div>
  );
}
