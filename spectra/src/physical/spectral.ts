import type { InversionMethod } from './types';

export const XYZ_TO_SRGB: readonly [readonly number[], readonly number[], readonly number[]] = [
  [3.2404542, -1.5371385, -0.4985314],
  [-0.9692660, 1.8760108, 0.0415560],
  [0.0556434, -0.2040259, 1.0572252],
];

export const BRADFORD_D50_TO_D65: readonly [readonly number[], readonly number[], readonly number[]] = [
  [0.9555766, -0.0230393, 0.0631636],
  [-0.0282895, 1.0099416, 0.0210077],
  [0.0122982, -0.0204830, 1.3299098],
];

export function planckSpd(wl: Float32Array, tempK: number, uvTaper = false): Float32Array {
  const n = wl.length;
  const spd = new Float32Array(n);
  let ref = 1;
  let refIdx = 0;
  let bestDist = 1e9;
  for (let i = 0; i < n; i++) {
    const lamM = wl[i] * 1e-9;
    let v = (1.0 / Math.pow(lamM, 5)) / (Math.exp(1.4388e-2 / (lamM * tempK)) - 1.0);
    if (uvTaper && wl[i] < 410) {
      v *= 0.35 + 0.65 * Math.max(0, Math.min(1, (wl[i] - 380) / 30));
    }
    spd[i] = v;
    const d = Math.abs(wl[i] - 560);
    if (d < bestDist) {
      bestDist = d;
      refIdx = i;
    }
  }
  ref = Math.max(spd[refIdx], 1e-12);
  for (let i = 0; i < n; i++) spd[i] /= ref;
  return spd;
}

export function cie1931Cmf(wl: Float32Array): Float32Array {
  // Returns flat (n * 3) array [x, y, z, ...]
  const n = wl.length;
  const out = new Float32Array(n * 3);
  const g = (w: number, mu: number, s1: number, s2: number) => {
    const t = (w - mu) / (w < mu ? s1 : s2);
    return Math.exp(-0.5 * t * t);
  };
  for (let i = 0; i < n; i++) {
    const w = wl[i];
    out[i * 3] = 1.056 * g(w, 599.8, 37.9, 31.0) + 0.362 * g(w, 442.0, 16.0, 26.7) - 0.065 * g(w, 501.1, 20.4, 26.2);
    out[i * 3 + 1] = 0.821 * g(w, 568.8, 46.9, 40.5) + 0.286 * g(w, 530.9, 16.3, 31.1);
    out[i * 3 + 2] = 1.217 * g(w, 437.0, 11.8, 36.0) + 0.681 * g(w, 459.0, 26.0, 13.8);
  }
  return out;
}

export function srgbToLinear(c: number): number {
  const x = Math.max(0, Math.min(1, c));
  return x <= 0.04045 ? x / 12.92 : Math.pow((x + 0.055) / 1.055, 2.4);
}

export function linearToSrgb(c: number): number {
  const x = Math.max(0, Math.min(1, c));
  return x <= 0.0031308 ? 12.92 * x : 1.055 * Math.pow(x, 1 / 2.4) - 0.055;
}

export function softGamutCompressPixel(r: number, g: number, b: number): [number, number, number] {
  const mx = Math.max(r, g, b, 1e-6);
  const mn = Math.min(r, g, b);
  if (mn < 0) {
    const t = -mn / (mx - mn + 1e-6);
    const k = Math.min(t * 0.92, 0.95);
    r = r * (1 - k) + mx * k;
    g = g * (1 - k) + mx * k;
    b = b * (1 - k) + mx * k;
  }
  return [Math.max(0, Math.min(1, r)), Math.max(0, Math.min(1, g)), Math.max(0, Math.min(1, b))];
}

