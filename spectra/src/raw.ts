import type { FilmWb } from './pack';
import { smoothstep } from './raw-highlights';

type Triplet = [number, number, number];
export interface RawPreview {
  width: number;
  height: number;
  cameraRgb: Float32Array;  // Native linear camera channels, averaged over complete Bayer cells.
  highlightLoss?: Uint8Array; // Per output pixel: coverage of near-white cells with two or more saturated colours (0..255).
  matrix: number[][];      // White-balanced camera RGB → linear sRGB.
  asShot: Triplet;
  presets: { kelvin: number; gains: Triplet }[];
  iso: number;
  shutter: number;
  aperture: number;
  cameraTone?: Float32Array; // Shared RGB tone response fitted from this capture's ordinary colour preview.
  cameraToneMode?: string;
}

/** OM SYSTEM MakerNote ImageProcessing IFD. Tags documented in ExifTool Olympus.pm.
 * All nested offsets are relative to the MakerNote; accept only bounded entries. */
export function omProcessing(bytes: ArrayBuffer): { presets: RawPreview['presets']; crop?: number[]; referenceMode?: string } {
  const view = new DataView(bytes);
  const presets: RawPreview['presets'] = [];
  let crop: number[] | undefined;
  const little = view.byteLength >= 8 && view.getUint16(0) === 0x4949;
  const u16 = (at: number) => view.getUint16(at, little);
  const u32 = (at: number) => view.getUint32(at, little);
  function field(ifd: number, tag: number, end: number) {
    if (ifd < 0 || ifd + 2 > end) return;
    const count = u16(ifd);
    if (ifd + 2 + count * 12 > end) return;
    for (let i = 0; i < count; i++) {
      const p = ifd + 2 + i * 12;
      if (u16(p) === tag) return p;
    }
  }
  if (!little) return { presets, crop };
  const root = u32(4);
  const exif = field(root, 0x8769, bytes.byteLength);
  const exifIfd = exif && u32(exif + 8);
  const maker = exifIfd && field(exifIfd, 0x927c, bytes.byteLength);
  if (!maker) return { presets, crop };
  const base = u32(maker + 8), end = Math.min(base + u32(maker + 4), bytes.byteLength);
  if (base + 18 > end || new TextDecoder().decode(bytes.slice(base, base + 9)) !== 'OM SYSTEM'
      || u16(base + 12) !== 0x4949) return { presets, crop };
  const image = field(base + 16, 0x2040, end);
  if (!image) return { presets, crop };
  const ifd = base + u32(image + 8);
  function values(tag: number, directory = ifd): number[] {
    const f = field(directory, tag, end);
    if (!f) return [];
    const type = u16(f + 2), count = u32(f + 4);
    if ((type !== 3 && type !== 4) || count < 1 || count > 4) return [];
    const stride = type === 3 ? 2 : 4, length = count * stride;
    const start = length <= 4 ? f + 8 : base + u32(f + 8);
    if (start + length > end) return [];
    return Array.from({ length: count }, (_, n) => type === 3 ? u16(start + n * stride) : u32(start + n * stride));
  }
  [3000, 3300, 3600, 3900, 4000, 4300, 4500, 4800, 5300, 6000, 6600, 7500].forEach((kelvin, i) => {
    const [r, b, g1, g2] = values(0x102 + i);
    const g = (g1 + g2) / 2;
    if (r > 0 && b > 0 && g > 0) presets.push({ kelvin, gains: [r / g, 1, b / g] });
  });
  const area = [0x612, 0x613, 0x614, 0x615].map(tag => values(tag)[0]);
  if (area.every(Number.isFinite) && area[2] > 0 && area[3] > 0) crop = area;
  const settings = field(base + 16, 0x2020, end);
  if (!settings) return { presets, crop };
  const camera = base + u32(settings + 8);
  // A Caduceus look may be recorded as Natural in PictureMode. Check both
  // its film label and photo code before fitting anything to the rendered JPEG.
  function tagText(directory: number, tag: number) {
    const f = field(directory, tag, bytes.byteLength);
    if (!f) return '';
    const type = u16(f + 2), size = u32(f + 4);
    if (type !== 2 && type !== 7 || size > bytes.byteLength) return '';
    const start = size <= 4 ? f + 8 : u32(f + 8);
    return start + size <= bytes.byteLength
      ? new TextDecoder('latin1').decode(new Uint8Array(bytes, start, Math.min(2048, size))) : '';
  }
  const modes: Record<number, string> = { 1: '鲜艳', 2: '自然', 3: '柔和', 4: '人像' };
  const label = tagText(root, 0x010e) + ' ' + tagText(exifIfd, 0x9286);
  const mode = modes[values(0x0520, camera)[0]];
  const standard = values(0x0529, camera)[0] === 0 && values(0x0507, camera)[0] === 0 &&
    values(0x0509, camera)[0] === 0 && !/\b(?:FILM\s+\d+|Caduceus|om3\.1\.)/i.test(label);
  return { presets, crop, referenceMode: standard ? mode : undefined };
}

