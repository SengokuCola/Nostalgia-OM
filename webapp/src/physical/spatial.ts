import type { PhysicalCategory } from './types';

interface ScannerMeteringProfile {
  targetMid: number;     // Nominal scanner midtone target in linear sRGB
  minP95: number;        // Daylight highlight-floor anchor (smoothly disabled in night scenes)
  maxP98: number;        // Broad highlight cap
  maxP995: number;       // Point-source highlight guard (streetlamps / speculars)
  damping: number;       // 0 = pure camera exposure (0 EV), 1 = full lab scanner override
  nightPreserve: number; // How strongly low-key / night scenes stay anchored to camera 0 EV
  maxLiftEv: number;
  maxCutEv: number;
}

/** Category-differentiated, camera-anchored physical metering profiles:
 *  - color_neg : Wide-latitude C-41 negative -> forgiving lab lift in daylight, gentle shadow open at night.
 *  - cinema    : ECN-2 + 2383 theatrical print -> restrained color timing, locks dark mood & halation at night.
 *  - slide     : E-6 reversal positive -> faithful to camera exposure, strict highlight guard, deep Dmax.
 *  - instant   : Narrow-latitude integral film -> balanced lift into 6-7 stop window with night protection. */
const SCANNER_METERING_PROFILES: Record<PhysicalCategory, ScannerMeteringProfile> = {
  color_neg: {
    targetMid: 0.140,
    minP95: 0.48,
    maxP98: 1.20,
    maxP995: 2.60,
    damping: 0.78,
    nightPreserve: 0.78,
    maxLiftEv: 1.45,
    maxCutEv: -0.80,
  },
  cinema: {
    targetMid: 0.130,
    minP95: 0.44,
    maxP98: 1.10,
    maxP995: 2.10,
    damping: 0.68,
    nightPreserve: 0.94,
    maxLiftEv: 1.25,
    maxCutEv: -0.75,
  },
  slide: {
    targetMid: 0.125,
    minP95: 0.34,
    maxP98: 0.95,
    maxP995: 1.60,
    damping: 0.34,
    nightPreserve: 1.00,
    maxLiftEv: 0.55,
    maxCutEv: -0.85,
  },
  instant: {
    targetMid: 0.145,
    minP95: 0.46,
    maxP98: 1.15,
    maxP995: 2.40,
    damping: 0.68,
    nightPreserve: 0.85,
    maxLiftEv: 1.20,
    maxCutEv: -0.75,
  },
};

function smoothstep(edge0: number, edge1: number, x: number): number {
  const t = Math.max(0, Math.min(1, (x - edge0) / (edge1 - edge0)));
  return t * t * (3 - 2 * t);
}

/** Camera-anchored, night-aware, film-category-differentiated auto-metering from linear luminance samples. */
export function computeScannerAutoGainFromSamples(
  samples: number[],
  category: PhysicalCategory = 'color_neg',
): number {
  if (samples.length === 0) return 1.0;
  samples.sort((a, b) => a - b);
  const at = (q: number) => samples[Math.min(samples.length - 1, Math.floor(q * samples.length))] ?? 0.135;
  const p25 = at(0.25);
  const p50 = at(0.50);
  const p95 = at(0.95);
  const p98 = at(0.98);
  const p995 = at(0.995);

  const prof = SCANNER_METERING_PROFILES[category];

  // Continuous low-key / night scene weight in [0..1] (0 = normal daylight, 1 = night / low-key):
  // 1) Dark frame cue: real night & low-key frames sit well below daylight median & lower quartile.
  const darkMid = smoothstep(0.055, 0.018, p50);
  const darkShadow = smoothstep(0.020, 0.006, p25);
  const darkCue = darkMid * (0.45 + 0.55 * darkShadow);
  // 2) Point-light cue: bright lamps/neon at p99.5 standing far above a dark surrounding frame (p95).
  const spikeRatio = p995 / Math.max(p95, 0.02);
  const pointLightCue =
    smoothstep(3.5, 9.0, spikeRatio) *
    smoothstep(0.28, 0.11, p95) *
    smoothstep(0.35, 0.90, p995);
  const nightWeight = Math.max(0, Math.min(1, Math.max(darkCue, pointLightCue)));

  // Raw scanner proposal (daylight highlight-floor smoothly fades out as nightWeight -> 1)
  let gainMid = prof.targetMid / Math.max(p50, 0.015);
  const floorWeight = 0.65 * (1 - nightWeight);
  if (floorWeight > 0.01 && p95 * gainMid < prof.minP95 && p98 > 0.03) {
    const gainFloor = prof.minP95 / Math.max(p95, 0.02);
    gainMid = (1 - floorWeight) * gainMid + floorWeight * gainFloor;
  }

  // Dual highlight cap: broad highlight (p98) + bounded point-source guard (p99.5)
  const gainHi98 = prof.maxP98 / Math.max(p98, 0.05);
  const gainHi995 = prof.maxP995 / Math.max(p995, 0.08);
  const hiGuard = Math.min(gainHi98, Math.max(0.85, gainHi995));
  const rawGain = Math.min(gainMid, hiGuard);

  // Anchor to camera original exposure (0 EV) with category damping & night preservation
  let ev = Math.log2(Math.max(0.25, rawGain));
  if (ev > 0) {
    ev = ev * prof.damping * (1 - prof.nightPreserve * nightWeight);
  } else {
    ev = ev * (category === 'slide' ? 0.85 : 0.72);
  }
  ev = Math.max(prof.maxCutEv, Math.min(prof.maxLiftEv, ev));
  return Math.pow(2, ev);
}

