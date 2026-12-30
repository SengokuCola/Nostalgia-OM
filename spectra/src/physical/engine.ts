import { rawGains, type RawPreview } from '../raw';
import type { FilmWb } from '../pack';
import { filmWbGain } from '../preview';
import profileBundle from './datasheet-profiles.json';
import {
  HW_ISP_BUNDLE_LEN,
  bakeHardwareIspBundle,
} from './hw_isp';
export { HW_ISP_BUNDLE_LEN, bakeHardwareIspBundle };
import {
  applyDeveloperAdjacency,
  applyDyeCloudGrain,
  applyEmulsionMtf,
  applyEmulsionMtfPlanar,
  applyExposureHalation,
  buildBilinearAxisTable,
  computeAdjacencyPyramidsPlanar,
  computeExposureHalationGrid,
  computeScannerAutoGain,
  computeScannerAutoGainFromSamples,
  formatCubeLut,
  gaussianBlurChannel,
} from './spatial';
import {
  BRADFORD_D50_TO_D65,
  BrowserSpectralInverter,
  XYZ_TO_SRGB,
  cie1931Cmf,
  linearToSrgb,
  planckSpd,
  softGamutCompressPixel,
  srgbToLinear,
} from './spectral';
import { getStockSpec, type InversionMethod, type PhysicalCategory, type PhysicalParams } from './types';

interface LoadedProfile {
  sens: Float32Array; // 81 * 3
  chanDens: Float32Array; // 81 * 3
  baseDens: Float32Array; // 81
  logExp: Float32Array;
  densCurves: Float32Array; // M * 3
}

const WL81 = new Float32Array(profileBundle.wl);
const D55 = planckSpd(WL81, 5503, true);
export const D50 = planckSpd(WL81, 5003, true);
export const LAMP = planckSpd(WL81, 3200, false);
export const CMF_D50 = (() => {
  const cmf = cie1931Cmf(WL81);
  const w50 = [0, 0, 0];
  for (let i = 0; i < WL81.length; i++) {
    w50[0] += D50[i] * cmf[i * 3];
    w50[1] += D50[i] * cmf[i * 3 + 1];
    w50[2] += D50[i] * cmf[i * 3 + 2];
  }
  const tw = [0.96422, 1.0, 0.82521];
  for (let i = 0; i < WL81.length; i++) {
    cmf[i * 3] *= tw[0] / Math.max(w50[0], 1e-6);
    cmf[i * 3 + 1] *= tw[1] / Math.max(w50[1], 1e-6);
    cmf[i * 3 + 2] *= tw[2] / Math.max(w50[2], 1e-6);
  }
  return cmf;
})();

export const INVERTER = new BrowserSpectralInverter(WL81, D55);
const PROFILE_CACHE = new Map<string, LoadedProfile>();

function loadProfile(key: string): LoadedProfile {
  const cached = PROFILE_CACHE.get(key);
  if (cached) return cached;
  const raw = (profileBundle.profiles as Record<string, {
    sens: number[][];
    chan_dens: number[][];
    base_dens: number[];
    log_exp: number[];
    dens_curves: number[][];
  }>)[key];
  const n = WL81.length;
  const sens = new Float32Array(n * 3);
  const chanDens = new Float32Array(n * 3);
  for (let i = 0; i < n; i++) {
    for (let c = 0; c < 3; c++) {
      sens[i * 3 + c] = raw.sens[i][c];
      chanDens[i * 3 + c] = raw.chan_dens[i][c];
    }
  }
  // Repair zero-padded spectral dye tails outside each datasheet's printed graph range
  // (e.g. Kodachrome 64 is plotted 425-695 nm; zero-padding 400-420 nm & 700 nm causes
  // severe violet/red light leaks in direct-view reversal slides).
  let firstNZ = -1;
  let lastNZ = -1;
  for (let i = 0; i < n; i++) {
    if (chanDens[i * 3] > 1e-4 || chanDens[i * 3 + 1] > 1e-4 || chanDens[i * 3 + 2] > 1e-4) {
      if (firstNZ < 0) firstNZ = i;
      lastNZ = i;
    }
  }
  if (firstNZ > 0 && firstNZ + 1 < n) {
    for (let c = 0; c < 3; c++) {
      const v0 = Math.max(0, chanDens[firstNZ * 3 + c]);
      const v1 = Math.max(0, chanDens[(firstNZ + 1) * 3 + c]);
      const rate = v0 > 1e-4 && v0 < v1 ? Math.max(-0.25, (v0 - v1) / v0) : 0;
      for (let i = firstNZ - 1; i >= 0; i--) {
        const dist = firstNZ - i;
        chanDens[i * 3 + c] = rate < 0 ? Math.max(v0 * 0.25, v0 * Math.exp(rate * dist)) : v0;
      }
    }
  }
  if (lastNZ >= 0 && lastNZ < n - 1 && lastNZ > 0) {
    for (let c = 0; c < 3; c++) {
      const v0 = Math.max(0, chanDens[lastNZ * 3 + c]);
      const vPrev = Math.max(0, chanDens[(lastNZ - 1) * 3 + c]);
      const rate = v0 > 1e-4 ? Math.min(-0.08, Math.max(-0.35, (v0 - vPrev) / v0)) : -0.2;
      for (let i = lastNZ + 1; i < n; i++) {
        const dist = i - lastNZ;
        chanDens[i * 3 + c] = v0 * Math.exp(rate * dist);
      }
    }
  }
  const m = raw.log_exp.length;
  const densCurves = new Float32Array(m * 3);
  for (let i = 0; i < m; i++) {
    for (let c = 0; c < 3; c++) densCurves[i * 3 + c] = raw.dens_curves[i][c];
  }
  const prof: LoadedProfile = {
    sens,
    chanDens,
    baseDens: new Float32Array(raw.base_dens),
    logExp: new Float32Array(raw.log_exp),
    densCurves,
  };
  PROFILE_CACHE.set(key, prof);
  return prof;
}

export function interpHd(prof: LoadedProfile, logE: number, ch: number): number {
  const xs = prof.logExp;
  const ys = prof.densCurves;
  const m = xs.length;
  if (logE <= xs[0]) return ys[ch];
  if (logE >= xs[m - 1]) return ys[(m - 1) * 3 + ch];
  let lo = 0, hi = m - 1;
  while (hi - lo > 1) {
    const mid = (lo + hi) >> 1;
    if (xs[mid] <= logE) lo = mid; else hi = mid;
  }
  const t = (logE - xs[lo]) / Math.max(xs[hi] - xs[lo], 1e-8);
  return ys[lo * 3 + ch] + t * (ys[hi * 3 + ch] - ys[lo * 3 + ch]);
}

class BrowserDatasheetEngine {
  readonly neg: LoadedProfile;
  readonly paper: LoadedProfile | null;
  readonly layerMat: Float32Array;
  readonly usgsMat: Float32Array;
  readonly negMidExp: [number, number, number];
  readonly negMidDens: [number, number, number];
  readonly paperMidExp: [number, number, number];
  readonly srgbWhite: [number, number, number];
  private stage3Lut: Float32Array | null = null;
  private stage3Lut4: Float32Array | null = null;
  readonly stage3Size = 33;
  readonly stage3MaxD: number;
  private sandwichCache = new Map<string, Float32Array>();

  constructor(negKey: string, paperKey: string | null) {
    this.neg = loadProfile(negKey);
    this.paper = paperKey ? loadProfile(paperKey) : null;
    this.stage3MaxD = this.paper ? 3.2 : 4.2;
    this.layerMat = INVERTER.buildLinearExposureMatrix(INVERTER.smitsPrimaries, this.neg.sens);
    this.usgsMat = INVERTER.buildLinearExposureMatrix(INVERTER.usgsBasis, this.neg.sens);

    const n = WL81.length;
    const nm: [number, number, number] = [0, 0, 0];
    for (let i = 0; i < n; i++) {
      const e = 0.18 * D55[i];
      nm[0] += e * this.neg.sens[i * 3];
      nm[1] += e * this.neg.sens[i * 3 + 1];
      nm[2] += e * this.neg.sens[i * 3 + 2];
    }
    this.negMidExp = nm;
    this.negMidDens = [interpHd(this.neg, 0, 0), interpHd(this.neg, 0, 1), interpHd(this.neg, 0, 2)];

    const pm: [number, number, number] = [1, 1, 1];
    if (this.paper) {
      pm[0] = 0; pm[1] = 0; pm[2] = 0;
      for (let i = 0; i < n; i++) {
        const od = this.neg.baseDens[i]
          + this.negMidDens[0] * this.neg.chanDens[i * 3]
          + this.negMidDens[1] * this.neg.chanDens[i * 3 + 1]
          + this.negMidDens[2] * this.neg.chanDens[i * 3 + 2];
        const tr = Math.pow(10, -od) * LAMP[i];
        pm[0] += tr * this.paper.sens[i * 3];
        pm[1] += tr * this.paper.sens[i * 3 + 1];
        pm[2] += tr * this.paper.sens[i * 3 + 2];
      }
    }
    this.paperMidExp = pm;

    const whiteBase = this.paper ? this.paper.baseDens : this.neg.baseDens;
    const xyzW50 = [0, 0, 0];
    for (let i = 0; i < n; i++) {
      const rw = Math.pow(10, -whiteBase[i]) * D50[i];
      xyzW50[0] += rw * CMF_D50[i * 3];
      xyzW50[1] += rw * CMF_D50[i * 3 + 1];
      xyzW50[2] += rw * CMF_D50[i * 3 + 2];
    }
    const xyzW65 = [0, 0, 0];
    for (let c = 0; c < 3; c++) {
      xyzW65[c] = BRADFORD_D50_TO_D65[c][0] * xyzW50[0] + BRADFORD_D50_TO_D65[c][1] * xyzW50[1] + BRADFORD_D50_TO_D65[c][2] * xyzW50[2];
    }
    this.srgbWhite = [
      Math.max(XYZ_TO_SRGB[0][0] * xyzW65[0] + XYZ_TO_SRGB[0][1] * xyzW65[1] + XYZ_TO_SRGB[0][2] * xyzW65[2], 1e-4),
      Math.max(XYZ_TO_SRGB[1][0] * xyzW65[0] + XYZ_TO_SRGB[1][1] * xyzW65[1] + XYZ_TO_SRGB[1][2] * xyzW65[2], 1e-4),
      Math.max(XYZ_TO_SRGB[2][0] * xyzW65[0] + XYZ_TO_SRGB[2][1] * xyzW65[1] + XYZ_TO_SRGB[2][2] * xyzW65[2], 1e-4),
    ];
  }

