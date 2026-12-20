# PHASE modular

![PHASE modular screenshot](docs/screenshot.png)

PHASE is a free random rack generator for modular music. Pick a style, hit RANDOMIZE, and PHASE wires up a rack of modules — drums, bass, lead, pad, sequencer, LFO, effects — procedurally, then plays it back in real time with no samples. PHASE is a native app: a C++20 audio engine and a Qt Quick (QML) interface that draws on the GPU. The musical logic (generators, genres, arrangement, undo) is TypeScript, run inside the app by Qt's JavaScript engine.

---

## Features

- **One-click generation** — RANDOMIZE builds a complete patch biased toward the selected genre
- **Modular rack** — drums, bass, lead, pad, sequencer, LFO, and effects modules connected by virtual cables
- **Add parts** — add individual modules (lead, pad, etc.) to an already-generated patch without regenerating everything
- **Lock modules** — lock any module before randomizing to keep it while everything else rebuilds
- **Genres** — 24 presets that set tempo, scale, drum and bass styles, lead modes and effects (see below)
- **Export** — mix, per-part stems, per-rack stems or MIDI; 16 or 24 bit WAV, rendered faster than real time in the background
- **Arrange** — build a track from parts (name, bars) with per-part mutes for drums, bass, lead and pad; AUTO-ARRANGE builds one from the rack; RECORD can capture the whole arrangement
- **Settings** — audio device (driver, device, sample rate, buffer), output level, generation defaults (startup genre, part length, harmony lock on RANDOMIZE), interface (knob sensitivity, cable style, meters), light and dark theme, autosave
- **Mixer** — a strip per part with dB fader and meter, variations, on/off and solo, and a master chain you can patch like any rack
- **Rack tabs, notes, saved parts and racks, style manager** — several racks on one clock, notes pinned on the canvas, your own styles
- **Save / load patches** — JSON patch files preserve the full rack state
- **Stereo mixes** — generated racks pan hats, percussion and leads and run most delays, choruses and reverbs in stereo; kick, bass and the drum kit stay centred. A pan survives a mono effect after it
- **Hardware-style panels** — a large main knob, labelled jacks in a bay along the bottom of each module (outputs on their own plate), lines from a knob to the jack that modulates it, filter curves, fader-style step strips and a tempo readout on the clock

## Genres

| Genre | BPM | Character |
|-------|-----|-----------|
| Minimal Techno | 124–130 | Sparse four-on-the-floor, offbeat and sub bass, stab and riff leads |
| Detroit Techno | 126–134 | Four-on-the-floor or broken drums, melodic leads and chord stabs, minor and dorian |
| Melodic Techno | 120–126 | Rolling bass, arpeggios over swelling pads, harmonic minor and phrygian |
| Industrial Techno | 132–145 | Pounding kicks, distortion and bitcrusher, phrygian |
| Acid Techno | 130–140 | TB-303-style acid bass with slides and resonant filter sweeps |
| Deep House | 118–124 | Heavily swung house drums, chord stabs, chorus and reverb |
| Progressive House | 122–128 | Rolling and pulsing bass, arpeggios, filter sweeps on the bass |
| Trance | 136–142 | Offbeat open hats, pulsing bass, arpeggios, harmonic minor |
| Ambient | 80–100 | Sparse drums in half the patches, sub bass, swelling pads, lots of reverb |
| Synth Pop | 110–124 | Pop drum machine, octave and 8th-note bass, melodic leads |
| Electro | 120–132 | Syncopated 808-style kicks, arpeggiated bass |
| Motorik | 116–130 | Steady Neu!-style beat, driving 8th-note bass, major and mixolydian |
| Italo Disco | 116–126 | Four-on-the-floor with tom fills, octave bass, melodic leads |
| Minimal Wave | 100–120 | Motorik, electro or synth-pop drums, square and triangle waves, phrygian |
| Drum & Bass | 160–175 | Jungle and broken breakbeats, reese bass |
| UK Garage | 130–136 | Swung 2-step drums, syncopated stepbass |
| EBM | 125–145 | Marching kick patterns, driving 8th-note bass, distortion |
| Big Beat | 110–130 | Breakbeats, distortion and flanger, blues scale |
| Krautrock | 108–128 | Kraftwerk-style machine beats, octave-jumping sequenced bass, bar-locked melodic cells, no swing or per-bar variation |
| Dub | 68–82 | Sparse one-drop drums, deep sine sub bass, stabs drowned in long regenerating delay and reverb |
| Berlin Techno | 128–140 | Dark, hypnotic and rolling, long chord changes, distortion, phrygian |
| Chaos | 90–180 | Glitchy and unstable: broken breaks, random note dropping, fast wild LFOs, bitcrusher, locrian and blues |
| Any (no rules) | 60–200 | Free-form: a random pile of sources and effects wired at random, knobs anywhere in their range, every scale |
| Modular | 100–140 | Free-form but musical: a clock, a few sources, effects and LFOs patched at random, mostly minor scales |

