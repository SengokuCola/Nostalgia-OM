export type PhysicalCategory = 'color_neg' | 'slide' | 'cinema' | 'instant';
export type InversionMethod = 'layer_sep' | 'hanatos' | 'usgs';
export type ComputeMode = 'full' | 'real' | 'fast';

export interface PhysicalStockSpec {
  id: string;
  om3Name: string;
  name: string;
  subtitle: string;
  category: PhysicalCategory;
  kind: 'datasheet' | 'instant';
  defaultComputeMode: ComputeMode;
  negProfile?: string;
  paperProfile?: string;
  paperLabel: string;
  iso: number;
  grainAmount: number;
  halationStrength: number;
  halationThresholdEv: number;
  halationRadiusPx: number;
  halationTint: [number, number, number];
}

export interface PhysicalParams {
  enabled?: boolean;
  stockId: string;
  /** Omitted for the stock's original print medium and for direct positives. */
  paperProfile?: string;
  computeMode: ComputeMode;
  inversion: InversionMethod;
  exposureEv: number;
  dirScale: number;
  autoExposure: boolean;
  enableMtf: boolean;
  enableHalation: boolean;
  enableAdjacency: boolean;
  enableGrain: boolean;
  instantSemantic: boolean;
}

export const PHYSICAL_CATEGORIES: { id: PhysicalCategory; label: string }[] = [
  { id: 'color_neg', label: '彩色负片 · 官方 81 波段' },
  { id: 'slide', label: '彩色反转片 · 官方 81 波段正片' },
  { id: 'cinema', label: '电影胶片 · 官方 81 波段' },
  { id: 'instant', label: '一次成像 · 拍立得独立方案' },
];

