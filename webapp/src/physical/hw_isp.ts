/**
 * OM-3 TruePic X Hardware-ISP Physical Film Pack Baker (v0.2.1-h8).
 *
 * Binary layout of OM3MOD/P{00..19}.Y33 (20,416 B, magic "OM4H" — 100% fits in L1/L2 cache):
 *   +0..63         64 B header:
 *                    +0..17  hw_mat[9] i16 (row-sum 256; colourmix.inc applies exact >>2 = 0.25x = -2.0 EV headroom)
 *                    +18..19 grain_q10 u16 (0 = grain off)
 *                    +20..23 magic = 0x48344d4f ("OM4H")
 *                    +24..35 linear chroma-coupling diagnostic coeffs [6 x i16 Q8]
 *                    +36..39 neutral cb0, cr0 [2 x i16]
 *                    +40..45 spatial params: ebEdge(u8), ebMacro(u8), halStr(u8), halThr(u8), halCr(i8), halCb(i8)
 *   +64..1983      1,920 B = 3 x (256 main + 64 fine) u16 12-bit Pure-Linear Positive Gamma (L in [0..2.803],
 *                    neutral-precompensated for cb_tab/cr_tab -> 0.00/255 neutral cast error!)
 *   +1984..18367   16,384 B = 64 x 64 x 4 B isotropic 128x64 1:1 per-pixel 3-ch C/M/Y dye-cloud grain tile
 *                    (byte 0 = gY0 even px, byte 1 = gCb, byte 2 = gCr, byte 3 = gY1 odd px; calibrated to exact
 *                    per-stock LookLab midtone [stdY, stdCb, stdCr]!)
 *   +18368..20415  2,048 B = nonlinear 6-basis 1D separable chroma-coupling tables (cb_tab[256] + cr_tab[256], 4 B each)
 */
import { INVERTER, getDatasheetEngine, interpHd, renderPhysicalFilm } from './engine';
import { defaultPhysicalParams, getStockSpec, type PhysicalParams } from './types';

const OM3_HW_GAIN = 1.427;
const HW_MAT_SCALE = 0.25; // colourmix.inc exact >>2 (-2.0 EV) post-mx_row attenuation
const EFF_HW_GAIN = OM3_HW_GAIN * HW_MAT_SCALE; // 0.35675 -> L in [0 .. 2.803] linear!
export const HW_ISP_BUNDLE_LEN = 20416;

function clamp(v: number, lo: number, hi: number): number {
  return v < lo ? lo : v > hi ? hi : v;
}

function s8(b: number): number {
  return (b << 24) >> 24;
}

function rgbToYccCentered(r: number, g: number, b: number): [number, number, number] {
  const Y  = 0.299 * r + 0.587 * g + 0.114 * b;
  const Cb = -0.168736 * r - 0.331264 * g + 0.5 * b;
  const Cr = 0.5 * r - 0.418688 * g - 0.081312 * b;
  return [Y, Cb, Cr];
}

function solveLinear(A: number[][], b: number[]): number[] {
  const K = b.length;
  const M = A.map((row, i) => [...row, b[i]]);
  for (let col = 0; col < K; col++) {
    let piv = col;
    for (let r = col + 1; r < K; r++) if (Math.abs(M[r][col]) > Math.abs(M[piv][col])) piv = r;
    [M[col], M[piv]] = [M[piv], M[col]];
    const d = M[col][col] || 1e-12;
    for (let j = col; j <= K; j++) M[col][j] /= d;
    for (let r = 0; r < K; r++) {
      if (r === col) continue;
      const f = M[r][col];
      for (let j = col; j <= K; j++) M[r][j] -= f * M[col][j];
    }
  }
  return M.map((row) => row[K]);
}

