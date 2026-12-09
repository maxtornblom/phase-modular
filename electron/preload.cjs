// Narrow, explicit bridge between the sandboxed renderer and the main process.
const { contextBridge, ipcRenderer, webFrame } = require('electron');

let lastCpu = 0;
contextBridge.exposeInMainWorld('phase', {
  platform: process.platform,
  setZoom: (f) => webFrame.setZoomFactor(f),
  ephemeral: process.argv.includes('--phase-ephemeral'),
  saveFile: (opts) => ipcRenderer.invoke('phase:save', opts),
  openFile: (opts) => ipcRenderer.invoke('phase:open', opts),
  cpuUsage: () => {
    try {
      lastCpu = process.getCPUUsage().percentCPUUsage;
    } catch {
      /* not available */
    }
    return lastCpu;
  },
  reportSelfTest: (result) => ipcRenderer.invoke('phase:selftest-result', result),
});