export const PHYSICAL_STOCKS: PhysicalStockSpec[] = [
  {
    id: 'ektar_ultra',
    om3Name: 'Kodak Ektar 100',
    name: 'Kodak Ektar 100',
    subtitle: '超鲜艳风光 · Ultra Endura 相纸',
    category: 'color_neg',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'kodak_ektar_100',
    paperProfile: 'kodak_ultra_endura',
    paperLabel: 'Kodak Ultra Endura',
    iso: 100,
    grainAmount: 0.018,
    halationStrength: 0.06,
    halationThresholdEv: 2.4,
    halationRadiusPx: 7.5,
    halationTint: [1.0, 0.24, 0.02],
  },
  {
    id: 'gold_ultra',
    om3Name: 'Kodak Gold 200',
    name: 'Kodak Gold 200',
    subtitle: '浓郁暖金 · Ultra Endura 相纸',
    category: 'color_neg',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'kodak_gold_200',
    paperProfile: 'kodak_ultra_endura',
    paperLabel: 'Kodak Ultra Endura',
    iso: 200,
    grainAmount: 0.026,
    halationStrength: 0.06,
    halationThresholdEv: 2.4,
    halationRadiusPx: 7.5,
    halationTint: [1.0, 0.26, 0.03],
  },
  {
    id: 'gold_portra',
    om3Name: 'Gold 200 Fast',
    name: 'Kodak Gold 200 (街拍)',
    subtitle: '温和日常 · Portra Endura 相纸',
    category: 'color_neg',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'kodak_gold_200',
    paperProfile: 'kodak_portra_endura',
    paperLabel: 'Kodak Portra Endura',
    iso: 200,
    grainAmount: 0.026,
    halationStrength: 0.055,
    halationThresholdEv: 2.4,
    halationRadiusPx: 7.5,
    halationTint: [1.0, 0.26, 0.03],
  },
  {
    id: 'portra400_portra',
    om3Name: 'Portra 400',
    name: 'Kodak Portra 400',
    subtitle: '柔润人像 · Portra Endura 相纸',
    category: 'color_neg',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'kodak_portra_400',
    paperProfile: 'kodak_portra_endura',
    paperLabel: 'Kodak Portra Endura',
    iso: 400,
    grainAmount: 0.034,
    halationStrength: 0.05,
    halationThresholdEv: 2.5,
    halationRadiusPx: 7.5,
    halationTint: [1.0, 0.28, 0.04],
  },
  {
    id: 'fuji_c200_ca',
    om3Name: 'Fuji C200 Fast',
    name: 'Fujifilm C200',
    subtitle: '日系清透 · Crystal Archive II 相纸',
    category: 'color_neg',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'fujifilm_c200',
    paperProfile: 'fujifilm_crystal_archive_typeii',
    paperLabel: 'Fujifilm Crystal Archive II',
    iso: 200,
    grainAmount: 0.026,
    halationStrength: 0.055,
    halationThresholdEv: 2.4,
    halationRadiusPx: 7.5,
    halationTint: [1.0, 0.25, 0.03],
  },
  {
    id: 'vision3_500t_2383',
    om3Name: 'Vision3 500T',
    name: 'Kodak Vision3 500T',
    subtitle: '好莱坞电影青橙 + 红光晕 · 2383 正片',
    category: 'cinema',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'kodak_vision3_500t',
    paperProfile: 'kodak_2383',
    paperLabel: 'Kodak 2383 Print Film',
    iso: 500,
    grainAmount: 0.034,
    halationStrength: 1.25,
    halationThresholdEv: 1.9,
    halationRadiusPx: 10.0,
    halationTint: [1.0, 0.11, 0.005],
  },
  {
    id: 'instant_instax',
    om3Name: 'Instax 800',
    name: '一次成像 / 拍立得',
    subtitle: '37 波段无色罩宽染料 · 奶油粉彩与轻雾暗部',
    category: 'instant',
    kind: 'instant',
    defaultComputeMode: 'full',
    paperLabel: '一次成像扩散受像层',
    iso: 800,
    grainAmount: 0.032,
    halationStrength: 0.06,
    halationThresholdEv: 2.4,
    halationRadiusPx: 8.0,
    halationTint: [1.0, 0.26, 0.03],
  },
  // ---- Additional official 81-band Datasheet stocks imported from spektrafilm (CC BY-SA 4.0) ----
  {
    id: 'portra160_portra',
    om3Name: 'Portra 160',
    name: 'Kodak Portra 160',
    subtitle: '细腻人像低饱和 · Portra Endura 相纸',
    category: 'color_neg',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'kodak_portra_160',
    paperProfile: 'kodak_portra_endura',
    paperLabel: 'Kodak Portra Endura',
    iso: 160,
    grainAmount: 0.022,
    halationStrength: 0.05,
    halationThresholdEv: 2.5,
    halationRadiusPx: 7.5,
    halationTint: [1.0, 0.28, 0.04],
  },
  {
    id: 'portra800_portra',
    om3Name: 'Portra 800',
    name: 'Kodak Portra 800',
    subtitle: '高感暖润人像 · Portra Endura 相纸',
    category: 'color_neg',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'kodak_portra_800',
    paperProfile: 'kodak_portra_endura',
    paperLabel: 'Kodak Portra Endura',
    iso: 800,
    grainAmount: 0.042,
    halationStrength: 0.06,
    halationThresholdEv: 2.4,
    halationRadiusPx: 8.0,
    halationTint: [1.0, 0.27, 0.04],
  },
  {
    id: 'portra800_p1_portra',
    om3Name: 'Portra 800 +1',
    name: 'Kodak Portra 800 (+1 迫冲)',
    subtitle: '迫冲高反差高感 · Portra Endura 相纸',
    category: 'color_neg',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'kodak_portra_800_push1',
    paperProfile: 'kodak_portra_endura',
    paperLabel: 'Kodak Portra Endura',
    iso: 1600,
    grainAmount: 0.048,
    halationStrength: 0.065,
    halationThresholdEv: 2.3,
    halationRadiusPx: 8.0,
    halationTint: [1.0, 0.27, 0.04],
  },
  {
    id: 'portra800_p2_portra',
    om3Name: 'Portra 800 +2',
    name: 'Kodak Portra 800 (+2 迫冲)',
    subtitle: '强迫冲浓郁夜景 · Portra Endura 相纸',
    category: 'color_neg',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'kodak_portra_800_push2',
    paperProfile: 'kodak_portra_endura',
    paperLabel: 'Kodak Portra Endura',
    iso: 3200,
    grainAmount: 0.055,
    halationStrength: 0.07,
    halationThresholdEv: 2.2,
    halationRadiusPx: 8.5,
    halationTint: [1.0, 0.26, 0.04],
  },
  {
    id: 'ultramax400_portra',
    om3Name: 'Ultramax 400',
    name: 'Kodak Ultramax 400',
    subtitle: '明快蓝调日常 · Portra Endura 相纸',
    category: 'color_neg',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'kodak_ultramax_400',
    paperProfile: 'kodak_portra_endura',
    paperLabel: 'Kodak Portra Endura',
    iso: 400,
    grainAmount: 0.036,
    halationStrength: 0.06,
    halationThresholdEv: 2.4,
    halationRadiusPx: 7.5,
    halationTint: [1.0, 0.26, 0.03],
  },
  {
    id: 'fuji_pro400h_ca',
    om3Name: 'Pro 400H',
    name: 'Fujifilm Pro 400H',
    subtitle: '第四感青层空气感 · Crystal Archive II',
    category: 'color_neg',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'fujifilm_pro_400h',
    paperProfile: 'fujifilm_crystal_archive_typeii',
    paperLabel: 'Fujifilm Crystal Archive II',
    iso: 400,
    grainAmount: 0.032,
    halationStrength: 0.05,
    halationThresholdEv: 2.5,
    halationRadiusPx: 7.5,
    halationTint: [1.0, 0.25, 0.03],
  },
  {
    id: 'fuji_xtra400_ca',
    om3Name: 'Superia 400',
    name: 'Fujifilm Superia X-Tra 400',
    subtitle: '冷绿洋红街拍 · Crystal Archive II',
    category: 'color_neg',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'fujifilm_xtra_400',
    paperProfile: 'fujifilm_crystal_archive_typeii',
    paperLabel: 'Fujifilm Crystal Archive II',
    iso: 400,
    grainAmount: 0.036,
    halationStrength: 0.055,
    halationThresholdEv: 2.4,
    halationRadiusPx: 7.5,
    halationTint: [1.0, 0.25, 0.03],
  },
  {
    id: 'ektachrome100_slide',
    om3Name: 'Ektachrome E100',
    name: 'Kodak Ektachrome E100',
    subtitle: '清冷通透反转片 · 观片台 D50 直出',
    category: 'slide',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'kodak_ektachrome_100',
    paperLabel: '反转片直出正片 (D50 观片台)',
    iso: 100,
    grainAmount: 0.016,
    halationStrength: 0.04,
    halationThresholdEv: 2.6,
    halationRadiusPx: 6.5,
    halationTint: [1.0, 0.25, 0.04],
  },
  {
    id: 'kodachrome64_slide',
    om3Name: 'Kodachrome 64',
    name: 'Kodak Kodachrome 64',
    subtitle: '经典暖红厚重反转片 · 观片台 D50 直出',
    category: 'slide',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'kodak_kodachrome_64',
    paperLabel: '反转片直出正片 (D50 观片台)',
    iso: 64,
    grainAmount: 0.015,
    halationStrength: 0.045,
    halationThresholdEv: 2.6,
    halationRadiusPx: 6.5,
    halationTint: [1.0, 0.22, 0.03],
  },
  {
    id: 'provia100f_slide',
    om3Name: 'Provia 100F',
    name: 'Fujifilm Provia 100F',
    subtitle: '忠实清润标准反转片 · 观片台 D50 直出',
    category: 'slide',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'fujifilm_provia_100f',
    paperLabel: '反转片直出正片 (D50 观片台)',
    iso: 100,
    grainAmount: 0.015,
    halationStrength: 0.04,
    halationThresholdEv: 2.6,
    halationRadiusPx: 6.5,
    halationTint: [1.0, 0.26, 0.04],
  },
  {
    id: 'velvia100_slide',
    om3Name: 'Velvia 100',
    name: 'Fujifilm Velvia 100',
    subtitle: '高饱和高反差风光反转片 · 观片台 D50 直出',
    category: 'slide',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'fujifilm_velvia_100',
    paperLabel: '反转片直出正片 (D50 观片台)',
    iso: 100,
    grainAmount: 0.015,
    halationStrength: 0.04,
    halationThresholdEv: 2.6,
    halationRadiusPx: 6.5,
    halationTint: [1.0, 0.24, 0.04],
  },
  {
    id: 'vision3_50d_2383',
    om3Name: 'Vision3 50D',
    name: 'Kodak Vision3 50D',
    subtitle: '超细颗粒日光电影片 · 2383 正片',
    category: 'cinema',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'kodak_vision3_50d',
    paperProfile: 'kodak_2383',
    paperLabel: 'Kodak 2383 Print Film',
    iso: 50,
    grainAmount: 0.014,
    halationStrength: 0.12,
    halationThresholdEv: 2.3,
    halationRadiusPx: 8.0,
    halationTint: [1.0, 0.16, 0.02],
  },
  {
    id: 'vision3_200t_2383',
    om3Name: 'Vision3 200T',
    name: 'Kodak Vision3 200T',
    subtitle: '细腻灯光电影片 · 2383 正片',
    category: 'cinema',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'kodak_vision3_200t',
    paperProfile: 'kodak_2383',
    paperLabel: 'Kodak 2383 Print Film',
    iso: 200,
    grainAmount: 0.024,
    halationStrength: 0.16,
    halationThresholdEv: 2.2,
    halationRadiusPx: 8.5,
    halationTint: [1.0, 0.14, 0.015],
  },
  {
    id: 'vision3_250d_2383',
    om3Name: 'Vision3 250D',
    name: 'Kodak Vision3 250D',
    subtitle: '全天候日光电影片 · 2383 正片',
    category: 'cinema',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'kodak_vision3_250d',
    paperProfile: 'kodak_2383',
    paperLabel: 'Kodak 2383 Print Film',
    iso: 250,
    grainAmount: 0.026,
    halationStrength: 0.14,
    halationThresholdEv: 2.3,
    halationRadiusPx: 8.5,
    halationTint: [1.0, 0.16, 0.02],
  },
  {
    id: 'verita200d_2383',
    om3Name: 'Verita 200D',
    name: 'Kodak Verita 200D',
    subtitle: '复古日光电影片 · 2383 正片',
    category: 'cinema',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'kodak_verita_200d',
    paperProfile: 'kodak_2383',
    paperLabel: 'Kodak 2383 Print Film',
    iso: 200,
    grainAmount: 0.025,
    halationStrength: 0.12,
    halationThresholdEv: 2.3,
    halationRadiusPx: 8.0,
    halationTint: [1.0, 0.18, 0.02],
  },
  {
    id: 'vision3_500t_2393',
    om3Name: 'Vision3 2393',
    name: 'Kodak Vision3 500T (2393)',
    subtitle: '深邃高反差电影暗部 · 2393 正片',
    category: 'cinema',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'kodak_vision3_500t',
    paperProfile: 'kodak_2393',
    paperLabel: 'Kodak 2393 Print Film',
    iso: 500,
    grainAmount: 0.034,
    halationStrength: 0.25,
    halationThresholdEv: 2.1,
    halationRadiusPx: 9.0,
    halationTint: [1.0, 0.13, 0.01],
  },
  {
    id: 'velvia50_slide',
    om3Name: 'Velvia 50',
    name: 'Fujichrome Velvia 50',
    subtitle: '传奇风光反转片 · 浓郁翠绿与深邃蓝紫',
    category: 'slide',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'fujifilm_velvia_50',
    paperLabel: 'E-6 反转正片直视 (D50)',
    iso: 50,
    grainAmount: 0.016,
    halationStrength: 0.03,
    halationThresholdEv: 2.6,
    halationRadiusPx: 6.5,
    halationTint: [1.0, 0.22, 0.04],
  },
  {
    id: 'fuji_pro160s_ca',
    om3Name: 'Pro 160S',
    name: 'Fujicolor Pro 160S',
    subtitle: '柔润肤色低反差人像 · Crystal Archive II',
    category: 'color_neg',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'fujifilm_pro_160s',
    paperProfile: 'fujifilm_crystal_archive_typeii',
    paperLabel: 'Fujifilm Crystal Archive II',
    iso: 160,
    grainAmount: 0.022,
    halationStrength: 0.045,
    halationThresholdEv: 2.5,
    halationRadiusPx: 7.5,
    halationTint: [1.0, 0.26, 0.03],
  },
  {
    id: 'fuji_pro160c_ca',
    om3Name: 'Fuji 160C',
    name: 'Fujicolor Pro 160C',
    subtitle: '浓郁鲜活高反差人像 · Crystal Archive II',
    category: 'color_neg',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'fujifilm_pro_160c',
    paperProfile: 'fujifilm_crystal_archive_typeii',
    paperLabel: 'Fujifilm Crystal Archive II',
    iso: 160,
    grainAmount: 0.022,
    halationStrength: 0.05,
    halationThresholdEv: 2.5,
    halationRadiusPx: 7.5,
    halationTint: [1.0, 0.25, 0.03],
  },
  {
    id: 'fuji_natura1600_ca',
    om3Name: 'Natura 1600',
    name: 'Fujicolor Natura 1600',
    subtitle: '日系夜拍月光高感 · Crystal Archive II',
    category: 'color_neg',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'fujifilm_natura_1600',
    paperProfile: 'fujifilm_crystal_archive_typeii',
    paperLabel: 'Fujifilm Crystal Archive II',
    iso: 1600,
    grainAmount: 0.048,
    halationStrength: 0.075,
    halationThresholdEv: 2.3,
    halationRadiusPx: 8.5,
    halationTint: [1.0, 0.24, 0.03],
  },
  {
    id: 'fuji_reala_ca',
    om3Name: 'Reala Ace',
    name: 'Fujicolor Superia Reala',
    subtitle: '第四感色层忠实自然 · Crystal Archive II',
    category: 'color_neg',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'fujifilm_superia_reala',
    paperProfile: 'fujifilm_crystal_archive_typeii',
    paperLabel: 'Fujifilm Crystal Archive II',
    iso: 100,
    grainAmount: 0.020,
    halationStrength: 0.045,
    halationThresholdEv: 2.5,
    halationRadiusPx: 7.0,
    halationTint: [1.0, 0.25, 0.03],
  },
  {
    id: 'fuji_eterna500_3513',
    om3Name: 'Eterna',
    name: 'Fujifilm Eterna 500',
    subtitle: '柔和平滑日系电影色调 · 2383 电影正片',
    category: 'cinema',
    kind: 'datasheet',
    defaultComputeMode: 'real',
    negProfile: 'fujifilm_eterna_500',
    paperProfile: 'kodak_2383',
    paperLabel: 'Kodak 2383 Print Film',
    iso: 500,
    grainAmount: 0.032,
    halationStrength: 0.22,
    halationThresholdEv: 2.1,
    halationRadiusPx: 8.5,
    halationTint: [1.0, 0.16, 0.02],
  },
];

