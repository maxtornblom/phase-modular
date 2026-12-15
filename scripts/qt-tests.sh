#!/usr/bin/env bash
# Headless checks of the Qt UI: engine + logic + files + export (--check) and simulated mouse/keyboard on the rack, mixer and arrange.
# Usage: scripts/qt-tests.sh   (build first: see NATIVE_UI_PLAN.md)
set -u
cd "$(dirname "$0")/.."
BIN=native/build/qt-proto/phase_qt_proto
LOGIC=--logic=native/qt-proto/data/logic.js
export QT_QPA_PLATFORM=offscreen
fail=0
run() { # name, expected text in the output, args...
  local name=$1 want=$2; shift 2
  local out; out=$(timeout 120 "$BIN" "$LOGIC" "$@" 2>&1); local code=$?
  if [ $code -eq 0 ] && grep -qE -- "$want" <<<"$out"; then echo "ok   $name"; else echo "FAIL $name (exit $code)"; echo "$out" | tail -8; fail=1; fi
}
run "engine, files, autosave, export" "export stems" --check
run "rack: drag, cables, menus, list" "cable click: right-click menu 1, left-click removed it" --drag-test --fresh
run "mixer: fader, on/off, solo" "clicked again: off = 0" --mixer-test --fresh --panels=mixer
run "arrange: move, delete, loop, draw" "draw tool at the end of lane 0: clips ([0-9]+) -> " --arrange-test --fresh --panels=arrange '--run=phase.song.autoArrangeSong()'
exit $fail