const temperatures: Partial<Record<FilmWb['mode'], number>> = {
  sunny: 5300, cloudy: 6000, shade: 7500, incandescent: 3000, fluorescent: 4000, flash: 5500,
};
export function rawGains(raw: RawPreview, wb?: FilmWb): Triplet {
  const k = wb && (wb.mode === 'custom' ? wb.kelvin : temperatures[wb.mode]);
  if (!k || !raw.presets.length) return raw.asShot;
  const hi = raw.presets.find(p => p.kelvin >= k) ?? raw.presets[raw.presets.length - 1];
  const lo = raw.presets[Math.max(0, raw.presets.indexOf(hi) - 1)];
  if (lo === hi || k >= hi.kelvin) return hi.gains;
  const t = (1 / k - 1 / lo.kelvin) / (1 / hi.kelvin - 1 / lo.kelvin);
  return lo.gains.map((v, i) => v + t * (hi.gains[i] - v)) as Triplet;
}

const knee = .65;
function shoulder(v: number) {
  const d = v - knee, room = 1 - knee;
  return d > 0 ? knee + room * d / (room + d) : v;
}

/** Camera WB and characterization first, followed by the film's WB trim and Color Mix in
 * linear sRGB. Keep values outside display gamut through both matrix operations. */
export function rawDisplay(raw: RawPreview, wb?: FilmWb, trim = [1, 1, 1], mix?: number[][] | null, ev = 0) {
  const gain = rawGains(raw, wb);
  const matrix = raw.matrix.map((row, i) => row.map((v, j) => v * gain[j] * trim[i]));
  const out = mix ? mix.map(row => [0, 1, 2].map(c =>
    row[0] * matrix[0][c] + row[1] * matrix[1][c] + row[2] * matrix[2][c])) : matrix;
  const display = new Float32Array(raw.cameraRgb.length);
  const exposure = 2 ** ev;
  const encode = (x: number) => x <= 0.0031308 ? 12.92 * Math.max(0, x) : 1.055 * x ** (1 / 2.4) - 0.055;
  for (let i = 0; i < display.length; i += 3) {
    const r = raw.cameraRgb[i], g = raw.cameraRgb[i + 1], b = raw.cameraRgb[i + 2];
    for (let c = 0; c < 3; c++) display[i + c] = exposure * (out[c][0] * r + out[c][1] * g + out[c][2] * b);
    const R = display[i], G = display[i + 1], B = display[i + 2], peak = Math.max(R, G, B);
    let scale = 1, offset = 0;
    if (peak > knee) {
      const mapped = shoulder(peak);
      scale = mapped / peak;
      // Map luminance as well as peak in bright, broad-spectrum reflections.
      // Contract chroma along its original hue; a single bright primary keeps its colour.
      const y = .2126 * R + .7152 * G + .0722 * B;
      const middle = Math.max(Math.min(R, G), Math.min(Math.max(R, G), B));
      const weight = smoothstep(knee, 1.5, y) * smoothstep(.08, .4, middle / peak);
      const lum = shoulder(y);
      const slope = peak - y > 1e-6 ? (mapped - lum) / (peak - y) : 0;
      scale += weight * (slope - scale);
      offset = weight * (lum - y * slope);
    }
    for (let c = 0; c < 3; c++) {
      const value = encode(display[i + c] * scale + offset);
      const curve = raw.cameraTone;
      if (curve) {
        const at = Math.min(1, value) * (curve.length - 1), lo = Math.min(curve.length - 2, Math.floor(at));
        display[i + c] = curve[lo] + (at - lo) * (curve[lo + 1] - curve[lo]);
      } else display[i + c] = value;
    }
  }
  return display;
}