export function defaultPhysicalParams(stockId = 'ektar_ultra'): PhysicalParams {
  const spec = getStockSpec(stockId);
  return {
    stockId: spec.id,
    computeMode: spec.defaultComputeMode,
    inversion: 'usgs',
    exposureEv: 0.0,
    dirScale: 1.0,
    autoExposure: true,
    enableMtf: true,
    enableHalation: true,
    enableAdjacency: true,
    enableGrain: true,
    instantSemantic: false,
  };
}

export function isPhysicalActive(look: { physical?: PhysicalParams } | null | undefined): boolean {
  return Boolean(look?.physical && look.physical.enabled !== false);
}

/** Built-in OM-3 films that default to Physical Darkroom (真实模拟) using their exact official Datasheet models. */
export const DEFAULT_PHYSICAL_STOCK_BY_FILM: Readonly<Record<string, string>> = {
  'Portra 400': 'portra400_portra',
  'Portra 160': 'portra160_portra',
  'Portra 800': 'portra800_portra',
  'Gold 200': 'gold_ultra',
  'Ektar 100': 'ektar_ultra',
  'Ektachrome E100': 'ektachrome100_slide',
  'Kodachrome 64': 'kodachrome64_slide',
  'CineStill 800T': 'vision3_500t_2383',
  'Provia 100F': 'provia100f_slide',
  'Pro 400H': 'fuji_pro400h_ca',
  'Superia 400': 'fuji_xtra400_ca',
  'Fuji C200': 'fuji_c200_ca',
  'Ultramax 400': 'ultramax400_portra',
  'Velvia 50': 'velvia50_slide',
  'Velvia 100': 'velvia100_slide',
  'Pro 160S': 'fuji_pro160s_ca',
  'Fuji 160C': 'fuji_pro160c_ca',
  'Natura 1600': 'fuji_natura1600_ca',
  'Reala Ace': 'fuji_reala_ca',
  'Eterna': 'fuji_eterna500_3513',
  'Fujifilm 200': 'gold_ultra',
  'Fujifilm 400': 'ultramax400_portra',
  'Vision3 250D': 'vision3_250d_2383',
  'Vision3 500T': 'vision3_500t_2383',
  'Instax Mini': 'instant_instax',
};

