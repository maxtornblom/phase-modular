// @ts-nocheck (the project has no types for node)
import { spawnSync } from 'node:child_process';
import { copyFileSync, existsSync, mkdirSync, mkdtempSync, readdirSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { expect, it } from 'vitest';

const runner = ['/usr/lib/qt6/bin/qmltestrunner', '/usr/lib/x86_64-linux-gnu/qt6/bin/qmltestrunner'].find((f) => existsSync(f));

// (only where Qt's test runner is installed)
it.skipIf(!runner)('Arrange holds nothing any more when its parts or sections change under a drag', { timeout: 60000 }, () => {
  const dir = mkdtempSync(join(tmpdir(), 'phase-arrange-'));
  try {
    const from = resolve(__dirname, '../native/app');
    mkdirSync(join(dir, 'app'));
    for (const f of readdirSync(from)) if (/\.(qml|mjs)$/.test(f)) copyFileSync(join(from, f), join(dir, 'app', f));
    writeFileSync(join(dir, 'app/qmldir'), ['Prefs', 'Help', 'Theme', 'Skin'].map((s) => `singleton ${s} 1.0 ${s}.qml\n`).join('') + 'ArrangePanel 1.0 ArrangePanel.qml\n');
    copyFileSync(resolve(__dirname, 'qml/tst_arrangedrag.qml'), join(dir, 'tst_arrangedrag.qml'));
    const env = { ...process.env, QT_QPA_PLATFORM: 'offscreen', XDG_CONFIG_HOME: join(dir, 'config'), XDG_DATA_HOME: join(dir, 'data'), XDG_CACHE_HOME: join(dir, 'cache') };
    const r = spawnSync(runner!, ['-input', join(dir, 'tst_arrangedrag.qml'), '-o', '-,txt'], { env, encoding: 'utf8', timeout: 50000 });
    expect(r.status, r.stdout + r.stderr).toBe(0);
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});
