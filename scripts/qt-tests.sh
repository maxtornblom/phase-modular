#!/usr/bin/env bash
# Headless checks of the Qt UI: engine + logic + files + export (--check) and simulated mouse/keyboard on the rack, mixer and arrange.
# Usage: scripts/qt-tests.sh   (build first: see NATIVE_UI_PLAN.md)
set -u
cd "$(dirname "$0")/.."
BIN=native/build/app/phase
LOGIC=--logic=native/app/data/logic.js
export QT_QPA_PLATFORM=offscreen
fail=0
run() { # name, expected text in the output, args...
  local name=$1 want=$2; shift 2
  local out; out=$(timeout 120 "$BIN" "$LOGIC" "$@" 2>&1); local code=$?
  if [ $code -eq 0 ] && grep -qE -- "$want" <<<"$out"; then echo "ok   $name"; else echo "FAIL $name (exit $code)"; echo "$out" | tail -8; fail=1; fi
}
run "engine, files, autosave, export, notes, saved racks" "saved rack added" --check
run "rack: drag, zoom, cables, menus, list" "wheel on empty rack" --drag-test --fresh
run "rack: marquee, multi-select, group drag, delete, duplicate" "multiselect: all ok" --multiselect-test --fresh
run "rack: hovering a cable lights both jacks" "cable hover: all ok" --cable-hover-test --fresh
run "dialog open: wheel does not zoom the rack" "(unchanged)" --dialog-wheel-test --fresh --dialog=settings
run "mixer: fader, on/off, solo" "clicked again: off = 0" --mixer-test --fresh --panels=mixer
run "arrange: move, delete, loop, draw" "draw tool at the end of lane 0: clips ([0-9]+) -> " --arrange-test --fresh --panels=arrange '--run=phase.song.autoArrangeSong()'
exit $fail