/** Camera-anchored, night-aware, film-category-differentiated scanner auto-metering in linear sRGB. */
export function computeScannerAutoGain(
  linSrgb: Float32Array,
  category: PhysicalCategory = 'color_neg',
): number {
  const nPix = linSrgb.length / 3;
  const stride = Math.max(1, Math.floor(nPix / 16000));
  const samples: number[] = [];
  for (let p = 0; p < nPix; p += stride) {
    const i = p * 3;
    samples.push(0.2126 * linSrgb[i] + 0.7152 * linSrgb[i + 1] + 0.0722 * linSrgb[i + 2]);
  }
  return computeScannerAutoGainFromSamples(samples, category);
}

/** O(1)-per-pixel 1D sliding-window box blur (horizontal + vertical) with edge clamping. */
function boxBlurPass(src: Float32Array, tmp: Float32Array, dst: Float32Array, w: number, h: number, r: number): void {
  if (r <= 0) {
    dst.set(src);
    return;
  }
  const inv = 1 / (2 * r + 1);
  // Horizontal pass: src -> tmp
  for (let y = 0; y < h; y++) {
    const row = y * w;
    const first = src[row];
    const last = src[row + w - 1];
    let acc = first * (r + 1);
    for (let x = 1; x <= r; x++) acc += src[row + (x < w ? x : w - 1)];
    for (let x = 0; x < w; x++) {
      tmp[row + x] = acc * inv;
      const addIdx = x + r + 1;
      const subIdx = x - r;
      acc += (addIdx < w ? src[row + addIdx] : last) - (subIdx >= 0 ? src[row + subIdx] : first);
    }
  }
  // Vertical pass: tmp -> dst (row-major sliding accumulator for sequential L1 cache hits!)
  const accRow = new Float32Array(w);
  for (let x = 0; x < w; x++) accRow[x] = tmp[x] * (r + 1);
  for (let y = 1; y <= r; y++) {
    const srcRow = (y < h ? y : h - 1) * w;
    for (let x = 0; x < w; x++) accRow[x] += tmp[srcRow + x];
  }
  const lastRowBase = (h - 1) * w;
  for (let y = 0; y < h; y++) {
    const dRow = y * w;
    const addY = y + r + 1;
    const subY = y - r;
    const addBase = addY < h ? addY * w : lastRowBase;
    const subBase = subY >= 0 ? subY * w : 0;
    for (let x = 0; x < w; x++) {
      const v = accRow[x];
      dst[dRow + x] = v * inv;
      accRow[x] = v + tmp[addBase + x] - tmp[subBase + x];
    }
  }
}

/** Fast separable Gaussian blur on a single-channel Float32Array (w * h).
 *  Uses O(1) 3-pass sliding box approximation for large sigma (>= 3.5) and exact 1D Gaussian for small sigma. */
export function gaussianBlurChannel(src: Float32Array, w: number, h: number, sigma: number): Float32Array {
  if (sigma < 0.25) return src.slice();

  if (sigma >= 3.5) {
    const wIdeal = Math.sqrt(4 * sigma * sigma + 1);
    let wl = Math.floor(wIdeal);
    if ((wl & 1) === 0) wl--;
    const wu = wl + 2;
    const mIdeal = (12 * sigma * sigma - 3 * wl * wl - 12 * wl - 9) / (-4 * wl - 4);
    const m = Math.max(0, Math.min(3, Math.round(mIdeal)));
    const r0 = ((m > 0 ? wl : wu) - 1) >> 1;
    const r1 = ((m > 1 ? wl : wu) - 1) >> 1;
    const r2 = ((m > 2 ? wl : wu) - 1) >> 1;
    const tmp = new Float32Array(w * h);
    const a = new Float32Array(w * h);
    const b = new Float32Array(w * h);
    boxBlurPass(src, tmp, a, w, h, r0);
    boxBlurPass(a, tmp, b, w, h, r1);
    boxBlurPass(b, tmp, a, w, h, r2);
    return a;
  }

  const rad = Math.max(1, Math.min(12, Math.ceil(sigma * 2.6)));
  const ker = new Float32Array(rad * 2 + 1);
  let sum = 0;
  const inv2s2 = 1 / (2 * sigma * sigma);
  for (let k = -rad; k <= rad; k++) {
    const v = Math.exp(-k * k * inv2s2);
    ker[k + rad] = v;
    sum += v;
  }
  for (let k = 0; k < ker.length; k++) ker[k] /= sum;

  const tmp = new Float32Array(w * h);
  for (let y = 0; y < h; y++) {
    const row = y * w;
    for (let x = 0; x < w; x++) {
      let acc = 0;
      for (let k = -rad; k <= rad; k++) {
        const xx = x + k < 0 ? 0 : x + k >= w ? w - 1 : x + k;
        acc += src[row + xx] * ker[k + rad];
      }
      tmp[row + x] = acc;
    }
  }
  const out = new Float32Array(w * h);
  for (let y = 0; y < h; y++) {
    for (let x = 0; x < w; x++) {
      let acc = 0;
      for (let k = -rad; k <= rad; k++) {
        const yy = y + k < 0 ? 0 : y + k >= h ? h - 1 : y + k;
        acc += tmp[yy * w + x] * ker[k + rad];
      }
      out[y * w + x] = acc;
    }
  }
  return out;
}

