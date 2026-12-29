// Spelling to speech sounds, for the words typed into Robot Talk. English has no strict rules, so common words that break them are listed;
// the rest goes letter by letter, each group of letters with what may stand before and after it. The sounds are those of
// native/core/src/modules/PlugSpeech.cpp; ' marks the vowel that a held word stays on.

/** The most the engine keeps: words, and sounds in a word. */
export const SPEECH_LIMITS = { words: 16, sounds: 16, text: 80 };

const EY = 'eh iy', AY = 'aa iy', OW = 'oh ow', AW = 'aa uw', OY = 'ao iy';

/** Words that are not said as they are written (and those of the module's own list, tuned by ear). */
const SAID: Record<string, string> = {
  one: 'w ah n', two: 't uw', three: 'th r iy', four: 'f ao rr', five: `f ${AY} v`, six: 's ih k s', seven: 's eh v ax n', eight: `${EY} t`, nine: `n ${AY} n`, ten: 't eh n',
  zero: `z ih r ${OW}`, the: 'dh ax', a: 'ax', i: AY, you: 'y uw', your: 'y ao rr', are: 'aa rr', we: 'w iy', me: 'm iy', he: 'hh iy', she: 'sh iy', be: 'b iy', my: `m ${AY}`, by: `b ${AY}`, to: 't uw', too: 't uw', do: 'd uw',
  of: 'ax v', off: 'ao f', and: 'ae n d', is: 'ih z', was: 'w aa z', his: 'hh ih z', has: 'hh ae z', as: 'ae z', have: 'hh ae v', give: 'g ih v', live: 'l ih v', love: 'l ah v', come: 'k ah m', some: 's ah m', done: 'd ah n', none: 'n ah n',
  who: 'hh uw', what: 'w ah t', where: 'w eh rr', there: 'dh eh rr', their: 'dh eh rr', they: `dh ${EY}`, this: 'dh ih s', that: 'dh ae t', these: 'dh iy z', those: `dh ${OW} z`, then: 'dh eh n', them: 'dh eh m', than: 'dh ae n', with: 'w ih dh',
  were: 'w er', here: 'hh iy rr', from: 'f r ah m', said: 's eh d', says: 's eh z', any: 'eh n iy', many: 'm eh n iy', only: `${OW} n l iy`, once: 'w ah n s', does: 'd ah z', gone: 'g ao n', again: 'ax g eh n',
  could: 'k uh d', would: 'w uh d', should: 'sh uh d', put: 'p uh t', full: 'f uh l', pull: 'p uh l', push: 'p uh sh', woman: 'w uh m ax n', women: 'w ih m ax n', water: 'w ao t er', want: 'w aa n t', world: 'w er l d', word: 'w er d', words: 'w er d z', work: 'w er k',
  people: 'p iy p ax l', heart: 'hh aa rr t', head: 'hh eh d', dead: 'd eh d', bread: 'b r eh d', ready: 'r eh d iy', heavy: 'hh eh v iy', heaven: 'hh eh v ax n', great: `g r ${EY} t`, break: `b r ${EY} k`, door: 'd ao rr', floor: 'f l ao rr', blood: 'b l ah d', flood: 'f l ah d',
  move: 'm uw v', prove: 'p r uw v', lose: 'l uw z', shoe: 'sh uw', through: 'th r uw', enough: 'ih n ah f', though: `dh ${OW}`, eye: AY, eyes: `${AY} z`, hour: 'aa uw er', our: 'aa uw er', island: `${AY} l ax n d`, friend: 'f r eh n d', school: 's k uw l', idea: `${AY} d iy ax`,
  hello: `hh ax l ${OW}`, robot: `r ${OW} b aa t`, robots: `r ${OW} b aa t s`, machine: 'm ax sh iy n', machines: 'm ax sh iy n z', human: 'hh y uw m ax n', computer: 'k ax m p y uw t er', music: 'm y uw z ih k', dance: 'd ae n s', rhythm: 'r ih dh ax m', sound: `s ${AW} n d`, body: 'b aa d iy',
  electric: 'ih l eh k t r ih k', electronic: 'ih l eh k t r aa n ih k', energy: 'eh n er jh iy', system: 's ih s t ax m', future: 'f y uw ch er', techno: `t eh k n ${OW}`, disco: `d ih s k ${OW}`, radio: `r ${EY} d iy ${OW}`, video: `v ih d iy ${OW}`, piano: `p iy ae n ${OW}`, studio: `s t uw d iy ${OW}`, tokyo: `t ${OW} k iy ${OW}`, berlin: 'b er l ih n',
  phase: `f ${EY} z`, bass: `b ${EY} s`, synth: 's ih n th', acid: 'ae s ih d', digital: 'd ih jh ih t ax l', analog: 'ae n ax l ao g', signal: 's ih g n ax l', control: `k ax n t r ${OW} l`, planet: 'p l ae n ax t', silence: `s ${AY} l ax n s`, science: `s ${AY} ax n s`, engine: 'eh n jh ih n', universe: 'y uw n ih v er s',
  party: 'p aa rr t iy', tonight: `t ax n ${AY} t`, today: `t ax d ${EY}`, tomorrow: `t ax m aa r ${OW}`, yesterday: `y eh s t er d ${EY}`, everybody: 'eh v r iy b aa d iy', every: 'eh v r iy', ever: 'eh v er', never: 'n eh v er', over: `${OW} v er`, open: `${OW} p ax n`, baby: `b ${EY} b iy`, money: 'm ah n iy', honey: 'hh ah n iy',
  very: 'v eh r iy', city: 's ih t iy', pretty: 'p r ih t iy', minute: 'm ih n ih t', second: 's eh k ax n d', other: 'ah dh er', mother: 'm ah dh er', brother: 'b r ah dh er', father: 'f aa dh er', another: 'ax n ah dh er', nothing: 'n ah th ih ng', something: 's ah m th ih ng', color: 'k ah l er', beautiful: 'b y uw t ih f ax l',
  welcome: 'w eh l k ax m', sorry: 's aa r iy', please: 'p l iy z', thank: 'th ae ng k', thanks: 'th ae ng k s', goodbye: `g uh d b ${AY}`, good: 'g uh d', look: 'l uh k', book: 'b uh k', foot: 'f uh t', stood: 's t uh d', wolf: 'w uh l f', ghost: `g ${OW} s t`, most: `m ${OW} s t`, both: `b ${OW} th`, old: `${OW} l d`,
  ocean: `${OW} sh ax n`, iron: `${AY} er n`, quiet: `k w ${AY} ax t`, equal: 'iy k w ax l', thousand: `th ${AW} z ax n d`, million: 'm ih l y ax n', house: `hh ${AW} s`, mouse: `m ${AW} s`, wind: 'w ih n d', search: 's er ch', orange: 'ao r ih n jh', river: 'r ih v er', wooden: 'w uh d ax n', police: 'p ax l iy s', diamond: `d ${AY} m ax n d`,
  echo: `eh k ${OW}`, chord: 'k ao rr d', chorus: 'k ao r ax s', orchestra: 'ao rr k ax s t r ax', record: 'r eh k er d', stereo: `s t eh r iy ${OW}`, mono: `m aa n ${OW}`, melody: 'm eh l ax d iy', harmony: 'hh aa rr m ax n iy', memory: 'm eh m er iy', organ: 'ao rr g ax n', octave: 'aa k t ih v', volume: 'v aa l y uw m', symphony: 's ih m f ax n iy', frequency: 'f r iy k w ax n s iy',
  sequence: 's iy k w ax n s', sequencer: 's iy k w ax n s er', synthesizer: `s ih n th ax s ${AY} z er`, oscillator: `aa s ax l ${EY} t er`, generator: `jh eh n er ${EY} t er`, resonance: 'r eh z ax n ax n s', modular: 'm aa jh uw l er', virtual: 'v er ch uw ax l', binary: `b ${AY} n er iy`, program: `p r ${OW} g r ae m`, reality: 'r iy ae l ih t iy', automatic: 'ao t ax m ae t ih k', mechanic: 'm ax k ae n ih k', magazine: 'm ae g ax z iy n', marine: 'm er iy n',
  emotion: `ih m ${OW} sh ax n`, keyboard: 'k iy b ao rr d', compressor: 'k ax m p r eh s er', microphone: `m ${AY} k r ax f ${OW} n`, violin: `v ${AY} ax l ih n`, arrive: `er ${AY} v`, around: `er ${AW} n d`, away: `ax w ${EY}`, allow: `ax l ${AW}`, lever: 'l eh v er', horror: 'hh ao r er', error: 'eh r er', terror: 't eh r er', mirror: 'm ih r er', hundred: 'hh ah n d r ax d', circuit: 's er k ih t', question: 'k w eh s ch ax n',
  museum: 'm y uw z iy ax m', chocolate: 'ch ao k l ax t', finger: 'f ih ng g er', anger: 'ae ng g er', hunger: 'hh ah ng g er', hungry: 'hh ah ng g r iy', camera: 'k ae m r ax', together: 't ax g eh dh er', target: 't aa rr g ax t', secret: 's iy k r ax t', chaos: `k ${EY} aa s`, ancient: `${EY} n ch ax n t`, icon: `${AY} k aa n`, neon: 'n iy aa n',
  lonely: `l ${OW} n l iy`, soldier: `s ${OW} l jh er`, vacuum: 'v ae k y uw m', leopard: 'l eh p er d', oxygen: 'aa k s ih jh ax n', hydrogen: `hh ${AY} d r ax jh ax n`, pyramid: 'p ih r ax m ih d', parade: `p er ${EY} d`, library: `l ${AY} b r eh r iy`, vitamin: `v ${AY} t ax m ih n`, violet: `v ${AY} ax l ax t`, theory: 'th iy r iy', serious: 's ih r iy ax s', penguin: 'p eh ng g w ih n',
  zoo: 'z uw', no: `n ${OW}`, so: `s ${OW}`, go: `g ${OW}`, war: 'w ao rr', warm: 'w ao rr m', car: 'k aa rr', fire: `f ${AY} er`, desire: `d ih z ${AY} er`, power: `p ${AW} er`, tower: `t ${AW} er`, flower: `f l ${AW} er`, sugar: 'sh uh g er', sure: 'sh uh rr', use: 'y uw z', busy: 'b ih z iy', business: 'b ih z n ax s',
};

