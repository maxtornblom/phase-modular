// Bundles src/logic/entry.ts into one plain script for the Qt app's JavaScript engine (React is stubbed: the store
// only uses it for UI hooks). Usage: node scripts/bundle-logic.mjs [out.js]
import { build } from 'esbuild';
import { mkdirSync, writeFileSync } from 'node:fs';
import { dirname } from 'node:path';

const out = process.argv[2] ?? 'native/qt-proto/data/logic.js';
mkdirSync(dirname(out), { recursive: true });
const reactStub = {
  name: 'react-stub',
  setup(b) {
    b.onResolve({ filter: /^react$/ }, () => ({ path: 'react-stub', namespace: 'stub' }));
    b.onLoad({ filter: /.*/, namespace: 'stub' }, () => ({ contents: 'export const useSyncExternalStore = () => { throw new Error("React hooks are not available in the logic bundle"); };', loader: 'js' }));
  },
};
const r = await build({ entryPoints: ['src/logic/entry.ts'], bundle: true, format: 'iife', target: 'es2016', outfile: out, plugins: [reactStub], metafile: true, logLevel: 'error' });
const size = Object.values(r.metafile.outputs)[0].bytes;
writeFileSync(`${out}.inputs.txt`, Object.keys(r.metafile.inputs).join('\n') + '\n');
console.log(`wrote ${out}: ${(size / 1024).toFixed(0)} KB from ${Object.keys(r.metafile.inputs).length} files`);
