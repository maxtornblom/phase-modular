// Narrow, explicit bridge between the sandboxed renderer and the main process.
const { contextBridge, ipcRenderer } = require('electron');

let lastCpu = 0;
contextBridge.exposeInMainWorld('phase', {
  platform: process.platform,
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
