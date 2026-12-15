# PHASE native UI plan (Qt 6 / QML)

> **Status: done.** The Qt UI replaced the React web UI, which was removed (see the commit history before "Remove the web UI" for the old code). The app now lives in `native/app`. The notes below are the plan and the progress log as it was written.

Goal: replace the web UI (React in a WebKitGTK web view) with a native Qt Quick UI that draws on the GPU, looks the
same "kinda", and stays smooth while playing. Free and open source (AGPLv3, see LICENSE), so Qt's LGPL/GPL is fine.

## Why

- The web view is the bottleneck on Linux: measured 21 fps playing before the shadow fix, ~50 after, vs 60 steady when
  nothing plays. Chromium in a browser is smooth. More CSS trimming helps, but the renderer stays the limit.
- Native also removes the JSON bridge (the UI reads engine state directly), the WebKitGTK/WebView2 dependency, and
  makes a plugin window (VST3/AU) simpler later.

## What stays

- `native/core` (engine, DSP, tests). It has no JUCE dependency, so it links straight into a Qt app.
- The logic in TypeScript: `src/core` (1.7k lines), `src/core/generate` (0.8k), `src/state` (0.95k),
  `src/engine-client` protocol/scenes (0.5k), plus 1.1k lines of vitest tests. ~4k lines, with the musical rules
  (genres, patterns, arrangement, undo) that the selftest checks. Do not rewrite it if it can be avoided (below).
- The design: layout, colours, module list, workflow.

## What is rebuilt

- ~3.2k lines of React/TSX and ~2.3k lines of CSS become QML: top bar, side bar + rail, panels, rack canvas
  (modules, cables, knobs, drum grid, zoom/pan), rack tabs, mixer, arrange, context menus, welcome, export dialog,
  settings, light/dark theme.
- `native/app` (3k lines C++): the web view, JSON codec and bridge are replaced by direct calls. Audio device,
  export and plugin hosting glue are kept.

## Architecture decisions

1. **App shell**: a Qt Quick application (C++ `main`, QML UI). Qt owns the event loop and the window.
2. **Logic layer, two options** (decide after the prototype):
   - **A (recommended): keep the TypeScript logic.** Bundle `src/core` + `src/state` (no DOM) into one JS file with
     esbuild (target ES2019), load it in Qt's JS engine, and expose the store to QML through a small C++ wrapper.
     Saves ~4k lines of porting and keeps vitest as the test suite. Needs shims for the few browser APIs in
     `settings`, `autosave`, `files` (localStorage, file dialogs).
   - **B: port to C++.** Faster at runtime, one language, but weeks of work and the generators must stay
     bit-identical (the parity tests exist). Only if A has a real problem.
3. **Engine link**: UI calls `phase::Engine` directly (`setSnapshot`, `play(resume)`, `stop`, telemetry accessors).
   Patch conversion (`toEnginePatch`, scenes, master chain, loop) stays in the logic layer; a small C++ function turns
   its JSON result into `PatchSnapshot` (the existing `ProtocolCodec::decodePatch` can be reused almost as is).
4. **Audio device**: the existing `EngineHost` uses JUCE `AudioDeviceManager`. Prototype question: can JUCE audio
   modules run inside a Qt app (needs `juce::ScopedJuceInitialiser_GUI`, no JUCE windows)? If it is painful,
   replace with miniaudio/RtAudio (MIT) and keep JUCE only for plugin hosting later.
5. **Rack drawing**: QML items for modules (rectangles, text), `QtQuick.Shapes` for cables (GPU curve renderer),
   a custom `Knob` component. Zoom/pan on one parent item with `layer.enabled` off (avoid offscreen textures).
   Fallback if item count hurts: one custom `QQuickItem` drawing all cables in a scene graph node.
6. **Keep the web UI building** until the Qt UI reaches parity, so nothing regresses (separate CMake target).
7. **Look**: flat borders, no blurred shadows (that was the web view's cost; Qt is fine with soft shadows via
   `MultiEffect` but use sparingly). Fonts bundled so labels match on every OS.

## Phases

| # | Phase | Time | Done when |
|---|---|---|---|
| 0 | **Prototype / go-no-go** | 2-3 days | Qt window + real engine playing; 20 modules and 40 cables drawn and animating with step lights; zoom/pan; fps measured against the web view (~50 fps) and JUCE audio runs next to the Qt event loop. |
| 1 | Shell + logic bridge | 1 week | Logic bundle loads in the JS engine; store exposed to QML; `setPatch` and transport work from QML; settings, theme, undo/redo wired; vitest still passes. |
| 2 | Rack | 2 weeks | Modules from the spec table, knobs, selects, drum grid, step strips, cables with drag/unplug, zoom/pan/fit/hand tool, rack tabs, master chain view, module context menus. |
| 3 | Mixer + Arrange | 1.5 weeks | Strips with faders/meters/solo/off, variations, add-part column; lanes, clips, draw/cut/select, loop region, variation clips + glides. |
| 4 | Chrome + dialogs | 1 week | Top bar rows, side bar (modules/presets), welcome, export, settings incl. audio devices, context menus, shortcuts, file open/save. |
| 5 | Polish + parity | 1-2 weeks | Selftest ported to run against the Qt app (same checks), dark/light themes match, packaging for Linux (and Windows/macOS later), old web UI target retired. |

