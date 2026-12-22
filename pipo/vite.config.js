// @ts-expect-error no @types/node in devDependencies
import fs from 'node:fs';
// @ts-expect-error no @types/node in devDependencies
import path from 'node:path';
// @ts-expect-error no @types/node in devDependencies
import process from 'node:process';
import { defineConfig } from 'vite';
import tailwindcss from '@tailwindcss/vite';
import { sveltekit } from '@sveltejs/kit/vite';

const host = process.env.TAURI_DEV_HOST;

function optionalYoutubeMarqueePlugin() {
  return {
    name: 'optional-youtube-marquee',
    /** @param {string} html */
    transformIndexHtml(html) {
      const fontPath = path.resolve('static/fonts/youtube-marquee.woff2');
      if (!fs.existsSync(fontPath)) {
        return html;
      }
      const styleTag =
        '<style>@font-face{font-family:"YouTube Marquee";src:url("/fonts/youtube-marquee.woff2") format("woff2");font-weight:100 900;font-stretch:25% 125%;font-display:swap;}</style>';
      return html.replace('</head>', `${styleTag}\n  </head>`);
    },
  };
}

// https://vite.dev/config/
export default defineConfig(() => ({
  plugins: [optionalYoutubeMarqueePlugin(), tailwindcss(), sveltekit()],

  // Vite options tailored for Tauri development and only applied in `tauri dev` or `tauri build`
  clearScreen: false,
  server: {
    port: 1420,
    strictPort: true,
    host: host || '127.0.0.1',
    hmr: host
      ? {
          protocol: 'ws',
          host,
          port: 1421,
        }
      : undefined,
    watch: {
      ignored: ['**/src-tauri/**'],
    },
  },
}));
