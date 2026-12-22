import path from 'node:path';
import { fileURLToPath } from 'node:url';

import { defineConfig } from '@rsbuild/core';

const here = path.dirname(fileURLToPath(import.meta.url));

// The page that hosts the Lynx web bundle: <lynx-view> plus the PipoBle and
// PipoHost native modules backed by Web Bluetooth and localStorage.
export default defineConfig({
  root: here,
  source: { entry: { index: './src/main.ts' } },
  html: { template: './index.html' },
  output: {
    distPath: { root: path.join(here, '../dist-web') },
    // dist-web sits outside web/, so Rsbuild won't empty it by default; stale
    // chunks would otherwise pile up and get deployed.
    cleanDistPath: true,
    // GitHub Pages serves the site from /<repo>/; the Lynx worker resolves its
    // chunks against this, so it has to be absolute rather than './'.
    assetPrefix: `${process.env.BASE_PATH ?? ''}/`,
    copy: [{ from: path.join(here, '../dist/main.web.bundle'), to: 'main.web.bundle' }],
  },
  server: { port: 3001 },
});