export function defaultPhysicalStockForFilm(filmName: string | undefined): string | undefined {
  return filmName ? DEFAULT_PHYSICAL_STOCK_BY_FILM[filmName] : undefined;
}

/** Infer the closest official 81-band Datasheet emulsion from a roll's name when enabling Physical mode. */
export function inferPhysicalStockId(rollName: string): string {
  const n = rollName.trim().toLowerCase();
  if (/portra\s*160/.test(n)) return 'portra160_portra';
  if (/portra\s*800.*(p2|\+2|push\s*2)/.test(n)) return 'portra800_p2_portra';
  if (/portra\s*800.*(p1|\+1|push\s*1)/.test(n)) return 'portra800_p1_portra';
  if (/portra\s*800/.test(n)) return 'portra800_portra';
  if (/portra/.test(n)) return 'portra400_portra';
  if (/ultramax/.test(n)) return 'ultramax400_portra';
  if (/ektachrome|e100/.test(n)) return 'ektachrome100_slide';
  if (/kodachrome/.test(n)) return 'kodachrome64_slide';
  if (/provia/.test(n)) return 'provia100f_slide';
  if (/velvia\s*50/.test(n)) return 'velvia50_slide';
  if (/velvia/.test(n)) return 'velvia100_slide';
  if (/pro\s*400/.test(n)) return 'fuji_pro400h_ca';
  if (/160c/.test(n)) return 'fuji_pro160c_ca';
  if (/160s|nps/.test(n)) return 'fuji_pro160s_ca';
  if (/natura/.test(n)) return 'fuji_natura1600_ca';
  if (/reala/.test(n)) return 'fuji_reala_ca';
  if (/eterna/.test(n)) return 'fuji_eterna500_3513';
  if (/fujifilm\s*400/.test(n)) return 'ultramax400_portra';
  if (/fujifilm\s*200/.test(n)) return 'gold_ultra';
  if (/superia|x-?tra/.test(n)) return 'fuji_xtra400_ca';
  if (/ektar/.test(n)) return 'ektar_ultra';
  if (/gold|colorplus/.test(n)) return 'gold_ultra';
  if (/2393/.test(n)) return 'vision3_500t_2393';
  if (/50d/.test(n)) return 'vision3_50d_2383';
  if (/200t/.test(n)) return 'vision3_200t_2383';
  if (/250d/.test(n)) return 'vision3_250d_2383';
  if (/verita/.test(n)) return 'verita200d_2383';
  if (/500t|800t|cinestill|vision3|2383/.test(n)) return 'vision3_500t_2383';
  if (/fuji|c200|pro\s*160|nps|nhg|natura/.test(n)) return 'fuji_c200_ca';
  if (/instax|polaroid|instant|拍立得|一次成像/.test(n)) return 'instant_instax';
  return 'gold_ultra';
}