type Rule = [before: RegExp | null, letters: string, after: RegExp | null, sounds: string];
const R = (before: string, letters: string, after: string, sounds: string): Rule => [before ? new RegExp(`(?:${before})$`) : null, letters, after ? new RegExp(`^(?:${after})`) : null, sounds];
const C = '[^aeiouy]', M = '[^aeiouyx]', END = '(?:s|d|r|rs)?$'; // a consonant; one that a silent e reaches over; the end of the word, plural and past included
/** By first letter, the first rule that fits wins. */
const RULES: Record<string, Rule[]> = {
  a: [R('', 'augh', '', 'ao'), R('', 'au', '', 'ao'), R('', 'aw', '', 'ao'), R('', 'air', '', 'eh rr'), R('', 'ai', '', EY), R('', 'ay', '', EY), R('', 'are', '$|s$', 'eh rr'), R('w|qu', 'ar', '', 'ao rr'), R('', 'arr', '', 'ae r'), R('', 'ar', `${C}|$`, 'aa rr'),
    R('', 'all', '', 'ao l'), R('', 'alk', '', 'ao k'), R('', 'alm', '', 'aa m'), R('', 'al', '[^aeiouylfpvi]', 'ao l'), R('w|qu', 'a', '[tnsd]', 'aa'), R('^(?:d|str|m)', 'anger', '', `${EY} n jh er`), R('', 'ange', '', `${EY} n jh`), R('', 'anging', '', `${EY} n jh ih ng`), R('', 'aste', '$|s$|d$', `${EY} s t`), R('[aeiouy].*', 'able', '$|s$', 'ax b ax l'), R('', 'able', '', `${EY} b ax l`),
    R('.', 'age', '$|s$', 'ih jh'), R('.[aeiouy].+', 'ate', '', `${EY} t`), R('', 'a', `tion|cion`, EY), R('', 'a', `(?:${M}|ch|th)e${END}`, EY), R('', 'a', `${C}(?:or|our|ure|ar|en|is|o)s?$`, EY), R('', 'a', `${C}ing$`, EY), R('', 'a', `${C}(?:y|ie|er)`, EY), R('.', 'al', '$|s$', 'ax l'), R('.[aeiouy].*', 'an', '$|s$', 'ax n'), R('', 'a', '$', 'ax'), R('^', 'a', '(?:b|g|l|w|cr)[aeiour]', 'ax'), R('', 'a', '', 'ae')],
  b: [R('m', 'b', '$|s$|ing|ed', ''), R('', 'bb', '', 'b'), R('', 'b', '', 'b')],
  c: [R('', 'chr', '', 'k r'), R('', 'tch', '', 'ch'), R('', 'ch', '[lr]', 'k'), R('s', 'ch', '', 'k'), R('', 'ch', '', 'ch'), R('', 'ck', '', 'k'), R('', 'cia', '', 'sh ax'), R('', 'cio', '', 'sh ax'), R('', 'cc', '[ei]', 'k s'), R('', 'cc', '', 'k'), R('s', 'c', '[eiy]', ''), R('', 'c', '[eiy]', 's'), R('', 'c', '', 'k')],
  d: [R('', 'dge', '', 'jh'), R('', 'dd', '', 'd'), R('', 'd', '', 'd')],
  e: [R('', 'eigh', '', EY), R('', 'ear', '[nlct]', 'er'), R('', 'ear', '', 'iy rr'), R('', 'eau', '', OW), R('', 'ea', '(?:sure|ther|lth|d$|dy|nt)', 'eh'), R('', 'ea', '', 'iy'), R('', 'eer', '', 'iy rr'), R('', 'ee', '', 'iy'), R('', 'ei', '', 'iy'), R('[rlj]', 'ew', '', 'uw'), R('', 'ew', '', 'y uw'), R('', 'ey', '$', 'iy'), R('', 'eu', '', 'y uw'),
    R('', 'ere', '$', 'iy rr'), R('', 'err', '', 'eh r'), R('', 'er', '', 'er'), R('[td]', 'ed', '$', 'ih d'), R('[aeiouy].*[pkfscxh]', 'ed', '$', 't'), R('[aeiouy].*', 'ed', '$', 'd'), R('[aeiouy].*(?:s|z|x|ch|sh|c|g)', 'es', '$', 'ih z'), R('[aeiouy].*', 'es', '$', 'z'), R(`${C}l`, 'e', '$', ''), R('^[^aeiouy]*', 'e', '$', 'iy'), R('', 'e', '$', ''),
    R('.', 'el', '$|s$', 'ax l'), R('[aeiouy].*', 'et', '$|s$', 'ax t'), R('.[aeiouy].*', 'en', '$|s$|t', 'ax n'), R('.', 'ement', '', 'm ax n t'), R('.', 'e', '(?:ly|ful|less|ness)$', ''), R('^(?:b|d|r|pr)', 'e', `${C}[aeiouy]`, 'ih'), R('', 'e', `${C}e${END}`, 'iy'), R('', 'e', '', 'eh')],
  f: [R('', 'ff', '', 'f'), R('', 'f', '', 'f')],
  g: [R('', 'gg', '', 'g'), R('^', 'gn', '', 'n'), R('', 'gn', '$|s$|ed|er|ing', 'n'), R('i', 'gh', '', ''), R('', 'ght', '', 't'), R('^', 'gh', '', 'g'), R('', 'gh', '', ''), R('', 'gu', '[eiy]', 'g'), R('^', 'g', '(?:et|ir|iv|if)', 'g'), R('', 'g', '[eiy]', 'jh'), R('', 'g', '', 'g')],
  h: [R('^', 'h', '(?:our|onest|onor)', ''), R('', 'h', '[aeiouy]', 'hh'), R('', 'h', '', '')],
  i: [R('', 'igh', '', AY), R('', 'ign', '$|s$|ed|er|ing', `${AY} n`), R('', 'ild', '$', `${AY} l d`), R('', 'ind', '$|s$|er|ing', `${AY} n d`), R('', 'ique', '', 'iy k'), R('', 'ier', '$|s$', 'iy er'), R('', 'ied', '$', `${AY} d`), R('', 'ies', '$', 'iy z'), R('^[^aeiouy]*', 'ie', '$|s$', AY), R('', 'ie', '', 'iy'), R('', 'ire', '', `${AY} er`), R('', 'irr', '', 'ih r'), R('', 'ir', `${C}|$`, 'er'),
    R('', 'ing', '$|s$', 'ih ng'), R('', 'ium', '$|s$', 'iy ax m'), R('', 'ine', '$|s$', `${AY} n`), R('[aeiouy].*', 'i', '(?:ve|te|ce|ne|c|t)$', 'ih'), R('', 'i', 'fi', 'ih'), R('', 'ify', '$', `ih f ${AY}`), R('', 'i', `(?:${M}|th)e${END}`, AY), R('^[^aeiouy]*', 'i', `${C}(?:or|al|us|ot)s?$`, AY), R('', 'i', `${C}ing$`, AY), R('^[^aeiouy]*', 'i', '[ao]', AY), R('', 'i', '[aou]', 'iy'), R('', 'i', '$', 'iy'), R('', 'i', '', 'ih')],
  j: [R('', 'j', '', 'jh')],
  k: [R('^', 'kn', '', 'n'), R('', 'kk', '', 'k'), R('', 'k', '', 'k')],
  l: [R('', 'll', '', 'l'), R(C, 'le', '$|s$|d$', 'ax l'), R('', 'l', '', 'l')],
  m: [R('', 'mm', '', 'm'), R('', 'm', '', 'm')],
  n: [R('', 'nn', '', 'n'), R('', 'nge', '', 'n jh'), R('', 'ng', '$|s$|ing|er$', 'ng'), R('', 'ng', '', 'ng g'), R('', 'nk', '', 'ng k'), R('m', 'n', '$', ''), R('', 'n', '', 'n')],
  o: [R('', 'ought', '', 'ao t'), R('', 'ough', '', 'ah f'), R('', 'oul', '', OW + ' l'), R('', 'ound', '', `${AW} n d`), R('', 'our', '', 'ao rr'), R('', 'ous', '$', 'ax s'), R('gr|s|y|c', 'ou', 'p', 'uw'), R('', 'ouble', '', 'ah b ax l'), R('t|c|y', 'ou', '(?:ch|sin|ntr|ng)', 'ah'), R('', 'ou', '', AW), R('', 'oor', '', 'ao rr'), R('', 'ook', '', 'uh k'), R('', 'oo', '', 'uw'), R('', 'oy', '', OY), R('', 'oi', '', OY),
    R('', 'oar', '', 'ao rr'), R('', 'oa', '', OW), R('^[^aeiouy]*[tdvpsfgh]', 'ow', '(?:n|er|el|d)', AW), R('^(?:n|h|c|br|cr|al|w|v)', 'ow', '', AW), R('', 'ow', '', OW), R('w', 'or', '', 'er'), R('', 'ore', '', 'ao rr'), R('.[aeiouy].*', 'or', '$|s$', 'er'), R('', 'or', '', 'ao rr'), R('^[^aeiouy]*', 'oe', '$|s$', OW), R('[mdlgv]', 'ove', '', 'ah v'), R('', 'old', '', `${OW} l d`), R('', 'olt', '', `${OW} l t`), R('', 'oll', '$', `${OW} l`),
    R('', 'ong', '', 'ao ng'), R('', 'ost', '$', `${OW} s t`), R('', 'on', '$|s$', 'ax n'), R('[aeiouy].*', 'om', '$|s$', 'ax m'), R('', 'oble', '$|s$', `${OW} b ax l`), R('', 'o', 'ment|ry$', OW), R('', 'o', `(?:${M}|th|ch)en?${END}`, OW), R('', 'o', `${C}ing$`, OW), R('', 'o', `${C}(?:y|ie|a|i[ao]|o)`, OW), R('', 'o', 'tion', OW), R('', 'o', '$|s$|es$', OW), R('', 'o', '(?:ss|ff|g$|gs$|ft)', 'ao'), R('', 'o', '', 'aa')],
  p: [R('', 'pph', '', 'f'), R('', 'ph', '', 'f'), R('^', 'ps', '', 's'), R('', 'pp', '', 'p'), R('', 'p', '', 'p')],
  q: [R('', 'que', '$|s$', 'k'), R('', 'qu', '', 'k w'), R('', 'q', '', 'k')],
  r: [R('', 'rh', '', 'r'), R('', 'rr', '', 'r'), R('', 'r', '', 'r')],
  s: [R('', 'sch', '', 's k'), R('', 'sh', '', 'sh'), R('[aeiouy]', 'sion', '', 'zh ax n'), R('', 'ssion', '', 'sh ax n'), R('', 'sion', '', 'sh ax n'), R('[aeou]', 'sure', '', 'zh er'), R('', 'ss', '', 's'), R('[aeiou]', 'sm', '$|s$', 'z ax m'), R('[bdglmnrvw]', 's', '$', 'z'), R('(?:ay|ey|oy|ee|ow|ie|oe|ew)', 's', '$', 'z'), R('^.*[aeiou]', 's', '(?:e|es|ed|ing)$', 'z'), R('[aeiou]', 's', '[aiouy]', 'z'), R('', 's', '', 's')],
  t: [R('', 'tch', '', 'ch'), R('', 'tion', '', 'sh ax n'), R('', 'tial', '', 'sh ax l'), R('', 'ture', '', 'ch er'), R('', 'stle', '', 's ax l'), R('', 'ther', '', 'dh er'), R('', 'the', '$|s$', 'dh'), R('', 'thm', '', 'dh ax m'), R('', 'th', '', 'th'), R('', 'tt', '', 't'), R('', 't', '', 't')],
  u: [R('', 'uy', '', AY), R('', 'ui', '', 'uw'), R('[rljbg]', 'ue', '$|s$|d$', 'uw'), R('', 'ue', '$|s$|d$', 'y uw'), R('', 'ure', '', 'y uh rr'), R('', 'urr', '', 'er'), R('', 'ur', `${C}|$`, 'er'), R('[rljst]|ch|sh', 'u', `${C}(?:e${END}|[aio])`, 'uw'), R('^', 'u', `n(?:i|a)|${C}e`, 'y uw'), R('', 'u', `${C}(?:e${END}|[aiou])`, 'y uw'), R('', 'u', '$', 'uw'), R('', 'ull', '$', 'uh l'), R('.[aeiouy].*', 'um', '$|s$', 'ax m'), R('.[aeiouy].*', 'us', '$', 'ax s'), R('', 'u', '', 'ah')],
  v: [R('', 'v', '', 'v')],
  w: [R('', 'wr', '', 'r'), R('', 'who', '', 'hh uw'), R('', 'wh', '', 'w'), R('', 'w', '[aeiouy]', 'w'), R('', 'w', '', '')],
  x: [R('^', 'x', '', 'z'), R('^e', 'x', '[aeiou]', 'g z'), R('', 'x', '', 'k s')],
  y: [R('^', 'y', '', 'y'), R('^[^aeiouy]*', 'y', '$', AY), R('[aeiou]', 'y', '[aeiou]', 'y'), R('', 'y', '$', 'iy'), R('', 'y', `${C}e`, AY), R('', 'y', '', 'ih')],
  z: [R('', 'zz', '', 'z'), R('', 'z', '', 'z')],
};
const NUMBERS = ['zero', 'one', 'two', 'three', 'four', 'five', 'six', 'seven', 'eight', 'nine'];
/** Letters of other alphabets of Latin script, as near as English gets. */
const FOREIGN: Record<string, string> = { å: 'aw', ä: 'e', æ: 'e', ö: 'er', ø: 'er', ü: 'oo', ß: 'ss', ñ: 'ny', ç: 's' };
const VOWELS = new Set(['iy', 'ih', 'eh', 'ae', 'aa', 'ao', 'uh', 'uw', 'ah', 'oh', 'er']);