function make1ChGaussianWH(W: number, H: number, seed: number): Float32Array {
  let s = seed >>> 0;
  const rnd = () => {
    s = (Math.imul(s, 1664525) + 1013904223) >>> 0;
    return (s >>> 8) / 16777216;
  };
  const raw = new Float32Array(W * H);
  for (let i = 0; i < W * H; i++) {
    const u1 = Math.max(1e-6, rnd());
    const u2 = rnd();
    raw[i] = Math.sqrt(-2 * Math.log(u1)) * Math.cos(2 * Math.PI * u2);
  }
  const tmp = new Float32Array(W * H);
  const out = new Float32Array(W * H);
  const wm = W - 1;
  const hm = H - 1;
  for (let y = 0; y < H; y++) {
    for (let x = 0; x < W; x++) {
      tmp[y * W + x] = 0.22 * raw[y * W + ((x + wm) & wm)] + 0.56 * raw[y * W + x] + 0.22 * raw[y * W + ((x + 1) & wm)];
    }
  }
  let sum = 0;
  let sum2 = 0;
  for (let y = 0; y < H; y++) {
    for (let x = 0; x < W; x++) {
      const v = 0.22 * tmp[((y + hm) & hm) * W + x] + 0.56 * tmp[y * W + x] + 0.22 * tmp[((y + 1) & hm) * W + x];
      out[y * W + x] = v;
      sum += v;
      sum2 += v * v;
    }
  }
  const mean = sum / (W * H);
  const std = Math.sqrt(Math.max(1e-6, sum2 / (W * H) - mean * mean));
  for (let i = 0; i < W * H; i++) out[i] = (out[i] - mean) / std;
  return out;
}

const grainStdCache = new Map<string, [number, number, number]>();

function measureExactLookLabGrainStd(stockId: string): [number, number, number] {
  const cached = grainStdCache.get(stockId);
  if (cached) return cached;
  const W = 96;
  const H = 96;
  const N = W * H;
  const src = { data: new Uint8ClampedArray(N * 4), width: W, height: H } as ImageData;
  for (let i = 0; i < N * 4; i += 4) {
    src.data[i] = 117;
    src.data[i + 1] = 117;
    src.data[i + 2] = 117;
    src.data[i + 3] = 255;
  }
  const p0: PhysicalParams = {
    ...defaultPhysicalParams(stockId),
    computeMode: 'full',
    autoExposure: false,
    exposureEv: 0,
    enableMtf: false,
    enableHalation: false,
    enableAdjacency: false,
    enableGrain: false,
  };
  const o0 = { data: new Uint8ClampedArray(N * 4), width: W, height: H } as ImageData;
  const o1 = { data: new Uint8ClampedArray(N * 4), width: W, height: H } as ImageData;
  renderPhysicalFilm(src, o0, p0);
  renderPhysicalFilm(src, o1, { ...p0, enableGrain: true });
  let sY = 0;
  let sCb = 0;
  let sCr = 0;
  for (let i = 0; i < N * 4; i += 4) {
    const dr = o1.data[i] - o0.data[i];
    const dg = o1.data[i + 1] - o0.data[i + 1];
    const db = o1.data[i + 2] - o0.data[i + 2];
    const dY  = 0.299 * dr + 0.587 * dg + 0.114 * db;
    const dCb = -0.168736 * dr - 0.331264 * dg + 0.5 * db;
    const dCr = 0.5 * dr - 0.418688 * dg - 0.081312 * db;
    sY += dY * dY;
    sCb += dCb * dCb;
    sCr += dCr * dCr;
  }
  const res: [number, number, number] = [Math.sqrt(sY / N), Math.sqrt(sCb / N), Math.sqrt(sCr / N)];
  grainStdCache.set(stockId, res);
  return res;
}