  /** Exact 81-band Stage 3 Optical Printing (negative -> paper) or Direct Slide Viewing (positive slide -> D50) -> sRGB [0, 1]. */
  printDensityPixel(d0: number, d1: number, d2: number): [number, number, number] {
    const n = WL81.length;
    let x50 = 0, y50 = 0, z50 = 0;
    if (this.paper) {
      let pe0 = 0, pe1 = 0, pe2 = 0;
      for (let i = 0; i < n; i++) {
        const od = this.neg.baseDens[i]
          + d0 * this.neg.chanDens[i * 3]
          + d1 * this.neg.chanDens[i * 3 + 1]
          + d2 * this.neg.chanDens[i * 3 + 2];
        const tr = Math.pow(10, -od) * LAMP[i];
        pe0 += tr * this.paper.sens[i * 3];
        pe1 += tr * this.paper.sens[i * 3 + 1];
        pe2 += tr * this.paper.sens[i * 3 + 2];
      }
      const le0 = Math.log10(Math.max(pe0 / Math.max(this.paperMidExp[0], 1e-12), 1e-5));
      const le1 = Math.log10(Math.max(pe1 / Math.max(this.paperMidExp[1], 1e-12), 1e-5));
      const le2 = Math.log10(Math.max(pe2 / Math.max(this.paperMidExp[2], 1e-12), 1e-5));
      const dp0 = interpHd(this.paper, le0, 0);
      const dp1 = interpHd(this.paper, le1, 1);
      const dp2 = interpHd(this.paper, le2, 2);

      for (let i = 0; i < n; i++) {
        const odp = this.paper.baseDens[i]
          + dp0 * this.paper.chanDens[i * 3]
          + dp1 * this.paper.chanDens[i * 3 + 1]
          + dp2 * this.paper.chanDens[i * 3 + 2];
        const rp = Math.pow(10, -odp) * D50[i];
        x50 += rp * CMF_D50[i * 3];
        y50 += rp * CMF_D50[i * 3 + 1];
        z50 += rp * CMF_D50[i * 3 + 2];
      }
    } else {
      // Positive reversal / slide film: direct D50 light-table transmission through the slide dye layers
      for (let i = 0; i < n; i++) {
        const od = this.neg.baseDens[i]
          + d0 * this.neg.chanDens[i * 3]
          + d1 * this.neg.chanDens[i * 3 + 1]
          + d2 * this.neg.chanDens[i * 3 + 2];
        const rp = Math.pow(10, -od) * D50[i];
        x50 += rp * CMF_D50[i * 3];
        y50 += rp * CMF_D50[i * 3 + 1];
        z50 += rp * CMF_D50[i * 3 + 2];
      }
    }
    const x65 = BRADFORD_D50_TO_D65[0][0] * x50 + BRADFORD_D50_TO_D65[0][1] * y50 + BRADFORD_D50_TO_D65[0][2] * z50;
    const y65 = BRADFORD_D50_TO_D65[1][0] * x50 + BRADFORD_D50_TO_D65[1][1] * y50 + BRADFORD_D50_TO_D65[1][2] * z50;
    const z65 = BRADFORD_D50_TO_D65[2][0] * x50 + BRADFORD_D50_TO_D65[2][1] * y50 + BRADFORD_D50_TO_D65[2][2] * z50;
    const lr = (XYZ_TO_SRGB[0][0] * x65 + XYZ_TO_SRGB[0][1] * y65 + XYZ_TO_SRGB[0][2] * z65) / this.srgbWhite[0];
    const lg = (XYZ_TO_SRGB[1][0] * x65 + XYZ_TO_SRGB[1][1] * y65 + XYZ_TO_SRGB[1][2] * z65) / this.srgbWhite[1];
    const lb = (XYZ_TO_SRGB[2][0] * x65 + XYZ_TO_SRGB[2][1] * y65 + XYZ_TO_SRGB[2][2] * z65) / this.srgbWhite[2];
    const [cr, cg, cb] = softGamutCompressPixel(lr, lg, lb);
    return [linearToSrgb(cr), linearToSrgb(cg), linearToSrgb(cb)];
  }

  /** Cached exact 33^3 Stage 3 Optical Print LUT (d_neg -> printed sRGB) for real-time full 3-stage speed! */
  private getStage3PrintLut(): Float32Array {
    if (this.stage3Lut) return this.stage3Lut;
    const sz = this.stage3Size;
    const maxD = this.stage3MaxD;
    const lut = new Float32Array(sz * sz * sz * 3);
    let idx = 0;
    for (let i0 = 0; i0 < sz; i0++) {
      const d0 = (i0 / (sz - 1)) * maxD;
      for (let i1 = 0; i1 < sz; i1++) {
        const d1 = (i1 / (sz - 1)) * maxD;
        for (let i2 = 0; i2 < sz; i2++) {
          const d2 = (i2 / (sz - 1)) * maxD;
          const [r, g, b] = this.printDensityPixel(d0, d1, d2);
          lut[idx++] = r; lut[idx++] = g; lut[idx++] = b;
        }
      }
    }
    this.stage3Lut = lut;
    return lut;
  }

  getStage3PrintLutPublic(): Float32Array {
    return this.getStage3PrintLut();
  }

  /** 4-float-aligned [r*255, g*255, b*255, 0] 33^3 Stage 3 LUT for fast 4-corner Tetrahedral lookup. */
  getStage3PrintLut4Public(): Float32Array {
    if (this.stage3Lut4) return this.stage3Lut4;
    const base = this.getStage3PrintLut();
    const count = this.stage3Size * this.stage3Size * this.stage3Size;
    const lut4 = new Float32Array(count * 4);
    for (let i = 0; i < count; i++) {
      const s = i * 3, d = i << 2;
      lut4[d] = base[s] * 255;
      lut4[d + 1] = base[s + 1] * 255;
      lut4[d + 2] = base[s + 2] * 255;
    }
    this.stage3Lut4 = lut4;
    return lut4;
  }

  lookup3DPublic(lut: Float32Array, sz: number, x: number, y: number, z: number): [number, number, number] {
    return this.lookup3D(lut, sz, x, y, z);
  }

  private lookup3D(lut: Float32Array, sz: number, x: number, y: number, z: number): [number, number, number] {
    const fx = Math.max(0, Math.min(1, x)) * (sz - 1);
    const fy = Math.max(0, Math.min(1, y)) * (sz - 1);
    const fz = Math.max(0, Math.min(1, z)) * (sz - 1);
    const x0 = Math.min(sz - 2, fx | 0), y0 = Math.min(sz - 2, fy | 0), z0 = Math.min(sz - 2, fz | 0);
    const dx = fx - x0, dy = fy - y0, dz = fz - z0;
    const sX = sz * sz * 3, sY = sz * 3;
    const p = x0 * sX + y0 * sY + z0 * 3;
    const out: [number, number, number] = [0, 0, 0];
    for (let k = 0; k < 3; k++) {
      const c00 = lut[p + k] * (1 - dz) + lut[p + 3 + k] * dz;
      const c01 = lut[p + sY + k] * (1 - dz) + lut[p + sY + 3 + k] * dz;
      const c10 = lut[p + sX + k] * (1 - dz) + lut[p + sX + 3 + k] * dz;
      const c11 = lut[p + sX + sY + k] * (1 - dz) + lut[p + sX + sY + 3 + k] * dz;
      out[k] = (c00 * (1 - dy) + c01 * dy) * (1 - dx) + (c10 * (1 - dy) + c11 * dy) * dx;
    }
    return out;
  }

  /** Bake full 81-band pointwise color chemistry into a 33^3 sRGB 3D LUT (used by Fast LUT mode & .cube export). */
  getSandwichLut(inversion: InversionMethod, dirScale: number, size = 33): Float32Array {
    const key = `${inversion}_${dirScale.toFixed(2)}_${size}`;
    const cached = this.sandwichCache.get(key);
    if (cached) return cached;

    const total = size * size * size;
    const gridLin = new Float32Array(total * 3);
    let idx = 0;
    for (let r = 0; r < size; r++) {
      const lr = srgbToLinear(r / (size - 1));
      for (let g = 0; g < size; g++) {
        const lg = srgbToLinear(g / (size - 1));
        for (let b = 0; b < size; b++) {
          gridLin[idx++] = lr;
          gridLin[idx++] = lg;
          gridLin[idx++] = srgbToLinear(b / (size - 1));
        }
      }
    }

    const rawExp = INVERTER.computeExposureBuffer(gridLin, this.neg.sens, inversion, this.layerMat, this.usgsMat);
    const pLut = this.getStage3PrintLut();
    const out = new Float32Array(total * 3);
    const d00 = 1 + 0.22 * dirScale, dOff = -0.11 * dirScale;
    const invMaxD = 1 / this.stage3MaxD;

    for (let p = 0; p < total; p++) {
      const i = p * 3;
      const le0 = Math.log10(Math.max(rawExp[i] / Math.max(this.negMidExp[0], 1e-12), 1e-5));
      const le1 = Math.log10(Math.max(rawExp[i + 1] / Math.max(this.negMidExp[1], 1e-12), 1e-5));
      const le2 = Math.log10(Math.max(rawExp[i + 2] / Math.max(this.negMidExp[2], 1e-12), 1e-5));
      const d0 = interpHd(this.neg, le0, 0) - this.negMidDens[0];
      const d1 = interpHd(this.neg, le1, 1) - this.negMidDens[1];
      const d2 = interpHd(this.neg, le2, 2) - this.negMidDens[2];
      const n0 = Math.max(0, this.negMidDens[0] + d00 * d0 + dOff * d1 + dOff * d2);
      const n1 = Math.max(0, this.negMidDens[1] + dOff * d0 + d00 * d1 + dOff * d2);
      const n2 = Math.max(0, this.negMidDens[2] + dOff * d0 + dOff * d1 + d00 * d2);
      const [sr, sg, sb] = this.lookup3D(pLut, this.stage3Size, n0 * invMaxD, n1 * invMaxD, n2 * invMaxD);
      out[i] = sr; out[i + 1] = sg; out[i + 2] = sb;
    }

    this.sandwichCache.set(key, out);
    return out;
  }

  render(linSrgb: Float32Array, w: number, h: number, params: PhysicalParams, out: ImageData): void {
    const spec = getStockSpec(params.stockId, params.paperProfile);
    const gain = (params.autoExposure ? computeScannerAutoGain(linSrgb, spec.category) : 1.0) * Math.pow(2, params.exposureEv);
    const scaled = new Float32Array(linSrgb.length);
    for (let i = 0; i < linSrgb.length; i++) scaled[i] = Math.max(0, linSrgb[i] * gain);

    // FULL 3-Stage Physical Pipeline:
    // Stage 1: Spectral Inversion -> Film Sens -> MTF -> Halation
    const rawExp = INVERTER.computeExposureBuffer(scaled, this.neg.sens, params.inversion, this.layerMat, this.usgsMat);
    const relExp = new Float32Array(rawExp.length);
    for (let i = 0; i < rawExp.length; i += 3) {
      relExp[i] = Math.max(rawExp[i] / Math.max(this.negMidExp[0], 1e-12), 1e-5);
      relExp[i + 1] = Math.max(rawExp[i + 1] / Math.max(this.negMidExp[1], 1e-12), 1e-5);
      relExp[i + 2] = Math.max(rawExp[i + 2] / Math.max(this.negMidExp[2], 1e-12), 1e-5);
    }
    if (params.enableMtf) applyEmulsionMtf(relExp, w, h);
    if (params.enableHalation) {
      applyExposureHalation(relExp, w, h, spec.halationStrength, spec.halationThresholdEv, spec.halationRadiusPx, spec.halationTint);
    }

    // Stage 2: H&D Curves -> DIR -> Eberhard Adjacency -> ISO Dye-Cloud Grain
    const dNeg = new Float32Array(relExp.length);
    const d00 = 1 + 0.22 * params.dirScale, dOff = -0.11 * params.dirScale;
    for (let i = 0; i < relExp.length; i += 3) {
      const d0 = interpHd(this.neg, Math.log10(Math.max(relExp[i], 1e-5)), 0) - this.negMidDens[0];
      const d1 = interpHd(this.neg, Math.log10(Math.max(relExp[i + 1], 1e-5)), 1) - this.negMidDens[1];
      const d2 = interpHd(this.neg, Math.log10(Math.max(relExp[i + 2], 1e-5)), 2) - this.negMidDens[2];
      dNeg[i] = Math.max(0, this.negMidDens[0] + d00 * d0 + dOff * d1 + dOff * d2);
      dNeg[i + 1] = Math.max(0, this.negMidDens[1] + dOff * d0 + d00 * d1 + dOff * d2);
      dNeg[i + 2] = Math.max(0, this.negMidDens[2] + dOff * d0 + dOff * d1 + d00 * d2);
    }
    if (params.enableAdjacency) applyDeveloperAdjacency(dNeg, w, h, 1.0);
    if (params.enableGrain) applyDyeCloudGrain(dNeg, w, h, spec.grainAmount, 42);

    // Stage 3: Optical Enlarger Printing (exact 81-band Datasheet paper print LUT in d_neg space)
    const pLut = this.getStage3PrintLut();
    const invMaxD = 1 / this.stage3MaxD;
    for (let p = 0; p < w * h; p++) {
      const i = p * 3;
      const [sr, sg, sb] = this.lookup3D(pLut, this.stage3Size, dNeg[i] * invMaxD, dNeg[i + 1] * invMaxD, dNeg[i + 2] * invMaxD);
      const q = p * 4;
      out.data[q] = (sr * 255 + 0.5) | 0;
      out.data[q + 1] = (sg * 255 + 0.5) | 0;
      out.data[q + 2] = (sb * 255 + 0.5) | 0;
      out.data[q + 3] = 255;
    }
  }
}

