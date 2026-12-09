// Bit depth + sample-rate reduction with dry/wet mix.
class PhaseBitcrusher extends AudioWorkletProcessor {
  static get parameterDescriptors() {
    return [
      { name: 'bits', defaultValue: 8, minValue: 1, maxValue: 16, automationRate: 'k-rate' },
      { name: 'down', defaultValue: 4, minValue: 1, maxValue: 64, automationRate: 'k-rate' },
      { name: 'mix', defaultValue: 0.5, minValue: 0, maxValue: 1, automationRate: 'k-rate' },
    ];
  }
  constructor() {
    super();
    this.hold = [0, 0];
    this.count = 0;
  }
  process(inputs, outputs, params) {
    const input = inputs[0];
    const output = outputs[0];
    const bits = params.bits[0];
    const down = Math.max(1, Math.round(params.down[0]));
    const mix = params.mix[0];
    const levels = Math.pow(2, bits - 1);
    const frames = output[0].length;
    for (let i = 0; i < frames; i++) {
      if (this.count <= 0) {
        for (let c = 0; c < output.length; c++) {
          const x = input[c] ? input[c][i] : input[0] ? input[0][i] : 0;
          this.hold[c] = Math.round(x * levels) / levels;
        }
        this.count = down;
      }
      this.count--;
      for (let c = 0; c < output.length; c++) {
        const dry = input[c] ? input[c][i] : input[0] ? input[0][i] : 0;
        output[c][i] = dry * (1 - mix) + (this.hold[c] || 0) * mix;
      }
    }
    return true;
  }
}
registerProcessor('phase-bitcrusher', PhaseBitcrusher);
