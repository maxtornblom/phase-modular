# PHASE modular

![PHASE modular screenshot](docs/screenshot.png)

Pick a genre, hit RANDOMIZE. PHASE wires up a rack of modules — drums, bass, lead, pad, sequencer, LFO, effects — procedurally, then plays it back in real time with no samples. The default engine is the Web Audio API in Electron; an experimental native C++/JUCE engine with VST3 hosting runs the same patches (see [Native engine](#native-engine-experimental)).

---

## Features

- **One-click generation** — RANDOMIZE builds a complete patch biased toward the selected genre
- **Modular rack** — drums, bass, lead, pad, sequencer, LFO, and effects modules connected by virtual cables
- **Add parts** — add individual modules (lead, pad, etc.) to an already-generated patch without regenerating everything
- **Lock modules** — lock any module before randomizing to keep it while everything else rebuilds
- **Genres** — 19 presets that set tempo, scale, drum and bass styles, lead modes and effects (see below)
- **Record** — record any number of bars to a lossless WAV file
- **Arrange** — build a track from parts (name, bars) with per-part mutes for drums, bass, lead and pad; AUTO-ARRANGE builds one from the rack; RECORD can capture the whole arrangement
- **Settings** — audio (output level, scheduler lookahead), generation defaults (startup genre, part length, harmony lock on RANDOMIZE), interface (knob sensitivity, cable style, meters, UI scale) and autosave
- **Save / load patches** — JSON patch files preserve the full rack state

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

## Modules

- **Drums** — kick, snare, clap, hi-hats with per-step velocity and swing
- **Bass** — oscillator + filter with styles: acid, rolling, sub, house, reese, stepbass, and more
- **Lead** — melodic voice with modes: melody, arp, riff, cell (Kraftwerk-style repeating phrase), plus optional FM for bell and metallic tones
- **Pad** — chord voice with sustain, pulse, or shimmer movement
- **Sequencer** — step sequencer for melodic or rhythmic patterns
- **LFO** — modulates filter cutoff, pitch, or volume on any target module
- **Effects** — delay, reverb, chorus, flanger, compressor, distortion, bitcrusher, lowpass and highpass filters

## Getting started

```bash
git clone https://github.com/maxtornblom/phase-modular.git
cd phase-modular
npm install
npm run dev
```

Requires Node 18+ and a Chromium-compatible environment for the Web Audio API.

## Scripts

| Command | Description |
|---------|-------------|
| `npm run dev` | Start Electron in development mode with hot reload |
| `npm run build` | Type-check and build the renderer |
| `npm run test` | Run the Vitest unit suite |
| `npm run selftest` | Build and run the in-app self-test (audio render check) |
| `npm run native:configure` / `native:build` / `native:dev` | Configure, build and run the native JUCE engine |
| `npm run dist:linux` | Package for Linux (AppImage, deb, pacman, tar.gz) |
| `npm run dist:win` | Package for Windows (NSIS installer + portable) |

## Native engine (experimental)

A C++20 / JUCE 8 build of PHASE runs the same React UI inside a JUCE web view and replaces Web Audio with a native engine. Every module, effect and the master bus is ported; the native render matches the Web Audio engine to within about 1 dB of level on all 19 genre presets.

- **VST3 hosting** — load a plugin, route a module's notes to it, open its editor. Plugin audio is mixed in after the engine.
- **Faster-than-realtime export** — native WAV export renders offline with progress and cancel.
- **Layout** — `native/core` is the audio engine (no JUCE dependency, doctest suite), `native/app` the JUCE shell, bridge and plugin host, `native/plugins` a test synth. The UI talks to either engine through the `EngineClient` interface in `src/engine-client`.

```bash
npm run native:configure   # first time; fetches JUCE (needs a C++20 compiler, Ninja, CMake and JUCE's Linux GTK/WebKit dev packages)
npm run native:build
npm run native:dev         # builds, then opens the app against the Vite dev server (run `npm run dev:web` first)
ctest --test-dir native/build/debug   # core tests, allocation guard and the hosting test
```

Useful flags for `PHASE Native`: `--webui-dir=dist` (serve a built UI), `--bridge-selftest[=ui]`, `--load-plugin=<path to .vst3>` with `--route=<module id or type>`, `--no-audio`, `--ephemeral`.

Web Audio parity checks: `npx electron . --selftest --parity=<genres> --bars=4` exports the Web Audio render to `selftest-output/`, then `PHASE_PARITY_DIR=selftest-output native/build/core/phase_core_tests -tc="Presets: native render vs*"` compares it with the native render.

The native engine is not packaged or released yet, and the JUCE license (AGPLv3 or commercial) has to be settled before a native binary is distributed.

## Stack

- **Electron 33** — desktop shell
- **Vite 5 + React 18 + TypeScript** — renderer
- **Web Audio API** — all synthesis, no samples
- **Vitest** — unit tests for the generation core
- **C++20 + JUCE 8** — optional native engine and VST3 host (experimental)
