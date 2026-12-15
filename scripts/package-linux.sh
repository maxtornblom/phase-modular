#!/usr/bin/env bash
# Builds the Qt app in release mode and installs it into dist/phase-linux (program, logic bundle, desktop entry, icon),
# then makes dist/phase-linux.tar.gz. If linuxdeploy (+ its Qt plugin) is on PATH it also makes an AppImage that carries Qt.
set -euo pipefail
cd "$(dirname "$0")/.."
node scripts/bundle-logic.mjs native/app/data/logic.js
cmake -S native/app -B native/build/app -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build native/build/app
rm -rf dist/phase-linux && cmake --install native/build/app --prefix dist/phase-linux --component phase
tar -C dist -czf dist/phase-linux.tar.gz phase-linux
echo "wrote dist/phase-linux.tar.gz (needs Qt 6 installed on the machine)"
if command -v linuxdeploy >/dev/null; then
  QML_SOURCES_PATHS=native/app linuxdeploy --appdir dist/AppDir --plugin qt -e dist/phase-linux/bin/phase \
    -d native/app/packaging/phase.desktop -i native/app/packaging/phase.svg --output appimage
fi
