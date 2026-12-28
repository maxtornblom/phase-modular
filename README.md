# PHASE modular

**[Visit the PHASE site](https://maxtornblom.github.io/phase-modular/)** to hear it and download it free.

![A random acid techno rack playing in PHASE](docs/screenshot.png)

PHASE is a free random rack generator for modular music. Pick a style, press Random, and PHASE wires up a rack of modules — drums, bass, lead, pad, sequencer, LFO, effects — procedurally, then plays it back in real time with no samples. PHASE is a native app: a C++20 audio engine and a Qt Quick (QML) interface that draws on the GPU. The musical logic (generators, genres, arrangement, undo) is TypeScript, run inside the app by Qt's JavaScript engine.

---

## Features

- **Random listens first** — PHASE renders a few candidates for the next Random in the background, for the current style and then for every other one, measures them (level, punch, width, balance, busyness) and plays you the best one
- **Mixed for you** — the chosen rack is measured part by part (kick, hats, bass, lead and so on) and its level knobs are set to suit the style; Undo takes it back
- **Lines with phrases** — bass and lead play two- or four-bar phrases with an answer and a turn at the end, on instruments picked per style; hard styles can add a rumble under the kick
- **Sections that develop** — the arrangement does not just drop parts out: later sections answer the tune and lift the drums, strips and breaks thin them, and fills lead from one section to the next. Every version follows the part itself, so a knob you turn or a step you edit is heard in all of them
- **Tidy racks** — every module is the same height and stands in rows like a hardware rack: clock and sequencers on top, each voice next to its effects, output last. Press T (or the Tidy button) to sort a rack you patched yourself
- **Knob automation** — right click any knob and choose Automate: a lane opens in the Arrange view where you draw the curve (click to add points, drag to move, double click to delete, hold points for steps). The knob follows it while the song plays and in exports, and dragging the knob by hand overrides it until you let go. The mixer and the master can be automated too, and their faders and knobs move along
- **One-click generation** — Random builds a complete patch biased toward the selected genre, and makes it move: an arrangement of sections (groove, full, break, drop, strip, sized per genre) that drops parts out and brings them back, slow 4-8 bar filter sweeps, livelier pattern variation, and in many styles an extra layer from the modular modules (a Euclid polyrhythm on Perc Quad, a Chord Arp pluck through a low pass gate and stereo delay, or a sweeping noise texture). An arrangement you made yourself is kept; turn the song off to loop the rack
- **Modular rack** — drums, bass, lead, pad, sequencer, LFO, and effects modules connected by virtual cables
- **Add parts** — add individual modules (lead, pad, etc.) to an already-generated patch without regenerating everything
- **Cables** — each in its own colour (or coloured by signal), hanging or tidied into lanes between the rows
- **Lock modules** — lock any module before randomizing to keep it while everything else rebuilds
- **Genres** — 34 presets that set tempo, scale, drum and bass styles, lead modes and effects, listed A to Z (see below)
- **Export** — mix, per-part stems, per-rack stems or MIDI; 16 or 24 bit WAV, rendered faster than real time in the background
- **Arrange** — clips per part on a timeline with named sections: move, copy, trim, split and fade them, give a clip its own variation or colour, drag a track by its head to change the order, loop a stretch. Auto-arrange builds the whole song from the rack
- **Settings** — audio device (driver, device, sample rate, buffer), output level, generation defaults (startup genre, part length, harmony lock on Random), interface (knob sensitivity, cable style, meters, sound display), light and dark theme, autosave, updates
- **Updates** — PHASE looks for a new version when it starts (there is a switch for that in the settings) and installs nothing until you say so. The Linux download (unpacked in a folder you can write to) and the Windows installer version update themselves; the Windows zip and self-built copies only tell you
- **Mixer** — a strip per part and per rack with dB fader, meter, pan, EQ, compressor and sends to a shared reverb and delay, variations, on/off and solo, and a master chain you can patch like any rack
- **Rack tabs, notes, saved parts and racks, style manager** — several racks on one clock, each with a name and a level, notes pinned on the canvas, your own styles
- **Save / load patches** — JSON patch files preserve the full rack state
- **Stereo mixes** — generated racks pan hats, percussion and leads and run most delays, choruses and reverbs in stereo; kick, bass and the drum kit stay centred. A pan survives a mono effect after it
- **A module list that explains itself** — rest the mouse on a module in the left panel: a large picture, what it does in plain words, something to try and its jacks
- **Panels like hardware** — every module is a metal front panel with fluted knobs, switches and chrome jacks, the outputs on a field of their own. Filter curves, step grids and tempo show on small orange displays. The drum voices, Delay, Reverb, Tremolo, Chorus, Flanger, Warm Wash, Voice Print, Stumble, Cross Mod, LPG, VCA, Drone, Noise and Resonator show their real sound live, LFO, Rise Fall and Gate Rule their real movement, Funnel and Quantizer the notes they send; ADSR, Compressor and Duck draw their curve from the knobs

## The window

![The Arrange view in the dark theme, with automation lanes](docs/arrange.png)

- **Top bar** — a round play button whose ring fills with the bar, the tempo and position on one screen, then swing, groove, key, scale and chords (the lock keeps them), save / open / export, light and dark
- **Styles and Random** — a click on a style makes a track in it. The die rolls another one; Variation, Random knobs, undo and Clear sit beside it
- **Parts** — Drums, Kick, Snare, Clap, Hat, Perc, Bass, Lead, Pad, Atmos and Seq. A click rolls that part again (Replace), adds another one (Add) or keeps only that one (Solo)
- **Left column** — the Racks, Mixer and Arrange views (Ctrl+click shows several at once), search, and an icon for each group: projects, saved sounds, styles and every kind of module. Modules show as pictures of their panels (rest the mouse on one to see it large) or as a list of names. Click one to add it or drag it into place; Ctrl+\\ folds the column to its icons
- **Above the rack** — the rack tabs, and at the right the pointer, zoom, fit, tidy, cable style and cable strength
- **Bottom bar** — the master, a sound display and the engine status. W (or the button at the right) switches the display off, which folds the bar to one line and gives the panels the room

![The mixer, with a fader, pan, variations and solo for every part](docs/mixer.png)

| Key | Action | Key | Action |
|-----|--------|-----|--------|
| Space | Play / stop | Ctrl+1 / 2 / 3 | Racks / Mixer / Arrange |
| R | Random track | Tab | Next view |
| N | Variation | T | Tidy the rack |
| K | Random knobs | F | Fit the rack or the selection |
| Ctrl+Z / Ctrl+Shift+Z | Undo / redo | V / H | Select / hand tool |
| Ctrl+S / O / E | Save / open / export | W | Sound display on / off |
| L | Tidy or hanging cables | M | Metronome (speakers only) |

## Genres

| Genre | BPM | Character |
|-------|-----|-----------|
| Acid Techno | 130–140 | TB-303-style acid bass with slides and resonant filter sweeps |
| Ambient | 80–100 | Sparse drums in half the patches, sub bass, swelling pads, lots of reverb |
| Any (no rules) | 60–200 | Free-form: a random pile of sources and effects wired at random, knobs anywhere in their range, every scale |
| Berlin Techno | 128–140 | Dark, hypnotic and rolling, long chord changes, distortion, phrygian |
| Big Beat | 110–130 | Breakbeats, distortion and flanger, blues scale |
| Chaos | 90–180 | Glitchy and unstable: broken breaks, random note dropping, fast wild LFOs, bitcrusher, locrian and blues |
| Deep House | 118–124 | Heavily swung house drums, chord stabs, chorus and reverb |
| Detroit Techno | 126–134 | Four-on-the-floor or broken drums, melodic leads and chord stabs, minor and dorian |
| Drum & Bass | 165–175 | Four kinds: calm, rolling, half-time and jungle |
| Dub | 68–82 | One-drop and steppers drums, round bass lines with holes in them, bright stabs in long regenerating delay and reverb |
| Dub Techno | 116–124 | Soft deep kick, one minor chord stab into a long echo and a big dark room, deep sub, very sparse hats |
| Dubstep | 138–142 | Half-time drums with the snare on the third beat, a deep sub, a wobble in time that changes its speed from bar to bar |
| EBM | 125–145 | Marching kick patterns, driving 8th-note bass, distortion |
| Electro | 120–132 | Syncopated 808-style kicks, arpeggiated bass |
| Hard Groove | 135–145 | Rolling toms, congas and ride over accented sixteenths, rolling bass, one chord |
| Hard Techno | 148–158 | A short overdriven kick on every beat over a loud rumble, screeching stabs and riffs, mostly one chord |
| Hardstyle | 150–160 | Distorted kicks with a tuned tail that follows the chords, reverse bass, supersaw anthems |
| House | 120–126 | Four on the floor with the clap on 2 and 4, a shaker, a warm round bass and offbeat chord stabs, two to four chords |
| Industrial Techno | 132–145 | Pounding kicks, distortion and bitcrusher, phrygian |
| Italo Disco | 116–126 | Four-on-the-floor with tom fills, octave bass, melodic leads |
| Krautrock | 87–128 | Machine music. Each rack is one of six characters with its own tempo, beat, bass and chords: dry drums, a sequenced bass, a lead that glides or speaks like a robot, no swing |
| Melodic Techno | 120–126 | Rolling bass, arpeggios over swelling pads, harmonic minor and phrygian |
| Minimal Techno | 124–130 | Sparse four-on-the-floor, offbeat and sub bass, stab and riff leads |
| Minimal Wave | 100–120 | Motorik, electro or synth-pop drums, square and triangle waves, phrygian |
| Modular | 100–140 | Free-form but musical: a clock, a few sources, effects and LFOs patched at random, mostly minor scales |
| Motorik | 116–130 | Steady Neu!-style beat, driving 8th-note bass, major and mixolydian |
| Nu Disco | 112–122 | Four on the floor with open hats against it, a bass that pops up to the octave, seventh chords through a filter that opens into the drops |
| Progressive House | 122–128 | Rolling and pulsing bass, arpeggios, filter sweeps on the bass |
| Psytrance | 138–146 | A short kick with the bass on the three 16ths between, twisting acid, FM and howling leads, zaps, one chord |
| Synth Pop | 110–124 | Pop drum machine, octave and 8th-note bass, melodic leads |
| Tech House | 124–130 | Swung, dry drums with the clap on 2 and 4, a short bouncing bass, stabs and riffs, one or two chords |
| Trance | 136–142 | Offbeat open hats, pulsing bass, arpeggios, harmonic minor |
| Trip Hop | 84–92 | A lazy swung break with ghost strokes and a worn second drummer, few deep bass notes, dark ninth chords, vinyl crackle |
| UK Garage | 130–136 | Swung 2-step drums, syncopated stepbass |

## Modules

- **Drums** — kick, snare, clap, hi-hats with per-step velocity and swing
- **Drum sequencer and drum voices** — a drum sequencer whose six rows trigger separate voice modules: Kick, Snare, Clap, Hi-Hat, Perc, plus Hard Kick (clean punch, distorted tail, clipping), Deep Kick, Analog Snare, Analog Clap, Metal (closed and open hats, ride with bell, crash) and FM Drum. Random sometimes builds the drums this way (more often in industrial, Berlin, dub and minimal styles), with a mixer that pans the hats and percussion; an acid bass is sometimes an Acid Seq playing an Acid Synth. The part buttons treat these as the Drums and Bass parts
- **Bass** — oscillator + filter with styles: acid, rolling, sub, house, reese, stepbass, and more
- **Lead** — melodic voice with modes: melody, arp, riff, cell (Kraftwerk-style repeating phrase), plus optional FM for bell and metallic tones
- **Pad** — chord voice with sustain, pulse, or shimmer movement
- **Sequencer** — step sequencer for melodic or rhythmic patterns; RHYTHM Euclid spreads a number of pulses evenly over the steps
- **LFO** — modulates filter cutoff, pitch, or volume on any target module; SIN / TRI / SAW / SQR outputs, RESET and RATE inputs, synced rates including the triplets 1/8T and 1/4T
- **VCO, ADSR, VCA** — patch a synth voice by hand: a sequencer's NOTE plays the VCO (OUT plays the WAVE choice, SIN / TRI / SAW / SQR give every wave at once; pulse width, glide, FM and PWM inputs), its GATE opens the ADSR, and the ADSR's ENV sets the VCA level or sweeps a filter's CUT
- **Resonator, Shards** — Resonator is a 16-mode body that rings like a string, a metal bar or a bell (STRUCT), struck by TRIG, retuned by V/OCT or fed any audio on IN; Shards fires bursts of up to 22 tiny stereo hits per trigger in eight surfaces (clicks to glass), with INF for an endless cloud
- **Dirty Filter, LPG, Twin Fold, Strike Filter** — Dirty Filter is a dirty 2-pole filter that clips in its loop and whistles at full resonance; LPG is a vactrol low pass gate pinged by TRIG; Twin Fold has an angular and a soft folder plus a rectify-and-multiply output; Strike Filter fires attack / hold / decay from a trigger or the sound itself to open a filter and a VCA, with an ENV output
- **Dual Filter, Peak Filter, XY Filter, Notch Bank, Cross Mod** — two linked filters in series or parallel with a built-in modulator; four morphing resonant peaks (vowels, phaser, comb, metal ...); a stereo 7-stage XY morph through eight sets of four frames; a stereo row of 2-10 notches, peaks or phaser stages with its own sweep; and nine ways to combine two sounds (ring, fold, XOR, compare, three vocoders) with a built-in oscillator
- **Step Seq, Seq 16, Fader Seq, Stage Seq, Quantizer, Either Or** — hand-made lines: Step Seq has a note per step with accents, ratchets, chance, swing, nudge and push (Seq 16 is the plain version); Fader Seq plays eight sliders forward, at random or there and back; Stage Seq gives each of eight stages a pulse count and gate mode; Quantizer snaps a CV or notes to a scale; Either Or sends each trigger to A or B
- **Duo Drum** — two channels, each a bass drum, snare, hat, FM drum, envelope or LFO with four knobs
- **Quad Seq** — four 16-step tracks (A-D) on one panel, each with its own division, length and mode: its own notes, an arpeggio over a chord, or following another track; accents, slides, ties, ratchets, swing and an EVOLVE knob that mutates the loop and brings it home again
- **Memory Dice, Harmony** — Memory Dice makes three random gates (coin toss, clusters, drums, Markov ...) and three random notes with a MEMORY that locks a loop; Harmony plays a chord progression on BASS / ROOT / 3RD / 5TH / 7TH with voice leading and moves melodies on IN 1-4 onto the chord
- **Perc Quad** — four FM percussion voices with pitch bend and noise, one set of knobs, 8 character sets (VARI); TRIG 1-4 in, OUT 1-4 and a soft-limited MIX out
- **Acid Seq, Chord Arp, Maybe Seq** — Acid Seq is a 303-style line of 16 steps, or up to four bars with LENGTH (note, octave up / down, accent, slide, rest, edited on its note grid and flag rows) whose CV plays the Acid Synth with its slides and accents; Chord Arp arpeggiates the patch's own chord progression from a 6-row grid (R, 3, 5 and an octave up) and sends the chord notes (C1-C4, ROOT, C GATE) for pads and bass; Maybe Seq is musical random with three rhythm (T1-T3) and three note (X1-X3) outputs and a LOOP control from always new to locked
- **Euclid, Random** — clocked generators: Euclid spreads PULSES hits over STEPS (TRIG and INV gate outputs), Random loops a 16-step memory of notes and gates that CHANGE slowly rewrites (CV and GATE outputs, notes in the patch key with QUANT)
- **Noise, Oscillator, Drone** — free-running sources (not clocked): white/pink/brown noise (WHITE / PINK / RED outputs, and a sample-and-hold S&H on TRIG), a plain oscillator with a pitch input, and a drone that holds a note of the patch key. Patch an LFO into CUT or PITCH for sweeps, risers and sirens
- **Swarm, Wave Shelf, Slow Choir, Weather** — Swarm is seven detuned oscillators as one wide voice; Wave Shelf scans through shelves of single-cycle waves; Slow Choir is a four-voice chord oscillator that never sits quite still; Weather makes crackle, dust, drops, hiss and static
- **Hertz Shift, Ceiling, Four Heads, Grain Cloud** — a frequency shifter with separate up and down outputs, a clipper from hard to round, a rotating echo with four switchable heads, and live granular processing with FREEZE
- **Rise Fall, Roamer** — modulation: one rise-and-fall shape that can be triggered, follow an input or cycle, and random curves at three speeds plus a chaotic one and a tape-like wobble
- **Gargle, Fold Pair** — Gargle is a talking, wobbling vowel bass synced to the tempo; Fold Pair is two oscillators where B bends the pitch of A into a wavefolder, with sync
- **Voice Print, Stairwell, Frost, Big Air** — a vocoder, a delay whose repeats climb or fall in pitch, spectral smearing and freezing, and a large reverb for long tails with shimmer
- **Funnel, Gate Rule, Four Hills, Stage Path** — modulation: three note lines folded into one, two gates compared by a rule, four related shapes from one cycle, and an envelope built from up to four stages
- **Howl, Chime Box** — Howl is a big detuned lead with FM and ring modulation into a screaming filter; Chime Box makes struck and plucked bars, strings and bells
- **Pitch Dust, Warm Wash, Round Tape, Cloud Lab** — a granular pitch shifter, a tube-warmed echo, flanger and ensemble, a tape loop that records over itself, and grains, time stretch, looping delay or spectral processing of the incoming sound
- **Stumble, Send Steps, Binder** — a clocked repeater that trips over the beat, a step sequencer that sends the sound to four effects, and a one-knob compressor with a peak limiter
- **Three Moons** — modulation from three bodies pulling on each other, with gates when they pass close or cross the middle
- **Effects** — delay, reverb, chorus, flanger, compressor, distortion, bitcrusher, lowpass and highpass filters, plus wavefolder, three-band EQ, duck (a beat-synced sidechain-style pump, or one that follows a TRIG or a sidechain SC input), tremolo, ring mod (X / Y) and a transient shaper

Most knobs can be moved by a cable (CV inputs), stereo effects have separate left and right outputs, and many modules have extra ones, such as the filter's band-pass and high-pass or the drum sequencer's accent and velocity. Racks saved with an earlier version still open and sound the same, even where a module has a new name.

PHASE is an independent project, inspired by hardware modular synths.

## Getting started

PHASE runs on Linux and Windows: [download the latest version](https://github.com/maxtornblom/phase-modular/releases/latest), or build it from the source. On Linux it needs Qt 6.8 or newer. On Windows 10 and 11, run `PHASE-Setup.exe` to install it, or unpack `phase-windows.zip` and run `phase.exe` without installing. PHASE 0.4.3 and older cannot update themselves, so download the newer version by hand once.

Requires Node 20+, CMake 3.22+, Ninja, a C++20 compiler (GCC 12+/Clang 15+) and Qt 6.7+ with the Quick and Quick Controls modules (`qt6-declarative`, `qt6-base`, `qt6-svg`, `qt6-shadertools` on Arch; Qt installer or `aqtinstall` elsewhere). The first build fetches JUCE (used for the audio device only).

```bash
git clone https://github.com/maxtornblom/phase-modular.git
cd phase-modular
npm install
npm run start        # bundles the logic, builds the app (Release) and runs it
```

## Scripts

| Command | Description |
|---------|-------------|
| `npm run start` | Build the app and run it |
| `npm run build` | Bundle the TypeScript logic and build the app into `native/build/app` |
| `npm test` | Vitest unit suite (generation, arrangement, undo, protocol...) and a TypeScript check |
| `scripts/qt-tests.sh` | Headless UI tests: engine, files, export, and simulated mouse/keyboard on the rack, mixer and arrange |
| `npm run test:native` | Engine tests (doctest, allocation guard) and the VST3 hosting test, through ctest |
| `npm run package` | Release build archived as `dist/phase-linux.tar.gz` (AppImage too when `linuxdeploy` is installed) |

Useful flags for the app: `--logic=<file>` (another logic bundle), `--fresh` (start from a new random rack), `--panels=racks,mixer,arrange`, `--check` (headless engine check), `--shot=<png>` (screenshot), `--theme=light`, `--no-autosave` (never replace the autosaved rack, for screenshots and tests), `--fit` (fit the whole rack in view), `--play`, `--size=1920x1080`, `--sidebar=closed`. The README pictures are `QT_QPA_PLATFORM=offscreen QT_SCALE_FACTOR=2 phase --fresh --no-autosave --play --fit --size=1440x960 --theme=light --run="phase.actions.randomizeAll('acid')" --shot=docs/screenshot.png` and the same with `--theme=dark --panels=arrange` (with a seeded `Math.random`).

Headless renders for comparing generator changes: `phase --render=<dir> --logic=native/build/app/logic.js --genres=acid,dub --takes=6 --bars=16 --seed=1` writes `<genre>-<n>.wav` and the rack as `<genre>-<n>.json`; the same seed gives the same racks and audio every run. `--js=<code>` runs after each randomise (for experiments). Render mode never autosaves.

CI (`.github/workflows/ci.yml`) runs the unit tests and the engine tests, and builds the app. It also checks that the Windows version builds; the Windows downloads themselves are made by hand (installer: `native/app/packaging/windows-installer.iss`), and macOS is not set up.

## Architecture

- `native/core` — the audio engine (plain C++20, no JUCE, doctest suite, allocation-guarded audio thread). Every module, effect and the master bus is ported, plus native-only modules (stereo width, the synth drum voices in `modules/SynthDrum.*`). The mix gets 6 dB of headroom before the master chain so the limiter does not flatten generated racks (the Chromium parity WAVs predate this and are now about 6 dB hotter).
- `native/app` — the Qt Quick app: QML panels (rack, mixer, arrange), the controller that owns the engine and the JavaScript logic, JUCE's audio device layer, export and the level display. The look of the window is in `Theme.qml`, the look of the modules in `Skin.qml`; after changing how panels look, run `scripts/draw-rack-art.py` (knobs, jacks) and `scripts/bake-panels.sh` (the pictures in the module list).
- `src/core`, `src/state`, `src/engine-client`, `src/logic` — the TypeScript logic, bundled by `scripts/bundle-logic.mjs` into one script the app loads at start. `src/engine` is the reference Web Audio engine the parity tests compare against.
- `native/hosting`, `native/plugins` — VST3 hosting library and a test synth (not yet wired into the app).
- **Faster-than-realtime export** — WAV export (16 or 24 bit) renders offline with progress and cancel; stems and MIDI too.

The UI used to be React in a web view; it was replaced by the native one (history before that change keeps the old code). See `NATIVE_UI_PLAN.md` for how the move was done.

JUCE is AGPLv3 or commercially licensed; PHASE is released under AGPL-3.0 (see `LICENSE`). The interface font is Inter, under the SIL Open Font License (`native/app/fonts/OFL-Inter.txt`).

## Stack

- **C++20 + Qt 6 Quick** — engine and UI, GPU-drawn, no web view
- **JUCE 8** — audio device layer and VST3 hosting
- **TypeScript** — musical logic, bundled with esbuild and run in Qt's JavaScript engine
- **Vitest** and **doctest** — unit tests for the logic and the native engine

## Contributors

- [maxtornblom](https://github.com/maxtornblom) — the boss
- [claude](https://github.com/claude) — hired hand