function solve3x3(a: Float64Array, b: Float64Array): [number, number, number] {
  // Gaussian elimination with partial pivoting for 3x3 linear system
  const m = [
    [a[0], a[1], a[2], b[0]],
    [a[3], a[4], a[5], b[1]],
    [a[6], a[7], a[8], b[2]],
  ];
  for (let col = 0; col < 3; col++) {
    let pivot = col;
    for (let r = col + 1; r < 3; r++) {
      if (Math.abs(m[r][col]) > Math.abs(m[pivot][col])) pivot = r;
    }
    if (pivot !== col) {
      const tmp = m[col];
      m[col] = m[pivot];
      m[pivot] = tmp;
    }
    const diag = m[col][col];
    if (Math.abs(diag) < 1e-12) return [0, 0, 0];
    for (let r = col + 1; r < 3; r++) {
      const f = m[r][col] / diag;
      for (let c = col; c < 4; c++) m[r][c] -= f * m[col][c];
    }
  }
  const x = [0, 0, 0];
  for (let r = 2; r >= 0; r--) {
    let s = m[r][3];
    for (let c = r + 1; c < 3; c++) s -= m[r][c] * x[c];
    x[r] = s / m[r][r];
  }
  return [x[0], x[1], x[2]];
}

export class BrowserSpectralInverter {
  readonly wl: Float32Array;
  readonly d55: Float32Array;
  readonly wlNorm: Float32Array;
  readonly mObs: Float32Array; // 3 x n
  readonly smitsPrimaries: Float32Array; // 3 x n
  readonly usgsBasis: Float32Array; // 3 x n (pre-composed D^T * pinv)
  private hanatosLut: Float32Array | null = null; // gridN^3 * 3
  readonly hanatosGridN = 12;

  constructor(wl: Float32Array, d55: Float32Array) {
    this.wl = wl;
    this.d55 = d55;
    const n = wl.length;
    this.wlNorm = new Float32Array(n);
    for (let i = 0; i < n; i++) this.wlNorm[i] = (wl[i] - 580) / 200;

    // Build D65 observer matrix M_obs (3 x n)
    const d65 = planckSpd(wl, 6504, true);
    const cmf = cie1931Cmf(wl);
    const w65 = [0, 0, 0];
    for (let i = 0; i < n; i++) {
      w65[0] += d65[i] * cmf[i * 3];
      w65[1] += d65[i] * cmf[i * 3 + 1];
      w65[2] += d65[i] * cmf[i * 3 + 2];
    }
    const targetW = [0.95047, 1.0, 1.08883];
    this.mObs = new Float32Array(3 * n);
    for (let i = 0; i < n; i++) {
      const x = d65[i] * cmf[i * 3] * (targetW[0] / Math.max(w65[0], 1e-6));
      const y = d65[i] * cmf[i * 3 + 1] * (targetW[1] / Math.max(w65[1], 1e-6));
      const z = d65[i] * cmf[i * 3 + 2] * (targetW[2] / Math.max(w65[2], 1e-6));
      for (let c = 0; c < 3; c++) {
        this.mObs[c * n + i] = XYZ_TO_SRGB[c][0] * x + XYZ_TO_SRGB[c][1] * y + XYZ_TO_SRGB[c][2] * z;
      }
    }

    // 1. Smits partition-of-unity smooth primaries (3 x n)
    this.smitsPrimaries = new Float32Array(3 * n);
    for (let i = 0; i < n; i++) {
      const sr = 1 / (1 + Math.exp(-(wl[i] - 585) / 8.5));
      const sb = 1 / (1 + Math.exp((wl[i] - 492) / 8.5));
      const sg = Math.max(0, 1 - sr - sb);
      this.smitsPrimaries[i] = sr;
      this.smitsPrimaries[n + i] = sg;
      this.smitsPrimaries[2 * n + i] = sb;
    }

    // 2. USGS 10-material natural reflectance dictionary -> pre-composed 3 x n reconstruction basis
    this.usgsBasis = this.buildUsgsBasis();
  }

