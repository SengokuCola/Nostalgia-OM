// Offline Spectra reference generator. The camera project owns its inputs and slot order.
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import type { RawPreview } from '../src/raw';
import { CMF_D50, D50, getDatasheetEngine, LAMP, renderPhysicalFilmAsync } from '../src/physical/engine';
import { BRADFORD_D50_TO_D65, XYZ_TO_SRGB } from '../src/physical/spectral';
import { defaultPhysicalParams, getStockSpec } from '../src/physical/types';

declare const __SPECTRA_CAMERA__: { width: number; height: number; stocks: string[]; papers?: (string | null)[] };
declare const __SPECTRA_ENGINE_SHA__: string;

const { width, height, stocks, papers } = __SPECTRA_CAMERA__;
const pixels = width * height;
const sha = (bytes: Uint8Array | Float32Array) => createHash('sha256').update(bytes).digest('hex');
const json = (value: unknown) => JSON.stringify(value, null, 2);

function stock(id: string, index: number) {
  const paper = papers?.[index] ?? undefined;
  const spec = getStockSpec(id, paper);
  assert(!paper || paper === spec.paperProfile, 'Unknown print medium: ' + paper);
  // The UI permits a fallback stock. A reference must have an exact match.
  assert(spec.id === id && spec.kind === 'datasheet' && spec.negProfile && spec.paperProfile,
    'Unknown stock or missing negative/paper profile: ' + id);
  return spec;
}

type Curve = ReturnType<typeof getDatasheetEngine>['neg'];
function curve(p: Curve) {
  return { dye: [...p.chanDens], base: [...p.baseDens], sens: [...p.sens], exp: [...p.logExp], curve: [...p.densCurves] };
}

function tables() {
  const list = stocks.map(stock);
  for (const [index, spec] of list.entries()) {
    const e = getDatasheetEngine(spec.negProfile!, spec.paperProfile);
    assert(e.paper);
    const base = 'ref/table' + (index + 1);
    const arr = e.getStage3PrintLutPublic();
    writeFileSync(base + '.f32', arr);
    writeFileSync(base + '.json', json({
      spec, M: [...e.usgsMat], mid: e.negMidExp, dens: e.negMidDens, max: e.stage3MaxD,
      steps: e.stage3Size, exp: [...e.neg.logExp], curve: [...e.neg.densCurves], sha: sha(arr),
    }));
    writeFileSync(base + '-spectra.json', JSON.stringify({
      paper: curve(e.paper), neg: curve(e.neg), paperMid: e.paperMidExp, white: e.srgbWhite,
      cmf: [...CMF_D50], lamp: [...LAMP], d50: [...D50], brad: BRADFORD_D50_TO_D65, xyz: XYZ_TO_SRGB,
    }));
    console.log(base, spec.id);
  }
}

async function render(i: number, f: number, opt: string) {
  const spec = stock(stocks[f - 1], f - 1);
  const base = 'raw/' + i + '/';
  const source = JSON.parse(readFileSync(base + 'source.json', 'utf8'));
  const buffer = readFileSync(base + 'camera16.bin');
  assert(buffer.length === pixels * 6 && sha(buffer) === source.camera16, 'Unexpected camera16 input');
  const matrix: number[] = source.matrix;
  const wb: number[] = source.WB;
  assert(matrix.length === 9 && matrix.every(Number.isFinite), 'Expected a camera RGB matrix');
  assert(wb.length >= 3 && wb[1] > 0 && wb.every(Number.isFinite), 'Expected camera white balance');
  const scale = Math.max(...wb) / wb[1];
  const values = new Uint16Array(buffer.buffer, buffer.byteOffset, pixels * 3);
  const cameraRgb = new Float32Array(values.length);
  for (let j = 0; j < values.length; j++) cameraRgb[j] = values[j] * scale / 65535;
  const param = {
    ...defaultPhysicalParams(spec.id), computeMode: 'real' as const, autoExposure: false,
    ...(papers?.[f - 1] ? { paperProfile: spec.paperProfile } : {}),
    exposureEv: 0, enableGrain: opt !== 'clean',
  };
  const raw: RawPreview = {
    width, height, asShot: [1, 1, 1], cameraRgb,
    matrix: [matrix.slice(0, 3), matrix.slice(3, 6), matrix.slice(6)],
    presets: [], iso: 0, aperture: 0, shutter: 0,
  };
  // Node has no DOM ImageData. Only width, height and the output data are used on this path.
  const src: ImageData = {
    width, height, colorSpace: 'srgb',
    get data(): never { throw Error('Unexpected 8-bit fallback'); },
  };
  const out: ImageData = { width, height, colorSpace: 'srgb', data: new Uint8ClampedArray(pixels * 4) };
  const stages: number[] = [];
  await renderPhysicalFilmAsync(src, out, param, raw, p => stages.push(p.pct));
  const rgb = Buffer.alloc(pixels * 3);
  for (let j = 0, k = 0; j < out.data.length; j += 4) {
    rgb[k++] = out.data[j];
    rgb[k++] = out.data[j + 1];
    rgb[k++] = out.data[j + 2];
  }
  const name = 'ref/' + i + '-' + f + '-' + opt;
  const hash = sha(rgb);
  writeFileSync(name + '.rgb', rgb);
  writeFileSync(name + '.json', json({
    i, f, opt, source: source.camera16, dng: source.dng, engine: __SPECTRA_ENGINE_SHA__, hash, param, stages,
  }));
  console.log(name, hash.slice(0, 14));
}

async function main(args: string[]) {
  mkdirSync('ref', { recursive: true });
  if (!args.length || (args.length === 1 && args[0] === 'tables')) return tables();
  const [image, slot, mode] = args;
  if (args.length !== 3 || !/^\d+$/.test(image) || !Number.isSafeInteger(+image)
      || !/^\d+$/.test(slot) || +slot < 1 || +slot > stocks.length || !['real', 'clean'].includes(mode)) {
    throw Error('Expected tables or <image number> <1-based stock slot> <real|clean>');
  }
  await render(+image, +slot, mode);
}
main(process.argv.slice(2)).catch(error => { console.error(error.message); process.exitCode = 1; });
