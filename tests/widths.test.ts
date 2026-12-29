// Modules stand where the user put them: one that grows covers its neighbour in every saved rack. These are the widths of released versions
// (up to 0.5.0). A new module is added here with the release it comes in; the number of one that is out stays.
import { expect, it } from 'vitest';
import { SPECS } from '../src/core/moduleSpecs';
import type { ModuleType } from '../src/core/types';

const RELEASED: Partial<Record<ModuleType, number>> = {
  acid: 560, acidseq: 640, aclap: 160, adsr: 240, asnare: 160, bass: 320, bigair: 260, binder: 160, bitcrusher: 160, carve: 320, ceiling: 160,
  chanceseq: 260, chimebox: 320, choir: 260, chordarp: 620, chorus: 160, clap: 80, clock: 260, cloudlab: 440, coin: 80, compressor: 320,
  deepkick: 160, delay: 260, distortion: 320, drone: 200, drums: 800, drumseq: 680, dualfilter: 380, duck: 260, eq: 260, euclid: 200, flanger: 160,
  fmdrum: 160, fold: 160, foldpair: 260, fourheads: 320, fourhills: 260, fracture: 260, frost: 200, funnel: 200, gargle: 260, gaterule: 200,
  graincloud: 260, hardkick: 260, harmony: 560, hat: 160, hertz: 320, highpass: 220, howl: 260, kick: 260, lead: 380, lfo: 160, lowpass: 220,
  lpg: 160, masterin: 80, masterout: 80, metal: 220, metroseq: 320, mixer: 380, morphfilter: 240, morphxy: 320, multifold: 160, multiseq: 680,
  noise: 200, osc: 160, output: 80, pad: 320, perc: 160, perc4: 320, pitchdust: 200, quantizer: 160, randmem: 440, random: 200, rawvcf: 220,
  resonator: 260, reverb: 160, ringmod: 80, risefall: 160, roamer: 160, roundtape: 260, sendsteps: 420, seq16: 500, sequencer: 320, sieve: 320,
  sliderseq: 300, snare: 160, stagepath: 320, stairwell: 260, stepseq: 560, stumble: 200, swarm: 320, threemoons: 260, transient: 160, tremolo: 160,
  twindrum: 320, vca: 80, vco: 320, voiceprint: 200, warmwash: 260, waveshelf: 260, weather: 260, width: 200, xmod: 320,
  mix8: 440, mix16: 800, stereomix: 280, oneknob: 220, robottalk: 340,   // 0.5.0
};

it('no module is wider than it was when it was released', () => {
  const wider = Object.entries(RELEASED).filter(([t, w]) => SPECS[t as ModuleType].width > w).map(([t, w]) => `${t}: ${w} -> ${SPECS[t as ModuleType].width}`);
  expect(wider).toEqual([]);
  expect(Object.keys(RELEASED).length).toBeGreaterThan(95);
});
