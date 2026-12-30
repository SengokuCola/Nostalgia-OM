// E068 8-bit OSD palette extension (slots 80..255 in 0x9be00400).
// Stock Fn menu uses only slots 0..68; slots 69..255 are empty on camera.
// Hardware format per u32 register: (alpha << 24) | (Cr << 16) | (Cb << 8) | Y.
export const PALETTE_BASE = 80;
export const PALETTE_COUNT = 176;

// Fixed UI indices at the start of our range (matching OM-3 film_gate.py).
export const UI = {
  SHADOW: 80,     // #09090b sprocket holes & recessed bezel shadow
  CHASSIS: 81,    // #111114 outer left gutter & chassis
  TRACK: 82,      // #19191e recessed inner film channel
  BEZEL: 83,      // #2e2e35 rounded bezel outline & 1px tag hairline
  CARD: 84,       // #ececef active OM-3 film-gate card
  WHITE: 85,      // #ffffff crisp top bevel & white ink
  MUTED: 86,      // #a6a6ad bottom bevel & muted tone
  RED: 87,        // #e2001a OM-3 Leica red pointer triangle
  TRIM: 88,       // #17171b dark trim
  HIGHLIGHT: 89,  // #323238 subtle rim highlight
};

const NAMED_RGB = [
  // 80..89: OM-3 Film Gate UI
  0x09090b, 0x111114, 0x19191e, 0x2e2e35, 0xececef,
  0xffffff, 0xa6a6ad, 0xe2001a, 0x17171b, 0x323238,
  // OM-3 STOCK_INKS (all 15 stock families from firmware/film_gate.py)
  0xdab958, 0x754675, 0xf3e9cd, // Portra
  0xb83735, 0xe99b20, 0xfff5d2, // Ektar
  0x164978, 0xd1ae54, 0xf1f2e1, // Ektachrome
  0xc8422f, 0xf6b83b, 0xfff4cc, // Kodachrome
  0x172e39, 0xb94c3f, 0xeee6cb, // CineStill
  0x407542, 0x9a3278, 0xf0edde, // Velvia
  0x146243, 0x4166a6, 0xe7eedf, // Provia
  0x347e64, 0x873c65, 0xf1efdf, // Pro
  0x36755c, 0x587ca8, 0xefe9cb, // NPS
  0x35683c, 0xbc835e, 0xefebd8, // NHG
  0x247348, 0xaa3638, 0xfff1d8, // Superia
  0x317849, 0xbc512e, 0xfaf2d7, // Fuji
  0x23875e, 0x614635, 0xf5ead5, // Fujifilm
  0x55775c, 0xb28ba3, 0xf6ebda, // Natura
  0x4a6441, 0xc28746, 0xe9e1bd, // Sunlit
  // Painted OM-3 ends: Portra 800, Gold 200, ColorPlus 200, Neutral
  0x937eb4, 0xedb738, 0x695376, 0xfff9e8,
  0xf3ab17, 0xce3024, 0x201f20, 0xef5142, 0x985588, 0xfff8ee,
  0xf3ad36, 0xc12735, 0x352920, 0xfff5db,
  0xc4bd9e, 0x5b6a62, 0x393c34,
  // Extra 4 standard rolls: Ultramax 400, Reala Ace, Eterna, Instax Mini
  0x1d3c78, 0xf5c11e, 0xe87a1e, 0xd62828,
  0x7d858d, 0x2a7b4f, 0x23272b, 0xf4f6f7,
  0x1f2426, 0x3a8559, 0xe6dec8,
  0x7a8ea3, 0xe05a7b, 0x30353b, 0xfaf8f5,
  // Built-in 12 modes (film-art.mjs palette + dimmed neutral for inactive small tiles)
  0x000000, 0xffce4b, 0xfff4d9, 0xe34b31, 0x196974,
  0x98545a, 0xbf7971, 0xd79474, 0xffc395, 0xf3d3b0,
  0xf67d32, 0x4d9470, 0x1b3c54, 0x9a9fa8,
];

function buildPalette() {
  const seen = new Set();
  const list = [];
  for (const rgb of NAMED_RGB) {
    if (!seen.has(rgb)) { seen.add(rgb); list.push(rgb); }
  }
  // Fill remaining slots with a uniform 4x4x4 RGB cube plus mid-grey ramp for arbitrary OM3L labels.
  const steps = [32, 108, 180, 240];
  for (const r of steps) for (const g of steps) for (const b of steps) {
    const rgb = (r << 16) | (g << 8) | b;
    if (list.length < PALETTE_COUNT && !seen.has(rgb)) { seen.add(rgb); list.push(rgb); }
  }
  for (let v = 16; list.length < PALETTE_COUNT && v < 256; v += 16) {
    const rgb = (v << 16) | (v << 8) | v;
    if (!seen.has(rgb)) { seen.add(rgb); list.push(rgb); }
  }
  if (list.length !== PALETTE_COUNT) throw Error('Unexpected E068 256-color palette size');
  return list.map((rgb, i) => {
    const r = rgb >>> 16, g = (rgb >>> 8) & 255, b = rgb & 255;
    const y = Math.max(0, Math.min(255, Math.round(0.299 * r + 0.587 * g + 0.114 * b))) & 0xfe;
    const u = Math.max(0, Math.min(255, Math.round(128 + (b - y) * 0.564))) & 0xfc;
    const v = Math.max(0, Math.min(255, Math.round(128 + (r - y) * 0.713))) & 0xfc;
    const word = ((0x0f << 24) | (v << 16) | (u << 8) | y) >>> 0;
    return { index: PALETTE_BASE + i, rgb, r, g, b, y, u, v, word };
  });
}

export const paletteEntries = buildPalette();

const exactMap = new Map(paletteEntries.map(e => [e.rgb, e.index]));

export function colorIndex(rgb) {
  const hit = exactMap.get(rgb);
  if (hit !== undefined) return hit;
  const r = rgb >>> 16, g = (rgb >>> 8) & 255, b = rgb & 255;
  const y = 0.299 * r + 0.587 * g + 0.114 * b;
  const u = 128 + (b - y) * 0.564, v = 128 + (r - y) * 0.713;
  return nearestPaletteEntry(y, u, v).index;
}

export function nearestPaletteEntry(y, u, v) {
  let best = paletteEntries[0], bestDist = Infinity;
  for (const e of paletteEntries) {
    const d = 1.5 * (e.y - y) ** 2 + 2 * (e.u - u) ** 2 + 2 * (e.v - v) ** 2;
    if (d < bestDist) { bestDist = d; best = e; }
  }
  return best;
}

export function paletteWords() {
  const buf = Buffer.alloc(PALETTE_COUNT * 4);
  paletteEntries.forEach((e, i) => buf.writeUInt32LE(e.word, i * 4));
  return buf;
}

// 4096-entry lookup table mapping quantized 4-bit (Y, Cb, Cr) -> 80..255.
export function colorTable256() {
  return Buffer.from(Array.from({ length: 4096 }, (_, i) =>
    nearestPaletteEntry((i >> 8) * 16 + 8, (i & 240) + 8, (i & 15) * 16 + 8).index
  ));
}