  private buildUsgsBasis(): Float32Array {
    const n = this.wl.length;
    const g = (w: number, mu: number, s: number) => Math.exp(-0.5 * Math.pow((w - mu) / s, 2));
    const M = 10;
    const D = new Float32Array(M * n);
    for (let i = 0; i < n; i++) {
      const w = this.wl[i];
      const vals = [
        1.0,
        0.05 + 0.16 * g(w, 550, 26) + 0.72 / (1 + Math.exp(-(w - 700) / 8)),
        0.05 + 0.70 / (1 + Math.exp(-(w - 535) / 14)),
        0.15 + 0.80 * Math.pow(400 / w, 3.2),
        0.08 + 0.55 / (1 + Math.exp(-(w - 585) / 22)),
        0.12 + 0.45 / (1 + Math.exp(-(w - 545) / 35)) - 0.12 * g(w, 560, 18),
        0.08 + 0.35 * (w - 380) / 400,
        0.45 * g(w, 425, 28) + 0.48 * g(w, 660, 32),
        0.65 * g(w, 485, 38),
        0.60 * g(w, 530, 32),
      ];
      for (let m = 0; m < M; m++) D[m * n + i] = Math.max(0.01, Math.min(1.0, vals[m]));
    }
    // A = M_obs @ D^T (3 x M)
    const A = new Float64Array(3 * M);
    for (let c = 0; c < 3; c++) {
      for (let m = 0; m < M; m++) {
        let sum = 0;
        for (let i = 0; i < n; i++) sum += this.mObs[c * n + i] * D[m * n + i];
        A[c * M + m] = sum;
      }
    }
    // AAt = A @ A^T + 1e-4 * I (3 x 3)
    const AAt = new Float64Array(9);
    for (let r = 0; r < 3; r++) {
      for (let c = 0; c < 3; c++) {
        let sum = r === c ? 1e-4 : 0;
        for (let m = 0; m < M; m++) sum += A[r * M + m] * A[c * M + m];
        AAt[r * 3 + c] = sum;
      }
    }
    // pinv = A^T @ inv(AAt) (M x 3)
    const pinv = new Float64Array(M * 3);
    for (let c = 0; c < 3; c++) {
      const rhs = new Float64Array([c === 0 ? 1 : 0, c === 1 ? 1 : 0, c === 2 ? 1 : 0]);
      const col = solve3x3(AAt, rhs);
      for (let m = 0; m < M; m++) {
        pinv[m * 3 + c] = A[m] * col[0] + A[M + m] * col[1] + A[2 * M + m] * col[2];
      }
    }
    // Basis (3 x n) = pinv^T @ D
    const basis = new Float32Array(3 * n);
    for (let c = 0; c < 3; c++) {
      for (let i = 0; i < n; i++) {
        let sum = 0;
        for (let m = 0; m < M; m++) sum += pinv[m * 3 + c] * D[m * n + i];
        basis[c * n + i] = sum;
      }
    }
    return basis;
  }

  private getHanatosLut(): Float32Array {
    if (this.hanatosLut) return this.hanatosLut;
    const gn = this.hanatosGridN;
    const n = this.wl.length;
    const lut = new Float32Array(gn * gn * gn * 3);
    const J = new Float64Array(9);
    const JtJ = new Float64Array(9);
    const Jte = new Float64Array(3);
    const pred = new Float64Array(3);
    const err = new Float64Array(3);

    let idx = 0;
    for (let ri = 0; ri < gn; ri++) {
      const tr = 0.02 + (0.96 * ri) / (gn - 1);
      for (let gi = 0; gi < gn; gi++) {
        const tg = 0.02 + (0.96 * gi) / (gn - 1);
        for (let bi = 0; bi < gn; bi++) {
          const tb = 0.02 + (0.96 * bi) / (gn - 1);
          let c0 = 0, c1 = 0, c2 = 0;
          for (let it = 0; it < 12; it++) {
            pred[0] = pred[1] = pred[2] = 0;
            J.fill(0);
            for (let i = 0; i < n; i++) {
              const x = this.wlNorm[i];
              const x2 = x * x;
              const p = c0 * x2 + c1 * x + c2;
              const sq = Math.sqrt(1 + p * p);
              const R = 0.5 + p / (2 * sq);
              const dR = 0.5 / (sq * (1 + p * p));
              const m0 = this.mObs[i], m1 = this.mObs[n + i], m2 = this.mObs[2 * n + i];
              pred[0] += R * m0; pred[1] += R * m1; pred[2] += R * m2;
              const d0 = dR * x2, d1 = dR * x, d2 = dR;
              J[0] += d0 * m0; J[1] += d1 * m0; J[2] += d2 * m0;
              J[3] += d0 * m1; J[4] += d1 * m1; J[5] += d2 * m1;
              J[6] += d0 * m2; J[7] += d1 * m2; J[8] += d2 * m2;
            }
            err[0] = tr - pred[0]; err[1] = tg - pred[1]; err[2] = tb - pred[2];
            for (let r = 0; r < 3; r++) {
              Jte[r] = J[r] * err[0] + J[3 + r] * err[1] + J[6 + r] * err[2];
              for (let c = 0; c < 3; c++) {
                JtJ[r * 3 + c] = J[r] * J[c] + J[3 + r] * J[3 + c] + J[6 + r] * J[6 + c] + (r === c ? 1e-3 : 0);
              }
            }
            const [dc0, dc1, dc2] = solve3x3(JtJ, Jte);
            c0 = Math.max(-35, Math.min(35, c0 + 0.85 * dc0));
            c1 = Math.max(-35, Math.min(35, c1 + 0.85 * dc1));
            c2 = Math.max(-35, Math.min(35, c2 + 0.85 * dc2));
          }
          lut[idx++] = c0;
          lut[idx++] = c1;
          lut[idx++] = c2;
        }
      }
    }
    this.hanatosLut = lut;
    return lut;
  }

