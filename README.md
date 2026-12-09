# PHASE — generative modular techno machine

A desktop app for building an autonomous electronic music machine out of modules (drums, bass, lead,
pad, sequencer, LFO and effects) patched together with virtual cables. Press **PLAY** and it plays
continuously and keeps evolving. Turn knobs while it runs, lock what you like, and **RANDOMIZE** the rest.

All sound is synthesized procedurally with the Web Audio API. It uses no samples.

## Run

```bash
npm install
npm run dev          # Vite + Electron with hot reload
npm run build && npm start   # production build in Electron
npm run dev:web      # browser only (http://localhost:5199), uses download/upload for files
```

## Test

```bash
npm test             # unit tests: theory, generators, setup builder, locks, serialization, WAV
npm run selftest     # end-to-end, inside the real Electron app and audio engine (see below)
```

`selftest` builds the app, starts Electron hidden, and runs these checks against the live engine and the rendered UI:

| Check | How it is verified |
|---|---|
| PLAY generates continuous music | master RMS sampled every 50 ms for 4 s, at least 90% of windows audible |
| Modules stay synchronized | every drum/bass event lands within 0.5 ms of the master 16th grid, and step indices agree |
| RANDOMIZE gives different results | 4 randomizations give 4 distinct setups, and audio keeps playing |
| Locks hold | a locked drum module is byte-identical after 5 randomizations, and still clocked and routed |
| Cables route audio and clock | unpatching the output silences the audio; unpatching the clock stops the drum triggers |
| Parameters work live | bass cutoff 150 Hz → 5 kHz moves the spectral centroid; master volume 0 → silence |
| Every effect works | each of the 7 effects passes and processes audio (bitcrusher runs in an AudioWorklet) |
| Save/load is complete | a serialized and re-loaded patch is deep-equal and plays |
| WAV export | header, frame count (exact to the sample) and non-silent content |
| UI interactions | real pointer events: drag cables (invalid ones refused), turn knobs, move modules, click to unpatch |
| No scheduler stalls | no steps dropped during the whole run |

Results go to stdout. The exported WAV is written to `selftest-output/export.wav`. The packaged
`release/win-unpacked/PHASE.exe --selftest` and the Linux build (`phase-modular --selftest`) run the same suite.

## Package

```bash
npm run dist:win     # NSIS installer + portable exe   → release/
npm run dist:linux   # AppImage, pacman (Arch), deb, tar.gz → release/
```

Build the Linux packages **on Linux**. AppImage and pacman need Linux tooling, and archives built on
Windows lose their executable bits. On Arch, install with `sudo pacman -U release/phase-modular-*.pacman`.
If your distro forbids unprivileged user namespaces, the AppImage may need `--no-sandbox`.

## Using it

* **Add modules** by clicking or dragging them from the left panel.
* **Patch** by dragging from a jack to a compatible jack; compatible targets light up. Dragging a patched
  input picks its cable up again. Click a cable to remove it.
* **Cable colours:** orange = audio, cyan = notes, violet = modulation, green = clock.
* Generators only play when a **Clock** is patched into their `CLK` input. A `NOTE` input overrides a
  synth's own pattern, so a sequencer can play the lead, or the drums in `Drums` mode.
* Panel header buttons: new pattern, randomize module, **lock**, duplicate, delete.
* The step grids are editable: click a step to toggle it.
* **Top bar:** BPM, swing and groove (drag or scroll), key and scale, and the chord progression (click to
  regenerate, lock icon to keep key/scale/chords through RANDOMIZE). Changing the **genre** generates a
  machine in that style. Locked modules are kept.
* Click a chord in a Pad panel to step it through the scale (right-click or Shift steps back), and click `Nb`
  to change bars per chord.
* **WAV:** records the chosen number of bars from the next downbeat, sample-accurately, then asks where to save.
* **Keys:** `Space` play/stop · `R` randomize · `Del` delete module · `Ctrl+D` duplicate · `Ctrl+S` / `Ctrl+O` save / load.
* Wheel zooms around the cursor. Drag the background to pan. **FIT** frames everything.

## Architecture

```
src/core/      pure, serializable model (no Web Audio, no React): unit-tested
  types.ts         Patch / ModuleState / Cable / patterns
  moduleSpecs.ts   every module's ports, params and panel geometry
  theory.ts rng.ts genres.ts patch.ts
  generate/        drum + melodic pattern generators, genre-aware param randomizer,
                   setup builder (wiring, effect chains, layout, lock preservation)
src/engine/    real-time audio engine (no React)
  Engine.ts        AudioContext owner; reconciles the live graph against each patch (diffs
                   modules and cables), so edits never stop playback
  Transport.ts     lookahead scheduler (250 ms horizon), pumped by an AudioWorklet heartbeat,
                   never setInterval; every 16th is scheduled at an exact AudioContext time
  modules/         drums, bass, lead, pad, sequencer, clock, LFO, effects (one class each)
  synth/           procedural drum voices, DSP helpers (shapers, impulse responses, ADSR)
  worklets/        clock heartbeat, bitcrusher, sample-accurate recorder (AudioWorklet)
  MasterBus.ts     low/high cut → drive → glue compressor → limiter → volume → analyser
  wav.ts           16-bit PCM encoder
src/state/     store (useSyncExternalStore), actions, engine binding, file IO, preset library
src/ui/        React: workspace (pan/zoom, cables, panels), knobs, widgets, top/side/bottom bars
electron/      main process (window, native dialogs, self-test runner) + sandboxed preload bridge
```

**Signal model.** Audio and modulation cables are real Web Audio connections. Modulation goes into
filter `detune` (±2 octaves) or oscillator pitch. Clock and note cables are routing tables: the
transport ticks Clock modules, which tick whatever they are patched to. Generators emit note events to
their `NOTE` outputs synchronously, so everything shares one sample-accurate timeline.

**Musical coherence.** Patterns store scale degrees relative to the current chord, not absolute
notes. That keeps key, scale and progression changes, and randomizing around locked parts, in key.
Each pattern step has an *importance* weight. The DENS knob thins or fills a pattern deterministically,
and PROB adds randomness on top. Patterns evolve at runtime (mutations, fills, drifting back toward
the saved base), while the saved base pattern stays untouched for save/load and locks.