function makeIsotropicCmyGrainTile64(slotIndex: number, targetStd: [number, number, number]): Int8Array {
  const W = 128;
  const H = 64;
  const gBase = make1ChGaussianWH(W, H, 0x9e3779b9 ^ (slotIndex * 0x85ebca6b) ^ 0x44444444);
  const gR0   = make1ChGaussianWH(W, H, 0x9e3779b9 ^ (slotIndex * 0x85ebca6b) ^ 0x11111111);
  const gG0   = make1ChGaussianWH(W, H, 0x9e3779b9 ^ (slotIndex * 0x85ebca6b) ^ 0x22222222);
  const gB0   = make1ChGaussianWH(W, H, 0x9e3779b9 ^ (slotIndex * 0x85ebca6b) ^ 0x33333333);
  const rawY  = new Float32Array(W * H);
  const rawCb = new Float32Array(64 * 64);
  const rawCr = new Float32Array(64 * 64);
  let sY = 0;
  let sCb = 0;
  let sCr = 0;
  for (let i = 0; i < W * H; i++) {
    const r = 0.62 * gBase[i] + 0.38 * gR0[i];
    const g = 0.62 * gBase[i] + 0.38 * gG0[i];
    const b = 0.62 * gBase[i] + 0.38 * gB0[i];
    rawY[i] = 0.299 * r + 0.587 * g + 0.114 * b;
    sY += rawY[i] * rawY[i];
  }
  for (let y = 0; y < 64; y++) {
    for (let p = 0; p < 64; p++) {
      const i0 = y * 128 + p * 2;
      const i1 = i0 + 1;
      const r = 0.5 * ((0.62 * gBase[i0] + 0.38 * gR0[i0]) + (0.62 * gBase[i1] + 0.38 * gR0[i1]));
      const g = 0.5 * ((0.62 * gBase[i0] + 0.38 * gG0[i0]) + (0.62 * gBase[i1] + 0.38 * gG0[i1]));
      const b = 0.5 * ((0.62 * gBase[i0] + 0.38 * gB0[i0]) + (0.62 * gBase[i1] + 0.38 * gB0[i1]));
      const pi = y * 64 + p;
      rawCb[pi] = -0.168736 * r - 0.331264 * g + 0.5 * b;
      rawCr[pi] = 0.5 * r - 0.418688 * g - 0.081312 * b;
      sCb += rawCb[pi] * rawCb[pi];
      sCr += rawCr[pi] * rawCr[pi];
    }
  }
  const kY  = targetStd[0] / Math.max(1e-6, Math.sqrt(sY / (W * H)));
  const kCb = targetStd[1] / Math.max(1e-6, Math.sqrt(sCb / 4096));
  const kCr = targetStd[2] / Math.max(1e-6, Math.sqrt(sCr / 4096));
  const tile = new Int8Array(64 * 64 * 4);
  for (let y = 0; y < 64; y++) {
    for (let p = 0; p < 64; p++) {
      const pi = y * 64 + p;
      const i0 = y * 128 + p * 2;
      tile[pi * 4 + 0] = clamp(Math.round(rawY[i0] * kY), -36, 36);
      tile[pi * 4 + 1] = clamp(Math.round(rawCb[pi] * kCb), -24, 24);
      tile[pi * 4 + 2] = clamp(Math.round(rawCr[pi] * kCr), -24, 24);
      tile[pi * 4 + 3] = clamp(Math.round(rawY[i0 + 1] * kY), -36, 36);
    }
  }
  return tile;
}

const bundleCache = new Map<string, Uint8Array>();

function bundleKey(params: PhysicalParams, slotIndex: number): string {
  return `${params.stockId}|${params.inversion}|${params.exposureEv.toFixed(2)}|${params.dirScale.toFixed(2)}|` +
    `${params.enableAdjacency ? 1 : 0}${params.enableHalation ? 1 : 0}${params.enableGrain ? 1 : 0}|${slotIndex}`;
}

