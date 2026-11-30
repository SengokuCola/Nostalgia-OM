import { describe, expect, it } from 'vitest';
import { omProcessing, rawDisplay, rawGains, type RawPreview } from '../src/raw';
import { recoverRawHighlights } from '../src/raw-highlights';
import { decodeOrf } from '../src/raw-decode';

function scene(rgb: number[]): RawPreview {
  return { cameraRgb: new Float32Array(rgb), width: rgb.length / 3, height: 1,
    asShot: [2, 1, 2], presets: [],
    matrix: [[1, 0, 0], [0, 1, 0], [0, 0, 1]], iso: 200, shutter: 1/30, aperture: 2 };
}

describe('ORF development', () => {
  it.each(['OM-1', 'OM-3', 'OM-5', 'Unlisted camera'])('aligns the Bayer channels before rotating a %s preview', (model) => {
    const width = 18, height = 14;
    const mosaic = Uint16Array.from({ length: width * height }, (_, i) =>
      300 + 16 * (i % width) + 40 * Math.floor(i / width));
    const decoder = {
      open() {}, unpack() {}, getIParams: () => ({ model }), getRawImage: () => mosaic,
      getFilters: () => 1, getColors: () => 3, getLeftMargin: () => 0, getTopMargin: () => 0,
      getRawWidth: () => width, getRawHeight: () => height, getActiveWidth: () => width, getActiveHeight: () => height,
      color: (y: number, x: number) => [2, 1, 3, 0][2 * (y % 2) + x % 2],
      getCdesc: (c: number) => 'RGBG'.charCodeAt(c), getBlackLevel: () => 0,
      getLinearMax: () => 4095, getCamMul: () => 1, getCmatrix: (r: number, c: number) => Number(r === c),
      getFlip: () => 5, getImgOther: () => ({}),
    } as unknown as Parameters<typeof decodeOrf>[0];
    const raw = decodeOrf(decoder, new ArrayBuffer(0), width / 2);
    expect([raw.width, raw.height]).toEqual([height / 2, width / 2]);
    for (let j = 1; j < height / 2 - 1; j++) for (let i = 1; i < width / 2 - 1; i++) {
      const expected = (300 + 16 * (2 * i + .5) + 40 * (2 * j + .5)) / 4095;
      const p = 3 * ((width / 2 - 1 - i) * raw.width + j);
      for (let c = 0; c < 3; c++) expect(raw.cameraRgb[p + c]).toBeCloseTo(expected, 6);
    }
    if (model === 'OM-3') {
      // Blue and only one green site clip. The other green still measures light.
      mosaic[0] = mosaic[1] = 4095;
      expect([...decodeOrf(decoder, new ArrayBuffer(0), 3).highlightLoss!]).toEqual([0, 0, 0, 0, 0, 0]);
      // Now the green pair and blue lose colour. One original cell in the
      // 3 × 3.5-cell footprint contributes 255/10.5 in the rotated output.
      mosaic[width] = 4095;
      expect([...decodeOrf(decoder, new ArrayBuffer(0), 3).highlightLoss!]).toEqual([0, 0, 0, 0, 24, 0]);
    }
  });
  it('keeps distinct scene values above display white through WB and exposure', () => {
    const raw = scene([.6, .2, .2, .8, .2, .2]);
    const display = rawDisplay(raw);
    expect(display[3]).toBeGreaterThan(display[0]);
    expect(rawDisplay(raw, undefined, undefined, null, -1)[3]).toBeLessThan(display[3]);
  });
  it('interpolates the camera calibration in inverse kelvin and honours as-shot WB', () => {
    const raw = scene([]);
    raw.presets = [{ kelvin: 3000, gains: [334/256, 1, 830/256] }, { kelvin: 3300, gains: [404/256, 1, 646/256] }];
    expect(rawGains(raw, { mode: 'custom', kelvin: 3200 })[0]).toBeCloseTo(1.49267578, 7);
    expect(rawGains(raw)).toEqual(raw.asShot);
    expect(omProcessing(new ArrayBuffer(3)).presets).toEqual([]);
  });
  it('estimates a clipped channel from supported neighbours while keeping measured channels', () => {
    const rgb = Float32Array.from({ length: 16 * 16 * 3 }, (_, i) => [.8, .4, .3][i % 3]);
    const p = 3 * 90;
    rgb.set([1, .7, .525], p);
    recoverRawHighlights(rgb, 16, 16, [2, 1, 2]);
    expect(rgb[p]).toBeCloseTo(1.4, 4);
    expect(rgb[p + 1]).toBeCloseTo(.7, 6);
    expect(rgb[p + 2]).toBeCloseTo(.525, 6);
  });
  it('renders a fully saturated patch neutral under as-shot WB', () => {
    const raw = scene([1, 1, 1]);
    recoverRawHighlights(raw.cameraRgb, 1, 1, raw.asShot);
    const [r, g, b] = rawDisplay(raw);
    expect(r).toBeCloseTo(g, 6);
    expect(b).toBeCloseTo(g, 6);
  });
  it('rolls a broad specular reflection towards white and retains saturated blue light', () => {
    const raw = scene([1, 1, 1, .02, .08, .92]);
    raw.asShot = [1.9921875, 1, 2.328125]; // P2992075, small reflections in a blue figure.
    raw.presets = [{ kelvin: 3200, gains: [1.49, 1, 2.83] }];
    recoverRawHighlights(raw.cameraRgb, 2, 1, raw.asShot);
    const d = rawDisplay(raw, { mode: 'custom', kelvin: 3200 });
    expect(Math.min(d[0], d[1], d[2])).toBeGreaterThan(.93);
    expect(d[2]).toBeGreaterThan(d[0]);
    expect(d[2] - d[0]).toBeLessThan(.05);
    expect(d[5] - d[3]).toBeGreaterThan(.65);
  });
  it('keeps the remaining measured sky channel across the two-channel saturation transition', () => {
    const raw = scene([.86, 1, .999, .87, 1, 1]);
    raw.asShot = [2.2734375, 1, 1.65625]; // OM-3 P1288130, sun through the stairwell.
    recoverRawHighlights(raw.cameraRgb, 2, 1, raw.asShot);
    const display = rawDisplay(raw);
    for (let p = 0; p < 6; p += 3) {
      expect(raw.cameraRgb[p]).toBeCloseTo(p ? .87 : .86);
      expect(display[p]).toBeCloseTo(display[p + 1], 5);
      expect(display[p]).toBeCloseTo(display[p + 2], 5);
    }
    expect(display[3]).toBeGreaterThan(display[0]);
    raw.presets = [{ kelvin: 3200, gains: [1.49, 1, 2.83] }];
    const tungsten = rawDisplay(raw, { mode: 'custom', kelvin: 3200 });
    expect(tungsten[2]).toBeGreaterThan(tungsten[0]);
  });
});
