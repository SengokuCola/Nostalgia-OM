// Build a Node CLI for a camera project without running the web or desktop app.
import { createHash } from 'node:crypto';
import { mkdir, readFile, writeFile } from 'node:fs/promises';
import { dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { build } from 'vite';

const root = fileURLToPath(new URL('../', import.meta.url));
const [profile, output, ...rest] = process.argv.slice(2);
if (!profile || !output?.endsWith('.cjs') || rest.length) {
  throw Error('Usage: node scripts/build-reference.mjs <camera.json> <output.cjs>');
}
const { width, height, stocks, papers } = JSON.parse(await readFile(profile, 'utf8'));
if (![width, height].every(n => Number.isSafeInteger(n) && n > 0)
    || !Array.isArray(stocks) || !stocks.length || stocks.some(id => typeof id !== 'string' || !id)) {
  throw Error('Expected positive width, height and an ordered list of Spectra stock IDs');
}
if (papers !== undefined && (!Array.isArray(papers) || papers.length !== stocks.length ||
    papers.some(p => p !== null && (typeof p !== 'string' || !p)))) {
  throw Error('Expected one paper profile ID or null per stock slot');
}
const engine = await readFile(resolve(root, 'src/physical/engine.ts'));
const hash = createHash('sha256').update(engine).digest('hex');
const result = await build({
  root,
  configFile: false,
  publicDir: false,
  logLevel: 'error',
  define: {
    __SPECTRA_CAMERA__: JSON.stringify({ width, height, stocks, papers }),
    __SPECTRA_ENGINE_SHA__: JSON.stringify(hash),
  },
  build: {
    ssr: resolve(root, 'scripts/physical-reference.ts'),
    target: 'node20',
    write: false,
    rollupOptions: {
      // preview.ts also imports optional OM effects. Only the white balance
      // helper is needed for Real. Do not embed local camera calibration assets.
      treeshake: { moduleSideEffects: id => !id.replaceAll('\\', '/').endsWith('/src/film-effects.ts') },
      output: { format: 'cjs', inlineDynamicImports: true },
    },
  },
});
const [chunk] = result.output;
if (result.output.length !== 1 || chunk.type !== 'chunk' ||
    chunk.dynamicImports.length || chunk.imports.some(name => !name.startsWith('node:'))) {
  throw Error('Expected one self-contained Node reference tool');
}
if (Object.keys(chunk.modules).some(id => id.includes('/sunlit.lut'))) {
  throw Error('Reference tools must not include local OM calibration data');
}
await mkdir(dirname(resolve(output)), { recursive: true });
await writeFile(output, chunk.code);
console.log('Spectra Real', hash, '→', output);