export function rawReference(raw: RawPreview, ev = 0): ImageData {
  const values = rawDisplay(raw, undefined, undefined, undefined, ev);
  const image = new ImageData(raw.width, raw.height);
  for (let p = 0, q = 0; p < image.data.length; p += 4, q += 3) {
    image.data[p] = values[q] * 255;
    image.data[p + 1] = values[q + 1] * 255;
    image.data[p + 2] = values[q + 2] * 255;
    image.data[p + 3] = 255;
  }
  return image;
}

/** Fast embedded JPEG thumbnail + EXIF orientation extractor for OM SYSTEM / Olympus .ORF files.
 *  Reads only the first 64 KiB header (or MakerNote 0x2020 preview slice), avoiding full 20 MB RAW reads on import. */
export async function extractOrfThumbFromFile(
  file: Blob,
): Promise<{ blob: Blob; orientation: number } | null> {
  const headLen = Math.min(file.size, 65536);
  if (headLen < 64) return null;
  const buf = await file.slice(0, headLen).arrayBuffer();
  const bytes = new Uint8Array(buf);
  const view = new DataView(buf);

  let orientation = 1;
  let previewStart = 0;
  let previewLen = 0;

  if (bytes[0] === 0x49 && bytes[1] === 0x49) {
    const ifd0 = view.getUint32(4, true);
    if (ifd0 > 0 && ifd0 + 2 <= bytes.length) {
      const n0 = view.getUint16(ifd0, true);
      let exifIfd = 0;
      for (let i = 0; i < n0 && ifd0 + 2 + (i + 1) * 12 <= bytes.length; i++) {
        const p = ifd0 + 2 + i * 12;
        const tag = view.getUint16(p, true);
        const val = view.getUint32(p + 8, true);
        if (tag === 0x0112) orientation = val & 0xffff;
        else if (tag === 0x8769) exifIfd = val;
      }
      if (exifIfd > 0 && exifIfd + 2 <= bytes.length) {
        const ne = view.getUint16(exifIfd, true);
        for (let i = 0; i < ne && exifIfd + 2 + (i + 1) * 12 <= bytes.length; i++) {
          const p = exifIfd + 2 + i * 12;
          if (view.getUint16(p, true) !== 0x927c) continue;
          const base = view.getUint32(p + 8, true);
          if (base + 18 > bytes.length) continue;
          const hdr = new TextDecoder('latin1').decode(bytes.subarray(base, base + 9));
          const mnIfd = hdr === 'OM SYSTEM' ? base + 16 : hdr.startsWith('OLYMPUS') ? base + 12 : 0;
          if (!mnIfd || mnIfd + 2 > bytes.length) continue;
          const nm = view.getUint16(mnIfd, true);
          for (let j = 0; j < nm && mnIfd + 2 + (j + 1) * 12 <= bytes.length; j++) {
            const mp = mnIfd + 2 + j * 12;
            if (view.getUint16(mp, true) !== 0x2020) continue;
            const cs = base + view.getUint32(mp + 8, true);
            if (cs + 2 > bytes.length) continue;
            const nc = view.getUint16(cs, true);
            for (let k = 0; k < nc && cs + 2 + (k + 1) * 12 <= bytes.length; k++) {
              const cp = cs + 2 + k * 12;
              const ctag = view.getUint16(cp, true);
              const cval = view.getUint32(cp + 8, true);
              if (ctag === 0x0101) previewStart = base + cval;
              else if (ctag === 0x0102) previewLen = cval;
            }
          }
        }
      }
    }
  }

  // 1. Fast path: small complete EXIF JPEG thumbnail inside first 64 KiB
  for (let i = 0; i + 4 < bytes.length; i++) {
    if (bytes[i] === 0xff && bytes[i + 1] === 0xd8 && bytes[i + 2] === 0xff) {
      for (let j = i + 3; j + 1 < bytes.length; j++) {
        if (bytes[j] === 0xff && bytes[j + 1] === 0xd9) {
          const len = j + 2 - i;
          if (len >= 1024) {
            return { blob: new Blob([bytes.subarray(i, j + 2)], { type: 'image/jpeg' }), orientation };
          }
          break;
        }
      }
      i += 2;
    }
  }

  // 2. Fallback: MakerNote 0x2020 embedded preview JPEG (~1 MB)
  if (previewStart > 0 && previewLen > 100 && previewStart + previewLen <= file.size) {
    const slice = file.slice(previewStart, previewStart + previewLen, 'image/jpeg');
    const sig = new Uint8Array(await slice.slice(0, 2).arrayBuffer());
    if (sig[0] === 0xff && sig[1] === 0xd8) {
      return { blob: slice, orientation };
    }
  }

  return null;
}