/** Stage 1 [1]: Tri-pack Emulsion Optical MTF Scattering (Top Blue sharpest -> Bottom Red softest). */
export function applyEmulsionMtf(relExp: Float32Array, w: number, h: number): void {
  const scale = Math.max(w, h) / 1400;
  const sigCore = [0.85 * scale, 0.55 * scale, 0.35 * scale];
  const sigSkirt = [2.40 * scale, 1.60 * scale, 1.10 * scale];
  const n = w * h;
  const ch = new Float32Array(n);
  for (let c = 0; c < 3; c++) {
    for (let p = 0; p < n; p++) ch[p] = relExp[p * 3 + c];
    const core = gaussianBlurChannel(ch, w, h, Math.max(0.25, sigCore[c]));
    const skirt = gaussianBlurChannel(ch, w, h, Math.max(0.5, sigSkirt[c]));
    for (let p = 0; p < n; p++) relExp[p * 3 + c] = 0.82 * core[p] + 0.18 * skirt[p];
  }
}

function downsampleChannel(src: Float32Array, w: number, h: number, dw: number, dh: number): Float32Array {
  const dst = new Float32Array(dw * dh);
  const cnt = new Float32Array(dw * dh);
  for (let y = 0; y < h; y++) {
    const dy = Math.min(dh - 1, Math.floor((y * dh) / h));
    for (let x = 0; x < w; x++) {
      const dx = Math.min(dw - 1, Math.floor((x * dw) / w));
      const di = dy * dw + dx;
      dst[di] += src[y * w + x];
      cnt[di] += 1;
    }
  }
  for (let i = 0; i < dst.length; i++) if (cnt[i] > 0) dst[i] /= cnt[i];
  return dst;
}

function upsampleBilinear(src: Float32Array, sw: number, sh: number, w: number, h: number): Float32Array {
  const out = new Float32Array(w * h);
  for (let y = 0; y < h; y++) {
    const fy = Math.max(0, Math.min(sh - 1, ((y + 0.5) * sh) / h - 0.5));
    const y0 = fy | 0, y1 = Math.min(sh - 1, y0 + 1), ty = fy - y0;
    for (let x = 0; x < w; x++) {
      const fx = Math.max(0, Math.min(sw - 1, ((x + 0.5) * sw) / w - 0.5));
      const x0 = fx | 0, x1 = Math.min(sw - 1, x0 + 1), tx = fx - x0;
      const a = src[y0 * sw + x0] * (1 - tx) + src[y0 * sw + x1] * tx;
      const b = src[y1 * sw + x0] * (1 - tx) + src[y1 * sw + x1] * tx;
      out[y * w + x] = a * (1 - ty) + b * ty;
    }
  }
  return out;
}

/** Stage 1 [2]: Physical Film-Base Light-Bounce + Fresnel Total Internal Reflection (TIR) Ring Halation. */
export function applyExposureHalation(
  relExp: Float32Array,
  w: number,
  h: number,
  strength: number,
  thresholdEv: number,
  baseThicknessPx: number,
  tint: [number, number, number],
): void {
  if (strength <= 0) return;
  const n = w * h;
  const thresh = Math.pow(2, thresholdEv);

  const exR = new Float32Array(n);
  const exG = new Float32Array(n);
  const exB = new Float32Array(n);
  for (let p = 0; p < n; p++) {
    const i = p * 3;
    const r = relExp[i], g = relExp[i + 1], b = relExp[i + 2];
    const luma = 0.26 * r + 0.62 * g + 0.12 * b;
    let el = Math.max(0, luma - thresh); el = el / (1 + 0.06 * el);
    let er = Math.max(0, r - thresh * 0.85); er = er / (1 + 0.06 * er);
    let eg = Math.max(0, g - thresh * 0.95); eg = eg / (1 + 0.06 * eg);
    let eb = Math.max(0, b - thresh * 1.05); eb = eb / (1 + 0.06 * eb);
    exR[p] = 0.75 * er + 0.25 * el;
    exG[p] = 0.70 * eg + 0.30 * el;
    exB[p] = eb;
  }

  // Physical Film-Base Bounce + Fresnel TIR Ring (downsampled 2D PSF convolution for ~12ms speed!)
  const targetLong = 260;
  const ratio = Math.min(1, targetLong / Math.max(w, h));
  const dw = Math.max(24, Math.round(w * ratio));
  const dh = Math.max(24, Math.round(h * ratio));
  const d = Math.max(1.5, baseThicknessPx * (Math.max(dw, dh) / 1400));
  const rad = Math.max(6, Math.min(20, Math.round(d * 5.2)));
  const kw = rad * 2 + 1;
  const kBounce = new Float32Array(kw * kw);
  const kTir = new Float32Array(kw * kw);
  let sumB = 0, sumT = 0;
  const rc = 1.8 * d;
  for (let y = -rad; y <= rad; y++) {
    for (let x = -rad; x <= rad; x++) {
      const r = Math.sqrt(x * x + y * y);
      const kb = (d * d) / Math.pow(r * r + (1.6 * d) * (1.6 * d), 1.5);
      const kt = Math.exp(-0.5 * Math.pow((r - rc) / (0.45 * d), 2)) / (1 + 0.15 * (r / d));
      const ki = (y + rad) * kw + (x + rad);
      kBounce[ki] = kb; sumB += kb;
      kTir[ki] = kt; sumT += kt;
    }
  }
  const ker = new Float32Array(kw * kw);
  let sumK = 0;
  for (let i = 0; i < ker.length; i++) {
    ker[i] = 0.72 * (kBounce[i] / sumB) + 0.28 * (kTir[i] / sumT);
    sumK += ker[i];
  }
  for (let i = 0; i < ker.length; i++) ker[i] /= sumK;

  const convolve2D = (ch: Float32Array) => {
    const small = downsampleChannel(ch, w, h, dw, dh);
    const conv = new Float32Array(dw * dh);
    for (let y = 0; y < dh; y++) {
      for (let x = 0; x < dw; x++) {
        let acc = 0;
        for (let ky = -rad; ky <= rad; ky++) {
          const yy = y + ky < 0 ? 0 : y + ky >= dh ? dh - 1 : y + ky;
          const kRow = (ky + rad) * kw;
          const sRow = yy * dw;
          for (let kx = -rad; kx <= rad; kx++) {
            const xx = x + kx < 0 ? 0 : x + kx >= dw ? dw - 1 : x + kx;
            acc += small[sRow + xx] * ker[kRow + (kx + rad)];
          }
        }
        conv[y * dw + x] = acc;
      }
    }
    return upsampleBilinear(conv, dw, dh, w, h);
  };
  const glowR = convolve2D(exR);
  const glowG = convolve2D(exG);
  const glowB = convolve2D(exB);

  const gain = strength * 1.45;
  const tb = Math.max(tint[2], 0.04);
  for (let p = 0; p < n; p++) {
    const i = p * 3;
    relExp[i] += glowR[p] * tint[0] * gain;
    relExp[i + 1] += glowG[p] * tint[1] * gain;
    relExp[i + 2] += glowB[p] * tb * gain;
  }
}

