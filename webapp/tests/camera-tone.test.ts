import { expect, it } from 'vitest';
import { fitCameraTone } from '../src/camera-tone';
import { omProcessing, rawDisplay, type RawPreview } from '../src/raw';

function metadata(mode: number, options: { filter?: number; scene?: number; description?: string; comment?: string } = {}) {
  const buffer = new ArrayBuffer(1000), v = new DataView(buffer), chars = new Uint8Array(buffer);
  const u16 = (p: number, x: number) => v.setUint16(p, x, true);
  const u32 = (p: number, x: number) => v.setUint32(p, x, true);
  function ifd(at: number, entries: number[][]) {
    u16(at, entries.length);
    for (let i = 0; i < entries.length; i++) {
      const [tag, type, count, value] = entries[i], p = at + 2 + 12 * i;
      u16(p, tag); u16(p + 2, type); u32(p + 4, count); u32(p + 8, value);
    }
  }
  u16(0, 0x4949); u32(4, 16);
  ifd(16, [[0x010e, 2, 32, 800], [0x8769, 4, 1, 60]]);
  ifd(60, [[0x927c, 7, 600, 100], [0x9286, 7, 80, 840]]);
  chars.set(new TextEncoder().encode('OM SYSTEM'), 100);
  u16(112, 0x4949);
  ifd(116, [[0x2020, 13, 1, 100], [0x2040, 13, 1, 300]]);
  ifd(200, [[0x520, 3, 2, mode], [0x529, 3, 4, 450], [0x507, 3, 1, 0], [0x509, 3, 1, options.scene ?? 0]]);
  u16(550, options.filter ?? 0);
  ifd(400, []);
  chars.set(new TextEncoder().encode(options.description ?? ''), 800);
  chars.set(new TextEncoder().encode(options.comment ?? ''), 840);
  return buffer;
}

it('uses ordinary colour previews and excludes both camera film markers and creative captures', () => {
  expect(omProcessing(metadata(4)).referenceMode).toBe('人像');
  expect(omProcessing(metadata(2)).referenceMode).toBe('自然');
  for (const entry of [metadata(2, { description: 'FILM 9 CineStill 800T' }), metadata(2, { comment: 'om3.1.test' }),
      metadata(4, { filter: 16 }), metadata(4, { scene: 12 }), metadata(5), metadata(13)])
    expect(omProcessing(entry).referenceMode).toBeUndefined();
});

it('fits one monotone tone response while keeping exposure and super-white differences in the RAW samples', () => {
  const w = 128, h = 96;
  const rgb = Float32Array.from({ length: w * h * 3 }, (_, i) => .02 + 1.4 * (Math.floor(i / 3) % w) / (w - 1));
  const raw: RawPreview = { width: w, height: h, cameraRgb: rgb, asShot: [1, 1, 1], presets: [],
    matrix: [[1, 0, 0], [0, 1, 0], [0, 0, 1]], iso: 200, shutter: .01, aperture: 4 };
  const original = rawDisplay(raw), camera = new Uint8ClampedArray(w * h * 4);
  for (let p = 0, i = 0; p < camera.length; p += 4, i += 3) {
    camera[p] = camera[p + 1] = camera[p + 2] = 255 * Math.sqrt(original[i]);
    camera[p + 3] = 255;
  }
  const tone = fitCameraTone(raw, { width: w, height: h, data: camera })!;
  expect(tone[0]).toBe(0); expect(tone[tone.length - 1]).toBe(1);
  for (let i = 1; i < tone.length; i++) expect(tone[i]).toBeGreaterThan(tone[i - 1]);
  const corrected = rawDisplay({ ...raw, cameraTone: tone });
  const darker = rawDisplay({ ...raw, cameraTone: tone }, undefined, undefined, null, -1);
  expect(Math.abs(corrected[48] - camera[64] / 255)).toBeLessThan(.02);
  expect(corrected[48]).toBeGreaterThan(original[48]);
  expect(darker[48]).toBeLessThan(corrected[48]);
  expect(corrected[3 * 127]).toBeGreaterThan(corrected[3 * 110]);
  expect(raw.cameraRgb[3 * 127]).toBeGreaterThan(1);
  expect(fitCameraTone(raw, { width: h, height: h, data: new Uint8ClampedArray(h * h * 4) })).toBeUndefined();
  expect(fitCameraTone(raw, { width: w, height: h, data: new Uint8ClampedArray(w * h * 4) })).toBeUndefined();
});
