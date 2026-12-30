import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { expect, it } from 'vitest';

const builder = fileURLToPath(new URL('../scripts/build-reference.mjs', import.meta.url));
const sha = (data: Buffer) => createHash('sha256').update(data).digest('hex');

it('builds a self-contained Real renderer with camera-defined slot order and no local OM assets', () => {
  const cwd = mkdtempSync(join(tmpdir(), 'Spectra reference '));
  const run = (...args: string[]) => execFileSync(process.execPath, args, { cwd, stdio: 'pipe' });
  const ref = (file: string) => readFileSync(join(cwd, 'ref', file));
  try {
    const width = 64, height = 48;
    const stocks = ['vision3_500t_2383', 'gold_ultra'];
    writeFileSync(join(cwd, 'profile.json'), JSON.stringify({ width, height, stocks }));
    run(builder, 'profile.json', 'build/reference.cjs');
    const tool = 'build/reference.cjs';
    expect(readFileSync(join(cwd, tool), 'utf8')).not.toMatch(/sunlit\.lut|data:application\/octet-stream/);
    run(tool, 'tables');
    stocks.forEach((id, index) => {
      const base = 'table' + (index + 1);
      expect(JSON.parse(ref(base + '.json').toString())).toMatchObject({
        spec: { id }, sha: sha(ref(base + '.f32')),
      });
    });
    const raw = join(cwd, 'raw', '1');
    mkdirSync(raw, { recursive: true });
    const pixels = Buffer.alloc(width * height * 6, 0x28);
    writeFileSync(join(raw, 'camera16.bin'), pixels);
    writeFileSync(join(raw, 'source.json'), JSON.stringify({
      camera16: sha(pixels), WB: [1, 1, 1], matrix: [1, 0, 0, 0, 1, 0, 0, 0, 1],
    }));
    for (const mode of ['real', 'clean']) {
      run(tool, '1', '1', mode);
      const rgb = ref('1-1-' + mode + '.rgb');
      expect(rgb.length).toBe(width * height * 3);
      expect(JSON.parse(ref('1-1-' + mode + '.json').toString())).toMatchObject({
        hash: sha(rgb), source: sha(pixels), param: { stockId: stocks[0], enableGrain: mode === 'real' },
      });
    }
    expect(() => run(tool, '1', '3', 'real')).toThrow(/stock slot/);
    const normal = sha(ref('1-1-clean.rgb'));
    writeFileSync(join(cwd, 'profile.json'), JSON.stringify({ width, height, stocks, papers: ['kodak_2393', null] }));
    run(builder, 'profile.json', tool);
    run(tool, 'tables');
    expect(JSON.parse(ref('table1.json').toString()).spec.paperProfile).toBe('kodak_2393');
    expect(JSON.parse(ref('table2.json').toString()).spec.paperProfile).toBe('kodak_ultra_endura');
    run(tool, '1', '1', 'clean');
    expect(sha(ref('1-1-clean.rgb'))).not.toBe(normal);
    writeFileSync(join(raw, 'camera16.bin'), pixels.fill(0));
    expect(() => run(tool, '1', '1', 'real')).toThrow(/camera16/);
  } finally {
    rmSync(cwd, { recursive: true, force: true });
  }
}, 20000);
