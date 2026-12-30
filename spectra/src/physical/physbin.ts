/**
 * OM3MOD/PHYS.BIN v1 (1,312 bytes) + Per-slot OM-3 Hardware-ISP bundle packer (P{00..19}.Y33, 20,416 B, "OM4H").
 *
 * Follows the exact OM3MOD/CURVES.BIN CRC-32 slot-binding convention:
 *   Header (32 B):
 *     +0..3   'OM3F' (0x46334D4F)
 *     +4..5   u16 version = 1
 *     +6..7   u16 total_len = 1312
 *     +8..11  u32 crc32(bytes[12..])
 *     +12..13 u16 slot_count = 20
 *     +14..15 u16 flags (bit0: has_full, bit1: has_real, bit2: has_instant, bit3: has_fast)
 *     +16..31 zero
 *   20 x 64-byte slot records at +32 + 64 * j (j = 0..19, FILM 1..20):
 *     +0..3   u32 looks_crc32 (CRC-32 of LOOKS.BIN[32 + 64*j .. 96 + 64*j])
 *     +4      u8  active (0 = standard OM-3 look, 1 = physical film roll)
 *     +5      u8  stock_index (index into PHYS_STOCK_IDS)
 *     +6      u8  compute_mode (0 = real, 1 = full, 2 = instant, 3 = fast)
 *     +7      u8  inversion (0 = layer_sep, 1 = hanatos, 2 = usgs)
 *     +8      u8  flags_bitmask:
 *                   bit0 autoExposure, bit1 enableMtf, bit2 enableHalation,
 *                   bit3 enableAdjacency, bit4 enableGrain, bit5 instantSemantic
 *     +9      i8  exposure_ev_x10 (-20..+20)
 *     +10     u8  dir_scale_x10 (0..30)
 *     +11     u8  iso_code (iso / 100, e.g. 1, 2, 4, 5, 8)
 *     +12..13 u16 grain_x1000
 *     +14..15 u16 halation_strength_x1000
 *     +16..17 i16 halation_thresh_ev_x100
 *     +18..19 u16 halation_radius_x10
 *     +20..25 u16 halation_tint_rgb_x1000[3]
 *     +26..31 u16 neg_mid_dens_x1000[3]
 *     +32..39 reserved (zero; legacy PxxA/B.LUT CRC slots)
 *     +40..43 u32 y33_crc32 (CRC-32 of OM3MOD/P{jj}.Y33)
 *     +44..45 optional Spectra print medium (0x50, paper code), zero for stock default
 *     +46..63 reserved (zero)
 */
import { crc32 } from '../format';
import type { Bank } from '../om3';
import { blankLook, type Look } from '../pack';
import { A53_PACK_LEN, bakeA53StockPack } from './a53pack';
import { getStockMidDens } from './engine';
import { HW_ISP_BUNDLE_LEN, bakeHardwareIspBundle } from './hw_isp';
import { applyStockLabel, stockFilmWb } from '../om3films';
import {
  PHYSICAL_STOCKS,
  PHYSICAL_PAPERS,
  defaultPhysicalParams,
  getStockSpec,
  isPhysicalActive,
  type ComputeMode,
  type InversionMethod,
  type PhysicalParams,
} from './types';

export const PHYS_MAGIC = 'OM3F';
export const PHYS_COUNT = 20;
export const PHYS_REC_LEN = 64;
export const PHYS_LEN = 32 + PHYS_COUNT * PHYS_REC_LEN; // 1,312 B
export const PHYS_Y33_LEN = HW_ISP_BUNDLE_LEN;          // 20,416 B (v0.2.1-h8 Hardware-ISP OM4H bundle)
export const PHYS_PHF_LEN = A53_PACK_LEN;               // 10,240 B (Cortex-A53 81-band multi-roll pack)

export const PHYS_STOCK_IDS = PHYSICAL_STOCKS.map((s) => s.id);
const INV_LIST: InversionMethod[] = ['layer_sep', 'hanatos', 'usgs'];

export const bankHasPhysical = (bank: Bank): boolean => bank.flat().some((l) => isPhysicalActive(l));

export interface CardFile {
  name: string;
  data: Uint8Array;
}

/** Build a first-class OM-3 Look object backed by a physical film stock (can be placed in any of the 20 slots). */
export function makePhysicalLook(stockId: string, overrides?: Partial<PhysicalParams>, customName?: string): Look {
  const spec = getStockSpec(stockId);
  const phys: PhysicalParams = { ...defaultPhysicalParams(spec.id), ...overrides };
  const look = blankLook('colour', customName ?? spec.om3Name);
  look.notes = `${spec.name} · ${spec.subtitle}`;
  look.physical = phys;
  const wb = stockFilmWb(phys.stockId);
  if (wb) look.film_wb = wb;
  // Populate sensible legacy OM-3 fallback metadata so older firmware still renders a pleasant base
  if (phys.enableGrain) look.film_grain = spec.iso >= 400 ? 2 : 1;
  if (phys.enableHalation && spec.halationStrength >= 0.5) look.halation = 4;
  else if (phys.enableHalation) look.halation = 1;
  look.origin = `physical:${spec.id}`;
  applyStockLabel(look);
  return look;
}

