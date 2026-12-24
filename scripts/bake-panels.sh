#!/usr/bin/env bash
# Photographs every module panel for the module list (native/app/panels/*.jpg). Run it after changing how panels look, then build again.
# Usage: scripts/bake-panels.sh [path of the phase program]
set -eu
cd "$(dirname "$0")/.."
BIN=${1:-native/build/app/phase}
TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT
mkdir -p native/app/panels
XDG_CONFIG_HOME=$TMP XDG_DATA_HOME=$TMP QT_QPA_PLATFORM=${QT_QPA_PLATFORM:-xcb} timeout 170 "$BIN" --logic=native/app/data/logic.js --fresh --no-autosave --theme=dark --size=1500x1000 --bake-panels=native/app/panels
