// The standard PHASE workflow: the native JUCE app. Usage: node scripts/native.mjs <command> [--release]
//   build      build the web UI (dist/) and the native app
//   dev        Vite dev server + native app pointed at it (hot reload)
//   start      run the built native app (embedded UI)
//   selftest   run the in-app self-test (src/selftest.ts) on the native engine; exit code = result
//   test       core + hosting tests (ctest)
//   package    build a release and archive it (native/build/release/packages/phase-<version>-<os>-<arch>.tar.gz|zip)
import { spawn, spawnSync } from 'node:child_process';
import { existsSync, mkdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { createRequire } from 'node:module';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const [command, ...flags] = process.argv.slice(2);
const preset = command === 'package' || flags.includes('--release') ? 'release' : 'debug';
const buildDir = join(root, 'native', 'build', preset);
const win = process.platform === 'win32';
const cfg = win ? ['--config', preset === 'release' ? 'Release' : 'Debug'] : [];

function run(cmd, args, opts = {}) {
  const r = spawnSync(cmd, args, { stdio: 'inherit', cwd: root, shell: win, ...opts });
  if (r.status !== 0) process.exit(r.status ?? 1);
}

function buildUi() {
  run('npm', ['run', 'build:ui']);
}

function buildNative() {
  if (!existsSync(join(buildDir, 'CMakeCache.txt'))) run('cmake', ['--preset', preset], { cwd: join(root, 'native') });
  run('cmake', ['--build', buildDir, '--target', 'PhaseNative', ...cfg, '-j']);
}

function appPath() {
  const dir = join(buildDir, 'app', 'PhaseNative_artefacts', preset === 'release' ? 'Release' : 'Debug');
  return join(dir, win ? 'PHASE Native.exe' : 'PHASE Native');
}

switch (command) {
  case 'build':
    buildUi();
    buildNative();
    break;
  case 'start':
    buildUi();
    buildNative();
    run(appPath(), flags.filter((f) => f !== '--release'));
    break;
  case 'dev': {
    const { createServer } = await import('vite');
    buildNative();
    const server = await createServer();
    await server.listen();
    const url = server.resolvedUrls.local[0];
    console.log(`vite ready at ${url}`);
    const child = spawn(appPath(), [`--dev-url=${url}`], { stdio: 'inherit' });
    child.on('exit', async (code) => {
      await server.close();
      process.exit(code ?? 0);
    });
    break;
  }
  case 'selftest': {
    buildUi();
    buildNative();
    const dir = join(buildDir, 'selftest');
    mkdirSync(dir, { recursive: true });
    const js = join(dir, 'run.js');
    writeFileSync(js, 'window.__phaseSelfTest()\n');
    run(appPath(), [`--webui-dir=${join(root, 'dist')}`, '--ephemeral', `--run-js=${js}`, '--quit-after=300']);
    break;
  }
  case 'test':
    buildNative();
    run('cmake', ['--build', buildDir, ...cfg, '-j']);
    run('ctest', ['--test-dir', buildDir, '--output-on-failure', ...(win ? ['-C', preset === 'release' ? 'Release' : 'Debug'] : [])]);
    break;
  case 'package':
    buildUi();
    buildNative();
    {
      const { version } = JSON.parse(readFileSync(join(root, 'package.json'), 'utf8'));
      const name = `phase-${version}-${process.platform}-${process.arch}`;
      const stage = join(buildDir, 'packages', name);
      rmSync(stage, { recursive: true, force: true });
      run('cmake', ['--install', buildDir, '--component', 'phase_app', '--prefix', stage, ...(win ? ['--config', 'Release'] : [])]);
      const archive = join(buildDir, 'packages', win ? `${name}.zip` : `${name}.tar.gz`);
      run('cmake', ['-E', 'tar', win ? 'cf' : 'czf', archive, ...(win ? ['--format=zip'] : []), '--', name], { cwd: join(buildDir, 'packages') });
      console.log(`package: ${archive}`);
    }
    break;
  default:
    console.error('usage: node scripts/native.mjs build|dev|start|selftest|test|package [--release]');
    process.exit(2);
}