/** Keep capture WB when removing the fallback ISP grade. The fallback's
 * creative A/B and G/M tint is part of that grade, not a second correction. */
export function physicalCardProfile(look: Look): Look {
  const neutral = blankLook('colour', look.name);
  if (look.boxLabel) neutral.boxLabel = look.boxLabel;
  if (look.notes) neutral.notes = look.notes;
  if (look.film_wb) neutral.film_wb = { ...look.film_wb };
  return neutral;
}

/** Pack OM3MOD/PHYS.BIN + per-slot P{00..19}.Y33 (OM4H hardware-ISP bundles) for all physical rolls in `bank`. */
export function buildPhysicalCardFiles(looksBin: Uint8Array, bank: Bank, ep1 = false): CardFile[] {
  if (looksBin.length < 1632 || String.fromCharCode(...looksBin.subarray(0, 4)) !== 'OM3P') {
    throw new Error('PHYS.BIN needs a v1 LOOKS.BIN');
  }
  const out = new Uint8Array(PHYS_LEN);
  const dv = new DataView(out.buffer);
  out.set([0x4f, 0x4d, 0x33, 0x46]); // 'OM3F'
  dv.setUint16(4, 1, true);
  dv.setUint16(6, PHYS_LEN, true);
  dv.setUint16(12, PHYS_COUNT, true);

  const files: CardFile[] = [];
  const looks = bank.flat();
  let hdrFlags = 0;

  for (let j = 0; j < PHYS_COUNT; j++) {
    const e = 32 + PHYS_REC_LEN * j;
    const look = looks[j];
    const lookCrc = crc32(looksBin.subarray(32 + 64 * j, 96 + 64 * j));
    dv.setUint32(e, lookCrc, true);

    const p = isPhysicalActive(look) ? look!.physical : undefined;
    if (!p) continue;

    const spec = getStockSpec(p.stockId);
    const stockIdx = Math.max(0, PHYS_STOCK_IDS.indexOf(spec.id));
    const modeCode = spec.kind === 'instant'
      ? 2
      : p.computeMode === 'full'
        ? 1
        : p.computeMode === 'fast'
          ? 3
          : 0;
    const invCode = Math.max(0, INV_LIST.indexOf(p.inversion));
    if (modeCode === 1) hdrFlags |= 1;
    else if (modeCode === 0) hdrFlags |= 2;
    else if (modeCode === 2) hdrFlags |= 4;
    else hdrFlags |= 8;

    const negMidDens = getStockMidDens(spec.id);
    const y33 = bakeHardwareIspBundle(p, j);
    const phf = ep1 ? null : bakeA53StockPack(p);
    const jj = String(j).padStart(2, '0');
    files.push({ name: `P${jj}.Y33`, data: y33 });
    if (phf) files.push({ name: `P${jj}.PHF`, data: phf });

    const flags =
      (p.autoExposure ? 0x01 : 0) |
      (p.enableMtf ? 0x02 : 0) |
      (p.enableHalation ? 0x04 : 0) |
      (p.enableAdjacency ? 0x08 : 0) |
      (p.enableGrain ? 0x10 : 0) |
      (p.instantSemantic ? 0x20 : 0);

    out[e + 4] = 1; // active
    out[e + 5] = stockIdx;
    out[e + 6] = modeCode;
    out[e + 7] = invCode;
    out[e + 8] = flags;
    dv.setInt8(e + 9, Math.max(-20, Math.min(20, Math.round(p.exposureEv * 10))));
    out[e + 10] = Math.max(0, Math.min(30, Math.round(p.dirScale * 10)));
    out[e + 11] = Math.max(1, Math.min(255, Math.round(spec.iso / 100)));
    dv.setUint16(e + 12, Math.round(spec.grainAmount * 1000), true);
    dv.setUint16(e + 14, Math.round(spec.halationStrength * 1000), true);
    dv.setInt16(e + 16, Math.round(spec.halationThresholdEv * 100), true);
    dv.setUint16(e + 18, Math.round(spec.halationRadiusPx * 10), true);
    dv.setUint16(e + 20, Math.round(spec.halationTint[0] * 1000), true);
    dv.setUint16(e + 22, Math.round(spec.halationTint[1] * 1000), true);
    dv.setUint16(e + 24, Math.round(spec.halationTint[2] * 1000), true);
    dv.setUint16(e + 26, Math.round(negMidDens[0] * 1000), true);
    dv.setUint16(e + 28, Math.round(negMidDens[1] * 1000), true);
    dv.setUint16(e + 30, Math.round(negMidDens[2] * 1000), true);
    if (phf) dv.setUint32(e + 32, crc32(phf), true); // A53 multi-roll P{jj}.PHF CRC-32
    dv.setUint32(e + 40, crc32(y33), true);
    const paper = PHYSICAL_PAPERS.find(item => item.id === p.paperProfile);
    if (paper && spec.paperProfile && paper.id !== spec.paperProfile) {
      out[e + 44] = 0x50;
      out[e + 45] = paper.code;
    }
  }

  dv.setUint16(14, hdrFlags, true);
  dv.setUint32(8, crc32(out.subarray(12)), true);

  return [{ name: 'PHYS.BIN', data: out }, ...files];
}