  /** Pre-integrate a (3 x 3) linear exposure matrix from a (3 x n) spectral basis against film sensitivity. */
  buildLinearExposureMatrix(basis3xN: Float32Array, filmSensNx3: Float32Array): Float32Array {
    const n = this.wl.length;
    const mat = new Float32Array(9); // row = film layer (0..2), col = sRGB channel (0..2)
    for (let fl = 0; fl < 3; fl++) {
      for (let sc = 0; sc < 3; sc++) {
        let sum = 0;
        for (let i = 0; i < n; i++) {
          sum += basis3xN[sc * n + i] * this.d55[i] * filmSensNx3[i * 3 + fl];
        }
        mat[fl * 3 + sc] = sum;
      }
    }
    return mat;
  }

  /** Compute raw tri-pack film exposure [eR, eG, eB] for one linear sRGB pixel under Hanatos sigmoid LUT. */
  evalHanatosPixel(r: number, g: number, b: number, filmSensNx3: Float32Array): [number, number, number] {
    const lut = this.getHanatosLut();
    const gn = this.hanatosGridN;
    const scale = Math.max(r, g, b, 1.0);
    const rr = Math.max(0, Math.min(1, r / scale)) * (gn - 1);
    const gg = Math.max(0, Math.min(1, g / scale)) * (gn - 1);
    const bb = Math.max(0, Math.min(1, b / scale)) * (gn - 1);
    const r0 = Math.min(gn - 2, rr | 0), g0 = Math.min(gn - 2, gg | 0), b0 = Math.min(gn - 2, bb | 0);
    const dr = rr - r0, dg = gg - g0, db = bb - b0;
    const strideR = gn * gn * 3, strideG = gn * 3;
    const i000 = r0 * strideR + g0 * strideG + b0 * 3;

    const c = [0, 0, 0];
    for (let k = 0; k < 3; k++) {
      const c00 = lut[i000 + k] * (1 - db) + lut[i000 + 3 + k] * db;
      const c01 = lut[i000 + strideG + k] * (1 - db) + lut[i000 + strideG + 3 + k] * db;
      const c10 = lut[i000 + strideR + k] * (1 - db) + lut[i000 + strideR + 3 + k] * db;
      const c11 = lut[i000 + strideR + strideG + k] * (1 - db) + lut[i000 + strideR + strideG + 3 + k] * db;
      const cc0 = c00 * (1 - dg) + c01 * dg;
      const cc1 = c10 * (1 - dg) + c11 * dg;
      c[k] = cc0 * (1 - dr) + cc1 * dr;
    }

    const n = this.wl.length;
    let e0 = 0, e1 = 0, e2 = 0;
    for (let i = 0; i < n; i++) {
      const x = this.wlNorm[i];
      const p = c[0] * x * x + c[1] * x + c[2];
      const spec = (0.5 + p / (2 * Math.sqrt(1 + p * p))) * scale * this.d55[i];
      e0 += spec * filmSensNx3[i * 3];
      e1 += spec * filmSensNx3[i * 3 + 1];
      e2 += spec * filmSensNx3[i * 3 + 2];
    }
    return [Math.max(e0, 1e-6), Math.max(e1, 1e-6), Math.max(e2, 1e-6)];
  }

