# PHASE modular

![PHASE modular screenshot](docs/screenshot.png)

Pick a genre, hit RANDOMIZE. PHASE wires up a rack of modules — drums, bass, lead, pad, sequencer, LFO, effects — procedurally, then plays it back in real time with no samples. PHASE is a native app: a C++20 audio engine on JUCE 8 with VST3 hosting, and the React UI inside a web view. The old Electron + Web Audio build is deprecated (see [Legacy Electron build](#legacy-electron-build)).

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

Requires Node 20+, CMake 3.22+, Ninja and a C++20 compiler (GCC 12+/Clang 15+). On Linux install the JUCE build dependencies first:

```bash
# Debian/Ubuntu
sudo apt install ninja-build libasound2-dev libjack-jackd2-dev libgtk-3-dev libwebkit2gtk-4.1-dev \
  libfreetype-dev libfontconfig1-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libgl1-mesa-dev

git clone https://github.com/maxtornblom/phase-modular.git
cd phase-modular
npm install
npm run dev          # builds the native app (first run fetches JUCE) and opens it against the Vite dev server
```

## Scripts

| Command | Description |
|---------|-------------|
| `npm run dev` | Native app against the Vite dev server (hot reload) |
| `npm run build` | Build the web UI and the native app (debug) |
| `npm run start` | Build and run the native app in release mode with the embedded UI |
| `npm test` | Vitest unit suite (generation core, protocol) |
| `npm run test:native` | Native core tests, allocation guard and the VST3 hosting test (ctest) |
| `npm run selftest` | Run the in-app end-to-end self-test on the native engine |
| `npm run dist` | Release build archived to `native/build/release/packages/phase-<version>-<os>-<arch>.tar.gz` (`.zip` on Windows) |
| `npm run dev:web` / `build:ui` | Web UI only (Vite dev server / type-check + build) |

CI (`.github/workflows/ci.yml`) runs the unit tests, builds and tests the native app on Linux, uploads the package, and attaches it to a GitHub release when a `v*` tag is pushed. The Windows build is not in CI for now (it compiled once in CI and the CMake/WebView2 changes are kept, but the app is untested on Windows).

## Native engine

`native/core` is the audio engine (no JUCE dependency, doctest suite, allocation-guarded audio thread), `native/app` the JUCE shell, bridge and plugin host, `native/plugins` a test synth. The UI talks to the engine through the `EngineClient` interface in `src/engine-client`. Every module, effect and the master bus is ported; the native render matches the old Web Audio engine to within about 1 dB of level on all 19 genre presets.

- **VST3 hosting** — load a plugin, route a module's notes to it, open its editor. Plugin audio is mixed in after the engine.
- **Faster-than-realtime export** — WAV export renders offline with progress and cancel.

Useful flags for `PHASE Native`: `--webui-dir=dist` (serve a built UI), `--bridge-selftest[=ui]`, `--load-plugin=<path to .vst3>` with `--route=<module id or type>`, `--no-audio`, `--ephemeral`.

JUCE is AGPLv3 or commercially licensed; the license for distributed native binaries is not settled yet.

## Legacy Electron build

The Electron + Web Audio build still exists as a fallback and as the reference for parity checks, but it is deprecated and gets no new features. It runs with `npm run legacy:dev`, `legacy:start`, `legacy:selftest` and packages with `legacy:dist:linux` / `legacy:dist:win`.

Web Audio parity checks against the native engine: `npm run build:ui && npx electron . --selftest --parity=<genres> --bars=4` exports the Web Audio render to `selftest-output/`, then `PHASE_PARITY_DIR=selftest-output native/build/core/phase_core_tests -tc="Presets: native render vs*"` compares it with the native render.

## Stack

- **C++20 + JUCE 8** — native audio engine, VST3 host and app shell; all synthesis, no samples
- **Vite 5 + React 18 + TypeScript** — UI, shown in the JUCE web view
- **Vitest** and **doctest** — unit tests for the generation core and the native engine
- **Electron 33 + Web Audio** — legacy build, deprecated
