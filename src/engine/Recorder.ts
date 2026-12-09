// Sample-accurate master recorder backed by an AudioWorklet.

export class Recorder {
  private node: AudioWorkletNode;
  private chunksL: Float32Array[] = [];
  private chunksR: Float32Array[] = [];
  private pending?: { resolve: (c: Float32Array[]) => void; reject: (e: Error) => void };
  frames = 0;

  constructor(ctx: AudioContext, source: AudioNode) {
    this.node = new AudioWorkletNode(ctx, 'phase-recorder', {
      numberOfInputs: 1,
      numberOfOutputs: 0,
      channelCount: 2,
      channelCountMode: 'explicit',
    });
    source.connect(this.node);
    this.node.port.onmessage = (e) => {
      const d = e.data as { type: string; l: Float32Array; r: Float32Array; done: boolean };
      if (d.type !== 'chunk') return;
      this.chunksL.push(d.l);
      this.chunksR.push(d.r);
      this.frames += d.l.length;
      if (d.done && this.pending) {
        const join = (parts: Float32Array[]) => {
          const out = new Float32Array(this.frames);
          let o = 0;
          for (const p of parts) {
            out.set(p, o);
            o += p.length;
          }
          return out;
        };
        const res = [join(this.chunksL), join(this.chunksR)];
        const p = this.pending;
        this.pending = undefined;
        p.resolve(res);
      }
    };
  }

  get busy() {
    return !!this.pending;
  }

  /** Capture the master bus between two AudioContext times. */
  record(start: number, end: number): Promise<Float32Array[]> {
    if (this.pending) return Promise.reject(new Error('Recording already in progress'));
    this.chunksL = [];
    this.chunksR = [];
    this.frames = 0;
    return new Promise((resolve, reject) => {
      this.pending = { resolve, reject };
      this.node.port.postMessage({ type: 'record', start, end });
    });
  }

  cancel() {
    this.node.port.postMessage({ type: 'cancel' });
    const p = this.pending;
    this.pending = undefined;
    p?.reject(new Error('Export cancelled'));
  }
}