Total: about 7-9 weeks full time for one person; less with the logic kept in TypeScript (option A).

## Risks

- **JUCE audio next to Qt's event loop** (phase 0). Mitigation: miniaudio/RtAudio.
- **JS engine limits** (option A): Qt's V4 engine is ES2020-capable but not as fast as V8. State changes are small
  (patch edits), generators run on button press, so this should be fine; measure `randomizeAll` and `buildScenes`.
- **Many QML items** in a big rack: batch with one scene graph, avoid per-item `layer`/effects, measure in phase 0.
- **Slower iteration** than React hot reload: use QML live reload (`qml --live` style) and keep logic in TS.
- **Contributors**: Qt/QML has fewer drive-by contributors than web UIs. Keep the QML plain and documented.
- **Plugin editors** (hosted VST3 windows) need a native window; handle in a later phase.

## Open questions for the owner

1. Logic layer: keep TypeScript in Qt's JS engine (A, faster) or port to C++ (B)?
2. Keep the web UI as a fallback build until parity? (Recommended: yes.)
3. Target platforms for the first release: Linux only, or Linux + Windows + macOS?
4. Is a VST3/AU plugin version a goal? It changes how the UI window must be built.

## Progress

- **Phase 0 done (go).** `native/app/`: Qt window + real engine + JUCE audio device (no underruns), modules,
  cables (GPU curves), activity lights, zoom/pan. Measured on the real display while playing: 95-100 fps, 0 slow
  frames, with 10 modules (23% of one core) and with 32 modules + ~560 knob-like items (82% of one core, redraw forced
  every frame). The web view managed about 50 fps (21 before the shadow fix).
- **Phase 1 mostly done.** The TypeScript logic bundle (`node scripts/bundle-logic.mjs`, 100 KB, no DOM) runs inside
  Qt's JavaScript engine: actions take 0-2 ms, the first full update 57 ms. The window now has Random/Variation/Undo/Redo,
  genre chips and shortcuts (Space, Ctrl+Z, Ctrl+Y, R, N), all calling the real actions. Decisions taken (defaults,
  change if you disagree): logic stays TypeScript in the JS engine; web UI stays as a fallback; Linux first; plugin
  later. Qt's JS engine needs ES2016 output and a defined `globalThis` (both handled).
- **Phase 1 finished:** localStorage shim backed by QSettings, autosave + restore on launch, New/Open/Save.
- **Phase 2 done:** knobs, selects (popup list), toggles, drum grid, step strips, LFO/compressor meters, chord strip,
  module and cable dragging (lift, reconnect, click or right-click a cable), selection, module menu, Delete/Ctrl+D,
  module list (click or drag onto the rack), rack tabs with on/off/solo, master chain, Parts row with mode, Random knobs, Clear.
- **Phase 3 done:** panel shell (icon rail, Ctrl+1/2/3, Shift adds, Tab cycles, draggable dividers), Mixer (strips with
  dB fader + meter, variations, on/off, solo, add part, Master with held peak, Chain), Arrange (sections, lanes, clips:
  select/move/Alt-copy/trim/draw/cut/delete/duplicate/copy-paste/arrows, variations and glides, loop region on the ruler,
  playhead, auto-arrange, zoom).
- **Phase 4 done:** top bar (BPM, swing, groove drag fields, key, scale, chords with lock), Export dialog (mix WAV,
  part stems, MIDI; offline render on a thread with progress and cancel), Settings dialog (audio driver, device, sample rate,
  buffer, output level, export length, generation and file options), Welcome screen (new, random, open, recent racks and
  demos with thumbnails, show at startup), light/dark theme (`Theme.qml` singleton, remembered), hover help on knobs and jacks.
- **Tests:** `scripts/qt-tests.sh` runs them all headless: `--check` (engine, logic, save/open, autosave, export), `--drag-test`,
  `--mixer-test`, `--arrange-test` (simulated mouse/keys); plus `--shot`, `--fps`, `--dialog=export|settings|welcome`, `--theme=light`.
- **Phase 5 so far:** side bar genre presets and "My presets", knob sensitivity / cable style / meter settings, Linux packaging (`scripts/package-linux.sh`: install tree + tar.gz, AppImage when linuxdeploy is present; the app finds its logic bundle by itself).
- **Left:** retiring the web UI (after you have used the Qt app for a while), Windows/macOS builds, the remaining web-app TODO items (per-part meters/pan, sidechain duck, 24-bit export, rack comments, tidy cables).
  sensitivity/cable style settings, retiring the web UI, the remaining web-app TODO items.

## Run the prototype

```
node scripts/bundle-logic.mjs native/app/data/logic.js
cmake -S native/app -B native/build/app -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build native/build/app
native/build/app/phase --logic=native/app/data/logic.js     # real logic, random racks
native/build/app/phase native/app/data/big.json --knobs --play --fps=6   # speed test
```

## Next step

Phase 0 prototype in `native/app/` (own CMake target, does not touch the working app). Qt 6.12 (base, declarative,
svg, shadertools) is already installed on this machine.
