import type { LibRaw } from '@colorhythm/libraw-wasm';
import { rawDisplay, type RawPreview } from './raw';

const quantiles = [.005, .02, .05, .1, .2, .3, .4, .5, .6, .7, .8, .9, .95, .98, .995];
const longSide = 320;

/** The embedded JPEG supplies a single display-tone curve. Every RGB pixel,
 * including WB, EV and recovered highlights, still comes from the mosaic. */
export function fitCameraTone(raw: RawPreview, reference: Pick<ImageData, 'width' | 'height' | 'data'>) {
  const aspect = (w: number, h: number) => Math.min(w, h) / Math.max(w, h);
  if (Math.min(reference.width, reference.height) < 64 ||
      reference.data.length !== reference.width * reference.height * 4 ||
      Math.abs(aspect(raw.width, raw.height) / aspect(reference.width, reference.height) - 1) > .02) return;
  const width = Math.max(1, Math.round(longSide * raw.width / Math.max(raw.width, raw.height)));
  const height = Math.max(1, Math.round(longSide * raw.height / Math.max(raw.width, raw.height)));
  const rgb = new Float32Array(width * height * 3);
  for (let y = 0; y < height; y++) for (let x = 0; x < width; x++) {
    const sx = Math.floor((x + .5) * raw.width / width), sy = Math.floor((y + .5) * raw.height / height);
    const s = (sy * raw.width + sx) * 3, p = (y * width + x) * 3;
    rgb[p] = raw.cameraRgb[s]; rgb[p + 1] = raw.cameraRgb[s + 1]; rgb[p + 2] = raw.cameraRgb[s + 2];
  }
  const display = rawDisplay({ ...raw, width, height, cameraRgb: rgb, cameraTone: undefined });
  function luminance(data: ArrayLike<number>, stride: number, range: number) {
    const values = new Float32Array(data.length / stride);
    for (let i = 0, p = 0; i < values.length; i++, p += stride)
      values[i] = (.2126 * data[p] + .7152 * data[p + 1] + .0722 * data[p + 2]) / range;
    values.sort();
    return quantiles.map(q => {
      const pos = (values.length - 1) * q, i = Math.floor(pos);
      return values[i] + (pos - i) * (values[i + 1] - values[i]);
    });
  }
  const input = luminance(display, 3, 1), target = luminance(reference.data, 4, 255);
  // A uniform scene cannot establish a reusable response when exposure changes.
  if (input[12] - input[2] < .10 || target[12] - target[2] < .10) return;
  const x = [0], y = [0];
  for (let i = 0; i < input.length; i++) {
    if (input[i] - x[x.length - 1] < 2 / 255 || input[i] > 1 - 2 / 255) continue;
    x.push(input[i]); y.push(target[i]);
  }
  x.push(1); y.push(1);
  const lut = new Float32Array(1025);
  for (let i = 0, j = 0; i < lut.length; i++) {
    const v = i / (lut.length - 1);
    while (v > x[j + 1]) j++;
    const t = (v - x[j]) / (x[j + 1] - x[j]);
    // The JPEG may contain a white plateau. Keep the RAW curve strictly increasing.
    lut[i] = .05 * v + .95 * (y[j] + t * (y[j + 1] - y[j]));
  }
  return lut;
}

export async function embeddedCameraTone(decoder: LibRaw, raw: RawPreview) {
  if (typeof createImageBitmap !== 'function' || typeof OffscreenCanvas !== 'function') return;
  try {
    decoder.unpackThumb();
    const jpeg = decoder.dcrawMakeMemThumb();
    if (jpeg.type_ !== 'LIBRAW_IMAGE_JPEG') return;
    const bitmap = await createImageBitmap(new Blob([jpeg.data], { type: 'image/jpeg' }));
    try {
      const ratio = Math.min(1, longSide / Math.max(bitmap.width, bitmap.height));
      const width = Math.round(bitmap.width * ratio), height = Math.round(bitmap.height * ratio);
      const canvas = new OffscreenCanvas(width, height);
      const ctx = canvas.getContext('2d', { willReadFrequently: true });
      if (!ctx) return;
      ctx.imageSmoothingQuality = 'high';
      ctx.drawImage(bitmap, 0, 0, width, height);
      return fitCameraTone(raw, ctx.getImageData(0, 0, width, height));
    } finally { bitmap.close(); }
  } catch { return; } // A damaged/missing preview does not invalidate the sensor data.
}
