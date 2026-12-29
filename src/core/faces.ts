// The panels: where every control and jack of a module sits. A panel is a rack module PANEL_H tall on a grid of columns
// that knobs and jacks share, so a knob can stand over the CV jack that moves it (joined by a line). From the top: title and
// hatched rule, a display or an editor, rows of controls, then the jacks; outputs stand on a plate at the bottom.
//
// A face is written as rows of ids:
//   rows   'decay tune _ level'   one control per column, _ leaves a column empty, `id@1.5` picks a column,
//                                 `:300` starts the row at that height, `*id` is the module's main knob (large, lit), `+id` a big one, `|id` a slider, `-id` a switch drawn as a small lit button
//   at     'decay@58,202 *tune@124,219'  instead of rows: every control by the place of its centre
//   jacks  'trig vel | out@3'     inputs, then the outputs after the bar; `~knob:port` puts the port under that knob
import type { ModuleType } from './types';

export const PANEL_H = 504;
/** The width grid of the case: every panel is a whole number of these wide. */
export const HP = 20;
const EDGE = 40; // from the side of the panel to the first column, at least
const JACK_ROW = 59;
const LAST_JACKS = 440;

export type ControlKind = 'knob' | 'hero' | 'big' | 'slider' | 'dial' | 'wave' | 'lamp';
export interface PlacedControl { x: number; y: number; k: ControlKind; r?: number }
export interface Bank { ids: string[]; kind: 'slider' | 'button'; label: string; y: number; h: number }
export interface PanelFace {
  width: number;
  title: string;
  dark?: boolean; // light dials on black (the acid modules)
  controls: Record<string, PlacedControl>;
  jacks: Record<string, [x: number, y: number]>;
  plate: [x: number, y: number, w: number, h: number] | null;
  lines: [x: number, y0: number, y1: number, port: string][];
  rule: number; // the line between controls and jacks (0 = none)
  display: string; // text of the display: {param} shows that param's value ('' = no display)
  caption: string; // the same, small in the corner of a picture
  widget: { kind: string; x: number; y: number; w: number; h: number } | null;
  banks: { x: number; w: number; label: string; numbers: boolean; rows: Bank[] } | null;
}

interface Def {
  title?: string;
  n: number; // columns
  p?: number; // column pitch
  w?: number;
  d?: string;
  widget?: [kind: string, h: number, w?: number];
  rows?: string[];
  at?: string;
  from?: number; // where the rows of controls start
  jacks: string[];
}

