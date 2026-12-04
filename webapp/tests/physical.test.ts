import { describe, expect, it } from 'vitest';
import { emptyBank, profilesBin } from '../src/om3';
import { filmByName, filmLook } from '../src/om3films';
import { exportPhysicalCubeLut, renderPhysicalFilm } from '../src/physical/engine';
import { computeScannerAutoGainFromSamples } from '../src/physical/spatial';
import {
  PHYS_LEN,
  PHYS_PHF_LEN,
  PHYS_Y33_LEN,
  bankHasPhysical,
  buildPhysicalCardFiles,
  makePhysicalLook,
  readPhysBin,
} from '../src/physical/physbin';
import {
  DEFAULT_PHYSICAL_STOCK_BY_FILM,
  defaultPhysicalParams,
  inferPhysicalStockId,
  isPhysicalActive,
  parsePhysicalParams,
} from '../src/physical/types';

function makeTestImage(w = 32, h = 24): ImageData {
  const data = new Uint8ClampedArray(w * h * 4);
  for (let y = 0; y < h; y++) {
    for (let x = 0; x < w; x++) {
      const i = (y * w + x) * 4;
      data[i] = Math.round((x / (w - 1)) * 220 + 20);
      data[i + 1] = Math.round((y / (h - 1)) * 200 + 30);
      data[i + 2] = 140;
      data[i + 3] = 255;
    }
  }
  return { width: w, height: h, data, colorSpace: 'srgb' } as ImageData;
}