// Stable codes for saved physical rolls. Zero always means the stock default.
export const PHYSICAL_PAPERS = [
  { code: 1, id: 'kodak_ultra_endura', label: 'Kodak Ultra Endura', group: '彩色相纸' },
  { code: 2, id: 'kodak_portra_endura', label: 'Kodak Portra Endura', group: '彩色相纸' },
  { code: 3, id: 'kodak_supra_endura', label: 'Kodak Supra Endura', group: '彩色相纸' },
  { code: 4, id: 'kodak_endura_premier', label: 'Kodak Endura Premier', group: '彩色相纸' },
  { code: 5, id: 'kodak_ektacolor_edge', label: 'Kodak Ektacolor Edge', group: '彩色相纸' },
  { code: 6, id: 'fujifilm_crystal_archive_typeii', label: 'Fujifilm Crystal Archive II', group: '彩色相纸' },
  { code: 7, id: 'kodak_2383', label: 'Kodak 2383 Print Film', group: '电影正片' },
  { code: 8, id: 'kodak_2393', label: 'Kodak 2393 Print Film', group: '电影正片' },
  { code: 9, id: 'fujifilm_3513di', label: 'Fujifilm 3513DI', group: '电影正片' },
] as const;

export function getStockSpec(stockId: string, paperProfile?: string): PhysicalStockSpec {
  const base = PHYSICAL_STOCKS.find((s) => s.id === stockId) ?? PHYSICAL_STOCKS[0];
  if (!base.paperProfile || !paperProfile || paperProfile === base.paperProfile) return base;
  const paper = PHYSICAL_PAPERS.find(p => p.id === paperProfile);
  return paper ? { ...base, paperProfile: paper.id, paperLabel: paper.label } : base;
}