const DRUM_SEQ_OUTS = '| bd@4 sd@5 cp@6 ch@7 oh@8 pc@9 acc@10';
const D: Partial<Record<ModuleType, Def>> = {
  // sequencers, clocks
  clock: { n: 4, d: '{_bpm} BPM', rows: ['*_bpm@0.3 run@2 _swing@3', 'rate@2 resetEvery@3'], jacks: ['| s16 s8 s4 bar', '| t16 t8 bar2 bar4', '| rst out'] },
  euclid: { n: 3, widget: ['euclid', 44], rows: ['steps pulses rotate', 'prob@0'], jacks: ['clk rst', '| hit inv acc'] },
  random: { n: 3, d: 'LEN {length}', rows: ['change range gatePct', 'length octave quant'], jacks: ['clk rst', '| cv gate smth'] },
  chanceseq: { title: 'maybe seq', n: 4, d: 'LOOP {loop} %  ·  {chanceScale}', rows: ['loop length tbias jitter', 'xspread xbias chanceScale'], jacks: ['clk | t1@1 t2@2 t3@3', 'rst | x1@1 x2@2 x3@3'] },
  randmem: { title: 'memory dice', n: 7, d: '{tmode}  ·  {rscale}', rows: ['rmrate tbias jitter tmode trange memory length', 'xspread xbias rsteps xrange rscale xmode gwidth'], jacks: ['tclk xclk rmratecv rmbiascv rmsprcv rmstpcv rmmemcv', '| t1 t2 t3 x1 x2 x3 ry', '| xm1@3 xm2@4 xm3@5'] },
  quantizer: { n: 2, p: 80, d: '{root}  {qscale}', widget: ['shape', 110], at: '*qscale@48,248 root@124,216 oct@124,282', jacks: ['qcv@0 note@0.5 trig@1', '| cv change'] },
  coin: { title: 'either or', n: 1, rows: ['prob'], jacks: ['trig', '| a', '| b'] },
  sequencer: { n: 5, widget: ['steps', 50], rows: ['length mode rhythm octave range', 'pulses density prob evolve gate'], jacks: ['clk rst | nout@2 cv@3 gate@4'] },
  drumseq: { title: 'drum seq', n: 11, widget: ['drumgrid', 172], rows: ['style density prob variation'], from: 272, jacks: [DRUM_SEQ_OUTS, 'clk rst | bdv@4 sdv@5 cpv@6 chv@7 ohv@8 pcv@9'] },
  chordarp: { title: 'chord arp', n: 10, widget: ['drumgrid', 172], rows: ['arpLen chordType every oct gate'], from: 272, jacks: ['| cv@6 gate@7 cgate@8 root@9', 'clk rst key | c1@6 c2@7 c3@8 c4@9'] },
  stepseq: { title: 'step seq', n: 9, widget: ['notes', 210], rows: ['length gatelen chance human sswing nudge push octave'], from: 310, jacks: ['clk rst | cv@5 gate@6 vel@7 acc@8'] },
  seq16: { title: 'seq 16', n: 8, widget: ['notes', 210], rows: ['length octave'], from: 310, jacks: ['clk rst | cv@6 gate@7'] },
  multiseq: { title: 'quad seq', n: 11, widget: ['multiseq', 232, 410], rows: ['mscale@7 mroot@8 a_mode@9 a_src@10', 'a_type@7 a_div@8 a_len@9 a_oct@10', 'a_gatelen@7 a_chance@8 a_swing@9 a_human@10', 'a_evolve@7 a_seed@8 a_ahead@9'], jacks: ['| macv@4.4 magate@5.2 mbcv@6 mbgate@6.8 mccv@7.6 mcgate@8.4 mdcv@9.2 mdgate@10', 'clk rst trans chord | mavel@4.4 maacc@5.2 mbvel@6 mbacc@6.8 mcvel@7.6 mcacc@8.4 mdvel@9.2 mdacc@10'] },
  sliderseq: { title: 'fader seq', n: 4, p: 72, rows: ['range length order octave'], from: 306, jacks: ['clk rst | cv@2 gate@3'] },
  metroseq: { title: 'stage seq', n: 5, rows: ['stages gatelen octave'], from: 318, jacks: ['clk rst | cv@2 gate@3 stage@4'] },
  harmony: { n: 9, d: '{hkey} {hscale}  ·  {hbars} BAR/CHORD  ·  {hcolor}', rows: ['hkey@5 hscale@6 hbars@7 hlen@8', 'hpush@5 hcolor@6 hbassin@7 hlead@8'], jacks: ['| hout1@5 hout2@6 hout3@7 hout4@8', 'hin1 hin2 hin3 hin4 | hroot@5 h3rd@6 h5th@7 h7th@8', 'clk rst | hbass@5 hchg@6'] },
  // sound sources
  vco: { n: 6, p: 48, rows: ['*coarse@0.4 fine@2.5 glide@3.75 age@5', 'wave +pw@1.25 linfm@2.5 +fm@3.75 level@5'], jacks: ['note ~pw:pwm sync@2.5 ~fm:pitch', '| subout sin tri saw sqr out'] },
  osc: { title: 'oscillator', n: 2, p: 80, d: '{wave}  {freq}', rows: ['*freq@0.5', 'fine level', 'wave@0.5'], jacks: ['pitch | out@1'] },
  noise: { n: 3, d: '{colour}', widget: ['shape', 86], at: '*tone@56,210 colour@126,227 level@174,227', jacks: ['in trig cut', '| white pink red', '| sh@1 out@2'] },
  drone: { n: 3, d: '{interval}  ·  {wave}', widget: ['shape', 90], at: '*cutoff@62,229 interval@150,196 octave@150,266 wave@40,344 detune@100,344 level@160,344', jacks: ['cut | out@2'] },
  bass: { n: 5, widget: ['steps', 50], rows: ['style wave octave sub level', 'cutoff res envAmt decay glide', 'density prob variation drive'], jacks: ['clk note cut | nout@3 out@4'] },
  lead: { title: 'lead', n: 6, widget: ['steps', 50], rows: ['mode arpDir wave wave2 detune octave', 'density prob variation attack decay sustain', 'release cutoff res envAmt modRate modDepth', 'modDest fmAmt fmRatio level@5'], jacks: ['clk note cut pitch | nout@4 out@5'] },
  pad: { n: 5, widget: ['chords', 30], rows: ['movement voicing wave octave detune', 'attack release cutoff res chorus', 'space level'], jacks: ['clk note cut | out@4'] },
  resonator: { n: 4, widget: ['shape', 100], at: '*freq@70,239 decay@160,206 structure@220,206 bright@160,280 level@220,280', jacks: ['trig note', 'in | out@3'] },
  fracture: { title: 'shards', n: 4, d: '{surface}', rows: ['freq fspread decay fpunch', 'inf surface _ tail', 'reverb level _ density'], jacks: ['trig acc ~decay:fdeccv ~density:denscv', '| out@1 l@2 r@3'] },
  swarm: { n: 5, d: '7 VOICES  ·  DETUNE {detune}', rows: ['coarse fine crowd sub level', 'detune blendw spread age'], jacks: ['~detune:detcv note', '| out@2 l@3 r@4'] },
  waveshelf: { title: 'wave shelf', n: 4, d: 'SHELF {shelf}  ·  WAVE {wavepos}', rows: ['coarse fine shelf wavepos', 'crush sub age level', 'waveamt shelfamt fm'], jacks: ['~waveamt:wavecv ~shelfamt:shelfcv ~fm:fmcv', 'note | out@2 subout@3'] },
  choir: { title: 'slow choir', n: 4, d: 'CHORD {chord}', rows: ['tune octshift blendw pwmove', 'detune drift spread sub', 'bright chord age level'], jacks: ['note note2 note3 note4', 'brightcv | out@1 l@2 r@3'] },
  weather: { n: 4, d: '{weather}', rows: ['weather *density@1.5 level@3', 'tone body drift spread'], jacks: ['~tone:tonecv denscv trig', '| out@1 l@2 r@3'] },
  gargle: { n: 4, d: 'WOB {wobrate}  ·  {wobshape}', rows: ['coarse ratio fmamt rough', 'sub dark drive', 'wobrate wobshape wob vowel'], jacks: ['~wob:wobcv ~vowel:vowelcv', 'note gate | out@3'] },
  foldpair: { title: 'fold pair', n: 4, d: 'B {ratiob}  ·  FOLD {foldamt}', rows: ['coarse ratiob shapeb sync', 'age@0 fmamt@2 foldamt@3'], jacks: ['note note2 ~fmamt:fmcv ~foldamt:foldcv', '| out@1 aout@2 bout@3'] },
  // drums
  drums: {
    title: 'drum machine', n: 13, widget: ['drumgrid', 178, 590],
    rows: ['style@10 density@11 prob@12', 'variation@10 level@11', ':296 kickLevel@0 kickTune@1 kickDecay@2 kickDrive@3 snareLevel@4 snareTone@5 clapLevel@6 hatLevel@7 hatDecay@8 hatTone@9 ohhLevel@10 percLevel@11 percTune@12'],
    jacks: ['clk trig | out@12'],
  },
  kick: { n: 4, widget: ['shape', 80], at: '*decay@58,202 tune@124,219 sweep@172,219 ptime@220,219 click@40,295 ktone@100,295 drive@160,295 level@220,295', jacks: ['trig acc velin voct', '| out@3'] },
  deepkick: { title: 'deep kick', n: 2, p: 80, widget: ['shape', 50], at: '+decay@80,162 tune@30,232 sweep@80,232 pdecay@130,232 click@30,296 drive@80,296 level@130,296', jacks: ['trig acc@0.5 voct@1', '| out@1'] },
  hardkick: { title: 'hard kick', n: 4, widget: ['shape', 64], at: '*decay@70,195 pitch@160,166 punch@220,166 ptime@160,230 dist@220,230 tailAt@40,295 tailTone@100,295 clip@160,295 level@220,295', jacks: ['trig acc velin voct', '| out@3'] },
  snare: { n: 2, p: 80, widget: ['shape', 130], at: '*tone@48,296 +level@122,305', jacks: ['trig | out@1'] },
  asnare: { title: 'analog snare', n: 2, p: 80, widget: ['shape', 56], at: '*decay@48,187 tune@124,158 snappy@124,222 tone@30,294 drop@80,294 level@130,294', jacks: ['trig acc@0.5 velin@1', 'voct | out@1'] },
  clap: { n: 1, widget: ['shape', 110], at: '+level@40,242', jacks: ['trig', '| out'] },
  aclap: { title: 'analog clap', n: 2, p: 80, widget: ['shape', 56], at: '*decay@48,187 tone@124,158 spread@124,222 body@48,294 level@124,294', jacks: ['trig velin', '| out@1'] },
  hat: { title: 'hats', n: 2, p: 80, widget: ['shape', 56], at: '*decay@48,187 mode@124,158 tone@124,222 tune@30,294 noise@80,294 level@130,294', jacks: ['trig velin', '| out@1'] },
  perc: { n: 2, p: 80, widget: ['shape', 130], at: '*tune@48,296 +level@122,305', jacks: ['trig | out@1'] },
  metal: { n: 3, p: 70, d: '{metalMode}', widget: ['shape', 80], at: '*decay@58,202 metalMode@126,219 tone@180,219 tune@40,295 grit@110,295 level@180,295', jacks: ['trig velin voct', 'choke | out@2'] },
  fmdrum: { title: 'fm drum', n: 2, p: 80, widget: ['shape', 50], at: '+pitch@80,162 decay@30,232 fm@80,232 modRatio@130,232 snap@30,296 drive@80,296 level@130,296', jacks: ['trig velin@0.5 voct@1', 'fmcv | out@1'] },
  perc4: { title: 'perc quad', n: 5, rows: ['noise tune decay fm fdbk', 'pspread bend vari level'], jacks: ['trig1 trig2 trig3 trig4', 'velcv voct deccv fmcv', '| o1 o2 o3 o4 out'] },
  twindrum: { title: 'duo drum', n: 5, d: '{modea}  /  {modeb}', rows: ['modea a1 a2 a3 a4', 'modeb b1 b2 b3 b4'], jacks: ['triga cva | moda@3 out@4', 'trigb cvb | modb@3 outb@4'] },
  // envelopes, modulation, level
  lfo: { n: 2, p: 80, d: '{rate}', widget: ['shape', 66], at: '*rate@48,199 shape@124,170 depth@124,234', jacks: ['rst ratein', '| out@0 sin@0.5 tri@1', '| saw@0.5 sqr@1'] },
  adsr: { n: 4, p: 48, widget: ['shape', 46], at: '|attack@48,197 |decay@96,197 |sustain@144,197 |release@192,197 long@144,295 depth@192,295', jacks: ['~attack:acv ~decay:dcv gate@3', '| out@3'] },
  risefall: { title: 'rise fall', n: 2, p: 80, widget: ['shape', 60], at: 'rise@36,162 depth@36,226 *fall@112,191 slope@36,298 cycle@112,298', jacks: ['trig slew', '| eoc@0 out@1'] },
  robottalk: { title: 'robot talk', n: 5, p: 62, d: '{word1}  {word2}  {word3}  {word4}', rows: ['word1 word2 word3 word4 worder', 'tspeed *head@2 lilt@4', 'vtune hoarse mellow sing level'], jacks: ['note say wordcv headcv', '| done@3 out@4'] },
  oneknob: { title: 'one knob', n: 4, p: 46, rows: ['*turn@1.5', 'amta amtb amtc amtd', 'lag@1.5'], jacks: ['turncv@1.5', '| out b c d'] },
  roamer: { n: 2, p: 80, rows: ['roam slow', 'depth steps'], jacks: ['roamcv', '| chaos wowout', '| out@0 b@0.5 c@1'] },
  funnel: { n: 3, d: '{pick}', widget: ['shape', 130], at: '*pick@66,262 gap@146,234 glide@146,296', jacks: ['note note2 note3', '| out nout hit'] },
  gaterule: { title: 'gate rule', n: 3, d: '{rule}', widget: ['shape', 130], at: '*rule@66,262 hold@146,234 depth@146,296', jacks: ['ga gb', '| out yes no'] },
  fourhills: { title: 'four hills', n: 4, d: '{run}  ·  {family}', rows: ['run family hrate depth', 'lean bend soft apart'], jacks: ['~lean:leancv ~bend:bendcv ~soft:softcv ~apart:apartcv', 'trig voct', '| out b c d'] },
  stagepath: { title: 'stage path', n: 5, d: '{count} STAGES  ·  LOOP {loopat}', rows: ['kind1 kind2 kind3 kind4 count', 'curve1 curve2 curve3 curve4 loopat', 'amt1 amt2 amt3 amt4 depth'], jacks: ['~amt1:amt1cv ~amt2:amt2cv ~amt3:amt3cv ~amt4:amt4cv trig@4', '| out@1 place@2 stageout@3 eoc@4'] },
  vca: { n: 1, widget: ['shape', 40], at: '+level@40,150 -exp@40,205', jacks: ['in', 'amp', 'amp2', '| out'] },
  mix8: { title: 'mix 8', n: 9, p: 44, rows: ['pan1 pan2 pan3 pan4 pan5 pan6 pan7 pan8', '|level1 |level2 |level3 |level4 |level5 |level6 |level7 |level8 |master'], jacks: ['in1 in2 in3 in4 in5 in6 in7 in8 | out@8'] },
  mix16: { title: 'mix 16', n: 17, p: 44, rows: ['pan1 pan2 pan3 pan4 pan5 pan6 pan7 pan8 pan9 pan10 pan11 pan12 pan13 pan14 pan15 pan16', '|level1 |level2 |level3 |level4 |level5 |level6 |level7 |level8 |level9 |level10 |level11 |level12 |level13 |level14 |level15 |level16 |master'], jacks: ['in1 in2 in3 in4 in5 in6 in7 in8 in9 in10 in11 in12 in13 in14 in15 in16 | out@16'] },
  stereomix: { title: 'stereo mix', n: 5, p: 50, rows: ['pan1 pan2 pan3 pan4', '|level1 |level2 |level3 |level4 |master'], jacks: ['in1l in2l in3l in4l', 'in1r in2r in3r in4r | out@4'] },
  mixer: { n: 7, p: 50, rows: ['|level1 |level2 |level3 |level4 |level5 |level6 |master', '_ _ _ _ _ _ part'], jacks: ['in1 in2 in3 in4 in5 in6 | out@6'] },
  // filters, shapers
  lowpass: { title: 'low-pass', n: 3, p: 70, widget: ['curve', 50], rows: ['*cutoff@1', 'res@0 cvamt@2'], jacks: ['~cvamt:cut', 'in cv2 cv3', '| out bp hp'] },
  highpass: { title: 'high-pass', n: 3, p: 70, widget: ['curve', 50], rows: ['*cutoff@1', 'res@0 cvamt@2'], jacks: ['~cvamt:cut', 'in cv2 cv3', '| out@2'] },
  rawvcf: { title: 'dirty filter', n: 3, p: 70, rows: ['mode *freq@1 analog', 'res drive cvamt'], jacks: ['in ~cvamt:cut', '| out@2'] },
  lpg: { n: 2, p: 80, widget: ['shape', 84], at: '*resp@80,204 offset@30,294 mode@80,294 analog@130,294', jacks: ['in trig@0.5 lpgcv@1', '| out@1'] },
  fold: { title: 'wave fold', n: 2, p: 80, rows: ['*drive@0.5', 'symm mix', 'analog'], jacks: ['in foldcv@1', '| out@1'] },
  multifold: { title: 'twin fold', n: 2, p: 80, rows: ['folda foldb', 'symm cvamt', 'analog'], jacks: ['in in2@0.5 ~cvamt:mfcv', '| out outb@0.5 outc@1'] },
  carve: { title: 'strike filter', n: 5, widget: ['carve', 44], rows: ['thresh attack hold envAmt vca', 'gate filter res leveldb', '_ decay cutoff drive'], jacks: ['trig ~decay:deccv ~cutoff:cutin ~drive:drivecv', 'in | env@1 out@2 l@3 r@4'] },
  dualfilter: { title: 'dual filter', n: 6, widget: ['dualfilter', 60], rows: ['freq1 res1 par link freq2 res2', 'shape1 pole1 rate wave shape2 pole2', 'drive analog mod sync mix'], jacks: ['in cut ~mod:modcv | lfo@4 out@5'] },
  morphfilter: { title: 'peak filter', n: 3, p: 80, d: '{frame}  ·  MORPH {morph} %', rows: ['frame emph drive', 'mix morph mfreq'], jacks: ['in ~morph:morphcv ~mfreq:freqcv', '| out@2'] },
  morphxy: { title: 'xy filter', n: 5, d: '{set}  ·  X {x}  Y {y}', rows: ['set emph x y drive', 'spread mix xamt yamt xyfreq'], jacks: ['in inr ~xamt:xcv ~yamt:ycv ~xyfreq:freqcv', '| out@2 l@3 r@4'] },
  sieve: { title: 'notch bank', n: 5, d: '{mode} x{count}  ·  {freq}', rows: ['mode count swidth depth fdbk', 'rate ssweep spread mix', '_ _ freq spacing smorph'], jacks: ['in inr ~freq:freqcv ~spacing:spacecv ~smorph:morphcv', '| out@2 l@3 r@4'] },
  xmod: { title: 'cross mod', n: 5, d: 'ALGO {algo}', widget: ['shape', 100], at: '*algo@58,238 +timbre@150,247 lvl1@222,206 lvl2@280,206 osc@222,280 freq@280,280', jacks: ['in mod algocv timbcv voct', 'lvl1cv lvl2cv | out@3 aux@4'] },
  // effects, dynamics
  ringmod: { title: 'ring', n: 1, rows: ['freq', 'mix'], jacks: ['in', 'y', '| out', '| rect'] },
  bitcrusher: { title: 'bitcrusher', n: 2, p: 80, d: '{bits} BIT', rows: ['bits ratehz', 'cdrive mix', 'rate cvamt'], jacks: ['in ~cvamt:ratecv', 'bitscv | out@1'] },
  distortion: { n: 5, d: '{mode}', rows: ['mode drive dshape bias split', 'upper lower tone rez agc', 'bits srate drop mix level'], jacks: ['in drivecv | out@4'] },
  reverb: { n: 2, p: 80, widget: ['shape', 74], at: '*size@80,195 predelay@30,290 damp@80,290 mix@130,290', jacks: ['in', '| out l@0.5 r@1'] },
  delay: { n: 4, d: '{time}  ·  {_bpm} BPM', widget: ['shape', 100], at: '*feedback@62,239 time@130,206 tone@178,206 mix@226,206 tapedrive@130,280 wow@178,280 pingpong@226,280', jacks: ['in timecv', '| out@1 l@2 r@3'] },
  chorus: { n: 2, p: 80, widget: ['shape', 110], at: '*depth@48,248 rate@124,216 mix@124,282', jacks: ['in', '| out l@0.5 r@1'] },
  flanger: { n: 2, p: 80, widget: ['shape', 84], at: '*depth@80,204 rate@30,294 feedback@80,294 mix@130,294', jacks: ['in', '| out l@0.5 r@1'] },
  tremolo: { n: 2, p: 80, widget: ['shape', 100], at: '*depth@48,236 +rate@122,245', jacks: ['in', '| out l@0.5 r@1'] },
  width: { n: 3, d: '{width} %  ·  <{bassHz} MONO', rows: ['*width@1', 'haas@0 bassHz@2'], jacks: ['in', '| out l r'] },
  eq: { n: 4, widget: ['eq', 72], rows: ['low@0.5 mid@1.5 high@2.5', 'lowfreq@0.5 freq@1.5 highfreq@2.5', 'lowcut@0.5 q@1.5 highcut@2.5'], jacks: ['in | out@1 l@2 r@3'] },
  compressor: { n: 5, widget: ['reduction', 100], at: '*threshold@70,239 ratio@160,206 knee@220,206 makeup@280,206 attack@160,280 release@220,280 cmix@280,280', jacks: ['in sc', '| gr@1 out@2 l@3 r@4'] },
  duck: { n: 4, d: '{every}  ·  -{depth} %', widget: ['shape', 100], at: '*depth@70,239 release@160,206 shape@220,206 every@160,280 thresh@220,280', jacks: ['in sc trig', '| env out l r'] },
  transient: { n: 2, p: 80, rows: ['+attack +sustain', 'speed outdb'], jacks: ['in', '| out l@0.5 r@1'] },
  hertz: { title: 'hertz shift', n: 5, d: 'SHIFT {shift}', rows: ['ingain *shift@2 feedback@4', 'dry up down lin@4'], jacks: ['in octcv shiftcv', '| out upout downout sinout cosout'] },
  ceiling: { n: 2, p: 80, rows: ['*drivedb@0.5', 'knee ceil', 'mix analog'], jacks: ['in', '| out l@0.5 r@1'] },
  fourheads: { title: 'four heads', n: 5, d: 'SPEED {speed}  ·  FDBK {feedback}', rows: ['echo speed feedback tone wow', 'head1 head2 head3 head4 rec', 'sync long swell'], jacks: ['in throw speedcv fbcv', '| wet@1 out@2 l@3 r@4'] },
  graincloud: { title: 'grain cloud', n: 4, d: '{size}  ·  PITCH {gpitch}', rows: ['size grate texture spread', 'gpitch freeze mix position'], jacks: ['in trig voct ~position:poscv', 'frz | out@1 l@2 r@3'] },
  voiceprint: { title: 'voice print', n: 3, widget: ['shape', 100], at: '*formant@62,238 narrow@150,204 fallms@150,272 hiss@40,346 dry@100,346 level@160,346', jacks: ['in voice | out@2'] },
  stairwell: { n: 4, d: 'STEPS {stepa} / {stepb}', rows: ['sync cross window tone', 'stepb fine spread', 'time stepa fbk mix'], jacks: ['~time:timecv ~stepa:stepcv ~fbk:fbcv', 'in | out@1 l@2 r@3'] },
  frost: { n: 3, d: '{way}', rows: ['way amount mix'], jacks: ['~amount:amtcv', 'in frz | out@2'] },
  bigair: { title: 'big air', n: 4, d: '{space}  ·  {decay}', rows: ['space decay size pre', 'tone sway glow mix'], jacks: ['in frz', '| out@1 l@2 r@3'] },
  howl: { n: 4, rows: ['tune detune fmamt ring', 'ratio thru drive dive', 'cutoff res fenv decay'], jacks: ['~cutoff:cutcv note@1 gate@2 acc@3', '| out@3'] },
  chimebox: { title: 'chime box', n: 5, d: '{model}', rows: ['model poly coarse fx', 'struct bright damp pos fmamt'], jacks: ['~struct:structcv ~bright:brightcv ~damp:dampcv ~pos:poscv ~fmamt:fmcv', 'in strum note | out@3 aux@4'] },
  pitchdust: { title: 'pitch dust', n: 3, d: 'PITCH {gpitch}', rows: ['gpitch fbk mix', 'size chaos'], jacks: ['~size:sizecv ~chaos:chaoscv', 'in voct | out@2'] },
  warmwash: { title: 'warm wash', n: 4, d: '{mode}', widget: ['shape', 140], at: '*depth@62,290 mode@130,252 rate@178,252 mix@226,252 fbk@130,328 tube@178,328 neg@226,328', jacks: ['in | out@1 l@2 r@3'] },
  roundtape: { title: 'round tape', n: 4, d: '{size}  ·  SPEED {speed}', rows: ['keep drift spread mix', 'size speed rec'], jacks: ['~size:sizecv ~speed:speedcv poscv@2 recg@3', 'in | out@1 l@2 r@3'] },
  threemoons: { title: 'three moons', n: 4, rows: ['depth seat', 'speed chaos'], jacks: ['~speed:speedcv rst@1', '| out y1 x2 y2', '| near hit cross'] },
  binder: { n: 2, p: 80, rows: ['*amount@0.5', 'limit@0.5'], jacks: ['in', '| out l@0.5 r@1'] },
  cloudlab: { title: 'cloud lab', n: 7, d: '{mode}', rows: ['mode gpitch fbk spread verb lofi freeze', 'position size density texture mix'], jacks: ['~position:poscv ~size:sizecv ~density:denscv ~texture:texcv ~mix:mixcv', 'in trig frz voct | out@4 l@5 r@6'] },
  stumble: { n: 3, d: 'SLICE {slice}', widget: ['shape', 110], at: '*repeat@62,246 slice@150,212 reverse@150,280 speed@62,348 mix@150,348', jacks: ['in clk | out@2'] },
  sendsteps: { title: 'send steps', n: 8, p: 48, rows: ['s1 s2 s3 s4 s5 s6 s7 s8', 's9 s10 s11 s12 s13 s14 s15 s16', 'length@0.5 hold@2.5 smooth@4.5 dry@6.5'], jacks: ['in clk rst | out@3 fx1@4 fx2@5 fx3@6 fx4@7'] },
  // ends of a rack
  output: { title: 'out', n: 1, widget: ['levels', 130], jacks: ['in'] },
  masterin: { title: 'in', n: 1, widget: ['levels', 130], jacks: ['| out'] },
  masterout: { title: 'out', n: 1, widget: ['levels', 130], jacks: ['in'] },
};

