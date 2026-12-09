import react from '@vitejs/plugin-react';
import { defineConfig } from 'vite';

// Strict CSP for the packaged app (dev needs inline scripts for hot reload, so only on build).
const csp = {
  name: 'phase-csp',
  apply: 'build' as const,
  transformIndexHtml: (html: string) =>
    html.replace(
      '<meta charset="UTF-8" />',
      `<meta charset="UTF-8" />\n    <meta http-equiv="Content-Security-Policy" content="default-src 'self'; script-src 'self' blob:; worker-src 'self' blob:; style-src 'self' 'unsafe-inline'; img-src 'self' data:; connect-src 'self'" />`,
    ),
};

export default defineConfig({
  base: './',
  plugins: [react(), csp],
  build: { outDir: 'dist', emptyOutDir: true, target: 'chrome120' },
  server: { port: 5199, strictPort: true },
  test: { environment: 'node', include: ['tests/**/*.test.ts'] },
} as never);
