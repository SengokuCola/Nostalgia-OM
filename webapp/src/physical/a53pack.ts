/**
 * OM-3 Cortex-A53 Multi-Roll Physical Film Pack Baker (`OM3MOD/P{00..19}.PHF`, 10,240 B).
 *
 * 100% lossless float32 81-band LookLab stock representation staged into Pool-3 (+0x02bb0000)
 * by MN10300 firmware before launching native 64-bit `a53raw64` on Cortex-A53.
 * Supports ALL 22 LookLab stocks: Color Negative, Reversal Slide (has_paper=0), Cinema, and Instant!
 *
 * Binary layout (little-endian, exact 10,240 B = 0x2800, matches `struct a53_stock_pack` in a53raw64.c):
 *   +0..3      u32   magic = 0x46485041 ("APHF")
 *   +4..7      u32   version = 1
 *   +8..11     u32   crc32(bytes[12..10239])
 *   +12        u8    category (0=color_neg, 1=slide, 2=cinema, 3=instant)
 *   +13        u8    kind (0=datasheet, 1=instant)
 *   +14        u8    has_paper (0=slide/instant, 1=negative+paper)
 *   +15        u8    flags (bit0=autoExp, bit1=mtf, bit2=halation, bit3=adjacency, bit4=grain, bit5=algC_fast)
 *   +16..31    char[16] stock_name (zero-padded ASCII)
 *   +32..35    f32   exposure_gain (2^exposureEv)
 *   +36..39    f32   dir_scale
 *   +40..43    f32   grain_amt
 *   +44..47    f32   hal_str
 *   +48..51    f32   hal_thev
 *   +52..55    f32   hal_rad
 *   +56..67    f32[3] hal_tint
 *   +68..79    f32[3] neg_mid_dens
 *   +80..115   f32[9] layer_mat (pre-normalized M / negMidExp for selected inversion)
 *   +116..119  f32   stage3_max_d (3.2 for negative/instant, 4.2 for slide)
 *   +120..127  u32[2] reserved (0)
 *   +128..643  f32[129] neg_lx
 *   +644..2191 f32[387] neg_dc (129 x 3)
 *   +2192..2707 f32[129] pap_lx
 *   +2708..4255 f32[387] pap_dc (129 x 3)
 *   +4256..4579 f32[81]  neg_bd
 *   +4580..5551 f32[243] neg_cd (81 x 3)
 *   +5552..6523 f32[243] lamp_pap_sens (81 x 3 = LAMP * pap.sens / paperMidExp)
 *   +6524..6847 f32[81]  pap_bd
 *   +6848..7819 f32[243] pap_cd (81 x 3)
 *   +7820..8791 f32[243] spec_to_lin (81 x 3 = D50 * CMF_D50 -> Bradford -> sRGB / srgbWhite)
 *   +8792..10239 u8[1448] zero pad
 */
import { crc32 } from '../format';
import { CMF_D50, D50, LAMP, getDatasheetEngine, interpHd } from './engine';
import { BRADFORD_D50_TO_D65, XYZ_TO_SRGB } from './spectral';
import { getStockSpec, type PhysicalCategory, type PhysicalParams } from './types';

export const A53_PACK_MAGIC = 0x46485041; // "APHF"
export const A53_PACK_VERSION = 1;
export const A53_PACK_LEN = 10240; // 0x2800 B (fits 22x inside Pool-3 free gap!)

const HD_N = 129;
const WL_N = 81;

const CAT_CODE: Record<PhysicalCategory, number> = {
  color_neg: 0,
  slide: 1,
  cinema: 2,
  instant: 3,
};

const packCache = new Map<string, Uint8Array>();

function packKey(p: PhysicalParams): string {
  return `${p.stockId}|${p.computeMode}|${p.inversion}|${p.exposureEv.toFixed(2)}|${p.dirScale.toFixed(2)}|` +
    `${p.autoExposure ? 1 : 0}${p.enableMtf ? 1 : 0}${p.enableHalation ? 1 : 0}${p.enableAdjacency ? 1 : 0}${p.enableGrain ? 1 : 0}`;
}

function writeF32(dv: DataView, byteOff: number, arr: ArrayLike<number>, count: number): void {
  for (let i = 0; i < count; i++) {
    dv.setFloat32(byteOff + i * 4, arr[i] ?? 0, true);
  }
}