describe('Physical Film Engine (3-Stage Datasheet + Instant)', () => {
  it('renders full 3-stage Datasheet with all 3 spectral inversion schemes', () => {
    const src = makeTestImage();
    for (const inv of ['layer_sep', 'hanatos', 'usgs'] as const) {
      const out = makeTestImage();
      const ms = renderPhysicalFilm(src, out, { ...defaultPhysicalParams('gold_ultra'), inversion: inv });
      expect(ms).toBeGreaterThanOrEqual(0);
      expect(out.data[3]).toBe(255);
      // Verify non-trivial pixel output
      let sum = 0;
      for (let i = 0; i < out.data.length; i += 4) sum += out.data[i];
      expect(sum / (src.width * src.height)).toBeGreaterThan(20);
    }
  });

  it('renders isp_equiv (1D+33^3 mathematically equivalent) mode and matches full mode closely', () => {
    const src = makeTestImage();
    const outFull = makeTestImage();
    const outFast = makeTestImage();
    const base = { ...defaultPhysicalParams('ektar_ultra'), enableMtf: false, enableHalation: false, enableAdjacency: false, enableGrain: false };
    renderPhysicalFilm(src, outFull, { ...base, computeMode: 'full' });
    renderPhysicalFilm(src, outFast, { ...base, computeMode: 'isp_equiv' });
    let diff = 0;
    for (let i = 0; i < outFull.data.length; i += 4) {
      diff += Math.abs(outFull.data[i] - outFast.data[i])
        + Math.abs(outFull.data[i + 1] - outFast.data[i + 1])
        + Math.abs(outFull.data[i + 2] - outFast.data[i + 2]);
    }
    const mae = diff / (src.width * src.height * 3);
    expect(mae).toBeLessThan(1.5);

    // Also verify isp_equiv with ALL 4 physical effects enabled (MTF + TIR Halation + Eberhard + Dye-Cloud Grain)
    const outFull4 = makeTestImage();
    const outFast4 = makeTestImage();
    const fullFx = { ...defaultPhysicalParams('ektar_ultra'), enableMtf: true, enableHalation: true, enableAdjacency: true, enableGrain: true };
    renderPhysicalFilm(src, outFull4, { ...fullFx, computeMode: 'full' });
    renderPhysicalFilm(src, outFast4, { ...fullFx, computeMode: 'isp_equiv' });
    let diff4 = 0;
    for (let i = 0; i < outFull4.data.length; i += 4) {
      diff4 += Math.abs(outFull4.data[i] - outFast4.data[i])
        + Math.abs(outFull4.data[i + 1] - outFast4.data[i + 1])
        + Math.abs(outFull4.data[i + 2] - outFast4.data[i + 2]);
    }
    expect(diff4 / (src.width * src.height * 3)).toBeLessThan(8);

    // Legacy saved modes migrate cleanly to isp_equiv
    for (const legacy of ['lut_fast', 'log_fast', 'dual17_int', 'ycc33_fast']) {
      expect(parsePhysicalParams({ stockId: 'gold_ultra', computeMode: legacy })?.computeMode).toBe('isp_equiv');
    }
  });

  it('renders standalone Instant Film (一次成像) and exports valid .cube LUT for Datasheet stocks', () => {
    const src = makeTestImage();
    const out = makeTestImage();
    renderPhysicalFilm(src, out, { ...defaultPhysicalParams('instant_instax'), instantSemantic: true });
    expect(out.data[3]).toBe(255);

    expect(exportPhysicalCubeLut(defaultPhysicalParams('instant_instax'))).toBeNull();
    const cube = exportPhysicalCubeLut(defaultPhysicalParams('gold_ultra'));
    expect(cube).not.toBeNull();
    expect(cube!.content).toContain('LUT_3D_SIZE 33');
  });

  it('packs and round-trips OM3MOD/PHYS.BIN + OM4H P{00..19}.Y33 bundles for all modes, inversions, and options', () => {
    const bank = emptyBank();
    bank[0][0] = makePhysicalLook('vision3_500t_2383', {
      computeMode: 'full',
      inversion: 'hanatos',
      exposureEv: 0.7,
      dirScale: 1.6,
      autoExposure: true,
      enableMtf: true,
      enableHalation: true,
      enableAdjacency: false,
      enableGrain: true,
    });
    bank[0][1] = makePhysicalLook('gold_portra', {
      computeMode: 'isp_equiv',
      inversion: 'usgs',
      exposureEv: -0.5,
      dirScale: 0.8,
      autoExposure: false,
      enableMtf: false,
      enableHalation: true,
      enableAdjacency: true,
      enableGrain: false,
    });
    bank[0][2] = makePhysicalLook('instant_instax', {
      exposureEv: 0.3,
      dirScale: 1.2,
      instantSemantic: true,
    });
    bank[0][3] = makePhysicalLook('gold_ultra', {
      computeMode: 'om3_h10_fast',
      inversion: 'layer_sep',
      exposureEv: 0.2,
      dirScale: 1.1,
    });

    expect(bankHasPhysical(bank)).toBe(true);
    const lb = profilesBin(bank, 28, true);
    const files = buildPhysicalCardFiles(lb, bank);

    // PHYS.BIN + 4 slots * (Pxx.Y33 + Pxx.PHF) = 9 files
    expect(files.length).toBe(9);
    expect(files[0].name).toBe('PHYS.BIN');
    expect(files[0].data.byteLength).toBe(PHYS_LEN);
    const y33Files = files.filter((f) => f.name.endsWith('.Y33'));
    const phfFiles = files.filter((f) => f.name.endsWith('.PHF'));
    expect(y33Files.length).toBe(4);
    expect(phfFiles.length).toBe(4);
    for (const f of y33Files) {
      expect(f.name).toMatch(/^P0[0-3]\.Y33$/);
      expect(f.data.byteLength).toBe(PHYS_Y33_LEN);
    }
    const physDv = new DataView(files[0].data.buffer, files[0].data.byteOffset, files[0].data.byteLength);
    for (let i = 0; i < phfFiles.length; i++) {
      const f = phfFiles[i];
      expect(f.name).toBe(`P0${i}.PHF`);
      expect(f.data.byteLength).toBe(PHYS_PHF_LEN);
      const dv = new DataView(f.data.buffer, f.data.byteOffset, f.data.byteLength);
      expect(dv.getUint32(0, true)).toBe(0x46485041); // "APHF"
      expect(dv.getUint32(4, true)).toBe(2); // v2 with pre-baked 33^3 Stage-3 LUT
      expect(physDv.getUint32(32 + 64 * i + 32, true)).not.toBe(0); // phf_crc32 populated
    }

    const parsed = readPhysBin(files[0].data, lb);
    expect(parsed[0]).toEqual(bank[0][0]!.physical);
    expect(parsed[1]).toEqual(bank[0][1]!.physical);
    expect(parsed[2]).toEqual(bank[0][2]!.physical);
    expect(parsed[3]).toEqual(bank[0][3]!.physical);
    expect(parsed[4]).toBeNull();
  });

  it('renders OM-3 Hardware-ISP v10 linear-MTF (h10_fast) preview closely matching full 81-band', () => {
    const src = makeTestImage(48, 36);
    const outFull = makeTestImage(48, 36);
    const base = { ...defaultPhysicalParams('gold_portra'), enableMtf: false, enableHalation: false, enableAdjacency: false, enableGrain: false };
    renderPhysicalFilm(src, outFull, { ...base, computeMode: 'full' });

    for (const mode of ['om3_h10_fast'] as const) {
      const outHw = makeTestImage(48, 36);
      renderPhysicalFilm(src, outHw, { ...base, computeMode: mode });
      let diff = 0;
      for (let i = 0; i < outFull.data.length; i += 4) {
        diff += Math.abs(outFull.data[i] - outHw.data[i])
          + Math.abs(outFull.data[i + 1] - outHw.data[i + 1])
          + Math.abs(outFull.data[i + 2] - outHw.data[i + 2]);
      }
      const mae = diff / (src.width * src.height * 3);
      expect(mae).toBeLessThan(4);
    }

    // Verify v10 linear-MTF runs cleanly with MTF + Halation + Adjacency + Grain enabled
    const fullFx = { ...defaultPhysicalParams('gold_ultra'), enableMtf: true, enableHalation: true, enableAdjacency: true, enableGrain: true };
    for (const mode of ['om3_h10_fast'] as const) {
      const outFx = makeTestImage(48, 36);
      const ms = renderPhysicalFilm(src, outFx, { ...fullFx, computeMode: mode });
      expect(ms).toBeGreaterThanOrEqual(0);
      expect(outFx.data[3]).toBe(255);
    }
  });

  it('supports unified per-roll mode toggling (enabled flag + stock inference + PHYS.BIN filtering)', () => {
    expect(inferPhysicalStockId('Gold 200')).toBe('gold_ultra');
    expect(inferPhysicalStockId('Portra 400')).toBe('portra400_portra');
    expect(inferPhysicalStockId('Ektar 100')).toBe('ektar_ultra');
    expect(inferPhysicalStockId('Fuji C200')).toBe('fuji_c200_ca');
    expect(inferPhysicalStockId('CineStill 800T')).toBe('vision3_500t_2383');
    expect(inferPhysicalStockId('Instax 800')).toBe('instant_instax');

    const roll = makePhysicalLook('gold_ultra');
    expect(isPhysicalActive(roll)).toBe(true);
    roll.physical!.enabled = false;
    expect(isPhysicalActive(roll)).toBe(false);
    expect(parsePhysicalParams(roll.physical)?.enabled).toBe(false);

    const bank = emptyBank();
    bank[0][0] = roll;
    expect(bankHasPhysical(bank)).toBe(false);
  });

  it('defaults tuned physical stocks to Physical Darkroom (真实模拟) while keeping other films in 快速算法', () => {
    for (const [filmName, stockId] of Object.entries(DEFAULT_PHYSICAL_STOCK_BY_FILM)) {
      const f = filmByName(filmName);
      expect(f).toBeDefined();
      const l = filmLook(f!);
      expect(isPhysicalActive(l)).toBe(true);
      expect(l.physical?.stockId).toBe(stockId);
    }
    for (const fastName of ['ColorPlus 200', 'NPS 160', 'NHG II 800', 'Polaroid 600']) {
      const f = filmByName(fastName);
      expect(f).toBeDefined();
      const l = filmLook(f!);
      expect(isPhysicalActive(l)).toBe(false);
      expect(l.physical).toBeUndefined();
    }
  });

  it('renders imported spektrafilm negative & reversal slide stocks across full, 1D+33^3, and H10 fast modes', () => {
    const src = makeTestImage(32, 24);
    for (const stockId of [
      'portra160_portra', 'fuji_pro400h_ca', 'ektachrome100_slide', 'kodachrome64_slide',
      'provia100f_slide', 'velvia100_slide', 'velvia50_slide', 'fuji_pro160s_ca',
      'fuji_pro160c_ca', 'fuji_natura1600_ca', 'fuji_reala_ca', 'fuji_eterna500_3513',
    ]) {
      for (const computeMode of ['full', 'isp_equiv', 'om3_h10_fast'] as const) {
        const out = makeTestImage(32, 24);
        const ms = renderPhysicalFilm(src, out, { ...defaultPhysicalParams(stockId), computeMode, enableGrain: false });
        expect(ms).toBeGreaterThanOrEqual(0);
        let sum = 0;
        for (let i = 0; i < out.data.length; i += 4) sum += out.data[i] + out.data[i + 1] + out.data[i + 2];
        const mean = sum / (32 * 24 * 3);
        expect(mean).toBeGreaterThan(20);
        expect(mean).toBeLessThan(235);
      }
    }
  });

  it('respects camera exposure in night scenes and differentiates film categories in daylight', () => {
    // Underexposed daylight scene (p50 ~ 0.09, p95 ~ 0.14, p99.5 ~ 0.22): color_neg > cinema > slide
    const daySamples: number[] = [];
    for (let i = 0; i < 1000; i++) {
      const t = i / 999;
      daySamples.push(0.03 + 0.12 * t + (t > 0.99 ? 0.07 : 0));
    }
    const gNegDay = computeScannerAutoGainFromSamples([...daySamples], 'color_neg');
    const gCinDay = computeScannerAutoGainFromSamples([...daySamples], 'cinema');
    const gSldDay = computeScannerAutoGainFromSamples([...daySamples], 'slide');
    expect(gNegDay).toBeGreaterThan(gCinDay);
    expect(gCinDay).toBeGreaterThan(gSldDay);
    expect(gNegDay).toBeGreaterThan(1.7);
    expect(gSldDay).toBeLessThan(1.5);

    // Night streetlight scene (p50 ~ 0.013, p95 ~ 0.084, p99.5 ~ 2.2): stays near camera 1.0x (never 7.5x!)
    const nightSamples: number[] = [];
    for (let i = 0; i < 1000; i++) {
      const t = i / 999;
      nightSamples.push(t < 0.5 ? 0.003 + 0.02 * t : t < 0.99 ? 0.07 + 0.025 * (t - 0.5) : 2.2);
    }
    const gNegNight = computeScannerAutoGainFromSamples([...nightSamples], 'color_neg');
    const gCinNight = computeScannerAutoGainFromSamples([...nightSamples], 'cinema');
    const gSldNight = computeScannerAutoGainFromSamples([...nightSamples], 'slide');
    expect(gCinNight).toBeGreaterThan(0.85);
    expect(gCinNight).toBeLessThan(1.15);
    expect(gNegNight).toBeLessThan(1.3);
    expect(gSldNight).toBeLessThanOrEqual(1.0);
  });

  it('extrapolates truncated spectral dye tails so Kodachrome 64 shadows have no violet light leak', () => {
    const src = makeTestImage(16, 16);
    for (let i = 0; i < src.data.length; i += 4) {
      src.data[i] = 48; src.data[i + 1] = 48; src.data[i + 2] = 48; src.data[i + 3] = 255;
    }
    const out = makeTestImage(16, 16);
    const params = defaultPhysicalParams('kodachrome64_slide');
    params.autoExposure = false;
    params.enableGrain = false;
    params.enableHalation = false;
    params.enableMtf = false;
    params.enableAdjacency = false;
    renderPhysicalFilm(src, out, params);
    const r = out.data[0], g = out.data[1], b = out.data[2];
    // Without tail extrapolation, 405-420nm violet light leaked ~63% through shadows (huge B >> G).
    // With smooth tail extrapolation, dark neutral gray stays dark and clean without a purple cast.
    expect(b - g).toBeLessThan(20);
    expect(r).toBeLessThan(60);
    expect(b).toBeLessThan(60);
  });
});
