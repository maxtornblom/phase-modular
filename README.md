# PHASE modular

![PHASE modular screenshot](docs/screenshot.png)

A generative modular synthesizer that builds and plays a full electronic music machine from a single button press. Each patch is a rack of interconnected modules — drums, bass, lead, pad, sequencer, LFO, effects — wired together procedurally and shaped by a chosen genre.

Built with Electron, Vite, React, TypeScript, and the Web Audio API.

---

## Features

- **One-click generation** — RANDOMIZE builds a complete patch biased toward the selected genre
- **Modular rack** — drums, bass, lead, pad, sequencer, LFO, and effects modules connected by virtual cables
- **Add parts** — add individual modules (lead, pad, etc.) to an already-generated patch without regenerating everything
- **Lock modules** — lock any module before randomizing to keep it while everything else rebuilds
- **Genres** — Techno, House, Acid, Melodic, Ambient, DnB, UK Garage, EBM, Big Beat, Krautrock
- **Live playback** — real-time synthesis via Web Audio API, no samples
- **WAV export** — render any number of bars to a lossless WAV file
- **Save / load patches** — JSON patch files preserve the full rack state

## Genres

| Genre | Character |
|-------|-----------|
| Techno | Hard kicks, sparse pads, minor scales |
| House | Swung grooves, chord stabs, 4/4 bass |
| Acid | TB-303-style slides, resonant filter sweeps |
| Melodic | Open harmonics, evolving pads, legato leads |
| Ambient | Slow movement, wide reverb, no drums |
| DnB | 170 BPM, reese bass, jungle breakbeats |
| UK Garage | Swung 2-step, syncopated stepbass |
| EBM | Rigid 4/4, industrial pulse bass, cold leads |
| Big Beat | Compressed breaks, distorted riffs |
| Krautrock | Motorik grid, Kraftwerk-style repeating cell melodies |

## Modules

- **Drums** — kick, snare, clap, hi-hats with per-step velocity and swing
- **Bass** — oscillator + filter with styles: acid, rolling, sub, house, reese, stepbass, and more
- **Lead** — melodic voice with modes: melody, arp, riff, cell (Kraftwerk-style repeating phrase)
- **Pad** — chord voice with sustain, pulse, or shimmer movement
- **Sequencer** — step sequencer for melodic or rhythmic patterns
- **LFO** — modulates filter cutoff, pitch, or volume on any target module
- **Effects** — delay, reverb, compressor, distortion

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
| `npm run dist:linux` | Package for Linux (AppImage, deb, pacman, tar.gz) |
| `npm run dist:win` | Package for Windows (NSIS installer + portable) |

## Stack

- **Electron 33** — desktop shell
- **Vite 5 + React 18 + TypeScript** — renderer
- **Web Audio API** — all synthesis, no samples
- **Vitest** — unit tests for the generation core
