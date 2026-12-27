#!/usr/bin/env bash
# Headless checks of the Qt UI: engine + logic + files + export (--check) and simulated mouse/keyboard on the rack, mixer and arrange.
# Usage: scripts/qt-tests.sh   (build first: see NATIVE_UI_PLAN.md)
set -u
cd "$(dirname "$0")/.."
BIN=${BIN:-native/build/app/phase}
LOGIC=--logic=native/app/data/logic.js
export QT_QPA_PLATFORM=offscreen ALSA_CONFIG_PATH=/dev/null PIPEWIRE_REMOTE=none   # (and not a sound from the speakers)
TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT
n=0
check() { # number, name, expected text in the output, args... (each check has its own empty settings folder)
  local id=$1 name=$2 want=$3; shift 3
  mkdir -p "$TMP/$id"
  local out; out=$(XDG_CONFIG_HOME="$TMP/$id" XDG_DATA_HOME="$TMP/$id" timeout 120 "$BIN" "$LOGIC" "$@" 2>&1); local code=$?
  if [ $code -eq 0 ] && grep -qE -- "$want" <<<"$out"; then echo "ok   $name"; else echo "FAIL $name (exit $code)"; echo "$out" | tail -8; fi >"$TMP/$id.txt"
}
run() { # three at a time (JOBS=4 for four), reported in order at the end
  n=$((n + 1))
  while [ "$(jobs -rp | wc -l)" -ge "${JOBS:-3}" ]; do wait -n; done
  check "$(printf %02d $n)" "$@" &
}
run "engine, files, autosave, export, notes, saved racks" "saved rack added" --check
run "rack: drag, zoom, cables, menus, list" "wheel on empty rack" --drag-test --fresh --sidebar=open
run "rack: marquee, multi-select, group drag, delete, duplicate" "multiselect: all ok" --multiselect-test --fresh
run "rack: hovering a cable lights both jacks" "cable hover: all ok" --cable-hover-test --fresh
run "dialog open: wheel does not zoom the rack" "(unchanged)" --dialog-wheel-test --fresh --dialog=settings
run "mixer: fader, pan, EQ, sends, reset, solo, meters, rack strips" "mixer: all ok" --mixer-test --fresh --size=1600x950 --panels=mixer "--run=phase.actions.randomizeAll('melodic')"
run "arrange: a clip takes its automation along" "automation point of the clip: bar 0.5 -> 3.5, after undo 0.5" --arrange-test --fresh --panels=arrange '--run=phase.song.autoArrangeSong()'
run "arrange: move, delete, loop, draw" "draw tool at the end of lane 0: clips [0-9]+ -> [0-9]+ .one more." --arrange-test --fresh --panels=arrange '--run=phase.song.autoArrangeSong()'
run "arrange: fades, rubber band, paste, snap, zoom, sections, headers, freehand" "arrange: all ok" --arrange-test --fresh --size=1400x860 --panels=arrange '--run=phase.song.autoArrangeSong()'
run "the hand and the song on one knob, slips, keys and hidden views" "hands: all ok" --hands-test --fresh --size=1600x950
run "automation: knob menu, lane click / drag / double-click / marquee" "automation: all ok" --automation-test --fresh --panels=racks,arrange
run "a new rack is shown whole" "fit: all ok" --fit-test --fresh --no-autosave --size=1400x860
run "views: the edges of Arrange can be dragged, views and tracks close and keep their height" "split: all ok" --split-test --fresh --no-autosave --size=1400x1000 --panels=racks,arrange '--run=phase.song.autoArrangeSong()'
run "acid panel: dial, switches, wave" "acid panel: all ok" --acid-test --fresh
run "module panels: knob, slider, switch, selector, step cells" "panels: all ok" --panel-test --fresh
run "top bar, random panel, module groups: clicks" "topbar: all ok" --topbar-test --fresh --size=1400x860
run "window: sound display switch, left column, views, voice buttons" "gui: all ok" --gui-test --fresh --sidebar=open
run "tips stand beside what they are about, the module pictures are sharp" "tips: all ok" --tip-test --fresh --no-autosave --size=1500x950 --sidebar=open
export PHASE_AUDITION_LOG=1 QT_ASSUME_STDERR_HAS_CONSOLE=1
run "update: button, dialog, never asked in a test" "update: all ok" --update-test --fresh --no-autosave
run "update: this program says that it starts" "^PHASE [0-9.]+ ok" --selftest
run "random: candidates heard, their roles mixed to about -14 LUFS" "mix kick .* hats .* bass .*whole -1[345]" "--render=$TMP/takes" --genres=minimal --takes=1 --bars=1 --seed=5 --audition=2
wait
cat "$TMP"/*.txt
! grep -q "^FAIL" "$TMP"/*.txt
