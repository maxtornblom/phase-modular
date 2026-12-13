// Electron main process: window, native file dialogs, and a headless self-test mode.
const { app, BrowserWindow, dialog, ipcMain, Menu } = require('electron');
const fs = require('fs');
const path = require('path');

app.commandLine.appendSwitch('autoplay-policy', 'no-user-gesture-required');

const SELFTEST = process.argv.includes('--selftest');
const SHOT = process.argv.find((a) => a.startsWith('--screenshot='));
const DEV_URL = process.env.PHASE_DEV_URL;

function createWindow() {
  const win = new BrowserWindow({
    width: 1500,
    height: 920,
    minWidth: 1000,
    minHeight: 640,
    backgroundColor: '#0d0e10',
    title: 'PHASE',
    icon: path.join(__dirname, '..', 'build', 'icons', '512x512.png'),
    show: !SELFTEST && !SHOT,
    autoHideMenuBar: true,
    webPreferences: {
      offscreen: !!SHOT, // screenshots: render offscreen so animation frames keep running
      preload: path.join(__dirname, 'preload.cjs'),
      contextIsolation: true,
      sandbox: true,
      nodeIntegration: false,
      backgroundThrottling: false,
      additionalArguments: SELFTEST || SHOT ? ['--phase-ephemeral'] : [],
    },
  });
  if (DEV_URL) win.loadURL(DEV_URL);
  else win.loadFile(path.join(__dirname, '..', 'dist', 'index.html'));
  return win;
}

ipcMain.handle('phase:save', async (e, { name, data, filters }) => {
  const win = BrowserWindow.fromWebContents(e.sender);
  const res = await dialog.showSaveDialog(win, { defaultPath: name, filters });
  if (res.canceled || !res.filePath) return null;
  await fs.promises.writeFile(res.filePath, typeof data === 'string' ? data : Buffer.from(data));
  return res.filePath;
});

ipcMain.handle('phase:open', async (e, { filters }) => {
  const win = BrowserWindow.fromWebContents(e.sender);
  const res = await dialog.showOpenDialog(win, { properties: ['openFile'], filters });
  if (res.canceled || !res.filePaths[0]) return null;
  const p = res.filePaths[0];
  return { path: p, text: await fs.promises.readFile(p, 'utf8') };
});

// Self-test: run the in-app test suite, write the WAV it produced, print results and exit.
ipcMain.handle('phase:selftest-result', async (_e, result) => {
  const outDir = path.join(process.cwd(), 'selftest-output');
  await fs.promises.mkdir(outDir, { recursive: true });
  for (const [genre, buf] of Object.entries(result.parity || {})) await fs.promises.writeFile(path.join(outDir, `parity-${genre}.wav`), Buffer.from(buf));
  if (result.wav) await fs.promises.writeFile(path.join(outDir, 'export.wav'), Buffer.from(result.wav));
  for (const r of result.results) console.log(`${r.ok ? 'PASS' : 'FAIL'}  ${r.name}${r.detail ? '  — ' + r.detail : ''}`);
  const failed = result.results.filter((r) => !r.ok).length;
  console.log(failed ? `\n${failed} check(s) failed` : '\nAll checks passed');
  setTimeout(() => app.exit(failed ? 1 : 0), 300);
});

app.whenReady().then(() => {
  Menu.setApplicationMenu(null);
  const win = createWindow();
  if (SELFTEST) {
    win.webContents.on('console-message', (_e, level, msg) => level >= 2 && console.log('[renderer]', msg));
    win.webContents.once('did-finish-load', () => {
      const parity = process.argv.find((a) => a.startsWith('--parity='));
      const bars = Number((process.argv.find((a) => a.startsWith('--bars=')) || '=4').split('=')[1]);
      const probe = process.argv.includes('--master-probe');
      win.webContents
        .executeJavaScript(probe ? 'window.__phaseMasterProbe()' : parity ? `window.__phaseParity(${JSON.stringify(parity.slice(parity.indexOf('=') + 1))}, ${bars})` : 'window.__phaseSelfTest && window.__phaseSelfTest()').catch((err) => {
        console.error('selftest crashed', err);
        app.exit(2);
      });
    });
  }
  if (SHOT) {
    const file = SHOT.split('=')[1];
    win.webContents.once('did-finish-load', async () => {
      const arg = (k, d) => (process.argv.find((a) => a.startsWith(`--${k}=`)) || `=${d}`).split('=')[1];
      await win.webContents.executeJavaScript(`window.__phaseDemo && window.__phaseDemo(${JSON.stringify(arg('genre', 'melodic'))}, ${Number(arg('zoom', 0))})`);
      await new Promise((r) => setTimeout(r, Number(arg('wait', 3000))));
      const img = await win.webContents.capturePage();
      await fs.promises.writeFile(file, img.toPNG());
      app.exit(0);
    });
  }
});

app.on('window-all-closed', () => app.quit());