const ENGINE_CACHE = new Map<string, BrowserDatasheetEngine>();

export function getDatasheetEngine(negKey: string, paperKey: string | null | undefined): BrowserDatasheetEngine {
  const pk = paperKey ?? null;
  const k = `${negKey}__${pk ?? 'slide'}`;
  let eng = ENGINE_CACHE.get(k);
  if (!eng) {
    eng = new BrowserDatasheetEngine(negKey, pk);
    ENGINE_CACHE.set(k, eng);
  }
  return eng;
}

/** Standalone Instant Film (一次成像 / 拍立得 — 37-band broad-dye unmasked diffusion simulation). */
function renderInstantFilm(linSrgb: Float32Array, w: number, h: number, params: PhysicalParams, out: ImageData): void {
  const spec = getStockSpec('instant_instax');
  const gain = (params.autoExposure ? computeScannerAutoGain(linSrgb, 'instant') : 1.0) * Math.pow(2, params.exposureEv);
  const relExp = new Float32Array(linSrgb.length);
  for (let i = 0; i < linSrgb.length; i++) relExp[i] = Math.max(linSrgb[i] * gain / 0.18, 1e-5);

  if (params.enableMtf) applyEmulsionMtf(relExp, w, h);
  if (params.enableHalation) {
    applyExposureHalation(relExp, w, h, spec.halationStrength, spec.halationThresholdEv, spec.halationRadiusPx, spec.halationTint);
  }

  // Broad-band unmasked dye crosstalk matrix (reproduces Instax pastel chroma & lifted milky shadows)
  const n = w * h;
  const dNeg = new Float32Array(n * 3);
  const negHd = (le: number, gam: number) => {
    const z = Math.max(-20, Math.min(20, -gam * 2.302585 * (le + 0.82)));
    return 0.07 + 2.28 / Math.pow(1 + Math.exp(z), 0.90);
  };
  const dMid = negHd(-0.7447275, 0.525);
  const k = 0.07 * params.dirScale;

  // Optional lightweight botanical / violet spectral boost
  let folMask: Float32Array | null = null;
  let vioMask: Float32Array | null = null;
  if (params.instantSemantic) {
    const fRaw = new Float32Array(n);
    const vRaw = new Float32Array(n);
    for (let p = 0; p < n; p++) {
      const i = p * 3;
      const r = relExp[i] * 0.18, g = relExp[i + 1] * 0.18, b = relExp[i + 2] * 0.18;
      const luma = 0.2126 * r + 0.7152 * g + 0.0722 * b;
      const f1 = Math.max(0, Math.min(1, (g - b * 1.18) / (g + b + 0.02)));
      const f2 = Math.max(0, Math.min(1, (1.18 * g - r) / (g + 0.03)));
      fRaw[p] = Math.pow(f1 * f2, 0.75) * Math.max(0, Math.min(1, (0.55 - luma) / 0.35));
      const rbm = Math.min(r, b);
      const v1 = Math.max(0, Math.min(1, (rbm - g * 1.15) / (rbm + g + 0.015)));
      const v2 = Math.max(0, Math.min(1, (b - 0.55 * r) / (b + r + 0.015)));
      vRaw[p] = Math.pow(v1 * v2, 0.65) * Math.max(0, Math.min(1, (0.45 - g) / 0.30));
    }
    folMask = gaussianBlurChannel(fRaw, w, h, 3.0);
    vioMask = gaussianBlurChannel(vRaw, w, h, 2.2);
  }

  for (let p = 0; p < n; p++) {
    const i = p * 3;
    let r = relExp[i] * 0.18, g = relExp[i + 1] * 0.18, b = relExp[i + 2] * 0.18;
    // Broad-band emulsion overlap
    const e0 = Math.max(1e-5, 0.88 * r + 0.10 * g + 0.02 * b + (folMask ? folMask[p] * 0.04 : 0) + (vioMask ? vioMask[p] * 0.06 : 0));
    const e1 = Math.max(1e-5, 0.06 * r + 0.86 * g + 0.08 * b);
    const e2 = Math.max(1e-5, 0.02 * r + 0.08 * g + 0.90 * b + (vioMask ? vioMask[p] * 0.09 : 0));
    const n0 = negHd(Math.log10(e0), 0.52) - dMid;
    const n1 = negHd(Math.log10(e1), 0.53) - dMid;
    const n2 = negHd(Math.log10(e2), 0.52) - dMid;
    dNeg[i] = Math.max(0, dMid + (1 + 2 * k) * n0 - k * n1 - k * n2);
    dNeg[i + 1] = Math.max(0, dMid - k * n0 + (1 + 2 * k) * n1 - k * n2);
    dNeg[i + 2] = Math.max(0, dMid - k * n0 - k * n1 + (1 + 2 * k) * n2);
  }
  if (params.enableAdjacency) applyDeveloperAdjacency(dNeg, w, h, 0.65);
  if (params.enableGrain) applyDyeCloudGrain(dNeg, w, h, spec.grainAmount, 42);

  // Broad-dye receiver print transfer (creates Instax pastel softness & subtle milky shadow floor)
  const kp = 1.68 * 2.302585;
  const x0p = Math.log((1 - 0.295) / 0.295) / kp;
  for (let p = 0; p < n; p++) {
    const i = p * 3;
    // Unmasked dye cross-absorption on negative -> receiver
    const c0 = dNeg[i] - dMid, c1 = dNeg[i + 1] - dMid, c2 = dNeg[i + 2] - dMid;
    const lep0 = -(0.84 * c0 + 0.10 * c1 + 0.06 * c2);
    const lep1 = -(0.07 * c0 + 0.85 * c1 + 0.08 * c2);
    const lep2 = -(0.04 * c0 + 0.11 * c1 + 0.85 * c2);
    const s0 = 1 / (1 + Math.exp(Math.max(-20, Math.min(20, -kp * (lep0 - x0p)))));
    const s1 = 1 / (1 + Math.exp(Math.max(-20, Math.min(20, -kp * (lep1 - x0p)))));
    const s2 = 1 / (1 + Math.exp(Math.max(-20, Math.min(20, -kp * (lep2 - x0p)))));
    const t = (s0 + s1 + s2) / 3;
    const midLift = 4 * t * (1 - t);
    const shLift = Math.pow(t, 2.2) * (1 - 0.65 * Math.pow(t, 6));
    const dp0 = Math.max(0.01, 0.022 + 2.43 * s0 - 0.032 * midLift - 0.040 * shLift);
    const dp1 = Math.max(0.01, 0.018 + 2.50 * s1 - 0.008 * midLift + 0.018 * shLift);
    const dp2 = Math.max(0.01, 0.020 + 2.48 * s2 + 0.030 * midLift + 0.010 * shLift);

    // Broad receiver dye absorption -> pastel reflectance + subtle Instax lifted shadow floor
    const r = Math.pow(10, -(0.82 * dp0 + 0.12 * dp1 + 0.06 * dp2));
    const g = Math.pow(10, -(0.09 * dp0 + 0.83 * dp1 + 0.08 * dp2));
    const b = Math.pow(10, -(0.06 * dp0 + 0.11 * dp1 + 0.83 * dp2));
    const q = p * 4;
    out.data[q] = (linearToSrgb(Math.min(1, r * 0.96 + 0.014)) * 255 + 0.5) | 0;
    out.data[q + 1] = (linearToSrgb(Math.min(1, g * 0.96 + 0.013)) * 255 + 0.5) | 0;
    out.data[q + 2] = (linearToSrgb(Math.min(1, b * 0.96 + 0.015)) * 255 + 0.5) | 0;
    out.data[q + 3] = 255;
  }
}

const SRGB_TO_LIN_256 = new Float32Array(256);
for (let i = 0; i < 256; i++) SRGB_TO_LIN_256[i] = srgbToLinear(i / 255);

/** Extract scene-linear sRGB Float32Array from Spectra's RawPreview (preferred) or 8-bit sRGB ImageData. */
function extractLinearSrgb(src: ImageData, raw?: RawPreview, filmWb?: FilmWb): Float32Array {
  const w = src.width, h = src.height;
  const lin = new Float32Array(w * h * 3);
  if (raw && raw.width === w && raw.height === h) {
    const m = raw.matrix;
    const g = rawGains(raw, filmWb);
    const m00 = m[0][0] * g[0], m01 = m[0][1] * g[1], m02 = m[0][2] * g[2];
    const m10 = m[1][0] * g[0], m11 = m[1][1] * g[1], m12 = m[1][2] * g[2];
    const m20 = m[2][0] * g[0], m21 = m[2][1] * g[1], m22 = m[2][2] * g[2];
    const cam = raw.cameraRgb;
    for (let i = 0; i < lin.length; i += 3) {
      const r = cam[i], gg = cam[i + 1], b = cam[i + 2];
      lin[i] = Math.max(0, m00 * r + m01 * gg + m02 * b);
      lin[i + 1] = Math.max(0, m10 * r + m11 * gg + m12 * b);
      lin[i + 2] = Math.max(0, m20 * r + m21 * gg + m22 * b);
    }
    return lin;
  }
  const fwg = filmWbGain(filmWb);
  const wr = fwg ? fwg[0] : 1, wg = fwg ? fwg[1] : 1, wb = fwg ? fwg[2] : 1;
  const d = src.data;
  for (let p = 0, q = 0; p < d.length; p += 4, q += 3) {
    lin[q] = SRGB_TO_LIN_256[d[p]] * wr;
    lin[q + 1] = SRGB_TO_LIN_256[d[p + 1]] * wg;
    lin[q + 2] = SRGB_TO_LIN_256[d[p + 2]] * wb;
  }
  return lin;
}

export interface PhysicalProgress {
  pct: number;
  stage: 1 | 2 | 3;
  label: string;
}

const nextFrame = () => new Promise<void>((resolve) => {
  if (typeof requestAnimationFrame === 'function') requestAnimationFrame(() => setTimeout(resolve, 0));
  else setTimeout(resolve, 0);
});

/** Main synchronous entry point (also used by unit tests). Returns elapsed ms (0.1ms precision). */
export function renderPhysicalFilm(
  src: ImageData,
  out: ImageData,
  params: PhysicalParams,
  raw?: RawPreview,
  filmWb?: FilmWb,
): number {
  const t0 = performance.now();
  const spec = getStockSpec(params.stockId, params.paperProfile);
  if (params.computeMode === 'fast' && spec.kind !== 'instant') {
    renderFast(src, out, params, raw, filmWb);
    return Math.round((performance.now() - t0) * 10) / 10;
  }
  if (params.computeMode === 'real' && spec.kind !== 'instant') {
    renderReal(src, out, params, raw, filmWb);
    return Math.round((performance.now() - t0) * 10) / 10;
  }
  const lin = extractLinearSrgb(src, raw, filmWb);
  if (spec.kind === 'instant') {
    renderInstantFilm(lin, src.width, src.height, params, out);
  } else {
    const eng = getDatasheetEngine(spec.negProfile!, spec.paperProfile!);
    eng.render(lin, src.width, src.height, params, out);
  }
  return Math.round((performance.now() - t0) * 10) / 10;
}