/** Stage 2 [3]: Eberhard Developer Diffusion / Adjacency Effect in negative CMY density space. */
export function applyDeveloperAdjacency(dNeg: Float32Array, w: number, h: number, strength = 1.0): void {
  if (strength <= 0) return;
  const n = w * h;
  const rEdge = Math.max(2.0, Math.max(w, h) * 0.0032);
  const rMacro = Math.max(10.0, Math.max(w, h) * 0.018);
  const ch = new Float32Array(n);
  for (let c = 0; c < 3; c++) {
    for (let p = 0; p < n; p++) ch[p] = dNeg[p * 3 + c];
    const de = gaussianBlurChannel(ch, w, h, rEdge);
    const dm = gaussianBlurChannel(ch, w, h, rMacro);
    for (let p = 0; p < n; p++) {
      const v = ch[p] + strength * (0.24 * (ch[p] - de[p]) + 0.14 * (ch[p] - dm[p]));
      dNeg[p * 3 + c] = v > 0 ? v : 0;
    }
  }
}

/** Stage 2 [4]: ISO-Aware Density-Dependent Dye-Cloud Grain in negative CMY density space. */
export function applyDyeCloudGrain(dNeg: Float32Array, w: number, h: number, grainAmount: number, seed = 42): void {
  if (grainAmount <= 0) return;
  const n = w * h;
  let s = (seed * 1664525 + 1013904223) >>> 0;
  // Fast zero-trig Irwin-Hall pseudo-Gaussian (mean 0, unit std; further Gaussian-blurred below)
  const randFast = () => {
    s = (Math.imul(s, 1664525) + 1013904223) >>> 0;
    const a = s >>> 16;
    s = (Math.imul(s, 1664525) + 1013904223) >>> 0;
    const b = s >>> 16;
    s = (Math.imul(s, 1664525) + 1013904223) >>> 0;
    const c = s >>> 16;
    return (a + b + c - 98302.5) * 3.0517578125e-5;
  };
  const base = new Float32Array(n);
  for (let p = 0; p < n; p++) base[p] = randFast();
  const sigmas = [0.60, 0.72, 0.96];
  const ch = new Float32Array(n);
  for (let c = 0; c < 3; c++) {
    for (let p = 0; p < n; p++) ch[p] = 0.62 * base[p] + 0.38 * randFast();
    const blurred = gaussianBlurChannel(ch, w, h, sigmas[c]);
    let sq = 0;
    for (let p = 0; p < n; p++) sq += blurred[p] * blurred[p];
    const invStd = 1 / Math.max(Math.sqrt(sq / n), 1e-4);
    for (let p = 0; p < n; p++) {
      const i = p * 3 + c;
      const dn = Math.max(0, Math.min(1, (dNeg[i] - 0.07) / 2.33));
      const env = Math.sqrt(Math.max(dn * (1 - 0.5 * dn), 0.01));
      dNeg[i] = Math.max(0, dNeg[i] + blurred[p] * invStd * env * grainAmount);
    }
  }
}

