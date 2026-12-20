import type { ModuleType } from '../core/types';
import type { EngineEnv, EngineModule } from './modules/base';
import { BassModule } from './modules/bass';
import { ClockModule, LfoModule, OutputModule, SequencerModule } from './modules/control';
import { DrumsModule } from './modules/drums';
import { BitcrusherModule, ChorusModule, CompressorModule, DelayModule, DistortionModule, FilterModule, FlangerModule, ReverbModule } from './modules/effects';
import { LeadModule } from './modules/lead';
import { PadModule } from './modules/pad';

/** Modular-workflow modules that only the native engine implements. */
export const MODULAR_NATIVE_ONLY: ModuleType[] = ['drumseq', 'kick', 'snare', 'clap', 'hat', 'perc', 'mixer', 'acid', 'width', 'hardkick', 'deepkick', 'asnare', 'aclap', 'metal', 'fmdrum'];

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
    case 'acid':
    case 'width':
    case 'hardkick':
    case 'deepkick':
    case 'asnare':
    case 'aclap':
    case 'metal':
    case 'fmdrum':
      throw new Error(`${type} exists only in the native engine`);
  }
}