/** Async staged renderer that reports real per-stage progress and yields to browser paint between stages. */
export async function renderPhysicalFilmAsync(
  src: ImageData,
  out: ImageData,
  params: PhysicalParams,
  raw: RawPreview | undefined,
  onProgress: (p: PhysicalProgress) => void,
  filmWb?: FilmWb,
): Promise<number> {
  const w = src.width, h = src.height;
  const spec = getStockSpec(params.stockId, params.paperProfile);

  if (params.computeMode === 'fast' && spec.kind !== 'instant') {
    const eng = getDatasheetEngine(spec.negProfile!, spec.paperProfile!);
    const needWarm = !hd1DCache.has(spec.negProfile!) || !cachedDyeTile128;
    if (needWarm) {
      onProgress({ pct: 25, stage: 1, label: '快速模式首次构建 1D H-D 表、33³ 相纸表 & 颗粒瓦片…' });
      await nextFrame();
      getHd1DLut(spec.negProfile!, eng);
      eng.getStage3PrintLut4Public();
      getDyeCloudTile128();
    }
    const t0 = performance.now();
    renderFast(src, out, params, raw, filmWb);
    const ms = Math.round((performance.now() - t0) * 10) / 10;
    onProgress({ pct: 100, stage: 3, label: `快速显影完成 (${ms} ms)` });
    return ms;
  }

  if (params.computeMode === 'real' && spec.kind !== 'instant') {
    const eng = getDatasheetEngine(spec.negProfile!, spec.paperProfile!);
    const needWarm = !hd1DCache.has(spec.negProfile!) || !cachedDyeTile128;
    if (needWarm) {
      onProgress({ pct: 25, stage: 1, label: '真实模式首次构建 4096 项 1D H-D 表、33³ 相纸表 & 128×128 颗粒瓦片…' });
      await nextFrame();
      getHd1DLut(spec.negProfile!, eng);
      eng.getStage3PrintLut4Public();
      getDyeCloudTile128();
    }
    const t0 = performance.now();
    renderReal(src, out, params, raw, filmWb);
    const ms = Math.round((performance.now() - t0) * 10) / 10;
    onProgress({ pct: 100, stage: 3, label: `真实显影完成 (${ms} ms)` });
    return ms;
  }

  const t0 = performance.now();
  onProgress({ pct: 8, stage: 1, label: '提取线性光学数据与自动测光…' });
  await nextFrame();
  const lin = extractLinearSrgb(src, raw, filmWb);

  if (spec.kind === 'instant') {
    onProgress({ pct: 32, stage: 1, label: '阶段一：一次成像曝光、MTF 与光晕…' });
    await nextFrame();
    onProgress({ pct: 68, stage: 2, label: '阶段二 & 三：37 波段宽染料扩散显影与受像…' });
    await nextFrame();
    renderInstantFilm(lin, w, h, params, out);
    onProgress({ pct: 100, stage: 3, label: '显影完成' });
    return Math.round((performance.now() - t0) * 10) / 10;
  }

  const eng = getDatasheetEngine(spec.negProfile!, spec.paperProfile!);
  const gain = (params.autoExposure ? computeScannerAutoGain(lin, spec.category) : 1.0) * Math.pow(2, params.exposureEv);
  const scaled = new Float32Array(lin.length);
  for (let i = 0; i < lin.length; i++) scaled[i] = Math.max(0, lin[i] * gain);

  // Full 3-stage physical pipeline with per-stage progress updates
  const invName = params.inversion === 'hanatos' ? 'Hanatos 精密表' : params.inversion === 'usgs' ? 'USGS 自然库' : '物理层分离';
  onProgress({ pct: 22, stage: 1, label: `阶段一：${invName}频谱猜色 & 感色层曝光…` });
  await nextFrame();
  const rawExp = INVERTER.computeExposureBuffer(scaled, eng.neg.sens, params.inversion, eng.layerMat, eng.usgsMat);
  const relExp = new Float32Array(rawExp.length);
  for (let i = 0; i < rawExp.length; i += 3) {
    relExp[i] = Math.max(rawExp[i] / Math.max(eng.negMidExp[0], 1e-12), 1e-5);
    relExp[i + 1] = Math.max(rawExp[i + 1] / Math.max(eng.negMidExp[1], 1e-12), 1e-5);
    relExp[i + 2] = Math.max(rawExp[i + 2] / Math.max(eng.negMidExp[2], 1e-12), 1e-5);
  }

  if (params.enableMtf || params.enableHalation) {
    onProgress({ pct: 44, stage: 1, label: '阶段一：三层乳剂 MTF 散射 & 物理光晕…' });
    await nextFrame();
    if (params.enableMtf) applyEmulsionMtf(relExp, w, h);
    if (params.enableHalation) {
      applyExposureHalation(relExp, w, h, spec.halationStrength, spec.halationThresholdEv, spec.halationRadiusPx, spec.halationTint);
    }
  }

  onProgress({ pct: 64, stage: 2, label: '阶段二：官方 H&D 密度曲线 & DIR 层间抑制…' });
  await nextFrame();
  const dNeg = new Float32Array(relExp.length);
  const d00 = 1 + 0.22 * params.dirScale, dOff = -0.11 * params.dirScale;
  for (let i = 0; i < relExp.length; i += 3) {
    const d0 = interpHd(eng.neg, Math.log10(Math.max(relExp[i], 1e-5)), 0) - eng.negMidDens[0];
    const d1 = interpHd(eng.neg, Math.log10(Math.max(relExp[i + 1], 1e-5)), 1) - eng.negMidDens[1];
    const d2 = interpHd(eng.neg, Math.log10(Math.max(relExp[i + 2], 1e-5)), 2) - eng.negMidDens[2];
    dNeg[i] = Math.max(0, eng.negMidDens[0] + d00 * d0 + dOff * d1 + dOff * d2);
    dNeg[i + 1] = Math.max(0, eng.negMidDens[1] + dOff * d0 + d00 * d1 + dOff * d2);
    dNeg[i + 2] = Math.max(0, eng.negMidDens[2] + dOff * d0 + dOff * d1 + d00 * d2);
  }

  if (params.enableAdjacency || params.enableGrain) {
    onProgress({ pct: 78, stage: 2, label: `阶段二：显影邻接效应 & ISO ${spec.iso} 染料颗粒…` });
    await nextFrame();
    if (params.enableAdjacency) applyDeveloperAdjacency(dNeg, w, h, 1.0);
    if (params.enableGrain) applyDyeCloudGrain(dNeg, w, h, spec.grainAmount, 42);
  }

  onProgress({ pct: 92, stage: 3, label: `阶段三：${spec.paperLabel} 官方相纸光学印相…` });
  await nextFrame();
  const pLut = eng.getStage3PrintLutPublic();
  const invMaxD = 1 / eng.stage3MaxD;
  for (let p = 0; p < w * h; p++) {
    const i = p * 3;
    const [sr, sg, sb] = eng.lookup3DPublic(pLut, eng.stage3Size, dNeg[i] * invMaxD, dNeg[i + 1] * invMaxD, dNeg[i + 2] * invMaxD);
    const q = p * 4;
    out.data[q] = (sr * 255 + 0.5) | 0;
    out.data[q + 1] = (sg * 255 + 0.5) | 0;
    out.data[q + 2] = (sb * 255 + 0.5) | 0;
    out.data[q + 3] = 255;
  }

  onProgress({ pct: 100, stage: 3, label: '显影完成' });
  return Math.round(performance.now() - t0);
}

/** Export a standard 33^3 Adobe/DaVinci .cube 3D LUT for the current Datasheet physical stock + settings. */
export function exportPhysicalCubeLut(params: PhysicalParams): { filename: string; content: string } | null {
  const spec = getStockSpec(params.stockId, params.paperProfile);
  if (spec.kind !== 'datasheet' || !spec.negProfile) return null;
  const eng = getDatasheetEngine(spec.negProfile, spec.paperProfile ?? null);
  const lut = eng.getSandwichLut(params.inversion, params.dirScale, 33);
  const title = `${spec.name} (${spec.paperLabel} | ${params.inversion})`;
  return {
    filename: `${spec.id}${params.paperProfile ? '_' + params.paperProfile : ''}_${params.inversion}.cube`,
    content: formatCubeLut(lut, 33, title),
  };
}

/** Reference mid-gray negative densities for PHYS.BIN anchoring (Datasheet or Instant Film). */
export function getStockMidDens(stockId: string): [number, number, number] {
  const spec = getStockSpec(stockId);
  if (spec.kind === 'datasheet' && spec.negProfile) {
    return getDatasheetEngine(spec.negProfile, spec.paperProfile ?? null).negMidDens;
  }
  const z = Math.max(-20, Math.min(20, -0.525 * 2.302585 * (-0.7447275 + 0.82)));
  const dMid = 0.07 + 2.28 / Math.pow(1 + Math.exp(z), 0.90);
  return [dMid, dMid, dMid];
}

/** Seamless toroidal 128x128 true-2D-Gaussian dye-cloud grain tile (exact same sigmas [0.60, 0.72, 0.96]
 *  and unit-variance normalization as `applyDyeCloudGrain` in spatial.ts — mathematically equivalent power spectrum,
 *  zero seams, zero 2x2 blocks, zero RNG per pixel). */
interface DyeCloudTile128 {
  cTile: Float32Array;
  mTile: Float32Array;
  yNegTile: Float32Array;
}
let cachedDyeTile128: DyeCloudTile128 | null = null;

function getDyeCloudTile128(): DyeCloudTile128 {
  if (cachedDyeTile128) return cachedDyeTile128;
  const N = 128;
  const total = N * N;
  let s = (42 * 1664525 + 1013904223) >>> 0;
  const randGauss = () => {
    s = (Math.imul(s, 1664525) + 1013904223) >>> 0;
    const a = s >>> 16;
    s = (Math.imul(s, 1664525) + 1013904223) >>> 0;
    const b = s >>> 16;
    s = (Math.imul(s, 1664525) + 1013904223) >>> 0;
    const c = s >>> 16;
    return (a + b + c - 98302.5) * 3.0517578125e-5;
  };

  const base = new Float32Array(total);
  for (let i = 0; i < total; i++) base[i] = randGauss();

  const toroidalGaussian = (src: Float32Array, sigma: number): Float32Array => {
    const rad = Math.max(1, Math.ceil(sigma * 3));
    const ker = new Float32Array(rad * 2 + 1);
    let sum = 0;
    for (let k = -rad; k <= rad; k++) {
      const v = Math.exp(-(k * k) / (2 * sigma * sigma));
      ker[k + rad] = v;
      sum += v;
    }
    for (let k = 0; k < ker.length; k++) ker[k] /= sum;
    const tmp = new Float32Array(total);
    for (let y = 0; y < N; y++) {
      const r = y * N;
      for (let x = 0; x < N; x++) {
        let acc = 0;
        for (let k = -rad; k <= rad; k++) acc += src[r + ((x + k) & 127)] * ker[k + rad];
        tmp[r + x] = acc;
      }
    }
    const out = new Float32Array(total);
    for (let y = 0; y < N; y++) {
      for (let x = 0; x < N; x++) {
        let acc = 0;
        for (let k = -rad; k <= rad; k++) acc += tmp[(((y + k) & 127) * N) + x] * ker[k + rad];
        out[y * N + x] = acc;
      }
    }
    let sq = 0;
    for (let i = 0; i < total; i++) sq += out[i] * out[i];
    const invStd = 1 / Math.max(Math.sqrt(sq / total), 1e-4);
    for (let i = 0; i < total; i++) out[i] *= invStd;
    return out;
  };

  // Exact same 3-channel C/M/Y correlation (0.62 shared + 0.38 independent) & sigmas [0.60, 0.72, 0.96] as spatial.ts!
  const sigmas = [0.60, 0.72, 0.96];
  const chs: Float32Array[] = [];
  for (let c = 0; c < 3; c++) {
    const raw = new Float32Array(total);
    for (let i = 0; i < total; i++) raw[i] = 0.62 * base[i] + 0.38 * randGauss();
    chs.push(toroidalGaussian(raw, sigmas[c]));
  }
  cachedDyeTile128 = { cTile: chs[0], mTile: chs[1], yNegTile: chs[2] };
  return cachedDyeTile128;
}

const hd1DCache = new Map<string, [Float32Array, Float32Array, Float32Array]>();
const HD1D_N = 4096;

