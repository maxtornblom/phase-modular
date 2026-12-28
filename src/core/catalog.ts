// How the module browser groups the modules, and the colour each style is marked with.
import type { ModuleType } from './types';

export interface Category {
  id: string;
  label: string;
  /** name of an icon in Icon.qml */
  icon: string;
  types: ModuleType[];
}

export const CATEGORIES: Category[] = [
  { id: 'seq', label: 'Sequencers', icon: 'notes', types: ['drumseq', 'multiseq', 'acidseq', 'sequencer', 'stepseq', 'seq16', 'sliderseq', 'metroseq', 'euclid', 'chanceseq', 'chordarp', 'harmony', 'randmem', 'random', 'coin', 'quantizer'] },
  { id: 'drums', label: 'Drums', icon: 'drum', types: ['drums', 'kick', 'deepkick', 'hardkick', 'snare', 'asnare', 'clap', 'aclap', 'hat', 'metal', 'perc', 'perc4', 'fmdrum', 'twindrum'] },
  { id: 'sources', label: 'Sound sources', icon: 'wave', types: ['osc', 'vco', 'acid', 'bass', 'lead', 'pad', 'drone', 'noise', 'resonator', 'fracture', 'swarm', 'waveshelf', 'choir', 'weather', 'gargle', 'foldpair', 'howl', 'robottalk', 'chimebox'] },
  { id: 'filters', label: 'Filters', icon: 'filter', types: ['lowpass', 'highpass', 'rawvcf', 'dualfilter', 'morphfilter', 'morphxy', 'lpg', 'sieve', 'carve', 'eq'] },
  { id: 'mod', label: 'Modulation', icon: 'envelope', types: ['clock', 'lfo', 'adsr', 'risefall', 'roamer', 'oneknob', 'funnel', 'gaterule', 'fourhills', 'stagepath', 'threemoons'] },
  { id: 'fx', label: 'Effects', icon: 'sparkle', types: ['reverb', 'delay', 'chorus', 'flanger', 'tremolo', 'ringmod', 'xmod', 'distortion', 'fold', 'multifold', 'bitcrusher', 'width', 'fourheads', 'graincloud', 'hertz', 'voiceprint', 'stairwell', 'frost', 'bigair', 'pitchdust', 'warmwash', 'roundtape', 'cloudlab', 'stumble', 'sendsteps'] },
  { id: 'mix', label: 'Mix and dynamics', icon: 'meter', types: ['mixer', 'mix8', 'mix16', 'stereomix', 'vca', 'compressor', 'duck', 'transient', 'ceiling', 'binder'] },
];

const COLORS: Record<string, string> = {
  any: '#8a8a90', chaos: '#e24fd0', modular: '#7fcfa8', berlin: '#f0452c', dnb: '#7ddb1f', bigbeat: '#d6b24a', krautrock: '#46a4c0', minimalwave: '#9aa4b0', minimal: '#8fc7c9', detroit: '#4a76c9', melodic: '#8f78f0', industrial: '#b03a30', acid: '#f0c808', deephouse: '#ff9a3d',
  proghouse: '#ffb84d', trance: '#4cc4f5', hardstyle: '#ff2e63', hardtechno: '#e8641e', techhouse: '#2ec4a6', hardgroove: '#c9d12e', ambient: '#8fb0c4', synthpop: '#ff6fb5', electro: '#ff5cc8', motorik: '#62b36b', italo: '#ff5f8a',
  dub: '#2d95f5', house: '#f2784b', psytrance: '#a63df0', dubtechno: '#3f7f95', ukg: '#c07af5', ebm: '#e0342b', dubstep: '#5b5fe8', nudisco: '#f7a8d8', triphop: '#a67c52',
};
const SPARE = ['#3fd39a', '#ff7a3d', '#e24fd0', '#a4e04a', '#5c8df6', '#f05c4f', '#d6b24a', '#46c4c0'];

/** The square in front of a style's name. A style without a colour of its own gets one from its id, always the same. */
export function styleColor(id: string): string {
  if (COLORS[id]) return COLORS[id];
  let h = 0;
  for (const c of id) h = (h * 31 + c.charCodeAt(0)) >>> 0;
  return SPARE[h % SPARE.length];
}
