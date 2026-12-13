// LEGACY (Electron + Web Audio): start Vite, then launch Electron against the dev server. The standard dev loop is scripts/native.mjs dev.
import { spawn } from 'node:child_process';
import { createRequire } from 'node:module';
import { createServer } from 'vite';

const require = createRequire(import.meta.url);
const electron = require('electron');

const server = await createServer();
await server.listen();
const url = server.resolvedUrls.local[0];
console.log(`vite ready at ${url}`);
const child = spawn(electron, ['.'], { stdio: 'inherit', env: { ...process.env, PHASE_DEV_URL: url } });
child.on('exit', async (code) => {
  await server.close();
  process.exit(code ?? 0);
});