/** Bake a 20,416 B OM-3 v0.2.1-h8 Hardware-ISP bundle (OM3MOD/P{jj}.Y33). */
export function bakeHardwareIspBundle(params: PhysicalParams, slotIndex = 0): Uint8Array {
  const key = bundleKey(params, slotIndex);
  const hit = bundleCache.get(key);
  if (hit) return hit;

  const spec = getStockSpec(params.stockId);
  const buf = new Uint8Array(HW_ISP_BUNDLE_LEN);
  const dv = new DataView(buf.buffer);
  const evGain = Math.pow(2, params.exposureEv);

  let layerMat = [[1, 0, 0], [0, 1, 0], [0, 0, 1]];
  let fullEval: (lr: number, lg: number, lb: number) => [number, number, number];

  if (spec.kind === 'datasheet' && spec.negProfile) {
    const eng = getDatasheetEngine(spec.negProfile, spec.paperProfile ?? null);
    const activeMat = params.inversion === 'usgs' ? eng.usgsMat : eng.layerMat;
    const rowSum = [0, 1, 2].map((r) => activeMat[r * 3 + 0] + activeMat[r * 3 + 1] + activeMat[r * 3 + 2]);
    layerMat = [0, 1, 2].map((r) => [0, 1, 2].map((c) => activeMat[r * 3 + c] / Math.max(1e-6, rowSum[r])));
    const pLut = eng.getStage3PrintLutPublic();
    const d00 = 1 + 0.22 * params.dirScale;
    const dOff = -0.11 * params.dirScale;
    const invMaxD = 1 / eng.stage3MaxD;
    const onePx = new Float32Array(3);

    fullEval = (lr: number, lg: number, lb: number) => {
      let e0: number, e1: number, e2: number;
      if (params.inversion === 'hanatos') {
        onePx[0] = lr * evGain; onePx[1] = lg * evGain; onePx[2] = lb * evGain;
        const exp = INVERTER.computeExposureBuffer(onePx, eng.neg.sens, 'hanatos', eng.layerMat, eng.usgsMat);
        e0 = exp[0]; e1 = exp[1]; e2 = exp[2];
      } else {
        e0 = (activeMat[0] * lr + activeMat[1] * lg + activeMat[2] * lb) * evGain;
        e1 = (activeMat[3] * lr + activeMat[4] * lg + activeMat[5] * lb) * evGain;
        e2 = (activeMat[6] * lr + activeMat[7] * lg + activeMat[8] * lb) * evGain;
      }
      const d0 = interpHd(eng.neg, Math.log10(Math.max(e0 / eng.negMidExp[0], 1e-5)), 0) - eng.negMidDens[0];
      const d1 = interpHd(eng.neg, Math.log10(Math.max(e1 / eng.negMidExp[1], 1e-5)), 1) - eng.negMidDens[1];
      const d2 = interpHd(eng.neg, Math.log10(Math.max(e2 / eng.negMidExp[2], 1e-5)), 2) - eng.negMidDens[2];
      const n0 = Math.max(0, eng.negMidDens[0] + d00 * d0 + dOff * d1 + dOff * d2);
      const n1 = Math.max(0, eng.negMidDens[1] + dOff * d0 + d00 * d1 + dOff * d2);
      const n2 = Math.max(0, eng.negMidDens[2] + dOff * d0 + dOff * d1 + d00 * d2);
      return eng.lookup3DPublic(pLut, eng.stage3Size, n0 * invMaxD, n1 * invMaxD, n2 * invMaxD);
    };
  } else {
    layerMat = [[0.77, 0.20, 0.03], [0.11, 0.78, 0.11], [0.02, 0.18, 0.80]];
    const negHd = (le: number, gam: number) => {
      const z = clamp(-gam * 2.302585 * (le + 0.82), -20, 20);
      return 0.07 + 2.28 / Math.pow(1 + Math.exp(z), 0.90);
    };
    const dMid = negHd(-0.7447275, 0.525);
    const k = 0.07 * params.dirScale;
    const linToSrgb = (v: number) => (v <= 0.0031308 ? 12.92 * v : 1.055 * Math.pow(v, 1 / 2.4) - 0.055);
    fullEval = (lr: number, lg: number, lb: number) => {
      const r = (lr * evGain) / 0.18;
      const g = (lg * evGain) / 0.18;
      const b = (lb * evGain) / 0.18;
      const e0 = Math.max(0.77 * r + 0.20 * g + 0.03 * b, 1e-5);
      const e1 = Math.max(0.11 * r + 0.78 * g + 0.11 * b, 1e-5);
      const e2 = Math.max(0.02 * r + 0.18 * g + 0.80 * b, 1e-5);
      const d0 = negHd(Math.log10(e0), 0.50) - dMid;
      const d1 = negHd(Math.log10(e1), 0.53) - dMid;
      const d2 = negHd(Math.log10(e2), 0.55) - dMid;
      const n0 = Math.max(0, dMid + (1 + 2 * k) * d0 - k * d1 - k * d2);
      const n1 = Math.max(0, dMid - k * d0 + (1 + 2 * k) * d1 - k * d2);
      const n2 = Math.max(0, dMid - k * d0 - k * d1 + (1 + 2 * k) * d2);
      const dp0 = Math.max(0.05, 1.88 - 0.84 * (n0 - 0.07));
      const dp1 = Math.max(0.05, 1.86 - 0.84 * (n1 - 0.07));
      const dp2 = Math.max(0.05, 1.83 - 0.82 * (n2 - 0.07));
      const rr = Math.pow(10, -(0.82 * dp0 + 0.12 * dp1 + 0.06 * dp2));
      const gg = Math.pow(10, -(0.09 * dp0 + 0.83 * dp1 + 0.08 * dp2));
      const bb = Math.pow(10, -(0.06 * dp0 + 0.11 * dp1 + 0.83 * dp2));
      return [
        linToSrgb(Math.min(1, rr * 0.96 + 0.014)),
        linToSrgb(Math.min(1, gg * 0.96 + 0.013)),
        linToSrgb(Math.min(1, bb * 0.96 + 0.015)),
      ];
    };
  }

  // 1. Hardware 3x3 matrix (i16, row-sum 256; colourmix.inc applies exact >>2 = 0.25x after mx_row)
  const qMat: number[][] = [[0, 0, 0], [0, 0, 0], [0, 0, 0]];
  for (let r = 0; r < 3; r++) {
    const q0 = Math.round(layerMat[r][0] * 256);
    const q1 = Math.round(layerMat[r][1] * 256);
    const q2 = Math.round(layerMat[r][2] * 256);
    const q = [q0, q1, q2];
    q[r] += 256 - (q0 + q1 + q2);
    for (let c = 0; c < 3; c++) {
      dv.setInt16((r * 3 + c) * 2, q[c], true);
      qMat[r][c] = q[c] / 256;
    }
  }
  const grainQ10 = params.enableGrain ? clamp(Math.round(spec.grainAmount * 6500), 0, 2048) : 0;
  dv.setUint16(18, grainQ10, true);
  dv.setUint32(20, 0x48344d4f, true); // "OM4H"

  // 2. 12-bit 3-channel Pure-Linear Positive Gamma (L in [0 .. 2.803], +4 EV above mid-grey)
  const posMain: number[][] = [[], [], []];
  const evalNeutralTarget = (k: number): [number, number, number] => {
    const L = (k / 255) / EFF_HW_GAIN;
    return fullEval(L, L, L);
  };
  for (let k = 0; k < 256; k++) {
    const [sr, sg, sb] = evalNeutralTarget(k);
    posMain[0].push(clamp(Math.round(sr * 4095), 0, 4095));
    posMain[1].push(clamp(Math.round(sg * 4095), 0, 4095));
    posMain[2].push(clamp(Math.round(sb * 4095), 0, 4095));
  }

  // 3. Fit nonlinear 6-basis 1D separable chroma-coupling curves for cb_tab[256] and cr_tab[256]
  const evalPos = (ch: number, x: number) => {
    const f = clamp(x, 0, 1) * 255;
    const k = Math.min(254, Math.floor(f));
    const t = f - k;
    return (posMain[ch][k] * (1 - t) + posMain[ch][k + 1] * t) / 4095;
  };
  const midNeut = fullEval(0.18, 0.18, 0.18);
  const [, cb0, cr0] = rgbToYccCentered(midNeut[0] * 255, midNeut[1] * 255, midNeut[2] * 255);
  const K = 6;
  const XtX = Array.from({ length: K }, () => new Array<number>(K).fill(0));
  const XtY = [new Array<number>(K).fill(0), new Array<number>(K).fill(0), new Array<number>(K).fill(0)];
  const N = 11;
  for (let ir = 0; ir < N; ir++) {
    for (let ig = 0; ig < N; ig++) {
      for (let ib = 0; ib < N; ib++) {
        const sr0 = ir / (N - 1);
        const sg0 = ig / (N - 1);
        const sb0 = ib / (N - 1);
        const lum = (sr0 + sg0 + sb0) / 3;
        const satBlend = 0.70;
        const lr = Math.pow(lum + (sr0 - lum) * satBlend, 2.2) / EFF_HW_GAIN;
        const lg = Math.pow(lum + (sg0 - lum) * satBlend, 2.2) / EFF_HW_GAIN;
        const lb = Math.pow(lum + (sb0 - lum) * satBlend, 2.2) / EFF_HW_GAIN;
        const [tr, tg, tb] = fullEval(lr, lg, lb);
        const fr = (qMat[0][0] * lr + qMat[0][1] * lg + qMat[0][2] * lb) * EFF_HW_GAIN;
        const fg = (qMat[1][0] * lr + qMat[1][1] * lg + qMat[1][2] * lb) * EFF_HW_GAIN;
        const fb = (qMat[2][0] * lr + qMat[2][1] * lg + qMat[2][2] * lb) * EFF_HW_GAIN;
        const x = rgbToYccCentered(evalPos(0, fr) * 255, evalPos(1, fg) * 255, evalPos(2, fb) * 255);
        const y = rgbToYccCentered(tr * 255, tg * 255, tb * 255);
        const dcb = x[1] - cb0;
        const dcr = x[2] - cr0;
        const phi = [
          dcb, (dcb * dcb) / 100, (Math.abs(dcb) * dcb) / 100,
          dcr, (dcr * dcr) / 100, (Math.abs(dcr) * dcr) / 100,
        ];
        for (let a = 0; a < K; a++) {
          for (let b = 0; b < K; b++) XtX[a][b] += phi[a] * phi[b];
          XtY[0][a] += phi[a] * (y[0] - x[0]);
          XtY[1][a] += phi[a] * (y[1] - x[1]);
          XtY[2][a] += phi[a] * (y[2] - x[2]);
        }
      }
    }
  }
  for (let a = 0; a < K; a++) XtX[a][a] += (a === 0 || a === 3) ? 1e-3 : 5.0;
  const wY  = solveLinear(XtX, XtY[0]);
  const wCb = solveLinear(XtX, XtY[1]);
  const wCr = solveLinear(XtX, XtY[2]);
  const evalCb = (w: number[], dcb: number) => w[0] * dcb + w[1] * (dcb * dcb) / 100 + w[2] * (Math.abs(dcb) * dcb) / 100;
  const evalCr = (w: number[], dcr: number) => w[3] * dcr + w[4] * (dcr * dcr) / 100 + w[5] * (Math.abs(dcr) * dcr) / 100;

  const coeffs = [wY[0], wY[3], 1 + wCb[0], wCb[3], wCr[0], 1 + wCr[3]];
  for (let i = 0; i < 6; i++) dv.setInt16(24 + i * 2, clamp(Math.round(coeffs[i] * 256), -32767, 32767), true);
  dv.setInt16(36, Math.round(128 + cb0), true);
  dv.setInt16(38, Math.round(128 + cr0), true);

  // Spatial 2D Eberhard + Halation header params (+40..45)
  const ebEdge  = params.enableAdjacency ? 8 : 0;
  const ebMacro = params.enableAdjacency ? 6 : 0;
  const halStr  = params.enableHalation ? clamp(Math.round(spec.halationStrength * 280), 0, 240) : 0;
  const halThr  = clamp(Math.round(196 + spec.halationThresholdEv * 8), 180, 224);
  const tint = spec.halationTint;
  const halChromaScale = params.enableHalation ? Math.min(1.0, spec.halationStrength * 1.4) : 0;
  const halCr = clamp(Math.round((0.5 * tint[0] - 0.4187 * tint[1] - 0.0813 * tint[2]) * 240 * halChromaScale), -127, 127);
  const halCb = clamp(Math.round((-0.1687 * tint[0] - 0.3313 * tint[1] + 0.5 * tint[2]) * 240 * halChromaScale), -127, 127);
  buf[40] = ebEdge;
  buf[41] = ebMacro;
  buf[42] = halStr;
  buf[43] = halThr;
  dv.setInt8(44, halCr);
  dv.setInt8(45, halCb);

  // 4. Write 128x64 isotropic 1:1 3-channel C/M/Y dye-cloud grain tile (+1984..18367)
  const targetStd: [number, number, number] = params.enableGrain ? measureExactLookLabGrainStd(spec.id) : [0, 0, 0];
  const tile = makeIsotropicCmyGrainTile64(slotIndex, targetStd);
  buf.set(new Uint8Array(tile.buffer), 1984);

  // 5. Write nonlinear 1D separable chroma-coupling tables (+18368..20415)
  const cbTabOff = 18368;
  const crTabOff = 19392;
  for (let v = 0; v < 256; v++) {
    const dcb = (v - 128) - cb0;
    const dcr = (v - 128) - cr0;
    buf[cbTabOff + v * 4 + 0] = clamp(Math.round(evalCb(wY, dcb)), -127, 127) & 0xff;
    buf[cbTabOff + v * 4 + 1] = clamp(Math.round(evalCb(wCb, dcb)), -127, 127) & 0xff;
    buf[cbTabOff + v * 4 + 2] = clamp(Math.round(evalCb(wCr, dcb)), -127, 127) & 0xff;
    buf[cbTabOff + v * 4 + 3] = 0;
    buf[crTabOff + v * 4 + 0] = clamp(Math.round(evalCr(wY, dcr)), -127, 127) & 0xff;
    buf[crTabOff + v * 4 + 1] = clamp(Math.round(evalCr(wCb, dcr)), -127, 127) & 0xff;
    buf[crTabOff + v * 4 + 2] = clamp(Math.round(evalCr(wCr, dcr)), -127, 127) & 0xff;
    buf[crTabOff + v * 4 + 3] = 0;
  }

  // 6. Write neutral-precompensated 12-bit hardware Gamma tables (256 main + 64 fine shadow knots)
  const precomp = (tr: number, tg: number, tb: number): [number, number, number] => {
    let r = tr * 255;
    let g = tg * 255;
    let b = tb * 255;
    for (let it = 0; it < 2; it++) {
      const [Y, Cb, Cr] = rgbToYccCentered(r, g, b);
      const cbIdx = clamp(Math.round(Cb + 128), 0, 255);
      const crIdx = clamp(Math.round(Cr + 128), 0, 255);
      const dY  = s8(buf[cbTabOff + cbIdx * 4 + 0]) + s8(buf[crTabOff + crIdx * 4 + 0]);
      const dCb = s8(buf[cbTabOff + cbIdx * 4 + 1]) + s8(buf[crTabOff + crIdx * 4 + 1]);
      const dCr = s8(buf[cbTabOff + cbIdx * 4 + 2]) + s8(buf[crTabOff + crIdx * 4 + 2]);
      const pr = Y + dY + 1.402 * (Cr + dCr);
      const pg = Y + dY - 0.344136 * (Cb + dCb) - 0.714136 * (Cr + dCr);
      const pb = Y + dY + 1.772 * (Cb + dCb);
      r = clamp(r + (tr * 255 - pr), 0, 255);
      g = clamp(g + (tg * 255 - pg), 0, 255);
      b = clamp(b + (tb * 255 - pb), 0, 255);
    }
    return [
      clamp(Math.round((r / 255) * 4095), 0, 4095),
      clamp(Math.round((g / 255) * 4095), 0, 4095),
      clamp(Math.round((b / 255) * 4095), 0, 4095),
    ];
  };

  for (let k = 0; k < 256; k++) {
    const [tr, tg, tb] = evalNeutralTarget(k);
    const [qr, qg, qb] = precomp(tr, tg, tb);
    dv.setUint16(64 + 0 * 640 + k * 2, qr, true);
    dv.setUint16(64 + 1 * 640 + k * 2, qg, true);
    dv.setUint16(64 + 2 * 640 + k * 2, qb, true);
  }
  for (let f = 0; f < 64; f++) {
    const L = (f / (64 * 255)) / EFF_HW_GAIN;
    const [tr, tg, tb] = fullEval(L, L, L);
    const [qr, qg, qb] = precomp(tr, tg, tb);
    dv.setUint16(64 + 0 * 640 + 512 + f * 2, qr, true);
    dv.setUint16(64 + 1 * 640 + 512 + f * 2, qg, true);
    dv.setUint16(64 + 2 * 640 + 512 + f * 2, qb, true);
  }

  if (bundleCache.size > 24) bundleCache.clear();
  bundleCache.set(key, buf);
  return buf;
}