## Modules

- **Drums** — kick, snare, clap, hi-hats with per-step velocity and swing
- **Drum sequencer and drum voices** — a drum sequencer whose six rows trigger separate voice modules: Kick, Snare, Clap, Hi-Hat, Perc, plus Hard Kick (clean punch, distorted tail, clipping), Deep Kick, Analog Snare, Analog Clap, Metal (closed and open hats, ride with bell, crash) and FM Drum. RANDOMIZE sometimes builds the drums this way (more often in industrial, Berlin, dub and minimal styles), with a mixer that pans the hats and percussion
- **Bass** — oscillator + filter with styles: acid, rolling, sub, house, reese, stepbass, and more
- **Lead** — melodic voice with modes: melody, arp, riff, cell (Kraftwerk-style repeating phrase), plus optional FM for bell and metallic tones
- **Pad** — chord voice with sustain, pulse, or shimmer movement
- **Sequencer** — step sequencer for melodic or rhythmic patterns; RHYTHM Euclid spreads a number of pulses evenly over the steps
- **LFO** — modulates filter cutoff, pitch, or volume on any target module
- **Noise, Oscillator, Drone** — free-running sources (not clocked): white/pink/brown noise, a plain oscillator with a pitch input, and a drone that holds a note of the patch key. Patch an LFO into CUT or PITCH for sweeps, risers and sirens
- **Effects** — delay, reverb, chorus, flanger, compressor, distortion, bitcrusher, lowpass and highpass filters, plus wavefolder, three-band EQ, duck (a beat-synced sidechain-style pump), tremolo, ring mod and a transient shaper

## Getting started

Requires Node 20+, CMake 3.22+, Ninja, a C++20 compiler (GCC 12+/Clang 15+) and Qt 6.5+ with the Quick and Quick Controls modules (`qt6-declarative`, `qt6-base`, `qt6-svg`, `qt6-shadertools` on Arch; Qt installer or `aqtinstall` elsewhere). The first build fetches JUCE (used for the audio device only).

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

Useful flags for the app: `--logic=<file>` (another logic bundle), `--fresh` (start from a new random rack), `--panels=racks,mixer,arrange`, `--check` (headless engine check), `--shot=<png>` (screenshot), `--theme=light`, `--no-autosave` (never replace the autosaved rack, for screenshots and tests), `--fit` (fit the whole rack in view), `--play`, `--size=1920x1080`, `--sidebar=closed`. The README screenshot is `QT_SCALE_FACTOR=2 phase --fresh --no-autosave --play --fit --size=1440x1000 --sidebar=closed --run="phase.actions.randomizeAll('industrial')" --shot=docs/screenshot.png` (with a seeded `Math.random`).

Headless renders for comparing generator changes: `phase --render=<dir> --logic=native/build/app/logic.js --genres=acid,dub --takes=6 --bars=16 --seed=1` writes `<genre>-<n>.wav` and the rack as `<genre>-<n>.json`; the same seed gives the same racks and audio every run. `--js=<code>` runs after each randomise (for experiments). Render mode never autosaves.

CI (`.github/workflows/ci.yml`) runs the unit tests and the engine tests, and builds the app. Windows and macOS builds are not set up yet.

## Architecture

- `native/core` — the audio engine (plain C++20, no JUCE, doctest suite, allocation-guarded audio thread). Every module, effect and the master bus is ported, plus native-only modules (stereo width, the synth drum voices in `modules/SynthDrum.*`). The mix gets 6 dB of headroom before the master chain so the limiter does not flatten generated racks (the Chromium parity WAVs predate this and are now about 6 dB hotter).
- `native/app` — the Qt Quick app: QML panels (rack, mixer, arrange), the controller that owns the engine and the JavaScript logic, JUCE's audio device layer, export and the level display.
- `src/core`, `src/state`, `src/engine-client`, `src/logic` — the TypeScript logic, bundled by `scripts/bundle-logic.mjs` into one script the app loads at start. `src/engine` is the reference Web Audio engine the parity tests compare against.
- `native/hosting`, `native/plugins` — VST3 hosting library and a test synth (not yet wired into the app).
- **Faster-than-realtime export** — WAV export (16 or 24 bit) renders offline with progress and cancel; stems and MIDI too.

The UI used to be React in a web view; it was replaced by the native one (history before that change keeps the old code). See `NATIVE_UI_PLAN.md` for how the move was done.

JUCE is AGPLv3 or commercially licensed; PHASE is released under AGPL-3.0 (see `LICENSE`).

## Stack

- **C++20 + Qt 6 Quick** — engine and UI, GPU-drawn, no web view
- **JUCE 8** — audio device layer and VST3 hosting
- **TypeScript** — musical logic, bundled with esbuild and run in Qt's JavaScript engine
- **Vitest** and **doctest** — unit tests for the logic and the native engine

## Contributors

- [maxtornblom](https://github.com/maxtornblom) — the boss
- [claude](https://github.com/claude) — hired hand