const BANKS: Partial<Record<ModuleType, (width: number) => PanelFace['banks']>> = {
  sliderseq: (w) => ({ x: 16, w: w - 32, label: 'NOTE', numbers: true, rows: [{ ids: seq('s'), kind: 'slider', label: '', y: 112, h: 118 }, { ids: seq('g'), kind: 'button', label: '', y: 246, h: 20 }] }),
  metroseq: (w) => ({
    x: 50, w: w - 66, label: '', numbers: true,
    rows: [
      { ids: seq('p'), kind: 'slider', label: 'NOTE', y: 108, h: 62 }, { ids: seq('pl'), kind: 'slider', label: 'PULSE', y: 176, h: 38 }, { ids: seq('md'), kind: 'slider', label: 'MODE', y: 220, h: 38 },
      { ids: seq('sl'), kind: 'button', label: 'SLIDE', y: 264, h: 15 }, { ids: seq('sk'), kind: 'button', label: 'SKIP', y: 284, h: 15 },
    ],
  }),
  harmony: () => ({ x: 16, w: 290, label: 'CHORD', numbers: true, rows: [{ ids: seq('hd'), kind: 'slider', label: '', y: 154, h: 116 }] }),
};
function seq(prefix: string): string[] {
  return [1, 2, 3, 4, 5, 6, 7, 8].map((i) => `${prefix}${i}`);
}