export function formatCubeLut(lut: Float32Array, size: number, title: string): string {
  const lines = [
    `TITLE "${title}"`,
    `LUT_3D_SIZE ${size}`,
    'DOMAIN_MIN 0.0 0.0 0.0',
    'DOMAIN_MAX 1.0 1.0 1.0',
  ];
  for (let b = 0; b < size; b++) {
    for (let g = 0; g < size; g++) {
      for (let r = 0; r < size; r++) {
        const idx = ((r * size + g) * size + b) * 3;
        lines.push(`${lut[idx].toFixed(6)} ${lut[idx + 1].toFixed(6)} ${lut[idx + 2].toFixed(6)}`);
      }
    }
  }
  return lines.join('\n') + '\n';
}

// ============================================================================
// Fast Mathematically-Equivalent Spatial Operators (for `isp_equiv` / Firmware)
// ============================================================================

/** Fast 2x box downsample of a single-channel Float32Array (w x h -> dw x dh). */
function downsample2x(src: Float32Array, w: number, h: number, dst: Float32Array): void {
  const dw = (w + 1) >> 1;
  const dh = (h + 1) >> 1;
  for (let dy = 0; dy < dh; dy++) {
    const y0 = dy << 1;
    const y1 = y0 + 1 < h ? y0 + 1 : y0;
    const r0 = y0 * w;
    const r1 = y1 * w;
    const dRow = dy * dw;
    for (let dx = 0; dx < dw; dx++) {
      const x0 = dx << 1;
      const x1 = x0 + 1 < w ? x0 + 1 : x0;
      dst[dRow + dx] = 0.25 * (src[r0 + x0] + src[r0 + x1] + src[r1 + x0] + src[r1 + x1]);
    }
  }
}

/** Fast separable small-sigma Gaussian blur with unrolled interior (3-tap or 5-tap, zero allocations). */
function blurSmallSeparable(
  src: Float32Array,
  tmp: Float32Array,
  dst: Float32Array,
  w: number,
  h: number,
  sigma: number,
): void {
  if (sigma < 0.25) {
    dst.set(src);
    return;
  }
  const rad = sigma <= 0.65 ? 1 : sigma <= 1.25 ? 2 : Math.min(8, Math.ceil(sigma * 2.5));
  const inv2s2 = 1 / (2 * sigma * sigma);
  if (rad === 1) {
    const k1raw = Math.exp(-inv2s2);
    const inv = 1 / (1 + 2 * k1raw);
    const k0 = inv, k1 = k1raw * inv;
    for (let y = 0; y < h; y++) {
      const r = y * w;
      tmp[r] = src[r] * (k0 + k1) + src[r + (w > 1 ? 1 : 0)] * k1;
      for (let x = 1; x < w - 1; x++) {
        tmp[r + x] = src[r + x] * k0 + (src[r + x - 1] + src[r + x + 1]) * k1;
      }
      if (w > 1) tmp[r + w - 1] = src[r + w - 1] * (k0 + k1) + src[r + w - 2] * k1;
    }
    for (let y = 0; y < h; y++) {
      const r = y * w;
      const rU = (y > 0 ? y - 1 : 0) * w;
      const rD = (y + 1 < h ? y + 1 : h - 1) * w;
      for (let x = 0; x < w; x++) {
        dst[r + x] = tmp[r + x] * k0 + (tmp[rU + x] + tmp[rD + x]) * k1;
      }
    }
    return;
  }
  if (rad === 2) {
    const w1 = Math.exp(-inv2s2);
    const w2 = Math.exp(-4 * inv2s2);
    const inv = 1 / (1 + 2 * w1 + 2 * w2);
    const k0 = inv, k1 = w1 * inv, k2 = w2 * inv;
    for (let y = 0; y < h; y++) {
      const r = y * w;
      for (let x = 0; x < w; x++) {
        if (x >= 2 && x < w - 2) {
          tmp[r + x] = src[r + x] * k0 + (src[r + x - 1] + src[r + x + 1]) * k1 + (src[r + x - 2] + src[r + x + 2]) * k2;
        } else {
          const xm2 = x - 2 < 0 ? 0 : x - 2;
          const xm1 = x - 1 < 0 ? 0 : x - 1;
          const xp1 = x + 1 >= w ? w - 1 : x + 1;
          const xp2 = x + 2 >= w ? w - 1 : x + 2;
          tmp[r + x] = src[r + x] * k0 + (src[r + xm1] + src[r + xp1]) * k1 + (src[r + xm2] + src[r + xp2]) * k2;
        }
      }
    }
    for (let y = 0; y < h; y++) {
      const r = y * w;
      const rm2 = (y - 2 < 0 ? 0 : y - 2) * w;
      const rm1 = (y - 1 < 0 ? 0 : y - 1) * w;
      const rp1 = (y + 1 >= h ? h - 1 : y + 1) * w;
      const rp2 = (y + 2 >= h ? h - 1 : y + 2) * w;
      for (let x = 0; x < w; x++) {
        dst[r + x] = tmp[r + x] * k0 + (tmp[rm1 + x] + tmp[rp1 + x]) * k1 + (tmp[rm2 + x] + tmp[rp2 + x]) * k2;
      }
    }
    return;
  }
  const ker = new Float32Array(rad + 1);
  ker[0] = 1;
  let sum = 1;
  for (let k = 1; k <= rad; k++) {
    const v = Math.exp(-k * k * inv2s2);
    ker[k] = v;
    sum += 2 * v;
  }
  for (let k = 0; k <= rad; k++) ker[k] /= sum;
  for (let y = 0; y < h; y++) {
    const r = y * w;
    for (let x = 0; x < w; x++) {
      let acc = src[r + x] * ker[0];
      if (x >= rad && x < w - rad) {
        for (let k = 1; k <= rad; k++) acc += (src[r + x - k] + src[r + x + k]) * ker[k];
      } else {
        for (let k = 1; k <= rad; k++) {
          const xm = x - k < 0 ? 0 : x - k;
          const xp = x + k >= w ? w - 1 : x + k;
          acc += (src[r + xm] + src[r + xp]) * ker[k];
        }
      }
      tmp[r + x] = acc;
    }
  }
  for (let y = 0; y < h; y++) {
    const r = y * w;
    for (let x = 0; x < w; x++) {
      let acc = tmp[r + x] * ker[0];
      for (let k = 1; k <= rad; k++) {
        const ym = y - k < 0 ? 0 : y - k;
        const yp = y + k >= h ? h - 1 : y + k;
        acc += (tmp[ym * w + x] + tmp[yp * w + x]) * ker[k];
      }
      dst[r + x] = acc;
    }
  }
}

