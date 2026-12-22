import { pluginReactLynx } from '@lynx-js/react-rsbuild-plugin';
import { defineConfig } from '@lynx-js/rspeedy';
import { pluginTypeCheck } from '@rsbuild/plugin-type-check';

import { readFileSync } from 'node:fs';

const pkg = JSON.parse(readFileSync(new URL('./package.json', import.meta.url), 'utf8')) as { version: string };

export default defineConfig({
  source: {
    entry: { main: './src/index.tsx' },
    define: {
      __APP_VERSION__: JSON.stringify(pkg.version),
      // Developer tools only in local debug builds; CI never sets it.
      __PIPO_DEV__: JSON.stringify(process.env.PIPO_DEV === '1'),
    },
  },
  plugins: [
    pluginReactLynx({
      // lynx-ui's Slider and drag handling use the new gesture system.
      enableNewGesture: true,
      enableCSSInheritance: true,
    }),
    pluginTypeCheck(),
  ],
  environments: {
    web: {},
    lynx: {},
  },
});
