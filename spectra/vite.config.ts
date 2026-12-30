// Modified by SengokuCola for the Caduceus for OM-3 fork.
import { realpathSync } from 'node:fs';
import { defineConfig, type Plugin } from 'vite';

const orfMimePlugin = (): Plugin => {
  const setOrfMime = (req: { url?: string }, res: { setHeader: (k: string, v: string) => void }, next: () => void) => {
    if (req.url && /\.orf(?:[?#].*)?$/i.test(req.url)) {
      res.setHeader('Content-Type', 'application/octet-stream');
    }
    next();
  };
  return {
    name: 'orf-mime',
    configureServer(server) { server.middlewares.use(setOrfMime); },
    configurePreviewServer(server) { server.middlewares.use(setOrfMime); },
  };
};

// base './' = relative asset URLs, so the same build works at a domain root or under a sub-path
// such as https://example.com/caduceus/ (no rebuild needed).
export default defineConfig({
  // Resolve Windows junctions before Rollup computes relative HTML paths.
  root: realpathSync(new URL('.', import.meta.url)),
  base: './',
  plugins: [orfMimePlugin()],
  server: {
    watch: {
      ignored: ['**/src-tauri/**'],
    },
  },
  esbuild: { legalComments: 'inline' },
  build: {
    target: 'es2022',
    assetsInlineLimit: 0,
    rollupOptions: {
      output: {
        banner: '/*! Modified by SengokuCola for the Caduceus for OM-3 fork. Apache-2.0. See LICENSE and NOTICE. */',
      },
    },
  },
  test: { environment: 'node', include: ['tests/**/*.test.ts'], testTimeout: 60000 },
} as any);
