// Sample-accurate capture of the master bus between two audio-clock times.
const CHUNK = 16384;
class PhaseRecorder extends AudioWorkletProcessor {
  constructor() {
    super();
    this.start = -1;
    this.end = -1;
    this.reset();
    this.port.onmessage = (e) => {
      const d = e.data;
      if (d.type === 'record') {
        this.start = Math.round(d.start * sampleRate);
        this.end = Math.round(d.end * sampleRate);
        this.reset();
      } else if (d.type === 'cancel') {
        this.start = -1;
      }
    };
  }
  reset() {
    this.l = new Float32Array(CHUNK);
    this.r = new Float32Array(CHUNK);
    this.i = 0;
  }
  flush(done) {
    const l = this.l.slice(0, this.i);
    const r = this.r.slice(0, this.i);
    this.port.postMessage({ type: 'chunk', l, r, done }, [l.buffer, r.buffer]);
    this.reset();
  }
  process(inputs) {
    if (this.start < 0) return true;
    const inp = inputs[0];
    const L = inp && inp[0];
    const R = inp && (inp[1] || inp[0]);
    for (let k = 0; k < 128; k++) {
      const f = currentFrame + k;
      if (f < this.start || f >= this.end) continue;
      this.l[this.i] = L ? L[k] : 0;
      this.r[this.i] = R ? R[k] : 0;
      if (++this.i >= CHUNK) this.flush(false);
    }
    if (currentFrame + 128 >= this.end) {
      this.flush(true);
      this.start = -1;
    }
    return true;
  }
}
registerProcessor('phase-recorder', PhaseRecorder);
