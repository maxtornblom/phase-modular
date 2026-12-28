import type { ModuleType } from '../core/types';
import type { EngineEnv, EngineModule } from './modules/base';
import { BassModule } from './modules/bass';
import { ClockModule, LfoModule, OutputModule, SequencerModule } from './modules/control';
import { DrumsModule } from './modules/drums';
import { BitcrusherModule, ChorusModule, CompressorModule, DelayModule, DistortionModule, FilterModule, FlangerModule, ReverbModule } from './modules/effects';
import { LeadModule } from './modules/lead';
import { PadModule } from './modules/pad';

/** Modular-workflow modules that only the native engine implements. */
export const MODULAR_NATIVE_ONLY: ModuleType[] = ['drumseq', 'kick', 'snare', 'clap', 'hat', 'perc', 'mixer', 'mix8', 'mix16', 'stereomix', 'oneknob', 'robottalk', 'acid', 'width', 'hardkick', 'deepkick', 'asnare', 'aclap', 'metal', 'fmdrum', 'vco', 'vca', 'adsr', 'euclid', 'random', 'acidseq', 'chordarp', 'chanceseq', 'perc4', 'resonator', 'fracture', 'rawvcf', 'lpg', 'multifold', 'carve', 'dualfilter', 'morphfilter', 'morphxy', 'sieve', 'xmod', 'stepseq', 'seq16', 'sliderseq', 'metroseq', 'quantizer', 'coin', 'twindrum', 'randmem', 'harmony', 'multiseq', 'swarm', 'waveshelf', 'choir', 'weather', 'hertz', 'ceiling', 'fourheads', 'graincloud', 'risefall', 'roamer', 'funnel', 'gaterule', 'fourhills', 'stagepath', 'gargle', 'foldpair', 'voiceprint', 'stairwell', 'frost', 'bigair', 'howl', 'chimebox', 'pitchdust', 'warmwash', 'roundtape', 'threemoons', 'binder', 'cloudlab', 'stumble', 'sendsteps'];

export function createEngineModule(type: ModuleType, id: string, env: EngineEnv): EngineModule {
  switch (type) {
    case 'output':
    case 'masterout': // resolved to an Output before it gets here (resolveMasterChain)
    case 'masterin':
      return new OutputModule(id, env);
    case 'clock':
      return new ClockModule(id, env);
    case 'drums':
      return new DrumsModule(id, env);
    case 'bass':
      return new BassModule(id, env);
    case 'lead':
      return new LeadModule(id, env);
    case 'pad':
      return new PadModule(id, env);
    case 'sequencer':
      return new SequencerModule(id, env);
    case 'lfo':
      return new LfoModule(id, env);
    case 'reverb':
      return new ReverbModule(id, env);
    case 'delay':
      return new DelayModule(id, env);
    case 'distortion':
      return new DistortionModule(id, env);
    case 'lowpass':
    case 'highpass':
      return new FilterModule(id, type, env);
    case 'compressor':
      return new CompressorModule(id, env);
    case 'bitcrusher':
      return new BitcrusherModule(id, env);
    case 'chorus':
      return new ChorusModule(id, env);
    case 'flanger':
      return new FlangerModule(id, env);
    case 'fold':
    case 'eq':
    case 'duck':
    case 'tremolo':
    case 'ringmod':
    case 'transient':
    case 'noise':
    case 'osc':
    case 'drone':
    case 'drumseq':
    case 'kick':
    case 'snare':
    case 'clap':
    case 'hat':
    case 'perc':
    case 'mixer':
    case 'mix8':
    case 'mix16':
    case 'stereomix':
    case 'oneknob':
    case 'robottalk':
    case 'acid':
    case 'width':
    case 'hardkick':
    case 'deepkick':
    case 'asnare':
    case 'aclap':
    case 'metal':
    case 'fmdrum':
    case 'vco':
    case 'vca':
    case 'adsr':
    case 'euclid':
    case 'random':
    case 'acidseq':
    case 'chordarp':
    case 'chanceseq':
    case 'perc4':
    case 'resonator':
    case 'fracture':
    case 'rawvcf':
    case 'lpg':
    case 'multifold':
    case 'carve':
    case 'dualfilter':
    case 'morphfilter':
    case 'morphxy':
    case 'sieve':
    case 'xmod':
    case 'stepseq':
    case 'seq16':
    case 'sliderseq':
    case 'metroseq':
    case 'quantizer':
    case 'coin':
    case 'twindrum':
    case 'randmem':
    case 'harmony':
    case 'multiseq':
    case 'swarm':
    case 'waveshelf':
    case 'choir':
    case 'weather':
    case 'hertz':
    case 'ceiling':
    case 'fourheads':
    case 'graincloud':
    case 'risefall':
    case 'roamer':
    case 'funnel':
    case 'gaterule':
    case 'fourhills':
    case 'stagepath':
    case 'gargle':
    case 'foldpair':
    case 'voiceprint':
    case 'stairwell':
    case 'frost':
    case 'bigair':
    case 'howl':
    case 'chimebox':
    case 'pitchdust':
    case 'warmwash':
    case 'roundtape':
    case 'threemoons':
    case 'binder':
    case 'cloudlab':
    case 'stumble':
    case 'sendsteps':
      throw new Error(`${type} exists only in the native engine`);
  }
}