// Historical serialized keys are accepted only when importing old rolls.
function parseComputeMode(value: unknown, fallback: ComputeMode): ComputeMode {
  switch (value) {
    case 'full': return 'full';
    case 'real':
    case 'isp_equiv':
    case 'lut_fast':
    case 'log_fast':
    case 'dual17_int':
    case 'ycc33_fast':
    case 'om3_h8': return 'real';
    case 'fast':
    case 'om3_h10_fast':
    case 'om3_h9a':
    case 'om3_h9b':
    case 'om3_h9c':
    case 'om3_h10_hq': return 'fast';
    default: return fallback;
  }
}

export function parsePhysicalParams(v: unknown): PhysicalParams | undefined {
  if (!v || typeof v !== 'object' || Array.isArray(v)) return undefined;
  const o = v as Record<string, unknown>;
  if (typeof o.stockId !== 'string' || !PHYSICAL_STOCKS.some((s) => s.id === o.stockId)) return undefined;
  const base = defaultPhysicalParams(o.stockId);
  const computeMode = parseComputeMode(o.computeMode, base.computeMode);
  const inversion: InversionMethod = o.inversion === 'hanatos' || o.inversion === 'usgs' || o.inversion === 'layer_sep'
    ? o.inversion : base.inversion;
  const num = (x: unknown, lo: number, hi: number, fallback: number) =>
    typeof x === 'number' && Number.isFinite(x) ? Math.max(lo, Math.min(hi, x)) : fallback;
  const bool = (x: unknown, fallback: boolean) => (typeof x === 'boolean' ? x : fallback);
  const parsed: PhysicalParams = {
    stockId: base.stockId,
    computeMode,
    inversion,
    exposureEv: Math.round(num(o.exposureEv, -2, 2, base.exposureEv) * 10) / 10,
    dirScale: Math.round(num(o.dirScale, 0, 3, base.dirScale) * 10) / 10,
    autoExposure: bool(o.autoExposure, base.autoExposure),
    enableMtf: bool(o.enableMtf, base.enableMtf),
    enableHalation: bool(o.enableHalation, base.enableHalation),
    enableAdjacency: bool(o.enableAdjacency, base.enableAdjacency),
    enableGrain: bool(o.enableGrain, base.enableGrain),
    instantSemantic: bool(o.instantSemantic, base.instantSemantic),
  };
  if (o.enabled === false) parsed.enabled = false;
  if (typeof o.paperProfile === 'string') {
    const spec = getStockSpec(base.stockId, o.paperProfile);
    if (spec.paperProfile !== getStockSpec(base.stockId).paperProfile) parsed.paperProfile = spec.paperProfile;
  }
  return parsed;
}