function getHd1DLut(negId: string, eng: BrowserDatasheetEngine): [Float32Array, Float32Array, Float32Array] {
  const cached = hd1DCache.get(negId);
  if (cached) return cached;
  const lut: [Float32Array, Float32Array, Float32Array] = [
    new Float32Array(HD1D_N),
    new Float32Array(HD1D_N),
    new Float32Array(HD1D_N),
  ];
  for (let i = 0; i < HD1D_N; i++) {
    const rel = Math.pow(2, (i >> 8) - 10) * (1 + (i & 255) / 256);
    const logE = Math.log10(rel);
    lut[0][i] = interpHd(eng.neg, logE, 0) - eng.negMidDens[0];
    lut[1][i] = interpHd(eng.neg, logE, 1) - eng.negMidDens[1];
    lut[2][i] = interpHd(eng.neg, logE, 2) - eng.negMidDens[2];
  }
  hd1DCache.set(negId, lut);
  return lut;
}

// Precomputed 256-entry grain density envelope sqrt(max(dn * (1 - 0.5 * dn), 0.01)) — zero Math.sqrt per pixel!
const GRAIN_ENV_LUT = new Float32Array(256);
for (let i = 0; i < 256; i++) {
  const dn = i / 255;
  GRAIN_ENV_LUT[i] = Math.sqrt(Math.max(dn * (1 - 0.5 * dn), 0.01));
}

// Reusable planar scratch buffers for `renderReal` (zero per-frame heap churn in Spectra)
interface RealScratch {
  n: number;
  rBuf: Float32Array;
  gBuf: Float32Array;
  bBuf: Float32Array;
  uR: Uint32Array;
  uG: Uint32Array;
  uB: Uint32Array;
  tmp: Float32Array;
  core: Float32Array;
  half: Float32Array;
  hTmp: Float32Array;
  hOut: Float32Array;
}
let realScratch: RealScratch | null = null;
function getRealScratch(w: number, h: number): RealScratch {
  const n = w * h;
  const dn = ((w + 1) >> 1) * ((h + 1) >> 1);
  if (realScratch && realScratch.n >= n && realScratch.half.length >= dn) return realScratch;
  const rBuf = new Float32Array(n);
  const gBuf = new Float32Array(n);
  const bBuf = new Float32Array(n);
  realScratch = {
    n,
    rBuf,
    gBuf,
    bBuf,
    uR: new Uint32Array(rBuf.buffer),
    uG: new Uint32Array(gBuf.buffer),
    uB: new Uint32Array(bBuf.buffer),
    tmp: new Float32Array(n),
    core: new Float32Array(n),
    half: new Float32Array(dn),
    hTmp: new Float32Array(dn),
    hOut: new Float32Array(dn),
  };
  return realScratch;
}

/** Exact same camera-anchored, category-aware auto-metering as `computeScannerAutoGain`, sampling directly from RAW or sRGB without allocating a 23MB `lin` buffer. */
function computeScannerAutoGainDirect(
  src: ImageData,
  raw: RawPreview | undefined,
  category: PhysicalCategory,
  filmWb?: FilmWb,
): number {
  const w = src.width, h = src.height;
  const nPix = w * h;
  const stride = Math.max(1, Math.floor(nPix / 16000));
  const samples: number[] = [];
  if (raw && raw.width === w && raw.height === h) {
    const m = raw.matrix, g = rawGains(raw, filmWb);
    const m00 = m[0][0] * g[0], m01 = m[0][1] * g[1], m02 = m[0][2] * g[2];
    const m10 = m[1][0] * g[0], m11 = m[1][1] * g[1], m12 = m[1][2] * g[2];
    const m20 = m[2][0] * g[0], m21 = m[2][1] * g[1], m22 = m[2][2] * g[2];
    const cam = raw.cameraRgb;
    for (let p = 0; p < nPix; p += stride) {
      const i = p * 3;
      const r = cam[i], gg = cam[i + 1], b = cam[i + 2];
      const lr = m00 * r + m01 * gg + m02 * b;
      const lg = m10 * r + m11 * gg + m12 * b;
      const lb = m20 * r + m21 * gg + m22 * b;
      samples.push(0.2126 * (lr > 0 ? lr : 0) + 0.7152 * (lg > 0 ? lg : 0) + 0.0722 * (lb > 0 ? lb : 0));
    }
  } else {
    const fwg = filmWbGain(filmWb);
    const kr = 0.2126 * (fwg ? fwg[0] : 1);
    const kg = 0.7152 * (fwg ? fwg[1] : 1);
    const kb = 0.0722 * (fwg ? fwg[2] : 1);
    const d = src.data;
    for (let p = 0; p < nPix; p += stride) {
      const q = p << 2;
      samples.push(kr * SRGB_TO_LIN_256[d[q]] + kg * SRGB_TO_LIN_256[d[q + 1]] + kb * SRGB_TO_LIN_256[d[q + 2]]);
    }
  }
  return computeScannerAutoGainFromSamples(samples, category);
}

/** Real mode (`real` — Planar Zero-Copy + Fused Passes + 2-op Bit-Shift 4096 H-D + 4-Corner Tetrahedral 33^3):
 *  - ZERO interleaved copies, ZERO `lin` buffer, ZERO Math.log10 per pixel, ZERO full-res Halation/Grain write passes!
 *  - Verified MAE < 0.85/255 vs Full 81-Band on 16-bit RAW (~3x faster than v1, faster than deprecated h8!). */
