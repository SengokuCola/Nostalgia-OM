import { describe, expect, it } from 'vitest';
import { emptyBank, profilesBin, readProfiles } from '../src/om3';
import { filmByName, filmLook } from '../src/om3films';
import type { RawPreview } from '../src/raw';
import { exportPhysicalCubeLut, renderPhysicalFilm } from '../src/physical/engine';
import { computeScannerAutoGainFromSamples } from '../src/physical/spatial';
import {
  PHYS_LEN,
  PHYS_PHF_LEN,
  PHYS_Y33_LEN,
  bankHasPhysical,
  buildPhysicalCardFiles,
  makePhysicalLook,
  physicalCardProfile,
  readPhysBin,
} from '../src/physical/physbin';
import {
  DEFAULT_PHYSICAL_STOCK_BY_FILM,
  PHYSICAL_PAPERS,
  getStockSpec,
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

describe('physical print media', () => {
  it('retains the emulsion and rejects unknown media and direct-positive overrides', () => {
    const gold = defaultPhysicalParams('gold_ultra');
    const original = getStockSpec(gold.stockId);
    expect(original.paperProfile).toBe('kodak_ultra_endura');
    const changed = getStockSpec(gold.stockId, 'kodak_portra_endura');
    expect(changed).toEqual({ ...original, paperProfile: 'kodak_portra_endura', paperLabel: 'Kodak Portra Endura' });
    expect(getStockSpec(gold.stockId)).toBe(original);
    expect(parsePhysicalParams({ ...gold, paperProfile: 'missing' })).toEqual(gold);
    for (const stockId of ['provia100f_slide', 'instant_instax']) {
      const p = defaultPhysicalParams(stockId);
      expect(parsePhysicalParams({ ...p, paperProfile: 'kodak_2383' })).toEqual(p);
    }
    expect(new Set(PHYSICAL_PAPERS.map(p => p.code)).size).toBe(PHYSICAL_PAPERS.length);
    expect(parsePhysicalParams({ ...gold, paperProfile: 'kodak_2393' })?.paperProfile).toBe('kodak_2393');
  });

  it('renders all nine media and returns to the original in each compute mode', () => {
    const src = makeTestImage();
    const base = { ...defaultPhysicalParams('gold_ultra'), enableGrain: false };
    function render(p: typeof base) {
      const dst = makeTestImage();
      renderPhysicalFilm(src, dst, p);
      return Array.from(dst.data).join(',');
    }
    const prints = PHYSICAL_PAPERS.map(p => render({ ...base, paperProfile: p.id }));
    expect(new Set(prints).size).toBe(PHYSICAL_PAPERS.length);
    for (const computeMode of ['real', 'full', 'fast'] as const) {
      const p = { ...base, computeMode };
      const first = render(p);
      expect(render({ ...p, paperProfile: 'kodak_2393' })).not.toBe(first);
      expect(render(p)).toBe(first);
    }
  }, 30000);

  it('updates the actual LUT and both baked packs on a same-slot paper change', () => {
    const bank = emptyBank();
    const look = makePhysicalLook('vision3_500t_2383');
    bank[0][0] = look;
    const lb = profilesBin(bank, 28, true);
    const before = buildPhysicalCardFiles(lb, bank);
    const lut = exportPhysicalCubeLut(look.physical!)!;
    look.physical!.paperProfile = 'kodak_2393';
    const files = buildPhysicalCardFiles(lb, bank);
    const next = exportPhysicalCubeLut(look.physical!)!;
    expect(next.filename).toContain('kodak_2393');
    expect(next.content.slice(-10000)).not.toBe(lut.content.slice(-10000));
    for (const i of [1, 2]) expect(files[i].data.some((v, j) => v !== before[i].data[j])).toBe(true);
    expect(readPhysBin(files[0].data, lb)[0]).toEqual(look.physical);
    expect(readPhysBin(before[0].data, lb)[0]?.paperProfile).toBeUndefined();
  }, 30000);
});

describe('physical roll white balance', () => {
  it.each([
    ['Portra 400', 'portra400_portra', 5200],
    ['Gold 200', 'gold_ultra', 5500],
    ['Pro 400H', 'fuji_pro400h_ca', 5600],
    ['Vision3 500T', 'vision3_500t_2383', 3200],
    ['CineStill 800T', 'vision3_500t_2383', 3200],
  ] as const)('keeps %s WB in the camera record without a fallback grade', (name, stock, kelvin) => {
    const builtIn = filmLook(filmByName(name)!);
    const expected = { mode: 'custom', kelvin };
    expect(makePhysicalLook(stock).film_wb).toEqual(expected);
    const bank = emptyBank();
    bank[0][0] = physicalCardProfile(builtIn);
    const loaded = readProfiles(profilesBin(bank, 28, false), true)[0][0]!;
    expect(loaded.film_wb).toEqual(expected);
    expect(loaded.hue.every(v => v === 0)).toBe(true);
    expect(loaded.wb).toBeNull();
  });
  it('respects manual mode and explicit Auto on subsequent exports', () => {
    const roll = makePhysicalLook('gold_ultra');
    roll.film_wb = { mode: 'shade' };
    const shade = physicalCardProfile(roll);
    delete roll.film_wb;
    expect(shade.film_wb?.mode).toBe('shade');
    expect(physicalCardProfile(roll).film_wb).toBeUndefined();
  });

  it('applies film_wb on RAW (via camera WB presets) and JPG across full, real, fast and instant modes', () => {
    const w = 64, h = 64; // >= 64 so renderFast exercises the half-res 2x2 path
    const src = makeTestImage(w, h);
    for (let i = 0; i < src.data.length; i += 4) {
      src.data[i] = 150; src.data[i + 1] = 150; src.data[i + 2] = 150; src.data[i + 3] = 255;
    }
    const cam = new Float32Array(w * h * 3);
    // Neutral daylight scene in native camera RGB where asShot (5300K) balances it to ~0.30 linear neutral
    for (let i = 0; i < cam.length; i += 3) {
      cam[i] = 0.15; cam[i + 1] = 0.30; cam[i + 2] = 0.20;
    }
    const raw: RawPreview = {
      width: w,
      height: h,
      cameraRgb: cam,
      matrix: [[1, 0, 0], [0, 1, 0], [0, 0, 1]],
      asShot: [2.0, 1.0, 1.5],
      presets: [
        { kelvin: 3000, gains: [1.25, 1.0, 2.45] },
        { kelvin: 5300, gains: [2.0, 1.0, 1.5] },
        { kelvin: 7500, gains: [2.45, 1.0, 1.15] },
      ],
      iso: 200,
      shutter: 1 / 250,
      aperture: 2.8,
    };

    const meanRgb = (img: ImageData): [number, number, number] => {
      let r = 0, g = 0, b = 0;
      const n = img.width * img.height;
      for (let i = 0; i < img.data.length; i += 4) {
        r += img.data[i]; g += img.data[i + 1]; b += img.data[i + 2];
      }
      return [r / n, g / n, b / n];
    };

    for (const computeMode of ['full', 'real', 'fast'] as const) {
      const params = { ...defaultPhysicalParams('vision3_500t_2383'), computeMode, enableGrain: false };
      const outAuto = makeTestImage(w, h);
      const outSunny = makeTestImage(w, h);
      const out3200 = makeTestImage(w, h);
      const outShade = makeTestImage(w, h);

      // RAW path: Auto matches asShot (5300K), 3200K shifts cooler (higher B-R), Shade (7500K) shifts warmer (higher R-B)
      renderPhysicalFilm(src, outAuto, params, raw, undefined);
      renderPhysicalFilm(src, outSunny, params, raw, { mode: 'sunny' });
      renderPhysicalFilm(src, out3200, params, raw, { mode: 'custom', kelvin: 3200 });
      renderPhysicalFilm(src, outShade, params, raw, { mode: 'shade' });
      expect(outSunny.data).toEqual(outAuto.data);
      const [rA, , bA] = meanRgb(outAuto);
      const [rC, , bC] = meanRgb(out3200);
      const [rW, , bW] = meanRgb(outShade);
      expect(bC - rC).toBeGreaterThan((bA - rA) + 20);
      expect(rW - bW).toBeGreaterThan((rA - bA) + 15);

      // JPG path (no RawPreview): Sunny (5300K) matches Auto; 3200K cooler, Shade warmer
      const jpgAuto = makeTestImage(w, h);
      const jpgSunny = makeTestImage(w, h);
      const jpg3200 = makeTestImage(w, h);
      const jpgShade = makeTestImage(w, h);
      renderPhysicalFilm(src, jpgAuto, params, undefined, undefined);
      renderPhysicalFilm(src, jpgSunny, params, undefined, { mode: 'sunny' });
      renderPhysicalFilm(src, jpg3200, params, undefined, { mode: 'custom', kelvin: 3200 });
      renderPhysicalFilm(src, jpgShade, params, undefined, { mode: 'shade' });
      expect(jpgSunny.data).toEqual(jpgAuto.data);
      const [jrA, , jbA] = meanRgb(jpgAuto);
      const [jrC, , jbC] = meanRgb(jpg3200);
      const [jrW, , jbW] = meanRgb(jpgShade);
      expect(jbC - jrC).toBeGreaterThan((jbA - jrA) + 20);
      expect(jrW - jbW).toBeGreaterThan((jrA - jbA) + 15);
    }

    // Instant film mode also respects film_wb
    const instParams = { ...defaultPhysicalParams('instant_instax'), enableGrain: false };
    const instAuto = makeTestImage(w, h);
    const inst3200 = makeTestImage(w, h);
    renderPhysicalFilm(src, instAuto, instParams, raw, undefined);
    renderPhysicalFilm(src, inst3200, instParams, raw, { mode: 'custom', kelvin: 3200 });
    const [irA, , ibA] = meanRgb(instAuto);
    const [irC, , ibC] = meanRgb(inst3200);
    expect(ibC - irC).toBeGreaterThan((ibA - irA) + 15);
  });
});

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

  it('preserves the three canonical mode names in saved rolls', () => {
    for (const computeMode of ['real', 'fast', 'full']) {
      expect(parsePhysicalParams({ stockId: 'gold_ultra', computeMode })?.computeMode).toBe(computeMode);
    }
  });

  it('renders real mode and matches full mode closely', () => {
    const src = makeTestImage();
    const outFull = makeTestImage();
    const outReal = makeTestImage();
    const base = { ...defaultPhysicalParams('ektar_ultra'), enableMtf: false, enableHalation: false, enableAdjacency: false, enableGrain: false };
    renderPhysicalFilm(src, outFull, { ...base, computeMode: 'full' });
    renderPhysicalFilm(src, outReal, { ...base, computeMode: 'real' });
    let diff = 0;
    for (let i = 0; i < outFull.data.length; i += 4) {
      diff += Math.abs(outFull.data[i] - outReal.data[i])
        + Math.abs(outFull.data[i + 1] - outReal.data[i + 1])
        + Math.abs(outFull.data[i + 2] - outReal.data[i + 2]);
    }
    const mae = diff / (src.width * src.height * 3);
    expect(mae).toBeLessThan(1.5);

    // Also verify real with ALL 4 physical effects enabled (MTF + TIR Halation + Eberhard + Dye-Cloud Grain)
    const outFull4 = makeTestImage();
    const outReal4 = makeTestImage();
    const fullFx = { ...defaultPhysicalParams('ektar_ultra'), enableMtf: true, enableHalation: true, enableAdjacency: true, enableGrain: true };
    renderPhysicalFilm(src, outFull4, { ...fullFx, computeMode: 'full' });
    renderPhysicalFilm(src, outReal4, { ...fullFx, computeMode: 'real' });
    let diff4 = 0;
    for (let i = 0; i < outFull4.data.length; i += 4) {
      diff4 += Math.abs(outFull4.data[i] - outReal4.data[i])
        + Math.abs(outFull4.data[i + 1] - outReal4.data[i + 1])
        + Math.abs(outFull4.data[i + 2] - outReal4.data[i + 2]);
    }
    expect(diff4 / (src.width * src.height * 3)).toBeLessThan(8);

    // Legacy saved modes migrate cleanly to real
    for (const legacy of ['lut_fast', 'log_fast', 'dual17_int', 'ycc33_fast']) {
      expect(parsePhysicalParams({ stockId: 'gold_ultra', computeMode: legacy })?.computeMode).toBe('real');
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
      computeMode: 'real',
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
      computeMode: 'fast',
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

  it('renders fast mode preview closely matching full 81-band', () => {
    const src = makeTestImage(48, 36);
    const outFull = makeTestImage(48, 36);
    const base = { ...defaultPhysicalParams('gold_portra'), enableMtf: false, enableHalation: false, enableAdjacency: false, enableGrain: false };
    renderPhysicalFilm(src, outFull, { ...base, computeMode: 'full' });

    for (const mode of ['fast'] as const) {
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
    for (const mode of ['fast'] as const) {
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

  it('renders imported spektrafilm negative & reversal slide stocks across full, real and fast modes', () => {
    const src = makeTestImage(32, 24);
    for (const stockId of [
      'portra160_portra', 'fuji_pro400h_ca', 'ektachrome100_slide', 'kodachrome64_slide',
      'provia100f_slide', 'velvia100_slide', 'velvia50_slide', 'fuji_pro160s_ca',
      'fuji_pro160c_ca', 'fuji_natura1600_ca', 'fuji_reala_ca', 'fuji_eterna500_3513',
    ]) {
      for (const computeMode of ['full', 'real', 'fast'] as const) {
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