function solve(type: ModuleType, def: Def): PanelFace {
  const pitch = def.p ?? 60;
  const width = Math.ceil((def.w ?? EDGE * 2 + (def.n - 1) * pitch) / HP) * HP;
  const edge = (width - (def.n - 1) * pitch) / 2;
  const colX = (c: number) => Math.round(edge + c * pitch);
  const read = (row: string) => {
    let col = 0;
    return row.trim().split(/\s+/).filter(Boolean).flatMap((tok) => {
      const [name, at] = tok.split('@');
      if (at !== undefined) col = Number(at);
      const out = { name, col };
      col = Math.floor(col) + 1;
      return name === '_' ? [] : [out];
    });
  };

  // jacks from the bottom up
  const jacks: PanelFace['jacks'] = {};
  const under: { knob: string; port: string; y: number }[] = [];
  const outs: [number, number][] = [];
  const top = LAST_JACKS - (def.jacks.length - 1) * JACK_ROW;
  def.jacks.forEach((row, i) => {
    const y = top + i * JACK_ROW;
    const [ins, plate = ''] = row.split('|');
    for (const { name, col } of read(ins)) {
      const link = /^~(\w+):(\w+)$/.exec(name);
      if (link) under.push({ knob: link[1], port: link[2], y });
      else jacks[name] = [colX(col), y];
    }
    for (const { name, col } of read(plate)) {
      jacks[name] = [colX(col), y];
      outs.push(jacks[name]);
    }
  });
  const rule = top - 44;

  // controls between the display (or the editor) and the rule
  const controls: PanelFace['controls'] = {};
  const fixed = (def.rows ?? []).map((row) => /^:(\d+) /.exec(row)?.[1]);
  const rows = (def.rows ?? []).map((row) => read(row.replace(/^:\d+ /, '')));
  const lead = { '*': 'hero', '+': 'big', '|': 'slider', '-': 'lamp' } as const;
  const kindOf = (name: string): ControlKind => lead[name[0] as '*'] ?? 'knob';
  const tall = (r: { name: string }[]) => Math.max(...r.map((c) => (kindOf(c.name) === 'hero' ? 104 : kindOf(c.name) === 'slider' ? 168 : kindOf(c.name) === 'big' ? 84 : 72)));
  const start = def.from ?? (def.widget && (def.widget[2] ?? width) >= width - 60 ? 74 + def.widget[1] + 10 : def.d ? 112 : 82);
  const wanted = rows.reduce((n, r, i) => n + (fixed[i] ? 0 : tall(r)), 0);
  const squeeze = Math.min(1.25, (rule - 6 - start) / Math.max(1, wanted)); // (with room to spare the rows stand a little wider apart)
  let y = start;
  for (const [i, r] of rows.entries()) {
    if (fixed[i]) y = Number(fixed[i]);
    const h = tall(r) * squeeze;
    const middle = y + Math.max(0, h - tall(r)) / 2 + (kindOf(r.find((c) => kindOf(c.name) !== 'knob')?.name ?? '') === 'hero' ? 42 : tall(r) === 168 ? 78 : tall(r) === 84 ? 34 : 27) * Math.min(1, squeeze + 0.05);
    for (const { name, col } of r) {
      const k = kindOf(name);
      controls[k === 'knob' ? name : name.slice(1)] = { x: colX(col), y: Math.round(middle), k };
    }
    y += h;
  }
  for (const tok of (def.at ?? '').split(' ').filter(Boolean)) {
    const [name, place] = tok.split('@');
    const [x, cy] = place.split(',').map(Number);
    const k = kindOf(name);
    controls[k === 'knob' ? name : name.slice(1)] = { x, y: cy, k };
  }
  const drawn = def.widget?.[0] === 'shape';
  const lines: PanelFace['lines'] = [];
  for (const { knob, port, y: jy } of under) {
    const c = controls[knob];
    jacks[port] = [c.x, jy];
    lines.push([c.x, c.y + (c.k === 'hero' ? 58 : c.k === 'big' ? 48 : c.k === 'slider' ? 66 : 40), jy - 12, port]);
  }
  const plate: PanelFace['plate'] = outs.length
    ? (() => {
        const xs = outs.map((o) => o[0]);
        const ys = outs.map((o) => o[1]);
        const half = Math.min(27, pitch * 0.45);
        const x0 = Math.min(...xs) - half;
        const y0 = Math.min(...ys) - 36;
        return [x0, y0, Math.max(...xs) + half - x0, Math.max(...ys) + 19 - y0];
      })()
    : null;
  return {
    width, title: def.title ?? type, controls, jacks, plate, lines, rule: rows.length || def.widget ? rule : 0, display: drawn ? '' : def.d ?? '', caption: drawn ? def.d ?? '' : '',
    widget: def.widget ? { kind: def.widget[0], x: 16, y: 74, w: (def.widget[2] ?? width) - 32, h: def.widget[1] } : null,
    banks: BANKS[type]?.(width) ?? null,
  };
}