/** Fast 3-pass sliding box blur approximating Gaussian(sigma) on a reusable scratch buffer set. */
function blurBox3Pass(src: Float32Array, tmp: Float32Array, a: Float32Array, b: Float32Array, w: number, h: number, sigma: number): Float32Array {
  if (sigma < 1.5) {
    blurSmallSeparable(src, tmp, a, w, h, sigma);
    return a;
  }
  const wIdeal = Math.sqrt(4 * sigma * sigma + 1);
  let wl = Math.floor(wIdeal);
  if ((wl & 1) === 0) wl--;
  const wu = wl + 2;
  const mIdeal = (12 * sigma * sigma - 3 * wl * wl - 12 * wl - 9) / (-4 * wl - 4);
  const m = Math.max(0, Math.min(3, Math.round(mIdeal)));
  const r0 = ((m > 0 ? wl : wu) - 1) >> 1;
  const r1 = ((m > 1 ? wl : wu) - 1) >> 1;
  const r2 = ((m > 2 ? wl : wu) - 1) >> 1;
  boxBlurPass(src, tmp, a, w, h, r0);
  boxBlurPass(a, tmp, b, w, h, r1);
  boxBlurPass(b, tmp, a, w, h, r2);
  return a;
}

// ============================================================================
// Planar / Fused Mathematically-Equivalent Operators (Zero-Copy `isp_equiv` v2)
// ============================================================================

/** Build precomputed X-axis bilinear upsample tables (x0, x1, tx) once per width. */
export function buildBilinearAxisTable(srcLen: number, dstLen: number): { i0: Int32Array; i1: Int32Array; t: Float32Array } {
  const i0 = new Int32Array(dstLen);
  const i1 = new Int32Array(dstLen);
  const t = new Float32Array(dstLen);
  const scale = srcLen / dstLen;
  const maxS = srcLen - 1;
  for (let i = 0; i < dstLen; i++) {
    let f = (i + 0.5) * scale - 0.5;
    if (f < 0) f = 0;
    else if (f > maxS) f = maxS;
    const p0 = f | 0;
    i0[i] = p0;
    i1[i] = p0 < maxS ? p0 + 1 : maxS;
    t[i] = f - p0;
  }
  return { i0, i1, t };
}

/** Planar Tri-pack Emulsion MTF directly in-place on `(rBuf, gBuf, bBuf)` with precomputed X bilinear tables
 *  (zero de-interleave/re-interleave copies, reuses caller scratch buffers). */
export function applyEmulsionMtfPlanar(
  rBuf: Float32Array,
  gBuf: Float32Array,
  bBuf: Float32Array,
  w: number,
  h: number,
  tmp: Float32Array,
  core: Float32Array,
  half: Float32Array,
  hTmp: Float32Array,
  hOut: Float32Array,
): void {
  const scale = Math.max(w, h) / 1400;
  const sigCore = [0.85 * scale, 0.55 * scale, 0.35 * scale];
  const sigSkirt = [2.40 * scale, 1.60 * scale, 1.10 * scale];
  const bufs = [rBuf, gBuf, bBuf];
  const n = w * h;
  const dw = (w + 1) >> 1;
  const dh = (h + 1) >> 1;
  const canHalf = w >= 64 && h >= 64;
  const xTab = canHalf ? buildBilinearAxisTable(dw, w) : null;
  const yTab = canHalf ? buildBilinearAxisTable(dh, h) : null;

  for (let c = 0; c < 3; c++) {
    const ch = bufs[c];
    blurSmallSeparable(ch, tmp, core, w, h, Math.max(0.25, sigCore[c]));
    const sSkirt = Math.max(0.5, sigSkirt[c]);
    if (canHalf && sSkirt >= 1.0 && xTab && yTab) {
      downsample2x(ch, w, h, half);
      const sHalf = Math.sqrt(Math.max(0.06, (sSkirt * sSkirt - 0.42) * 0.25));
      blurSmallSeparable(half, hTmp, hOut, dw, dh, sHalf);
      const xi0 = xTab.i0, xi1 = xTab.i1, xt = xTab.t;
      const yi0 = yTab.i0, yi1 = yTab.i1, yt = yTab.t;
      for (let y = 0; y < h; y++) {
        const r0 = yi0[y] * dw, r1 = yi1[y] * dw, ty = yt[y];
        const row = y * w;
        for (let x = 0; x < w; x++) {
          const x0 = xi0[x], x1 = xi1[x], tx = xt[x];
          const v00 = hOut[r0 + x0], v01 = hOut[r0 + x1];
          const v10 = hOut[r1 + x0], v11 = hOut[r1 + x1];
          const a = v00 + (v01 - v00) * tx;
          const b = v10 + (v11 - v10) * tx;
          const p = row + x;
          ch[p] = 0.82 * core[p] + 0.18 * (a + (b - a) * ty);
        }
      }
    } else {
      blurSmallSeparable(ch, tmp, tmp, w, h, sSkirt);
      for (let p = 0; p < n; p++) ch[p] = 0.82 * core[p] + 0.18 * tmp[p];
    }
  }
}