/** A listed word, or one made from it: moves, moving, mover, moved. */
function said(word: string): string | undefined {
  if (SAID.hasOwnProperty(word)) return SAID[word];
  for (const [end, sounds] of [['ing', 'ih ng'], ['er', 'er'], ['ed', 'd'], ['s', 'z']] as const) {
    if (!word.endsWith(end) || word.length < end.length + 3) continue;
    const stem = word.slice(0, -end.length);
    const base = [stem, `${stem}e`].find((w) => SAID.hasOwnProperty(w));
    if (!base) continue;
    const last = SAID[base].split(' ').pop()!;
    const hard = ['p', 't', 'k', 'f', 'th'].includes(last), hissing = ['s', 'z', 'sh', 'ch', 'jh'].includes(last);
    return `${SAID[base]} ${end === 's' ? (hissing ? 'ih z' : hard ? 's' : 'z') : end === 'ed' ? (last === 't' || last === 'd' ? 'ih d' : hard || ['s', 'sh', 'ch'].includes(last) ? 't' : 'd') : sounds}`;
  }
  return undefined;
}

/** One word (letters only) as sounds. */
export function wordSounds(word: string): string[] {
  let made: string[] = [];
  const known = said(word);
  if (known) made = known.split(' ');
  else if (!/[aeiouy]/.test(word) && word.length <= 4) made = [...word].flatMap((c) => LETTERS[c].split(' ')); // DJ, BPM
  else
    for (let at = 0; at < word.length; ) {
      const before = word.slice(0, at), rest = word.slice(at);
      const rule = RULES[word[at]]?.find(([b, l, a]) => rest.startsWith(l) && (!b || b.test(before)) && (!a || a.test(rest.slice(l.length))));
      if (!rule) { at++; continue; }
      if (rule[3]) made.push(...rule[3].split(' '));
      at += rule[1].length;
    }
  made = made.slice(0, SPEECH_LIMITS.sounds);
  const held = made.findIndex((s) => VOWELS.has(s));
  return made.map((s, i) => (i === held ? `'${s}` : s));
}
const LETTERS: Record<string, string> = {
  a: EY, b: 'b iy', c: 's iy', d: 'd iy', e: 'iy', f: 'eh f', g: 'jh iy', h: `${EY} ch`, i: AY, j: `jh ${EY}`, k: `k ${EY}`, l: 'eh l', m: 'eh m', n: 'eh n', o: OW, p: 'p iy', q: 'k y uw', r: 'aa rr', s: 'eh s', t: 't iy', u: 'y uw', v: 'v iy', w: 'd ah b ax l y uw', x: 'eh k s', y: `w ${AY}`, z: 'z iy',
};

/** The words of a text, in small letters; digits are said one by one. */
export function textWords(text: string): string[] {
  const plain = text.slice(0, SPEECH_LIMITS.text).toLowerCase().replace(/[åäæöøüßñç]/g, (c) => FOREIGN[c]).normalize('NFD').replace(/[\u0300-\u036f'’]/g, '').replace(/[0-9]/g, (d) => ` ${NUMBERS[Number(d)]} `);
  return (plain.match(/[a-z]+/g) ?? []).slice(0, SPEECH_LIMITS.words);
}
/** A text as the engine takes it: sounds with a space between them, words with a slash. '' = nothing to say. */
export const textSounds = (text: string): string => textWords(text).map((w) => wordSounds(w).join(' ')).filter(Boolean).join('/');
