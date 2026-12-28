#include "phase/Semantics.h"

namespace phase
{
namespace
{
using S = SignalType;
using D = PortDir;
constexpr PortDef clkIn { "clk", S::clock, D::in };
constexpr PortDef noteIn { "note", S::note, D::in };
constexpr PortDef noteOut { "nout", S::note, D::out };
constexpr PortDef audioIn { "in", S::audio, D::in };
constexpr PortDef audioOut { "out", S::audio, D::out };
constexpr PortDef cutMod { "cut", S::mod, D::in };

constexpr PortDef pOutput[] = { audioIn };
// Index in this array = clock output id (modules/Clock.h ClockOut); `out` (0) is the legacy rate/run output.
constexpr PortDef pClock[] = { { "out", S::clock, D::out },  { "s16", S::clock, D::out }, { "s8", S::clock, D::out },
                               { "s4", S::clock, D::out },   { "bar", S::clock, D::out }, { "bar2", S::clock, D::out },
                               { "bar4", S::clock, D::out }, { "t8", S::clock, D::out },  { "t16", S::clock, D::out },
                               { "rst", S::clock, D::out } };
constexpr PortDef rstIn { "rst", S::clock, D::in };
// Index in this array - 2 = drum lane (bd sd cp ch oh pc = kick snare clap chh ohh perc).
constexpr PortDef pDrumSeq[] = { clkIn, rstIn, { "bd", S::gate, D::out }, { "sd", S::gate, D::out }, { "cp", S::gate, D::out },
                                 { "ch", S::gate, D::out }, { "oh", S::gate, D::out }, { "pc", S::gate, D::out }, { "acc", S::gate, D::out },
                                 { "bdv", S::mod, D::out }, { "sdv", S::mod, D::out }, { "cpv", S::mod, D::out }, { "chv", S::mod, D::out },
                                 { "ohv", S::mod, D::out }, { "pcv", S::mod, D::out } };
constexpr PortDef pVoice[] = { { "trig", S::gate, D::in }, audioOut };
// the KICK / HATS / synth drum modules: + V/OCT, ACC, CHOKE, VEL (and FMDRUM's FM CV)
constexpr PortDef pDrumVoice[] = { { "trig", S::gate, D::in }, audioOut, { "voct", S::note, D::in }, { "acc", S::gate, D::in }, { "choke", S::gate, D::in },
                                   { "velin", S::mod, D::in }, { "fmcv", S::mod, D::in } };
constexpr PortDef pMix8[] = { { "in1", S::audio, D::in }, { "in2", S::audio, D::in }, { "in3", S::audio, D::in }, { "in4", S::audio, D::in }, { "in5", S::audio, D::in }, { "in6", S::audio, D::in }, { "in7", S::audio, D::in }, { "in8", S::audio, D::in }, { "out", S::audio, D::out } };
constexpr PortDef pMix16[] = { { "in1", S::audio, D::in }, { "in2", S::audio, D::in }, { "in3", S::audio, D::in }, { "in4", S::audio, D::in }, { "in5", S::audio, D::in }, { "in6", S::audio, D::in }, { "in7", S::audio, D::in }, { "in8", S::audio, D::in }, { "in9", S::audio, D::in }, { "in10", S::audio, D::in }, { "in11", S::audio, D::in }, { "in12", S::audio, D::in }, { "in13", S::audio, D::in }, { "in14", S::audio, D::in }, { "in15", S::audio, D::in }, { "in16", S::audio, D::in }, { "out", S::audio, D::out } };
constexpr PortDef pStereoMix[] = { { "in1l", S::audio, D::in }, { "in1r", S::audio, D::in }, { "in2l", S::audio, D::in }, { "in2r", S::audio, D::in }, { "in3l", S::audio, D::in }, { "in3r", S::audio, D::in }, { "in4l", S::audio, D::in }, { "in4r", S::audio, D::in }, { "out", S::audio, D::out } };
constexpr PortDef pRobotTalk[] = { { "note", S::note, D::in }, { "say", S::gate, D::in }, { "wordcv", S::mod, D::in }, { "headcv", S::mod, D::in }, audioOut, { "done", S::gate, D::out } };
constexpr PortDef pOneKnob[] = { { "turncv", S::mod, D::in }, { "out", S::mod, D::out }, { "b", S::mod, D::out }, { "c", S::mod, D::out }, { "d", S::mod, D::out } };
constexpr PortDef pMixer[] = { { "in1", S::audio, D::in }, { "in2", S::audio, D::in }, { "in3", S::audio, D::in },
                               { "in4", S::audio, D::in }, { "in5", S::audio, D::in }, { "in6", S::audio, D::in }, audioOut };
constexpr PortDef pAcid[] = { { "gate", S::gate, D::in }, { "cv", S::note, D::in }, cutMod, { "acc", S::gate, D::in }, { "slide", S::gate, D::in }, audioOut };
constexpr PortDef pDrums[] = { clkIn, { "trig", S::note, D::in }, audioOut };
constexpr PortDef pBass[] = { clkIn, noteIn, cutMod, audioOut, noteOut };
constexpr PortDef pLead[] = { clkIn, noteIn, cutMod, { "pitch", S::mod, D::in }, audioOut, noteOut };
constexpr PortDef pPad[] = { clkIn, noteIn, cutMod, audioOut };
constexpr PortDef pSeq[] = { clkIn, noteOut, { "rst", S::clock, D::in }, { "cv", S::note, D::out }, { "gate", S::gate, D::out } };
constexpr PortDef pLfo[] = { { "rst", S::gate, D::in }, { "out", S::mod, D::out }, { "sin", S::mod, D::out }, { "tri", S::mod, D::out }, { "saw", S::mod, D::out }, { "sqr", S::mod, D::out }, { "ratein", S::mod, D::in } };
constexpr PortDef pFx[] = { audioIn, audioOut };
constexpr PortDef lOut { "l", S::audio, D::out };
constexpr PortDef rOut { "r", S::audio, D::out };
constexpr PortDef pFxLR[] = { audioIn, audioOut, lOut, rOut }; // stereo-capable effects: L and R on their own
constexpr PortDef pDelay[] = { audioIn, audioOut, lOut, rOut, { "timecv", S::mod, D::in } };
constexpr PortDef pFold[] = { audioIn, audioOut, { "foldcv", S::mod, D::in } };
constexpr PortDef pDist[] = { audioIn, audioOut, { "drivecv", S::mod, D::in } };
constexpr PortDef pCrush[] = { audioIn, audioOut, { "ratecv", S::mod, D::in }, { "bitscv", S::mod, D::in } };
constexpr PortDef pLowpass[] = { audioIn, cutMod, audioOut, { "bp", S::audio, D::out }, { "hp", S::audio, D::out }, { "cv2", S::mod, D::in }, { "cv3", S::mod, D::in } };
constexpr PortDef pNoise[] = { cutMod, audioOut, { "white", S::audio, D::out }, { "pink", S::audio, D::out }, { "red", S::audio, D::out }, { "in", S::audio, D::in }, { "trig", S::gate, D::in }, { "sh", S::mod, D::out } };
constexpr PortDef pRing[] = { audioIn, { "y", S::audio, D::in }, audioOut, { "rect", S::audio, D::out } };
constexpr PortDef pDuck[] = { audioIn, { "sc", S::audio, D::in }, { "trig", S::gate, D::in }, audioOut, lOut, rOut, { "env", S::mod, D::out } };
constexpr PortDef pComp[] = { audioIn, { "sc", S::audio, D::in }, audioOut, lOut, rOut, { "gr", S::mod, D::out } };
constexpr PortDef pFilter[] = { audioIn, cutMod, audioOut, { "cv2", S::mod, D::in }, { "cv3", S::mod, D::in } };
constexpr PortDef pTone[] = { cutMod, audioOut };                         // noise, drone
constexpr PortDef pOsc[] = { { "pitch", S::mod, D::in }, audioOut };
constexpr PortDef pVco[] = { { "note", S::note, D::in }, { "pitch", S::mod, D::in }, { "pwm", S::mod, D::in }, { "sync", S::audio, D::in }, audioOut,
                             { "sin", S::audio, D::out }, { "tri", S::audio, D::out }, { "saw", S::audio, D::out }, { "sqr", S::audio, D::out }, { "subout", S::audio, D::out } };
constexpr PortDef pVca[] = { audioIn, { "amp", S::mod, D::in }, { "amp2", S::mod, D::in }, audioOut };
constexpr PortDef pEuclid[] = { clkIn, rstIn, { "hit", S::gate, D::out }, { "inv", S::gate, D::out }, { "acc", S::gate, D::out } };
constexpr PortDef pRandom[] = { clkIn, rstIn, { "cv", S::note, D::out }, { "gate", S::gate, D::out }, { "smth", S::mod, D::out } };
constexpr PortDef pAcidSeq[] = { clkIn, rstIn, { "cv", S::note, D::out }, { "gate", S::gate, D::out }, { "acc", S::gate, D::out }, { "slide", S::gate, D::out }, { "key", S::note, D::in } };
constexpr PortDef pChordArp[] = { clkIn, rstIn, { "cv", S::note, D::out }, { "gate", S::gate, D::out }, { "c1", S::note, D::out }, { "c2", S::note, D::out },
                                  { "c3", S::note, D::out }, { "c4", S::note, D::out }, { "root", S::note, D::out }, { "cgate", S::gate, D::out }, { "key", S::note, D::in } };
constexpr PortDef pChanceSeq[] = { clkIn, rstIn, { "t1", S::gate, D::out }, { "t2", S::gate, D::out }, { "t3", S::gate, D::out },
                                   { "x1", S::note, D::out }, { "x2", S::note, D::out }, { "x3", S::note, D::out } };
constexpr PortDef pPerc4[] = { { "trig1", S::gate, D::in }, { "trig2", S::gate, D::in }, { "trig3", S::gate, D::in }, { "trig4", S::gate, D::in }, audioOut,
                               { "o1", S::audio, D::out }, { "o2", S::audio, D::out }, { "o3", S::audio, D::out }, { "o4", S::audio, D::out }, { "voct", S::note, D::in }, { "fmcv", S::mod, D::in }, { "deccv", S::mod, D::in }, { "velcv", S::mod, D::in } };
constexpr PortDef pResonator[] = { audioIn, { "trig", S::gate, D::in }, { "note", S::note, D::in }, audioOut };
constexpr PortDef pFracture[] = { { "trig", S::gate, D::in }, audioOut, lOut, rOut, { "acc", S::gate, D::in }, { "denscv", S::mod, D::in }, { "fdeccv", S::mod, D::in } };
constexpr PortDef pRawVcf[] = { audioIn, cutMod, audioOut };
constexpr PortDef pLpg[] = { audioIn, { "trig", S::gate, D::in }, { "lpgcv", S::mod, D::in }, audioOut };
constexpr PortDef pMultiFold[] = { audioIn, { "in2", S::audio, D::in }, { "mfcv", S::mod, D::in }, audioOut, { "outb", S::audio, D::out }, { "outc", S::audio, D::out } };
constexpr PortDef pCarve[] = { audioIn, { "trig", S::gate, D::in }, { "cutin", S::mod, D::in }, { "deccv", S::mod, D::in }, { "drivecv", S::mod, D::in },
                               audioOut, lOut, rOut, { "env", S::mod, D::out } };
constexpr PortDef pDualFilter[] = { audioIn, cutMod, { "modcv", S::mod, D::in }, audioOut, { "lfo", S::mod, D::out } };
constexpr PortDef pMorphFilter[] = { audioIn, { "morphcv", S::mod, D::in }, { "freqcv", S::mod, D::in }, audioOut };
constexpr PortDef pMorphXY[] = { audioIn, { "inr", S::audio, D::in }, { "xcv", S::mod, D::in }, { "ycv", S::mod, D::in }, { "freqcv", S::mod, D::in },
                                 audioOut, lOut, rOut };
constexpr PortDef pSieve[] = { audioIn, { "inr", S::audio, D::in }, { "freqcv", S::mod, D::in }, { "spacecv", S::mod, D::in }, { "morphcv", S::mod, D::in },
                               audioOut, lOut, rOut };
constexpr PortDef pXMod[] = { audioIn, { "mod", S::audio, D::in }, { "algocv", S::mod, D::in }, { "timbcv", S::mod, D::in }, { "voct", S::note, D::in },
                              { "lvl1cv", S::mod, D::in }, { "lvl2cv", S::mod, D::in }, audioOut, { "aux", S::audio, D::out } };
constexpr PortDef pStepSeq[] = { clkIn, rstIn, { "cv", S::note, D::out }, { "gate", S::gate, D::out }, { "acc", S::gate, D::out }, { "vel", S::mod, D::out } };
constexpr PortDef pSeq16[] = { clkIn, rstIn, { "cv", S::note, D::out }, { "gate", S::gate, D::out } };
constexpr PortDef pMetroSeq[] = { clkIn, rstIn, { "cv", S::note, D::out }, { "gate", S::gate, D::out }, { "stage", S::gate, D::out } };
constexpr PortDef pQuantizer[] = { { "qcv", S::mod, D::in }, noteIn, { "trig", S::gate, D::in }, { "cv", S::note, D::out }, { "change", S::gate, D::out } };
constexpr PortDef pCoin[] = { { "trig", S::gate, D::in }, { "a", S::gate, D::out }, { "b", S::gate, D::out } };
constexpr PortDef pTwinDrum[] = { { "triga", S::gate, D::in }, { "trigb", S::gate, D::in }, { "cva", S::mod, D::in }, { "cvb", S::mod, D::in }, audioOut,
                                  { "outb", S::audio, D::out }, { "moda", S::mod, D::out }, { "modb", S::mod, D::out } };
constexpr PortDef pRandMem[] = { { "tclk", S::clock, D::in }, { "xclk", S::clock, D::in }, { "rmratecv", S::mod, D::in }, { "rmbiascv", S::mod, D::in },
                                  { "rmsprcv", S::mod, D::in }, { "rmstpcv", S::mod, D::in }, { "rmmemcv", S::mod, D::in },
                                  { "t1", S::gate, D::out }, { "t2", S::gate, D::out }, { "t3", S::gate, D::out },
                                  { "x1", S::note, D::out }, { "x2", S::note, D::out }, { "x3", S::note, D::out },
                                  { "xm1", S::mod, D::out }, { "xm2", S::mod, D::out }, { "xm3", S::mod, D::out }, { "ry", S::mod, D::out } };
constexpr PortDef pHarmony[] = { clkIn, rstIn, { "hin1", S::note, D::in }, { "hin2", S::note, D::in }, { "hin3", S::note, D::in }, { "hin4", S::note, D::in },
                                 { "hbass", S::note, D::out }, { "hchg", S::gate, D::out },
                                 { "hout1", S::note, D::out }, { "hout2", S::note, D::out }, { "hout3", S::note, D::out }, { "hout4", S::note, D::out },
                                 { "hroot", S::note, D::out }, { "h3rd", S::note, D::out }, { "h5th", S::note, D::out }, { "h7th", S::note, D::out } };
constexpr PortDef pMultiSeq[] = { clkIn, rstIn, { "trans", S::note, D::in }, { "chord", S::note, D::in },
                                  { "macv", S::note, D::out }, { "magate", S::gate, D::out }, { "mbcv", S::note, D::out }, { "mbgate", S::gate, D::out },
                                  { "mccv", S::note, D::out }, { "mcgate", S::gate, D::out }, { "mdcv", S::note, D::out }, { "mdgate", S::gate, D::out },
                                  { "maacc", S::gate, D::out }, { "mbacc", S::gate, D::out }, { "mcacc", S::gate, D::out }, { "mdacc", S::gate, D::out },
                                  { "mavel", S::mod, D::out }, { "mbvel", S::mod, D::out }, { "mcvel", S::mod, D::out }, { "mdvel", S::mod, D::out } };
// plug modules (modules/Plug.h numbers their inputs and extra outputs in this order)
constexpr PortDef trigIn { "trig", S::gate, D::in };
constexpr PortDef pSwarm[] = { noteIn, { "detcv", S::mod, D::in }, audioOut, lOut, rOut };
constexpr PortDef pWaveShelf[] = { noteIn, { "fmcv", S::mod, D::in }, { "wavecv", S::mod, D::in }, { "shelfcv", S::mod, D::in }, audioOut, { "subout", S::audio, D::out } };
constexpr PortDef pChoir[] = { noteIn, { "note2", S::note, D::in }, { "note3", S::note, D::in }, { "note4", S::note, D::in }, { "brightcv", S::mod, D::in }, audioOut, lOut, rOut };
constexpr PortDef pWeather[] = { trigIn, { "denscv", S::mod, D::in }, { "tonecv", S::mod, D::in }, audioOut, lOut, rOut };
constexpr PortDef pHertz[] = { audioIn, { "octcv", S::mod, D::in }, { "shiftcv", S::mod, D::in }, audioOut, { "upout", S::audio, D::out }, { "downout", S::audio, D::out },
                               { "sinout", S::audio, D::out }, { "cosout", S::audio, D::out } };
constexpr PortDef pFourHeads[] = { audioIn, { "throw", S::gate, D::in }, { "speedcv", S::mod, D::in }, { "fbcv", S::mod, D::in }, audioOut, lOut, rOut, { "wet", S::audio, D::out } };
constexpr PortDef pGrainCloud[] = { audioIn, trigIn, { "frz", S::gate, D::in }, { "voct", S::note, D::in }, { "poscv", S::mod, D::in }, audioOut, lOut, rOut };
constexpr PortDef pRiseFall[] = { trigIn, { "slew", S::mod, D::in }, { "out", S::mod, D::out }, { "eoc", S::gate, D::out } };
constexpr PortDef pRoamer[] = { { "roamcv", S::mod, D::in }, { "out", S::mod, D::out }, { "b", S::mod, D::out }, { "c", S::mod, D::out }, { "chaos", S::mod, D::out }, { "wowout", S::mod, D::out } };
constexpr PortDef pFunnel[] = { noteIn, { "note2", S::note, D::in }, { "note3", S::note, D::in }, { "out", S::mod, D::out }, { "nout", S::note, D::out }, { "hit", S::gate, D::out } };
constexpr PortDef pGateRule[] = { { "ga", S::gate, D::in }, { "gb", S::gate, D::in }, { "out", S::mod, D::out }, { "yes", S::gate, D::out }, { "no", S::gate, D::out } };
constexpr PortDef pFourHills[] = { trigIn, { "voct", S::note, D::in }, { "leancv", S::mod, D::in }, { "bendcv", S::mod, D::in }, { "softcv", S::mod, D::in }, { "apartcv", S::mod, D::in }, { "out", S::mod, D::out }, { "b", S::mod, D::out }, { "c", S::mod, D::out }, { "d", S::mod, D::out } };
constexpr PortDef pStagePath[] = { trigIn, { "amt1cv", S::mod, D::in }, { "amt2cv", S::mod, D::in }, { "amt3cv", S::mod, D::in }, { "amt4cv", S::mod, D::in }, { "out", S::mod, D::out }, { "place", S::mod, D::out }, { "stageout", S::mod, D::out }, { "eoc", S::gate, D::out } };
constexpr PortDef pGargle[] = { noteIn, { "gate", S::gate, D::in }, { "wobcv", S::mod, D::in }, { "vowelcv", S::mod, D::in }, audioOut };
constexpr PortDef pFoldPair[] = { noteIn, { "note2", S::note, D::in }, { "fmcv", S::mod, D::in }, { "foldcv", S::mod, D::in }, audioOut, { "aout", S::audio, D::out }, { "bout", S::audio, D::out } };
constexpr PortDef pVoicePrint[] = { audioIn, { "voice", S::audio, D::in }, audioOut };
constexpr PortDef pStairwell[] = { audioIn, { "timecv", S::mod, D::in }, { "stepcv", S::mod, D::in }, { "fbcv", S::mod, D::in }, audioOut, lOut, rOut };
constexpr PortDef pFrost[] = { audioIn, { "amtcv", S::mod, D::in }, { "frz", S::gate, D::in }, audioOut };
constexpr PortDef pBigAir[] = { audioIn, { "frz", S::gate, D::in }, audioOut, lOut, rOut };
constexpr PortDef pHowl[] = { noteIn, { "gate", S::gate, D::in }, { "acc", S::gate, D::in }, { "cutcv", S::mod, D::in }, audioOut };
constexpr PortDef pChimeBox[] = { audioIn, { "strum", S::gate, D::in }, noteIn, { "fmcv", S::mod, D::in }, { "structcv", S::mod, D::in }, { "brightcv", S::mod, D::in }, { "dampcv", S::mod, D::in }, { "poscv", S::mod, D::in }, audioOut, { "aux", S::audio, D::out } };
constexpr PortDef pPitchDust[] = { audioIn, { "voct", S::note, D::in }, { "chaoscv", S::mod, D::in }, { "sizecv", S::mod, D::in }, audioOut };
constexpr PortDef pWarmWash[] = { audioIn, audioOut, lOut, rOut };
constexpr PortDef pRoundTape[] = { audioIn, { "recg", S::gate, D::in }, { "sizecv", S::mod, D::in }, { "speedcv", S::mod, D::in }, { "poscv", S::mod, D::in }, audioOut, lOut, rOut };
constexpr PortDef pThreeMoons[] = { { "speedcv", S::mod, D::in }, { "rst", S::gate, D::in }, { "out", S::mod, D::out }, { "y1", S::mod, D::out }, { "x2", S::mod, D::out }, { "y2", S::mod, D::out }, { "near", S::mod, D::out }, { "hit", S::gate, D::out }, { "cross", S::gate, D::out } };
constexpr PortDef pBinder[] = { audioIn, audioOut, lOut, rOut };
constexpr PortDef pCloudLab[] = { audioIn, trigIn, { "frz", S::gate, D::in }, { "voct", S::note, D::in }, { "poscv", S::mod, D::in }, { "sizecv", S::mod, D::in }, { "denscv", S::mod, D::in }, { "texcv", S::mod, D::in }, { "mixcv", S::mod, D::in }, audioOut, lOut, rOut };
constexpr PortDef pStumble[] = { audioIn, clkIn, audioOut };
constexpr PortDef pSendSteps[] = { audioIn, clkIn, rstIn, audioOut, { "fx1", S::audio, D::out }, { "fx2", S::audio, D::out }, { "fx3", S::audio, D::out }, { "fx4", S::audio, D::out } };
constexpr PortDef pAdsr[] = { { "gate", S::gate, D::in }, { "out", S::mod, D::out }, { "acv", S::mod, D::in }, { "dcv", S::mod, D::in } };

template <size_t N>
constexpr PortList L(const PortDef (&a)[N]) { return { a, (int) N }; }

constexpr const char* kNames[] = { "output", "clock", "drums", "bass", "lead", "pad", "sequencer", "lfo",
                                   "reverb", "delay", "distortion", "lowpass", "highpass", "compressor",
                                   "bitcrusher", "chorus", "flanger", "fold", "eq", "duck", "tremolo", "ringmod", "transient", "noise", "osc", "drone",
                                   "drumseq", "kick", "snare", "clap", "hat", "perc", "mixer", "acid", "width",
                                   "hardkick", "deepkick", "asnare", "aclap", "metal", "fmdrum", "vco", "vca", "adsr", "euclid", "random", "acidseq", "chordarp", "chanceseq", "perc4", "resonator", "fracture",
                                   "rawvcf", "lpg", "multifold", "carve", "dualfilter", "morphfilter", "morphxy", "sieve", "xmod",
                                   "stepseq", "seq16", "sliderseq", "metroseq", "quantizer", "coin", "twindrum", "randmem", "harmony", "multiseq",
                                   "swarm", "waveshelf", "choir", "weather", "hertz", "ceiling", "fourheads", "graincloud", "risefall", "roamer",
                                   "funnel", "gaterule", "fourhills", "stagepath", "gargle", "foldpair", "voiceprint", "stairwell", "frost", "bigair",
                                   "howl", "chimebox", "pitchdust", "warmwash", "roundtape", "threemoons", "binder", "cloudlab", "stumble", "sendsteps",
                                   "mix8", "mix16", "stereomix", "oneknob", "robottalk",
                                   "strip" };
static_assert(sizeof(kNames) / sizeof(kNames[0]) == (size_t) ModuleType::unknown, "kNames must list every ModuleType");
} // namespace

PortList modulePorts(ModuleType t) noexcept
{
    switch (t)
    {
        case ModuleType::output: return L(pOutput);
        case ModuleType::clock: return L(pClock);
        case ModuleType::drums: return L(pDrums);
        case ModuleType::bass: return L(pBass);
        case ModuleType::lead: return L(pLead);
        case ModuleType::pad: return L(pPad);
        case ModuleType::sequencer: return L(pSeq);
        case ModuleType::lfo: return L(pLfo);
        case ModuleType::lowpass: return L(pLowpass);
        case ModuleType::highpass: return L(pFilter);
        case ModuleType::noise: return L(pNoise);
        case ModuleType::drone: return L(pTone);
        case ModuleType::osc: return L(pOsc);
        case ModuleType::drumseq: return L(pDrumSeq);
        case ModuleType::snare:
        case ModuleType::clap:
        case ModuleType::perc: return L(pVoice);
        case ModuleType::kick:
        case ModuleType::hat:
        case ModuleType::hardkick:
        case ModuleType::deepkick:
        case ModuleType::asnare:
        case ModuleType::aclap:
        case ModuleType::metal:
        case ModuleType::fmdrum: return L(pDrumVoice);
        case ModuleType::mixer: return L(pMixer);
        case ModuleType::mix8: return L(pMix8);
        case ModuleType::mix16: return L(pMix16);
        case ModuleType::stereomix: return L(pStereoMix);
        case ModuleType::oneknob: return L(pOneKnob);
        case ModuleType::robottalk: return L(pRobotTalk);
        case ModuleType::acid: return L(pAcid);
        case ModuleType::delay: return L(pDelay);
        case ModuleType::compressor: return L(pComp);
        case ModuleType::duck: return L(pDuck);
        case ModuleType::reverb:
        case ModuleType::chorus:
        case ModuleType::flanger:
        case ModuleType::eq:
        case ModuleType::tremolo:
        case ModuleType::transient:
        case ModuleType::width: return L(pFxLR);
        case ModuleType::distortion: return L(pDist);
        case ModuleType::strip: return L(pFx);
        case ModuleType::bitcrusher: return L(pCrush);
        case ModuleType::fold: return L(pFold);
        case ModuleType::ringmod: return L(pRing);
        case ModuleType::vco: return L(pVco);
        case ModuleType::vca: return L(pVca);
        case ModuleType::adsr: return L(pAdsr);
        case ModuleType::euclid: return L(pEuclid);
        case ModuleType::random: return L(pRandom);
        case ModuleType::acidseq: return L(pAcidSeq);
        case ModuleType::chordarp: return L(pChordArp);
        case ModuleType::chanceseq: return L(pChanceSeq);
        case ModuleType::perc4: return L(pPerc4);
        case ModuleType::resonator: return L(pResonator);
        case ModuleType::fracture: return L(pFracture);
        case ModuleType::rawvcf: return L(pRawVcf);
        case ModuleType::lpg: return L(pLpg);
        case ModuleType::multifold: return L(pMultiFold);
        case ModuleType::carve: return L(pCarve);
        case ModuleType::dualfilter: return L(pDualFilter);
        case ModuleType::morphfilter: return L(pMorphFilter);
        case ModuleType::morphxy: return L(pMorphXY);
        case ModuleType::sieve: return L(pSieve);
        case ModuleType::xmod: return L(pXMod);
        case ModuleType::stepseq: return L(pStepSeq);
        case ModuleType::seq16:
        case ModuleType::sliderseq: return L(pSeq16);
        case ModuleType::metroseq: return L(pMetroSeq);
        case ModuleType::quantizer: return L(pQuantizer);
        case ModuleType::coin: return L(pCoin);
        case ModuleType::twindrum: return L(pTwinDrum);
        case ModuleType::randmem: return L(pRandMem);
        case ModuleType::harmony: return L(pHarmony);
        case ModuleType::multiseq: return L(pMultiSeq);
        case ModuleType::swarm: return L(pSwarm);
        case ModuleType::waveshelf: return L(pWaveShelf);
        case ModuleType::choir: return L(pChoir);
        case ModuleType::weather: return L(pWeather);
        case ModuleType::hertz: return L(pHertz);
        case ModuleType::ceiling: return L(pFxLR);
        case ModuleType::fourheads: return L(pFourHeads);
        case ModuleType::graincloud: return L(pGrainCloud);
        case ModuleType::risefall: return L(pRiseFall);
        case ModuleType::roamer: return L(pRoamer);
        case ModuleType::funnel: return L(pFunnel);
        case ModuleType::gaterule: return L(pGateRule);
        case ModuleType::fourhills: return L(pFourHills);
        case ModuleType::stagepath: return L(pStagePath);
        case ModuleType::gargle: return L(pGargle);
        case ModuleType::foldpair: return L(pFoldPair);
        case ModuleType::voiceprint: return L(pVoicePrint);
        case ModuleType::stairwell: return L(pStairwell);
        case ModuleType::frost: return L(pFrost);
        case ModuleType::bigair: return L(pBigAir);
        case ModuleType::howl: return L(pHowl);
        case ModuleType::chimebox: return L(pChimeBox);
        case ModuleType::pitchdust: return L(pPitchDust);
        case ModuleType::warmwash: return L(pWarmWash);
        case ModuleType::roundtape: return L(pRoundTape);
        case ModuleType::threemoons: return L(pThreeMoons);
        case ModuleType::binder: return L(pBinder);
        case ModuleType::cloudlab: return L(pCloudLab);
        case ModuleType::stumble: return L(pStumble);
        case ModuleType::sendsteps: return L(pSendSteps);
        case ModuleType::unknown: break;
    }
    return { nullptr, 0 };
}

const PortDef* portDef(ModuleType t, std::string_view id, PortDir dir) noexcept
{
    const PortList l = modulePorts(t);
    for (int i = 0; i < l.count; ++i)
        if (l.ports[i].dir == dir && id == l.ports[i].id) return &l.ports[i];
    return nullptr;
}

const char* moduleTypeName(ModuleType t) noexcept
{
    const auto i = (size_t) t;
    return i < sizeof(kNames) / sizeof(kNames[0]) ? kNames[i] : "unknown";
}

ModuleType moduleTypeFromName(std::string_view n) noexcept
{
    for (size_t i = 0; i < sizeof(kNames) / sizeof(kNames[0]); ++i)
        if (n == kNames[i]) return (ModuleType) i;
    return ModuleType::unknown;
}
} // namespace phase