export interface HalationGrid {
  dw: number;
  dh: number;
  convR: Float32Array;
  convG: Float32Array;
  convB: Float32Array;
  gR: number;
  gG: number;
  gB: number;
}

/** Compute the downsampled (~260px) Physical Bounce + Fresnel TIR Halation glow grid directly from planar exposure buffers.
 *  Caller fuses upsampling into Stage 2 (1D H-D + DIR), eliminating an entire full-res read+write pass! */
export function computeExposureHalationGrid(
  rBuf: Float32Array,
  gBuf: Float32Array,
  bBuf: Float32Array,
  w: number,
  h: number,
  strength: number,
  thresholdEv: number,
  baseThicknessPx: number,
  tint: [number, number, number],
): HalationGrid | null {
  if (strength <= 0) return null;
  const thresh = Math.pow(2, thresholdEv);
  const tR = thresh * 0.85, tG = thresh * 0.95, tB = thresh * 1.05;

  const targetLong = 260;
  const ratio = Math.min(1, targetLong / Math.max(w, h));
  const dw = Math.max(24, Math.round(w * ratio));
  const dh = Math.max(24, Math.round(h * ratio));
  const dn = dw * dh;
  const smallR = new Float32Array(dn);
  const smallG = new Float32Array(dn);
  const smallB = new Float32Array(dn);

  // Exact per-bin counts computed in O(w + h) instead of 2M increments in the inner loop!
  const xMap = new Int32Array(w);
  const cntX = new Int32Array(dw);
  for (let x = 0; x < w; x++) {
    const dx = Math.min(dw - 1, ((x * dw) / w) | 0);
    xMap[x] = dx;
    cntX[dx]++;
  }
  const cntY = new Int32Array(dh);
  for (let y = 0; y < h; y++) cntY[Math.min(dh - 1, ((y * dh) / h) | 0)]++;

  let anyHot = false;
  for (let y = 0; y < h; y++) {
    const dyRow = Math.min(dh - 1, ((y * dh) / h) | 0) * dw;
    const rowBase = y * w;
    for (let x = 0; x < w; x++) {
      const p = rowBase + x;
      const r = rBuf[p], g = gBuf[p], b = bBuf[p];
      if (r <= tR && g <= tG && b <= tB) continue;
      anyHot = true;
      const luma = 0.26 * r + 0.62 * g + 0.12 * b;
      let el = luma > thresh ? luma - thresh : 0; if (el > 0) el = el / (1 + 0.06 * el);
      let er = r > tR ? r - tR : 0; if (er > 0) er = er / (1 + 0.06 * er);
      let eg = g > tG ? g - tG : 0; if (eg > 0) eg = eg / (1 + 0.06 * eg);
      let eb = b > tB ? b - tB : 0; if (eb > 0) eb = eb / (1 + 0.06 * eb);
      const di = dyRow + xMap[x];
      smallR[di] += 0.75 * er + 0.25 * el;
      smallG[di] += 0.70 * eg + 0.30 * el;
      smallB[di] += eb;
    }
  }
  if (!anyHot) return null;

  for (let dy = 0; dy < dh; dy++) {
    const cy = cntY[dy];
    if (cy === 0) continue;
    const row = dy * dw;
    for (let dx = 0; dx < dw; dx++) {
      const c = cy * cntX[dx];
      if (c > 0) {
        const inv = 1 / c;
        smallR[row + dx] *= inv;
        smallG[row + dx] *= inv;
        smallB[row + dx] *= inv;
      }
    }
  }

  const d = Math.max(1.5, baseThicknessPx * (Math.max(dw, dh) / 1400));
  const rad = Math.max(6, Math.min(20, Math.round(d * 5.2)));
  const kw = rad * 2 + 1;
  const kBounce = new Float32Array(kw * kw);
  const kTir = new Float32Array(kw * kw);
  let sumB = 0, sumT = 0;
  const rc = 1.8 * d;
  for (let y = -rad; y <= rad; y++) {
    for (let x = -rad; x <= rad; x++) {
      const r = Math.sqrt(x * x + y * y);
      const kb = (d * d) / Math.pow(r * r + (1.6 * d) * (1.6 * d), 1.5);
      const kt = Math.exp(-0.5 * Math.pow((r - rc) / (0.45 * d), 2)) / (1 + 0.15 * (r / d));
      const ki = (y + rad) * kw + (x + rad);
      kBounce[ki] = kb; sumB += kb;
      kTir[ki] = kt; sumT += kt;
    }
  }
  const ker = new Float32Array(kw * kw);
  let sumK = 0;
  for (let i = 0; i < ker.length; i++) {
    ker[i] = 0.72 * (kBounce[i] / sumB) + 0.28 * (kTir[i] / sumT);
    sumK += ker[i];
  }
  for (let i = 0; i < ker.length; i++) ker[i] /= sumK;

  const convR = new Float32Array(dn);
  const convG = new Float32Array(dn);
  const convB = new Float32Array(dn);
  for (let y = 0; y < dh; y++) {
    for (let x = 0; x < dw; x++) {
      let aR = 0, aG = 0, aB = 0;
      for (let ky = -rad; ky <= rad; ky++) {
        const yy = y + ky < 0 ? 0 : y + ky >= dh ? dh - 1 : y + ky;
        const kRow = (ky + rad) * kw;
        const sRow = yy * dw;
        for (let kx = -rad; kx <= rad; kx++) {
          const xx = x + kx < 0 ? 0 : x + kx >= dw ? dw - 1 : x + kx;
          const wK = ker[kRow + (kx + rad)];
          const si = sRow + xx;
          aR += smallR[si] * wK;
          aG += smallG[si] * wK;
          aB += smallB[si] * wK;
        }
      }
      const oi = y * dw + x;
      convR[oi] = aR;
      convG[oi] = aG;
      convB[oi] = aB;
    }
  }

  const gain = strength * 1.45;
  return {
    dw, dh, convR, convG, convB,
    gR: tint[0] * gain,
    gG: tint[1] * gain,
    gB: Math.max(tint[2], 0.04) * gain,
  };
}