/** Bake a 10,240 B lossless 81-band Cortex-A53 physical film pack (`OM3MOD/P{jj}.PHF`). */
export function bakeA53StockPack(params: PhysicalParams): Uint8Array {
  const key = packKey(params);
  const hit = packCache.get(key);
  if (hit) return hit;

  const spec = getStockSpec(params.stockId);
  const buf = new Uint8Array(A53_PACK_LEN);
  const dv = new DataView(buf.buffer);

  const isInstant = spec.kind === 'instant' || !spec.negProfile;
  const algFast = params.computeMode === 'om3_h10_fast' ? 1 : 0;
  const flags =
    (params.autoExposure ? 0x01 : 0) |
    (params.enableMtf ? 0x02 : 0) |
    (params.enableHalation ? 0x04 : 0) |
    (params.enableAdjacency ? 0x08 : 0) |
    (params.enableGrain ? 0x10 : 0) |
    (algFast ? 0x20 : 0);

  dv.setUint32(0, A53_PACK_MAGIC, true);
  dv.setUint32(4, A53_PACK_VERSION, true);
  // crc32 written at offset +8 at the end
  buf[12] = CAT_CODE[spec.category] ?? 0;
  buf[13] = isInstant ? 1 : 0;
  buf[15] = flags;

  const shortName = spec.id.slice(0, 15);
  for (let i = 0; i < shortName.length; i++) buf[16 + i] = shortName.charCodeAt(i) & 0x7f;

  dv.setFloat32(32, Math.pow(2, params.exposureEv), true);
  dv.setFloat32(36, params.dirScale, true);
  dv.setFloat32(40, spec.grainAmount, true);
  dv.setFloat32(44, spec.halationStrength, true);
  dv.setFloat32(48, spec.halationThresholdEv, true);
  dv.setFloat32(52, spec.halationRadiusPx, true);
  dv.setFloat32(56, spec.halationTint[0], true);
  dv.setFloat32(60, spec.halationTint[1], true);
  dv.setFloat32(64, spec.halationTint[2], true);

  if (isInstant) {
    buf[14] = 0; // has_paper = 0 (uses built-in Instax receiver chemistry in A53)
    const negHd = (le: number, gam: number) => {
      const z = Math.max(-20, Math.min(20, -gam * 2.302585 * (le + 0.82)));
      return 0.07 + 2.28 / Math.pow(1 + Math.exp(z), 0.90);
    };
    const dMid = negHd(-0.7447275, 0.525);
    dv.setFloat32(68, dMid, true);
    dv.setFloat32(72, dMid, true);
    dv.setFloat32(76, dMid, true);
    // Broad-band Instax exposure matrix (relExp = M * linSrgb * gain / 0.18 -> e = relExp*0.18)
    // Wait: in A53, relExp is fed into log10(relExp), and Instax negHd expects log10(e) where e = M_inst * linSrgb * gain!
    const instMat = [
      0.88, 0.10, 0.02,
      0.06, 0.86, 0.08,
      0.02, 0.08, 0.90,
    ];
    writeF32(dv, 80, instMat, 9);
    dv.setFloat32(116, 3.2, true); // stage3_max_d

    const negLx = new Float32Array(HD_N);
    const negDc = new Float32Array(HD_N * 3);
    for (let i = 0; i < HD_N; i++) {
      const le = -3.0 + (7.0 * i) / (HD_N - 1);
      negLx[i] = le;
      negDc[i * 3 + 0] = negHd(le, 0.52);
      negDc[i * 3 + 1] = negHd(le, 0.53);
      negDc[i * 3 + 2] = negHd(le, 0.52);
    }
    writeF32(dv, 128, negLx, HD_N);
    writeF32(dv, 644, negDc, HD_N * 3);
  } else {
    const eng = getDatasheetEngine(spec.negProfile!, spec.paperProfile ?? null);
    const hasPaper = eng.paper !== null;
    buf[14] = hasPaper ? 1 : 0;

    dv.setFloat32(68, eng.negMidDens[0], true);
    dv.setFloat32(72, eng.negMidDens[1], true);
    dv.setFloat32(76, eng.negMidDens[2], true);

    // Normalized layer exposure matrix: relExp = layerMatNorm * linSrgb * gain
    const activeMat = params.inversion === 'usgs' ? eng.usgsMat : eng.layerMat;
    const layerMatNorm = new Float32Array(9);
    for (let r = 0; r < 3; r++) {
      const invMid = 1 / Math.max(eng.negMidExp[r], 1e-12);
      for (let c = 0; c < 3; c++) layerMatNorm[r * 3 + c] = activeMat[r * 3 + c] * invMid;
    }
    writeF32(dv, 80, layerMatNorm, 9);
    dv.setFloat32(116, eng.stage3MaxD, true);

    // Resample negative H-D curve cleanly to fixed 129 points
    const nLx0 = eng.neg.logExp[0];
    const nLx1 = eng.neg.logExp[eng.neg.logExp.length - 1];
    const negLx = new Float32Array(HD_N);
    const negDc = new Float32Array(HD_N * 3);
    for (let i = 0; i < HD_N; i++) {
      const le = eng.neg.logExp.length === HD_N
        ? eng.neg.logExp[i]
        : nLx0 + ((nLx1 - nLx0) * i) / (HD_N - 1);
      negLx[i] = le;
      negDc[i * 3 + 0] = interpHd(eng.neg, le, 0);
      negDc[i * 3 + 1] = interpHd(eng.neg, le, 1);
      negDc[i * 3 + 2] = interpHd(eng.neg, le, 2);
    }
    writeF32(dv, 128, negLx, HD_N);
    writeF32(dv, 644, negDc, HD_N * 3);

    // 81-band negative base + dye densities
    writeF32(dv, 4256, eng.neg.baseDens, WL_N);
    writeF32(dv, 4580, eng.neg.chanDens, WL_N * 3);

    // Optional paper tables (when hasPaper == true)
    if (hasPaper && eng.paper) {
      const pLx0 = eng.paper.logExp[0];
      const pLx1 = eng.paper.logExp[eng.paper.logExp.length - 1];
      const papLx = new Float32Array(HD_N);
      const papDc = new Float32Array(HD_N * 3);
      for (let i = 0; i < HD_N; i++) {
        const le = eng.paper.logExp.length === HD_N
          ? eng.paper.logExp[i]
          : pLx0 + ((pLx1 - pLx0) * i) / (HD_N - 1);
        papLx[i] = le;
        papDc[i * 3 + 0] = interpHd(eng.paper, le, 0);
        papDc[i * 3 + 1] = interpHd(eng.paper, le, 1);
        papDc[i * 3 + 2] = interpHd(eng.paper, le, 2);
      }
      writeF32(dv, 2192, papLx, HD_N);
      writeF32(dv, 2708, papDc, HD_N * 3);

      const lampPapSens = new Float32Array(WL_N * 3);
      for (let i = 0; i < WL_N; i++) {
        for (let c = 0; c < 3; c++) {
          lampPapSens[i * 3 + c] = (LAMP[i] * eng.paper.sens[i * 3 + c]) / Math.max(eng.paperMidExp[c], 1e-12);
        }
      }
      writeF32(dv, 5552, lampPapSens, WL_N * 3);
      writeF32(dv, 6524, eng.paper.baseDens, WL_N);
      writeF32(dv, 6848, eng.paper.chanDens, WL_N * 3);
    }

    // Combined 81x3 spectral-to-linear-sRGB observer matrix (matches LookLab D50 -> Bradford D65 -> sRGB / srgbWhite)
    const M: number[][] = [[0, 0, 0], [0, 0, 0], [0, 0, 0]];
    for (let r = 0; r < 3; r++) {
      for (let c = 0; c < 3; c++) {
        M[r][c] = (
          XYZ_TO_SRGB[r][0] * BRADFORD_D50_TO_D65[0][c] +
          XYZ_TO_SRGB[r][1] * BRADFORD_D50_TO_D65[1][c] +
          XYZ_TO_SRGB[r][2] * BRADFORD_D50_TO_D65[2][c]
        ) / eng.srgbWhite[r];
      }
    }
    const specToLin = new Float32Array(WL_N * 3);
    for (let i = 0; i < WL_N; i++) {
      const cx = CMF_D50[i * 3 + 0];
      const cy = CMF_D50[i * 3 + 1];
      const cz = CMF_D50[i * 3 + 2];
      const w50 = D50[i];
      specToLin[i * 3 + 0] = (M[0][0] * cx + M[0][1] * cy + M[0][2] * cz) * w50;
      specToLin[i * 3 + 1] = (M[1][0] * cx + M[1][1] * cy + M[1][2] * cz) * w50;
      specToLin[i * 3 + 2] = (M[2][0] * cx + M[2][1] * cy + M[2][2] * cz) * w50;
    }
    writeF32(dv, 7820, specToLin, WL_N * 3);
  }

  dv.setUint32(8, crc32(buf.subarray(12)), true);

  if (packCache.size > 32) packCache.clear();
  packCache.set(key, buf);
  return buf;
}