  /** Compute exposure array (N * 3) from linear sRGB array (N * 3) using selected inversion method. */
  computeExposureBuffer(
    linSrgb: Float32Array,
    filmSensNx3: Float32Array,
    method: InversionMethod,
    layerMat: Float32Array,
    usgsMat: Float32Array,
  ): Float32Array {
    const out = new Float32Array(linSrgb.length);
    if (method === 'layer_sep' || method === 'usgs') {
      const m = method === 'layer_sep' ? layerMat : usgsMat;
      const m0 = m[0], m1 = m[1], m2 = m[2];
      const m3 = m[3], m4 = m[4], m5 = m[5];
      const m6 = m[6], m7 = m[7], m8 = m[8];
      for (let i = 0; i < linSrgb.length; i += 3) {
        const r = linSrgb[i], g = linSrgb[i + 1], b = linSrgb[i + 2];
        out[i] = Math.max(m0 * r + m1 * g + m2 * b, 1e-6);
        out[i + 1] = Math.max(m3 * r + m4 * g + m5 * b, 1e-6);
        out[i + 2] = Math.max(m6 * r + m7 * g + m8 * b, 1e-6);
      }
      return out;
    }

    // Hanatos: use fast 17^3 pre-integrated Hanatos -> film exposure 3D LUT for per-pixel speed (~3ms!)
    const gN = 17;
    const expLut = new Float32Array(gN * gN * gN * 3);
    let idx = 0;
    for (let ri = 0; ri < gN; ri++) {
      const r = ri / (gN - 1);
      for (let gi = 0; gi < gN; gi++) {
        const g = gi / (gN - 1);
        for (let bi = 0; bi < gN; bi++) {
          const b = bi / (gN - 1);
          const [e0, e1, e2] = this.evalHanatosPixel(r, g, b, filmSensNx3);
          expLut[idx++] = e0; expLut[idx++] = e1; expLut[idx++] = e2;
        }
      }
    }
    const strideR = gN * gN * 3, strideG = gN * 3;
    for (let i = 0; i < linSrgb.length; i += 3) {
      const r = linSrgb[i], g = linSrgb[i + 1], b = linSrgb[i + 2];
      const scale = Math.max(r, g, b, 1.0);
      const rr = Math.max(0, Math.min(1, r / scale)) * (gN - 1);
      const gg = Math.max(0, Math.min(1, g / scale)) * (gN - 1);
      const bb = Math.max(0, Math.min(1, b / scale)) * (gN - 1);
      const r0 = Math.min(gN - 2, rr | 0), g0 = Math.min(gN - 2, gg | 0), b0 = Math.min(gN - 2, bb | 0);
      const dr = rr - r0, dg = gg - g0, db = bb - b0;
      const p0 = r0 * strideR + g0 * strideG + b0 * 3;
      for (let k = 0; k < 3; k++) {
        const c00 = expLut[p0 + k] * (1 - db) + expLut[p0 + 3 + k] * db;
        const c01 = expLut[p0 + strideG + k] * (1 - db) + expLut[p0 + strideG + 3 + k] * db;
        const c10 = expLut[p0 + strideR + k] * (1 - db) + expLut[p0 + strideR + 3 + k] * db;
        const c11 = expLut[p0 + strideR + strideG + k] * (1 - db) + expLut[p0 + strideR + strideG + 3 + k] * db;
        const v = (c00 * (1 - dg) + c01 * dg) * (1 - dr) + (c10 * (1 - dg) + c11 * dg) * dr;
        out[i + k] = Math.max(v * scale, 1e-6);
      }
    }
    return out;
  }
}