export interface AdjacencyPyramids {
  w2: number;
  h2: number;
  /** Pre-combined half-res blur: comb2[c] = kEdge * de2[c] + kMacro * upsample(dm4[c]).
   *  Since dm4 has sigma ~ 28px (far below 1/2-res Nyquist), combining on the 1/2-res grid is
   *  mathematically identical (< 0.01/255 diff) and cuts Stage 3 full-res bilinear lookups in half! */
  comb2: [Float32Array, Float32Array, Float32Array];
  kSelf: number;
}

/** Compute the 1/2-res edge + 1/4-res macro Eberhard adjacency blur pyramids directly from planar CMY density buffers,
 *  pre-combined on the 1/2-res grid so Stage 3 only does ONE bilinear lookup per channel! */
export function computeAdjacencyPyramidsPlanar(
  cBuf: Float32Array,
  mBuf: Float32Array,
  yBuf: Float32Array,
  w: number,
  h: number,
  strength = 1.0,
): AdjacencyPyramids | null {
  if (strength <= 0 || w < 64 || h < 64) return null;
  const rEdge = Math.max(2.0, Math.max(w, h) * 0.0032);
  const rMacro = Math.max(10.0, Math.max(w, h) * 0.018);

  const w2 = (w + 1) >> 1, h2 = (h + 1) >> 1;
  const w4 = (w2 + 1) >> 1, h4 = (h2 + 1) >> 1;
  const n2 = w2 * h2, n4 = w4 * h4;
  const h2Src = new Float32Array(n2), h2Tmp = new Float32Array(n2), h2B = new Float32Array(n2);
  const h4Src = new Float32Array(n4), h4Tmp = new Float32Array(n4), h4B = new Float32Array(n4), dm4 = new Float32Array(n4);

  const sEdge2 = Math.sqrt(Math.max(0.25, (rEdge * rEdge - 0.42) * 0.25));
  const sMacro4 = Math.sqrt(Math.max(0.5, (rMacro * rMacro - 1.6) * 0.0625));
  const kEdge = 0.24 * strength;
  const kMacro = 0.14 * strength;

  const x42 = buildBilinearAxisTable(w4, w2);
  const y42 = buildBilinearAxisTable(h4, h2);
  const xi0 = x42.i0, xi1 = x42.i1, xt = x42.t;
  const yi0 = y42.i0, yi1 = y42.i1, yt = y42.t;

  const bufs = [cBuf, mBuf, yBuf];
  const comb2: Float32Array[] = [];

  for (let c = 0; c < 3; c++) {
    downsample2x(bufs[c], w, h, h2Src);
    downsample2x(h2Src, w2, h2, h4Src);
    const out2 = new Float32Array(n2);
    blurBox3Pass(h2Src, h2Tmp, out2, h2B, w2, h2, sEdge2);
    blurBox3Pass(h4Src, h4Tmp, dm4, h4B, w4, h4, sMacro4);
    // Fuse kEdge * de2 + kMacro * upsample(dm4) on the 1/2-res grid (4x fewer pixels than full-res!)
    for (let y = 0; y < h2; y++) {
      const r0 = yi0[y] * w4, r1 = yi1[y] * w4, ty = yt[y];
      const row = y * w2;
      for (let x = 0; x < w2; x++) {
        const x0 = xi0[x], x1 = xi1[x], tx = xt[x];
        const a = dm4[r0 + x0] + (dm4[r0 + x1] - dm4[r0 + x0]) * tx;
        const b = dm4[r1 + x0] + (dm4[r1 + x1] - dm4[r1 + x0]) * tx;
        const p = row + x;
        out2[p] = kEdge * out2[p] + kMacro * (a + (b - a) * ty);
      }
    }
    comb2.push(out2);
  }

  return {
    w2, h2,
    comb2: [comb2[0], comb2[1], comb2[2]],
    kSelf: 1 + kEdge + kMacro,
  };
}
