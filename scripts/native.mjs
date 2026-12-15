// The PHASE workflow. Usage: node scripts/native.mjs <command>
//   build     bundle the TypeScript logic and build the Qt app (Release) into native/build/app
//   start     build, then run the app
//   test      the engine's own tests (native/core) and the VST3 hosting test, through ctest
//   package   build and archive the Linux app (scripts/package-linux.sh)
import { spawnSync } from 'node:child_process';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const [command] = process.argv.slice(2);
const appDir = join(root, 'native', 'build', 'app');

function run(cmd, args, opts = {}) {
  const r = spawnSync(cmd, args, { stdio: 'inherit', cwd: root, ...opts });
  if (r.status !== 0) process.exit(r.status ?? 1);
}

function build() {
  run('node', ['scripts/bundle-logic.mjs', 'native/app/data/logic.js']);
  run('cmake', ['-S', 'native/app', '-B', appDir, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release']);
  run('cmake', ['--build', appDir]);
}

switch (command) {
  case 'build':
    build();
    break;
  case 'start':
    build();
    run(join(appDir, 'phase'), process.argv.slice(3));
    break;
  case 'test': {
    const dir = join(root, 'native', 'build', 'release');
    run('cmake', ['--preset', 'release'], { cwd: join(root, 'native') });
    run('cmake', ['--build', dir, '-j']);
    run('ctest', ['--test-dir', dir, '--output-on-failure']);
    break;
  }
  case 'package':
    run('bash', ['scripts/package-linux.sh']);
    break;
  default:
    console.error('usage: node scripts/native.mjs build | start | test | package');
    process.exit(2);
}