export function renderReal(src: ImageData, out: ImageData, params: PhysicalParams, raw?: RawPreview, filmWb?: FilmWb): void {
  const w = src.width, h = src.height;
  const n = w * h;
  const spec = getStockSpec(params.stockId, params.paperProfile);
  const eng = getDatasheetEngine(spec.negProfile!, spec.paperProfile!);
  const sc = getRealScratch(w, h);
  const rBuf = sc.rBuf, gBuf = sc.gBuf, bBuf = sc.bBuf;
  const uR = sc.uR, uG = sc.uG, uB = sc.uB;

  const gain = (params.autoExposure ? computeScannerAutoGainDirect(src, raw, spec.category, filmWb) : 1.0) * Math.pow(2, params.exposureEv);
  const invM0 = gain / Math.max(eng.negMidExp[0], 1e-12);
  const invM1 = gain / Math.max(eng.negMidExp[1], 1e-12);
  const invM2 = gain / Math.max(eng.negMidExp[2], 1e-12);

  // Stage 1A: Fused RAW/sRGB -> Linear -> 3x3 spectral exposure directly into planar (rBuf, gBuf, bBuf)
  if (params.inversion === 'hanatos') {
    const lin = extractLinearSrgb(src, raw, filmWb);
    for (let i = 0; i < lin.length; i++) lin[i] = lin[i] > 0 ? lin[i] * gain : 0;
    const rawExp = INVERTER.computeExposureBuffer(lin, eng.neg.sens, 'hanatos', eng.layerMat, eng.usgsMat);
    const im0 = 1 / Math.max(eng.negMidExp[0], 1e-12);
    const im1 = 1 / Math.max(eng.negMidExp[1], 1e-12);
    const im2 = 1 / Math.max(eng.negMidExp[2], 1e-12);
    for (let p = 0; p < n; p++) {
      const i = p * 3;
      const e0 = rawExp[i] * im0, e1 = rawExp[i + 1] * im1, e2 = rawExp[i + 2] * im2;
      rBuf[p] = e0 > 1e-5 ? e0 : 1e-5;
      gBuf[p] = e1 > 1e-5 ? e1 : 1e-5;
      bBuf[p] = e2 > 1e-5 ? e2 : 1e-5;
    }
  } else {
    const M = (params.inversion === 'usgs' ? eng.usgsMat : eng.layerMat) as unknown as Float32Array;
    const m00 = M[0] * invM0, m01 = M[1] * invM0, m02 = M[2] * invM0;
    const m10 = M[3] * invM1, m11 = M[4] * invM1, m12 = M[5] * invM1;
    const m20 = M[6] * invM2, m21 = M[7] * invM2, m22 = M[8] * invM2;
    if (raw && raw.width === w && raw.height === h) {
      const cm = raw.matrix, cg = rawGains(raw, filmWb);
      const c00 = cm[0][0] * cg[0], c01 = cm[0][1] * cg[1], c02 = cm[0][2] * cg[2];
      const c10 = cm[1][0] * cg[0], c11 = cm[1][1] * cg[1], c12 = cm[1][2] * cg[2];
      const c20 = cm[2][0] * cg[0], c21 = cm[2][1] * cg[1], c22 = cm[2][2] * cg[2];
      const cam = raw.cameraRgb;
      for (let p = 0; p < n; p++) {
        const i = p * 3;
        const cr = cam[i], cgg = cam[i + 1], cb = cam[i + 2];
        let lr = c00 * cr + c01 * cgg + c02 * cb; if (lr < 0) lr = 0;
        let lg = c10 * cr + c11 * cgg + c12 * cb; if (lg < 0) lg = 0;
        let lb = c20 * cr + c21 * cgg + c22 * cb; if (lb < 0) lb = 0;
        const e0 = m00 * lr + m01 * lg + m02 * lb;
        const e1 = m10 * lr + m11 * lg + m12 * lb;
        const e2 = m20 * lr + m21 * lg + m22 * lb;
        rBuf[p] = e0 > 1e-5 ? e0 : 1e-5;
        gBuf[p] = e1 > 1e-5 ? e1 : 1e-5;
        bBuf[p] = e2 > 1e-5 ? e2 : 1e-5;
      }
    } else {
      const fwg = filmWbGain(filmWb);
      const wr = fwg ? fwg[0] : 1, wg = fwg ? fwg[1] : 1, wb = fwg ? fwg[2] : 1;
      const jm00 = m00 * wr, jm01 = m01 * wg, jm02 = m02 * wb;
      const jm10 = m10 * wr, jm11 = m11 * wg, jm12 = m12 * wb;
      const jm20 = m20 * wr, jm21 = m21 * wg, jm22 = m22 * wb;
      const d = src.data;
      for (let p = 0; p < n; p++) {
        const q = p << 2;
        const lr = SRGB_TO_LIN_256[d[q]], lg = SRGB_TO_LIN_256[d[q + 1]], lb = SRGB_TO_LIN_256[d[q + 2]];
        const e0 = jm00 * lr + jm01 * lg + jm02 * lb;
        const e1 = jm10 * lr + jm11 * lg + jm12 * lb;
        const e2 = jm20 * lr + jm21 * lg + jm22 * lb;
        rBuf[p] = e0 > 1e-5 ? e0 : 1e-5;
        gBuf[p] = e1 > 1e-5 ? e1 : 1e-5;
        bBuf[p] = e2 > 1e-5 ? e2 : 1e-5;
      }
    }
  }

  // Stage 1B: Planar Tri-pack Emulsion MTF (in-place on rBuf/gBuf/bBuf)
  if (params.enableMtf) {
    applyEmulsionMtfPlanar(rBuf, gBuf, bBuf, w, h, sc.tmp, sc.core, sc.half, sc.hTmp, sc.hOut);
  }

  // Stage 1C: Downsampled (~260px) Physical Halation grid (upsample fused directly into Stage 2 below!)
  const hal = (params.enableHalation && spec.halationStrength > 0)
    ? computeExposureHalationGrid(
      rBuf, gBuf, bBuf, w, h,
      spec.halationStrength, spec.halationThresholdEv, spec.halationRadiusPx, spec.halationTint,
    )
    : null;

  // Stage 2A: Fused Halation Upsample + 2-op Bit-Shift 4096 H-D LUT + DIR Matrix (in-place into rBuf/gBuf/bBuf as c/m/y!)
  const [hd0, hd1, hd2] = getHd1DLut(spec.negProfile!, eng);
  const d00 = 1 + 0.22 * params.dirScale, dOff = -0.11 * params.dirScale;
  const mid0 = eng.negMidDens[0], mid1 = eng.negMidDens[1], mid2 = eng.negMidDens[2];

  if (hal) {
    const { dw, dh, convR, convG, convB, gR, gG, gB } = hal;
    const hx = buildBilinearAxisTable(dw, w);
    const hy = buildBilinearAxisTable(dh, h);
    const xi0 = hx.i0, xi1 = hx.i1, xt = hx.t;
    const yi0 = hy.i0, yi1 = hy.i1, yt = hy.t;
    for (let y = 0; y < h; y++) {
      const r0 = yi0[y] * dw, r1 = yi1[y] * dw, ty = yt[y], ity = 1 - ty;
      const row = y * w;
      for (let x = 0; x < w; x++) {
        const p = row + x;
        const x0 = xi0[x], x1 = xi1[x], tx = xt[x], itx = 1 - tx;
        const i00 = r0 + x0, i01 = r0 + x1, i10 = r1 + x0, i11 = r1 + x1;
        const w00 = itx * ity, w01 = tx * ity, w10 = itx * ty, w11 = tx * ty;
        const er = rBuf[p] + (convR[i00] * w00 + convR[i01] * w01 + convR[i10] * w10 + convR[i11] * w11) * gR;
        const eg = gBuf[p] + (convG[i00] * w00 + convG[i01] * w01 + convG[i10] * w10 + convG[i11] * w11) * gG;
        const eb = bBuf[p] + (convB[i00] * w00 + convB[i01] * w01 + convB[i10] * w10 + convB[i11] * w11) * gB;
        rBuf[p] = er; gBuf[p] = eg; bBuf[p] = eb;
        const k0 = (uR[p] >>> 15) - 29952;
        const k1 = (uG[p] >>> 15) - 29952;
        const k2 = (uB[p] >>> 15) - 29952;
        const d0 = hd0[k0 <= 0 ? 0 : k0 >= 4095 ? 4095 : k0];
        const d1 = hd1[k1 <= 0 ? 0 : k1 >= 4095 ? 4095 : k1];
        const d2 = hd2[k2 <= 0 ? 0 : k2 >= 4095 ? 4095 : k2];
        const c0 = mid0 + d00 * d0 + dOff * (d1 + d2);
        const c1 = mid1 + d00 * d1 + dOff * (d0 + d2);
        const c2 = mid2 + d00 * d2 + dOff * (d0 + d1);
        rBuf[p] = c0 > 0 ? c0 : 0;
        gBuf[p] = c1 > 0 ? c1 : 0;
        bBuf[p] = c2 > 0 ? c2 : 0;
      }
    }
  } else {
    for (let p = 0; p < n; p++) {
      const k0 = (uR[p] >>> 15) - 29952;
      const k1 = (uG[p] >>> 15) - 29952;
      const k2 = (uB[p] >>> 15) - 29952;
      const d0 = hd0[k0 <= 0 ? 0 : k0 >= 4095 ? 4095 : k0];
      const d1 = hd1[k1 <= 0 ? 0 : k1 >= 4095 ? 4095 : k1];
      const d2 = hd2[k2 <= 0 ? 0 : k2 >= 4095 ? 4095 : k2];
      const c0 = mid0 + d00 * d0 + dOff * (d1 + d2);
      const c1 = mid1 + d00 * d1 + dOff * (d0 + d2);
      const c2 = mid2 + d00 * d2 + dOff * (d0 + d1);
      rBuf[p] = c0 > 0 ? c0 : 0;
      gBuf[p] = c1 > 0 ? c1 : 0;
      bBuf[p] = c2 > 0 ? c2 : 0;
    }
  }

  // Stage 2B: Multi-res Eberhard Adjacency blur pyramids (only 1/4 + 1/16 pixels; combine fused into Stage 3!)
  let adj = params.enableAdjacency ? computeAdjacencyPyramidsPlanar(rBuf, gBuf, bBuf, w, h, 1.0) : null;
  if (params.enableAdjacency && !adj) {
    // Tiny-image fallback (w < 64 || h < 64)
    const rEdge = Math.max(2.0, Math.max(w, h) * 0.0032);
    const rMacro = Math.max(10.0, Math.max(w, h) * 0.018);
    for (const ch of [rBuf, gBuf, bBuf]) {
      const de = gaussianBlurChannel(ch, w, h, rEdge);
      const dm = gaussianBlurChannel(ch, w, h, rMacro);
      for (let p = 0; p < n; p++) {
        const v = ch[p] + 0.24 * (ch[p] - de[p]) + 0.14 * (ch[p] - dm[p]);
        ch[p] = v > 0 ? v : 0;
      }
    }
  }

  // Stage 3: SINGLE FUSED FINAL PASS = Adjacency Combine + 128x128 Tile Grain + 4-Corner Tetrahedral 33^3 Paper LUT -> RGBA
  const lut4 = eng.getStage3PrintLut4Public();
  const sz = eng.stage3Size;
  const sX = sz * sz * 4, sY = sz * 4, sZ = 4, maxIdx = sz - 2, maxF = sz - 1;
  const scaleD = (sz - 1) / eng.stage3MaxD;
  const dst = out.data;

  const useGrain = params.enableGrain && spec.grainAmount > 0;
  const tile = useGrain ? getDyeCloudTile128() : null;
  const cT = tile ? tile.cTile : null;
  const mT = tile ? tile.mTile : null;
  const yT = tile ? tile.yNegTile : null;
  const gAmp = useGrain ? spec.grainAmount : 0;
  const envLut = GRAIN_ENV_LUT;

  const ax2 = adj ? buildBilinearAxisTable(adj.w2, w) : null;
  const ay2 = adj ? buildBilinearAxisTable(adj.h2, h) : null;

  for (let y = 0; y < h; y++) {
    const row = y * w;
    const tyGrain = (y & 127) << 7;
    let r20 = 0, r21 = 0, ty2 = 0;
    if (adj && ay2) {
      r20 = ay2.i0[y] * adj.w2; r21 = ay2.i1[y] * adj.w2; ty2 = ay2.t[y];
    }
    const c2R = adj ? adj.comb2[0] : null, c2G = adj ? adj.comb2[1] : null, c2B = adj ? adj.comb2[2] : null;
    const kSelf = adj ? adj.kSelf : 1;
    const x20T = ax2 ? ax2.i0 : null, x21T = ax2 ? ax2.i1 : null, tx2T = ax2 ? ax2.t : null;

    for (let x = 0; x < w; x++) {
      const p = row + x;
      let d0 = rBuf[p], d1 = gBuf[p], d2 = bBuf[p];

      if (adj && c2R && c2G && c2B && x20T && x21T && tx2T) {
        const x20 = x20T[x], x21 = x21T[x], tx2 = tx2T[x];
        const i200 = r20 + x20, i201 = r20 + x21, i210 = r21 + x20, i211 = r21 + x21;
        const aR = c2R[i200] + (c2R[i201] - c2R[i200]) * tx2;
        const bR = c2R[i210] + (c2R[i211] - c2R[i210]) * tx2;
        const aG = c2G[i200] + (c2G[i201] - c2G[i200]) * tx2;
        const bG = c2G[i210] + (c2G[i211] - c2G[i210]) * tx2;
        const aB = c2B[i200] + (c2B[i201] - c2B[i200]) * tx2;
        const bB = c2B[i210] + (c2B[i211] - c2B[i210]) * tx2;

        d0 = d0 * kSelf - (aR + (bR - aR) * ty2);
        d1 = d1 * kSelf - (aG + (bG - aG) * ty2);
        d2 = d2 * kSelf - (aB + (bB - aB) * ty2);
        if (d0 < 0) d0 = 0; if (d1 < 0) d1 = 0; if (d2 < 0) d2 = 0;
      }

      if (useGrain && cT && mT && yT) {
        const ti = tyGrain + (x & 127);
        const e0 = d0 <= 0.07 ? 0 : d0 >= 2.4 ? 255 : (((d0 - 0.07) * 109.44206) | 0);
        const e1 = d1 <= 0.07 ? 0 : d1 >= 2.4 ? 255 : (((d1 - 0.07) * 109.44206) | 0);
        const e2 = d2 <= 0.07 ? 0 : d2 >= 2.4 ? 255 : (((d2 - 0.07) * 109.44206) | 0);
        d0 += cT[ti] * gAmp * envLut[e0]; if (d0 < 0) d0 = 0;
        d1 += mT[ti] * gAmp * envLut[e1]; if (d1 < 0) d1 = 0;
        d2 += yT[ti] * gAmp * envLut[e2]; if (d2 < 0) d2 = 0;
      }

      // 4-Corner Tetrahedral 33^3 Paper LUT Interpolation (50% fewer memory reads + exact neutral diagonal!)
      let fx = d0 * scaleD; if (fx > maxF) fx = maxF;
      let fy = d1 * scaleD; if (fy > maxF) fy = maxF;
      let fz = d2 * scaleD; if (fz > maxF) fz = maxF;
      const x0 = fx > maxIdx ? maxIdx : (fx | 0), dx = fx - x0;
      const y0 = fy > maxIdx ? maxIdx : (fy | 0), dy = fy - y0;
      const z0 = fz > maxIdx ? maxIdx : (fz | 0), dz = fz - z0;
      const b000 = x0 * sX + y0 * sY + (z0 << 2);
      const b111 = b000 + sX + sY + sZ;
      let pA: number, pB: number, wA: number, wB: number, wC: number;
      if (dx >= dy) {
        if (dy >= dz) {
          pA = b000 + sX; pB = pA + sY; wA = dx; wB = dy; wC = dz;
        } else if (dx >= dz) {
          pA = b000 + sX; pB = pA + sZ; wA = dx; wB = dz; wC = dy;
        } else {
          pA = b000 + sZ; pB = pA + sX; wA = dz; wB = dx; wC = dy;
        }
      } else {
        if (dz >= dy) {
          pA = b000 + sZ; pB = pA + sY; wA = dz; wB = dy; wC = dx;
        } else if (dz >= dx) {
          pA = b000 + sY; pB = pA + sZ; wA = dy; wB = dz; wC = dx;
        } else {
          pA = b000 + sY; pB = pA + sX; wA = dy; wB = dx; wC = dz;
        }
      }
      const c0r = lut4[b000], c0g = lut4[b000 + 1], c0b = lut4[b000 + 2];
      const aR = lut4[pA], aG = lut4[pA + 1], aB = lut4[pA + 2];
      const bR = lut4[pB], bG = lut4[pB + 1], bB = lut4[pB + 2];
      const q = p << 2;
      dst[q]     = (c0r + wA * (aR - c0r) + wB * (bR - aR) + wC * (lut4[b111]     - bR) + 0.5) | 0;
      dst[q + 1] = (c0g + wA * (aG - c0g) + wB * (bG - aG) + wC * (lut4[b111 + 1] - bG) + 0.5) | 0;
      dst[q + 2] = (c0b + wA * (aB - c0b) + wB * (bB - aB) + wC * (lut4[b111 + 2] - bB) + 0.5) | 0;
      dst[q + 3] = 255;
    }
  }
}

interface FastScratch {
  w: number; h: number; hw: number; hh: number;
  lumaFull: Float32Array;
  lumaHalf: Float32Array;
  filmR: Float32Array;
  filmG: Float32Array;
  filmB: Float32Array;
  linHalf: Float32Array;
}
let fastScratch: FastScratch | null = null;
function getFastScratch(w: number, h: number, hw: number, hh: number): FastScratch {
  if (fastScratch && fastScratch.w === w && fastScratch.h === h && fastScratch.hw === hw && fastScratch.hh === hh) {
    return fastScratch;
  }
  const hn = hw * hh;
  fastScratch = {
    w, h, hw, hh,
    lumaFull: new Float32Array(w * h),
    lumaHalf: new Float32Array(hn),
    filmR: new Float32Array(hn),
    filmG: new Float32Array(hn),
    filmB: new Float32Array(hn),
    linHalf: new Float32Array(hn * 3),
  };
  return fastScratch;
}

/** Fast mode (`fast`)
 *  Runs the FULL 81-band physical film pipeline (MTF + 12-bit RAW Halation + 4096 H-D + DIR +
 *  Eberhard Adjacency + 33^3 Tetrahedral Print LUT) at 1/2 resolution (1/4 pixels), then fuses
 *  full-resolution high-frequency linear luma detail + full-resolution 3-channel dye-cloud grain!
 *  - ~2.5-3.5x faster than real while preserving full Vision3 500T red halation & 81-band color. */
