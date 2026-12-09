// Audio-thread heartbeat. Posts the audio clock to the main thread every N render quanta.
// The main-thread scheduler uses these ticks (not setInterval) to schedule events ahead of time.
class PhaseClock extends AudioWorkletProcessor {
  constructor(options) {
    super();
    this.n = 0;
    this.every = (options.processorOptions && options.processorOptions.every) || 4;
    this.alive = true;
    this.port.onmessage = (e) => {
      if (e.data === 'dispose') this.alive = false;
    };
  }
  process() {
    if (++this.n >= this.every) {
      this.n = 0;
      this.port.postMessage(currentTime);
    }
    return this.alive;
  }
}
registerProcessor('phase-clock', PhaseClock);