const dial = (x: number, y: number, r: number): PlacedControl => ({ x, y, r, k: 'dial' });
/** Panels drawn by hand (artwork in native/app/AcidFace.qml). */
const moved = (f: PanelFace, dx: number): PanelFace => ({
  ...f,
  controls: Object.fromEntries(Object.entries(f.controls).map(([id, c]) => [id, { ...c, x: c.x + dx }])),
  jacks: Object.fromEntries(Object.entries(f.jacks).map(([id, [x, y]]) => [id, [x + dx, y] as [number, number]])),
  widget: f.widget && { ...f.widget, x: f.widget.x + dx },
});
const OWN: Partial<Record<ModuleType, PanelFace>> = {
  acid: moved({
    width: 560, title: 'acid synth', dark: true, plate: null, lines: [], rule: 0, display: '', caption: '', widget: null, banks: null,
    controls: {
      cutoff: dial(276, 142, 52), envAmt: dial(98, 116, 33), res: dial(454, 116, 33),
      decay: dial(98, 214, 25), tune: dial(177, 214, 25), drive: dial(375, 214, 25), accent: dial(454, 214, 25),
      softatk: dial(59, 314, 16), vcadec: dial(131, 314, 16), accdec: dial(203, 314, 16), fsweep: dial(59, 382, 16), muffler: dial(131, 382, 16), accsweep: dial(203, 382, 16),
      glide: dial(349, 314, 16), filterfm: dial(421, 314, 16), tracking: dial(493, 314, 16), wave: { x: 349, y: 382, r: 16, k: 'wave' }, sub: dial(421, 382, 16), level: dial(493, 382, 16),
    },
    jacks: { cv: [59, 446], gate: [131, 446], acc: [203, 446], cut: [276, 446], slide: [349, 446], out: [493, 446] },
  }, 4),
  acidseq: moved({
    width: 640, title: 'acid seq', dark: true, plate: null, lines: [], rule: 0, display: '', caption: '', banks: null,
    widget: { kind: 'notes', x: 22, y: 146, w: 592, h: 236 },
    controls: { length: dial(330, 92, 23), transpose: dial(420, 92, 23), octave: dial(510, 92, 23) },
    jacks: { clk: [52, 446], rst: [104, 446], key: [156, 446], cv: [452, 446], gate: [498, 446], acc: [544, 446], slide: [590, 446] },
  }, 2),
};

const solved = new Map<ModuleType, PanelFace>();
export function faceOf(type: ModuleType): PanelFace {
  let f = solved.get(type);
  if (!f) {
    const def = D[type];
    f = OWN[type] ?? (def ? solve(type, def) : undefined);
    if (!f) throw new Error(`no panel for ${type}`);
    solved.set(type, f);
  }
  return f;
}