/** Async variant of `buildPhysicalCardFiles` that yields to the UI between slots and reports baking progress. */
export async function buildPhysicalCardFilesAsync(
  looksBin: Uint8Array,
  bank: Bank,
  onProgress?: (done: number, total: number, name: string) => void,
  ep1 = false,
): Promise<CardFile[]> {
  if (looksBin.length < 1632 || String.fromCharCode(...looksBin.subarray(0, 4)) !== 'OM3P') {
    throw new Error('PHYS.BIN needs a v1 LOOKS.BIN');
  }
  const looks = bank.flat();
  const activeIndices: number[] = [];
  for (let j = 0; j < PHYS_COUNT; j++) {
    if (isPhysicalActive(looks[j])) activeIndices.push(j);
  }
  const total = activeIndices.length;
  for (let i = 0; i < total; i++) {
    const j = activeIndices[i];
    const look = looks[j]!;
    onProgress?.(i + 1, total, look.name || `FILM ${j + 1}`);
    await new Promise<void>((r) => setTimeout(r, 0));
    bakeHardwareIspBundle(look.physical!, j);
    if (!ep1) bakeA53StockPack(look.physical!);
  }
  return buildPhysicalCardFiles(looksBin, bank, ep1);
}

/** Parse and verify an OM3MOD/PHYS.BIN binary image back into per-slot PhysicalParams (or null for standard slots). */
export function readPhysBin(bytes: Uint8Array, looksBin?: Uint8Array): (PhysicalParams | null)[] {
  if (bytes.length !== PHYS_LEN || String.fromCharCode(...bytes.subarray(0, 4)) !== PHYS_MAGIC) {
    throw new Error('Invalid PHYS.BIN header or length');
  }
  const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  if (dv.getUint16(4, true) !== 1 || dv.getUint16(6, true) !== PHYS_LEN || dv.getUint16(12, true) !== PHYS_COUNT) {
    throw new Error('Unsupported PHYS.BIN version');
  }
  const expectedCrc = dv.getUint32(8, true);
  if (crc32(bytes.subarray(12)) !== expectedCrc) {
    throw new Error('PHYS.BIN CRC-32 mismatch');
  }

  const slots: (PhysicalParams | null)[] = [];
  for (let j = 0; j < PHYS_COUNT; j++) {
    const e = 32 + PHYS_REC_LEN * j;
    if (bytes[e + 4] !== 1) {
      slots.push(null);
      continue;
    }
    if (looksBin && looksBin.length >= 1632) {
      const lookCrc = crc32(looksBin.subarray(32 + 64 * j, 96 + 64 * j));
      if (dv.getUint32(e, true) !== lookCrc) {
        slots.push(null);
        continue;
      }
    }
    const stockId = PHYS_STOCK_IDS[bytes[e + 5]] ?? PHYS_STOCK_IDS[0];
    const modeCode = bytes[e + 6];
    const computeMode: ComputeMode = modeCode === 0 ? 'real' : modeCode === 3 ? 'fast' : 'full';
    const inversion: InversionMethod = INV_LIST[bytes[e + 7]] ?? 'layer_sep';
    const flags = bytes[e + 8];
    const paper = bytes[e + 44] === 0x50 && getStockSpec(stockId).paperProfile
      ? PHYSICAL_PAPERS.find(item => item.code === bytes[e + 45]) : undefined;
    slots.push({
      stockId,
      ...(paper ? { paperProfile: paper.id } : {}),
      computeMode,
      inversion,
      exposureEv: dv.getInt8(e + 9) / 10,
      dirScale: bytes[e + 10] / 10,
      autoExposure: !!(flags & 0x01),
      enableMtf: !!(flags & 0x02),
      enableHalation: !!(flags & 0x04),
      enableAdjacency: !!(flags & 0x08),
      enableGrain: !!(flags & 0x10),
      instantSemantic: !!(flags & 0x20),
    });
  }
  return slots;
}
