// Bundles src/logic/entry.ts into one plain script for the Qt app's JavaScript engine. Usage: node scripts/bundle-logic.mjs [out.js]
import { build } from 'esbuild';
import { mkdirSync, writeFileSync } from 'node:fs';
import { dirname } from 'node:path';

const out = process.argv[2] ?? 'native/app/data/logic.js';
mkdirSync(dirname(out), { recursive: true });
// Built-ins newer than Qt's JavaScript engine knows (esbuild only rewrites syntax, not library calls).
const polyfills = `
if (!Object.fromEntries) Object.fromEntries = function (it) { var o = {}; for (var e of it) o[e[0]] = e[1]; return o; };
if (!Array.prototype.flat) Array.prototype.flat = function (d) { d = d === undefined ? 1 : d; return d < 1 ? this.slice() : this.reduce(function (a, x) { return a.concat(Array.isArray(x) ? x.flat(d - 1) : [x]); }, []); };
if (!Array.prototype.flatMap) Array.prototype.flatMap = function (f, t) { return this.map(f, t).flat(); };
if (!String.prototype.replaceAll) String.prototype.replaceAll = function (a, b) { return typeof a === 'string' ? this.split(a).join(b) : this.replace(a, b); };
`;
const r = await build({ entryPoints: ['src/logic/entry.ts'], bundle: true, format: 'iife', target: 'es2016', outfile: out, banner: { js: polyfills }, metafile: true, logLevel: 'error' });
const size = Object.values(r.metafile.outputs)[0].bytes;
writeFileSync(`${out}.inputs.txt`, Object.keys(r.metafile.inputs).join('\n') + '\n');
console.log(`wrote ${out}: ${(size / 1024).toFixed(0)} KB from ${Object.keys(r.metafile.inputs).length} files`);