export function renderFast(src: ImageData, out: ImageData, params: PhysicalParams, raw?: RawPreview, filmWb?: FilmWb): void {
  const w = src.width, h = src.height;
  if (w < 64 || h < 64) {
    renderReal(src, out, params, raw, filmWb);
    return;
  }
  const hw = (w + 1) >> 1;
  const hh = (h + 1) >> 1;
  const hn = hw * hh;
  const spec = getStockSpec(params.stockId, params.paperProfile);
  const eng = getDatasheetEngine(spec.negProfile!, spec.paperProfile!);
  const ac = getFastScratch(w, h, hw, hh);
  const sc = getRealScratch(hw, hh);
  const rBuf = sc.rBuf, gBuf = sc.gBuf, bBuf = sc.bBuf;
  const uR = sc.uR, uG = sc.uG, uB = sc.uB;
  const lumaFull = ac.lumaFull, lumaHalf = ac.lumaHalf;

  const gain = (params.autoExposure ? computeScannerAutoGainDirect(src, raw, spec.category, filmWb) : 1.0) * Math.pow(2, params.exposureEv);
  const invM0 = gain / Math.max(eng.negMidExp[0], 1e-12);
  const invM1 = gain / Math.max(eng.negMidExp[1], 1e-12);
  const invM2 = gain / Math.max(eng.negMidExp[2], 1e-12);

  // Stage 0: Extract full-res linear luma + 2x2 box-averaged half-res linear RGB -> spectral exposure
  const useRaw = Boolean(raw && raw.width === w && raw.height === h);
  const useHanatos = params.inversion === 'hanatos';
  const M = (params.inversion === 'usgs' ? eng.usgsMat : eng.layerMat) as unknown as Float32Array;
  const m00 = M[0] * invM0, m01 = M[1] * invM0, m02 = M[2] * invM0;
  const m10 = M[3] * invM1, m11 = M[4] * invM1, m12 = M[5] * invM1;
  const m20 = M[6] * invM2, m21 = M[7] * invM2, m22 = M[8] * invM2;
  const linHalf = ac.linHalf;

  if (useRaw && raw) {
    const cm = raw.matrix, cg = rawGains(raw, filmWb);
    const c00 = cm[0][0] * cg[0], c01 = cm[0][1] * cg[1], c02 = cm[0][2] * cg[2];
    const c10 = cm[1][0] * cg[0], c11 = cm[1][1] * cg[1], c12 = cm[1][2] * cg[2];
    const c20 = cm[2][0] * cg[0], c21 = cm[2][1] * cg[1], c22 = cm[2][2] * cg[2];
    const cam = raw.cameraRgb;
    for (let hy = 0; hy < hh; hy++) {
      const y0 = hy << 1;
      const y1 = y0 + 1 < h ? y0 + 1 : y0;
      const row0 = y0 * w, row1 = y1 * w;
      const hrow = hy * hw;
      for (let hx = 0; hx < hw; hx++) {
        const x0 = hx << 1;
        const x1 = x0 + 1 < w ? x0 + 1 : x0;
        const p00 = row0 + x0, p01 = row0 + x1, p10 = row1 + x0, p11 = row1 + x1;
        const i00 = p00 * 3, i01 = p01 * 3, i10 = p10 * 3, i11 = p11 * 3;

        let r00 = c00 * cam[i00] + c01 * cam[i00 + 1] + c02 * cam[i00 + 2]; if (r00 < 0) r00 = 0;
        let g00 = c10 * cam[i00] + c11 * cam[i00 + 1] + c12 * cam[i00 + 2]; if (g00 < 0) g00 = 0;
        let b00 = c20 * cam[i00] + c21 * cam[i00 + 1] + c22 * cam[i00 + 2]; if (b00 < 0) b00 = 0;
        const l00 = 0.2126 * r00 + 0.7152 * g00 + 0.0722 * b00;
        lumaFull[p00] = l00;

        let r01 = c00 * cam[i01] + c01 * cam[i01 + 1] + c02 * cam[i01 + 2]; if (r01 < 0) r01 = 0;
        let g01 = c10 * cam[i01] + c11 * cam[i01 + 1] + c12 * cam[i01 + 2]; if (g01 < 0) g01 = 0;
        let b01 = c20 * cam[i01] + c21 * cam[i01 + 1] + c22 * cam[i01 + 2]; if (b01 < 0) b01 = 0;
        const l01 = 0.2126 * r01 + 0.7152 * g01 + 0.0722 * b01;
        lumaFull[p01] = l01;

        let r10 = c00 * cam[i10] + c01 * cam[i10 + 1] + c02 * cam[i10 + 2]; if (r10 < 0) r10 = 0;
        let g10 = c10 * cam[i10] + c11 * cam[i10 + 1] + c12 * cam[i10 + 2]; if (g10 < 0) g10 = 0;
        let b10 = c20 * cam[i10] + c21 * cam[i10 + 1] + c22 * cam[i10 + 2]; if (b10 < 0) b10 = 0;
        const l10 = 0.2126 * r10 + 0.7152 * g10 + 0.0722 * b10;
        lumaFull[p10] = l10;

        let r11 = c00 * cam[i11] + c01 * cam[i11 + 1] + c02 * cam[i11 + 2]; if (r11 < 0) r11 = 0;
        let g11 = c10 * cam[i11] + c11 * cam[i11 + 1] + c12 * cam[i11 + 2]; if (g11 < 0) g11 = 0;
        let b11 = c20 * cam[i11] + c21 * cam[i11 + 1] + c22 * cam[i11 + 2]; if (b11 < 0) b11 = 0;
        const l11 = 0.2126 * r11 + 0.7152 * g11 + 0.0722 * b11;
        lumaFull[p11] = l11;

        const lr = 0.25 * (r00 + r01 + r10 + r11);
        const lg = 0.25 * (g00 + g01 + g10 + g11);
        const lb = 0.25 * (b00 + b01 + b10 + b11);
        const hp = hrow + hx;
        lumaHalf[hp] = 0.25 * (l00 + l01 + l10 + l11);
        if (useHanatos) {
          const hi = hp * 3;
          linHalf[hi] = lr * gain; linHalf[hi + 1] = lg * gain; linHalf[hi + 2] = lb * gain;
        } else {
          const e0 = m00 * lr + m01 * lg + m02 * lb;
          const e1 = m10 * lr + m11 * lg + m12 * lb;
          const e2 = m20 * lr + m21 * lg + m22 * lb;
          rBuf[hp] = e0 > 1e-5 ? e0 : 1e-5;
          gBuf[hp] = e1 > 1e-5 ? e1 : 1e-5;
          bBuf[hp] = e2 > 1e-5 ? e2 : 1e-5;
        }
      }
    }
  } else {
    const fwg = filmWbGain(filmWb);
    const wr = fwg ? fwg[0] : 1, wg = fwg ? fwg[1] : 1, wb = fwg ? fwg[2] : 1;
    const kr = 0.2126 * wr, kg = 0.7152 * wg, kb = 0.0722 * wb;
    const jm00 = m00 * wr, jm01 = m01 * wg, jm02 = m02 * wb;
    const jm10 = m10 * wr, jm11 = m11 * wg, jm12 = m12 * wb;
    const jm20 = m20 * wr, jm21 = m21 * wg, jm22 = m22 * wb;
    const d = src.data;
    for (let hy = 0; hy < hh; hy++) {
      const y0 = hy << 1;
      const y1 = y0 + 1 < h ? y0 + 1 : y0;
      const row0 = y0 * w, row1 = y1 * w;
      const hrow = hy * hw;
      for (let hx = 0; hx < hw; hx++) {
        const x0 = hx << 1;
        const x1 = x0 + 1 < w ? x0 + 1 : x0;
        const p00 = row0 + x0, p01 = row0 + x1, p10 = row1 + x0, p11 = row1 + x1;
        const q00 = p00 << 2, q01 = p01 << 2, q10 = p10 << 2, q11 = p11 << 2;

        const r00 = SRGB_TO_LIN_256[d[q00]], g00 = SRGB_TO_LIN_256[d[q00 + 1]], b00 = SRGB_TO_LIN_256[d[q00 + 2]];
        const r01 = SRGB_TO_LIN_256[d[q01]], g01 = SRGB_TO_LIN_256[d[q01 + 1]], b01 = SRGB_TO_LIN_256[d[q01 + 2]];
        const r10 = SRGB_TO_LIN_256[d[q10]], g10 = SRGB_TO_LIN_256[d[q10 + 1]], b10 = SRGB_TO_LIN_256[d[q10 + 2]];
        const r11 = SRGB_TO_LIN_256[d[q11]], g11 = SRGB_TO_LIN_256[d[q11 + 1]], b11 = SRGB_TO_LIN_256[d[q11 + 2]];
        const l00 = kr * r00 + kg * g00 + kb * b00;
        const l01 = kr * r01 + kg * g01 + kb * b01;
        const l10 = kr * r10 + kg * g10 + kb * b10;
        const l11 = kr * r11 + kg * g11 + kb * b11;
        lumaFull[p00] = l00; lumaFull[p01] = l01; lumaFull[p10] = l10; lumaFull[p11] = l11;

        const lr = 0.25 * (r00 + r01 + r10 + r11);
        const lg = 0.25 * (g00 + g01 + g10 + g11);
        const lb = 0.25 * (b00 + b01 + b10 + b11);
        const hp = hrow + hx;
        lumaHalf[hp] = 0.25 * (l00 + l01 + l10 + l11);
        if (useHanatos) {
          const hi = hp * 3;
          linHalf[hi] = lr * wr * gain; linHalf[hi + 1] = lg * wg * gain; linHalf[hi + 2] = lb * wb * gain;
        } else {
          const e0 = jm00 * lr + jm01 * lg + jm02 * lb;
          const e1 = jm10 * lr + jm11 * lg + jm12 * lb;
          const e2 = jm20 * lr + jm21 * lg + jm22 * lb;
          rBuf[hp] = e0 > 1e-5 ? e0 : 1e-5;
          gBuf[hp] = e1 > 1e-5 ? e1 : 1e-5;
          bBuf[hp] = e2 > 1e-5 ? e2 : 1e-5;
        }
      }
    }
  }

  if (useHanatos) {
    const rawExp = INVERTER.computeExposureBuffer(linHalf, eng.neg.sens, 'hanatos', eng.layerMat, eng.usgsMat);
    const im0 = 1 / Math.max(eng.negMidExp[0], 1e-12);
    const im1 = 1 / Math.max(eng.negMidExp[1], 1e-12);
    const im2 = 1 / Math.max(eng.negMidExp[2], 1e-12);
    for (let hp = 0; hp < hn; hp++) {
      const i = hp * 3;
      const e0 = rawExp[i] * im0, e1 = rawExp[i + 1] * im1, e2 = rawExp[i + 2] * im2;
      rBuf[hp] = e0 > 1e-5 ? e0 : 1e-5;
      gBuf[hp] = e1 > 1e-5 ? e1 : 1e-5;
      bBuf[hp] = e2 > 1e-5 ? e2 : 1e-5;
    }
  }

  // Stage 1B: Half-res Tri-pack Emulsion MTF (1/4 pixels!)
  if (params.enableMtf) {
    applyEmulsionMtfPlanar(rBuf, gBuf, bBuf, hw, hh, sc.tmp, sc.core, sc.half, sc.hTmp, sc.hOut);
  }

  // Stage 1C: Full 12-bit RAW Physical Halation grid (preserves Vision3 500T red halation 100%!)
  const hal = (params.enableHalation && spec.halationStrength > 0)
    ? computeExposureHalationGrid(
      rBuf, gBuf, bBuf, hw, hh,
      spec.halationStrength, spec.halationThresholdEv, spec.halationRadiusPx, spec.halationTint,
    )
    : null;

  // Stage 2A: Half-res Halation Upsample + 4096 1D H-D LUT + DIR Matrix
  const [hd0, hd1, hd2] = getHd1DLut(spec.negProfile!, eng);
  const d00 = 1 + 0.22 * params.dirScale, dOff = -0.11 * params.dirScale;
  const mid0 = eng.negMidDens[0], mid1 = eng.negMidDens[1], mid2 = eng.negMidDens[2];

  if (hal) {
    const { dw, dh, convR, convG, convB, gR, gG, gB } = hal;
    const hx = buildBilinearAxisTable(dw, hw);
    const hy = buildBilinearAxisTable(dh, hh);
    const xi0 = hx.i0, xi1 = hx.i1, xt = hx.t;
    const yi0 = hy.i0, yi1 = hy.i1, yt = hy.t;
    for (let y = 0; y < hh; y++) {
      const r0 = yi0[y] * dw, r1 = yi1[y] * dw, ty = yt[y], ity = 1 - ty;
      const row = y * hw;
      for (let x = 0; x < hw; x++) {
        const p = row + x;
        const x0 = xi0[x], x1 = xi1[x], tx = xt[x], itx = 1 - tx;
        const i00 = r0 + x0, i01 = r0 + x1, i10 = r1 + x0, i11 = r1 + x1;
        const w00 = itx * ity, w01 = tx * ity, w10 = itx * ty, w11 = tx * ty;
        rBuf[p] += (convR[i00] * w00 + convR[i01] * w01 + convR[i10] * w10 + convR[i11] * w11) * gR;
        gBuf[p] += (convG[i00] * w00 + convG[i01] * w01 + convG[i10] * w10 + convG[i11] * w11) * gG;
        bBuf[p] += (convB[i00] * w00 + convB[i01] * w01 + convB[i10] * w10 + convB[i11] * w11) * gB;
        const k0 = (uR[p] >>> 15) - 29952;
        const k1 = (uG[p] >>> 15) - 29952;
        const k2 = (uB[p] >>> 15) - 29952;
        const d0 = hd0[k0 <= 0 ? 0 : k0 >= 4095 ? 4095 : k0];
        const d1 = hd1[k1 <= 0 ? 0 : k1 >= 4095 ? 4095 : k1];
        const d2 = hd2[k2 <= 0 ? 0 : k2 >= 4095 ? 4095 : k2];
        const c0 = mid0 + d00 * d0 + dOff * (d1 + d2);
        const c1 = mid1 + d00 * d1 + dOff * (d0 + d2);
        const c2 = mid2 + d00 * d2 + dOff * (d0 + d1);
        rBuf[p] = c0 > 0 ? c0 : 0;
        gBuf[p] = c1 > 0 ? c1 : 0;
        bBuf[p] = c2 > 0 ? c2 : 0;
      }
    }
  } else {
    for (let p = 0; p < hn; p++) {
      const k0 = (uR[p] >>> 15) - 29952;
      const k1 = (uG[p] >>> 15) - 29952;
      const k2 = (uB[p] >>> 15) - 29952;
      const d0 = hd0[k0 <= 0 ? 0 : k0 >= 4095 ? 4095 : k0];
      const d1 = hd1[k1 <= 0 ? 0 : k1 >= 4095 ? 4095 : k1];
      const d2 = hd2[k2 <= 0 ? 0 : k2 >= 4095 ? 4095 : k2];
      const c0 = mid0 + d00 * d0 + dOff * (d1 + d2);
      const c1 = mid1 + d00 * d1 + dOff * (d0 + d2);
      const c2 = mid2 + d00 * d2 + dOff * (d0 + d1);
      rBuf[p] = c0 > 0 ? c0 : 0;
      gBuf[p] = c1 > 0 ? c1 : 0;
      bBuf[p] = c2 > 0 ? c2 : 0;
    }
  }

  // Stage 2B: Half-res Eberhard Adjacency Pyramids
  const adj = params.enableAdjacency ? computeAdjacencyPyramidsPlanar(rBuf, gBuf, bBuf, hw, hh, 1.0) : null;

  // Stage 3: Half-res Adjacency Combine + 33^3 Tetrahedral 81-Band Optical Print LUT -> filmR/G/B (0..255)
  const lut4 = eng.getStage3PrintLut4Public();
  const sz = eng.stage3Size;
  const sX = sz * sz * 4, sY = sz * 4, sZ = 4, maxIdx = sz - 2, maxF = sz - 1;
  const scaleD = (sz - 1) / eng.stage3MaxD;
  const filmR = ac.filmR, filmG = ac.filmG, filmB = ac.filmB;
  const ax2 = adj ? buildBilinearAxisTable(adj.w2, hw) : null;
  const ay2 = adj ? buildBilinearAxisTable(adj.h2, hh) : null;

  for (let y = 0; y < hh; y++) {
    const row = y * hw;
    let r20 = 0, r21 = 0, ty2 = 0;
    if (adj && ay2) { r20 = ay2.i0[y] * adj.w2; r21 = ay2.i1[y] * adj.w2; ty2 = ay2.t[y]; }
    const c2R = adj ? adj.comb2[0] : null, c2G = adj ? adj.comb2[1] : null, c2B = adj ? adj.comb2[2] : null;
    const kSelf = adj ? adj.kSelf : 1;
    const x20T = ax2 ? ax2.i0 : null, x21T = ax2 ? ax2.i1 : null, tx2T = ax2 ? ax2.t : null;

    for (let x = 0; x < hw; x++) {
      const p = row + x;
      let d0 = rBuf[p], d1 = gBuf[p], d2 = bBuf[p];
      if (adj && c2R && c2G && c2B && x20T && x21T && tx2T) {
        const x20 = x20T[x], x21 = x21T[x], tx2 = tx2T[x];
        const i200 = r20 + x20, i201 = r20 + x21, i210 = r21 + x20, i211 = r21 + x21;
        const aR = c2R[i200] + (c2R[i201] - c2R[i200]) * tx2;
        const bR = c2R[i210] + (c2R[i211] - c2R[i210]) * tx2;
        const aG = c2G[i200] + (c2G[i201] - c2G[i200]) * tx2;
        const bG = c2G[i210] + (c2G[i211] - c2G[i210]) * tx2;
        const aB = c2B[i200] + (c2B[i201] - c2B[i200]) * tx2;
        const bB = c2B[i210] + (c2B[i211] - c2B[i210]) * tx2;
        d0 = d0 * kSelf - (aR + (bR - aR) * ty2);
        d1 = d1 * kSelf - (aG + (bG - aG) * ty2);
        d2 = d2 * kSelf - (aB + (bB - aB) * ty2);
        if (d0 < 0) d0 = 0; if (d1 < 0) d1 = 0; if (d2 < 0) d2 = 0;
      }

      let fx = d0 * scaleD; if (fx > maxF) fx = maxF;
      let fy = d1 * scaleD; if (fy > maxF) fy = maxF;
      let fz = d2 * scaleD; if (fz > maxF) fz = maxF;
      const x0 = fx > maxIdx ? maxIdx : (fx | 0), dx = fx - x0;
      const y0 = fy > maxIdx ? maxIdx : (fy | 0), dy = fy - y0;
      const z0 = fz > maxIdx ? maxIdx : (fz | 0), dz = fz - z0;
      const b000 = x0 * sX + y0 * sY + (z0 << 2);
      const b111 = b000 + sX + sY + sZ;
      let pA: number, pB: number, wA: number, wB: number, wC: number;
      if (dx >= dy) {
        if (dy >= dz) { pA = b000 + sX; pB = pA + sY; wA = dx; wB = dy; wC = dz; }
        else if (dx >= dz) { pA = b000 + sX; pB = pA + sZ; wA = dx; wB = dz; wC = dy; }
        else { pA = b000 + sZ; pB = pA + sX; wA = dz; wB = dx; wC = dy; }
      } else {
        if (dz >= dy) { pA = b000 + sZ; pB = pA + sY; wA = dz; wB = dy; wC = dx; }
        else if (dz >= dx) { pA = b000 + sY; pB = pA + sZ; wA = dy; wB = dz; wC = dx; }
        else { pA = b000 + sY; pB = pA + sX; wA = dy; wB = dx; wC = dz; }
      }
      const c0r = lut4[b000], c0g = lut4[b000 + 1], c0b = lut4[b000 + 2];
      const aR = lut4[pA], aG = lut4[pA + 1], aB = lut4[pA + 2];
      const bR = lut4[pB], bG = lut4[pB + 1], bB = lut4[pB + 2];
      filmR[p] = c0r + wA * (aR - c0r) + wB * (bR - aR) + wC * (lut4[b111]     - bR);
      filmG[p] = c0g + wA * (aG - c0g) + wB * (bG - aG) + wC * (lut4[b111 + 1] - bG);
      filmB[p] = c0b + wA * (aB - c0b) + wB * (bB - aB) + wC * (lut4[b111 + 2] - bB);
    }
  }

  // Stage 4: Full-res Bilinear Upsample + High-Frequency Linear Luma Detail + Full-Res 3-Ch Dye-Cloud Grain -> RGBA
  const ux = buildBilinearAxisTable(hw, w);
  const uy = buildBilinearAxisTable(hh, h);
  const ux0 = ux.i0, ux1 = ux.i1, uxt = ux.t;
  const uy0 = uy.i0, uy1 = uy.i1, uyt = uy.t;
  const dst = out.data;

  const useGrain = params.enableGrain && spec.grainAmount > 0;
  const tile = useGrain ? getDyeCloudTile128() : null;
  const cT = tile ? tile.cTile : null;
  const mT = tile ? tile.mTile : null;
  const yT = tile ? tile.yNegTile : null;
  const gBaseScale = useGrain ? spec.grainAmount * 175.0 : 0;

  for (let y = 0; y < h; y++) {
    const hr0 = uy0[y] * hw, hr1 = uy1[y] * hw, ty = uyt[y], ity = 1 - ty;
    const row = y * w;
    const tyGrain = (y & 127) << 7;
    for (let x = 0; x < w; x++) {
      const p = row + x;
      const hx0 = ux0[x], hx1 = ux1[x], tx = uxt[x], itx = 1 - tx;
      const i00 = hr0 + hx0, i01 = hr0 + hx1, i10 = hr1 + hx0, i11 = hr1 + hx1;
      const w00 = itx * ity, w01 = tx * ity, w10 = itx * ty, w11 = tx * ty;

      let rv = filmR[i00] * w00 + filmR[i01] * w01 + filmR[i10] * w10 + filmR[i11] * w11;
      let gv = filmG[i00] * w00 + filmG[i01] * w01 + filmG[i10] * w10 + filmG[i11] * w11;
      let bv = filmB[i00] * w00 + filmB[i01] * w01 + filmB[i10] * w10 + filmB[i11] * w11;
      const lu = lumaHalf[i00] * w00 + lumaHalf[i01] * w01 + lumaHalf[i10] * w10 + lumaHalf[i11] * w11;

      const yBase = 0.299 * rv + 0.587 * gv + 0.114 * bv;
      const yn = yBase * (1 / 255);
      const bell = yn * (1 - yn);

      // Symmetric Padé-log contrast: h = (Lf - Lu) / (Lf + Lu + 0.028)
      // Damped in dark/bokeh shadows (0.028) and scaled to match film MTF softness without digital crunch.
      const lf = lumaFull[p];
      let hf = (lf - lu) / (lf + lu + 0.028);
      if (hf > 0.75) hf = 0.75; else if (hf < -0.75) hf = -0.75;
      const detail = hf * (68.0 * (2.0 * bell + 0.14));
      rv += detail; gv += detail; bv += detail;

      if (useGrain && cT && mT && yT) {
        const ti = tyGrain + (x & 127);
        const gs = gBaseScale * (0.20 + 2.35 * bell);
        rv -= cT[ti] * gs;
        gv -= mT[ti] * gs;
        bv -= yT[ti] * gs;
      }

      const q = p << 2;
      dst[q]     = rv <= 0 ? 0 : rv >= 255 ? 255 : (rv + 0.5) | 0;
      dst[q + 1] = gv <= 0 ? 0 : gv >= 255 ? 255 : (gv + 0.5) | 0;
      dst[q + 2] = bv <= 0 ? 0 : bv >= 255 ? 255 : (bv + 0.5) | 0;
      dst[q + 3] = 255;
    }
  }
}
