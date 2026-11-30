import { parseLabel, type BoxLabel } from './boxlabel';
import { parseFilmEffects, type FilmEffect } from './film-effects';
import { parseSplit, type Split } from './split';
import { parseCurves, parseMix, type RgbCurves } from './curves';
import { parsePhysicalParams, type PhysicalParams } from './physical/types';
// Pack model (schema "caduceus-pack/1") and its structural parsing. The value vocabulary is the one of the repo's
// library/bundle JSON (bundles/*.json, patches/bundles/build.py) so packs read naturally next to the Python tools.

export const SECTORS = ['Yellow', 'Orange', 'Orange-red', 'Red', 'Magenta', 'Violet', 'Blue', 'Blue-cyan', 'Cyan',
  'Green-cyan', 'Green', 'Yellow-green'] as const;
// v0.22 firmware "natural grain" (camera Noise Filter). JSON name -> slot byte -> camera label:
//   off -> 0 "Global" (Noise Filter untouched), standard -> 6 "Off" (Standard), fine -> 1 "Fine" (Low), film -> 2 "Film" (Off).
// Older bytes 3..5 read as film. Index = share-code digit (v1/v2: off/fine/film = old 0/1/2; standard = digit 6, v5/v6).
// v0.23 (OM-3 only): high -> the camera's Noise Filter High; the E-P7 has none and writes it as standard.
export const GRAINS = ['off', 'fine', 'film', 'standard', 'high'] as const;
export const GRAIN_BYTE: Record<string, number> = { off: 0, fine: 1, film: 2, standard: 6, high: 6 };
export const GRAIN_LABEL: Record<string, string> = { off: 'Camera', standard: 'Standard', fine: 'Low', film: 'Off (most texture)', high: 'High' };   // "Noise reduction: …"
// Older names (packs / share codes made before v0.22), by their old byte: low -> fine, medium..extreme -> film.
export const LEGACY_GRAINS = ['off', 'low', 'medium', 'high', 'heavy', 'extreme'] as const;
export const grainFromByte = (b: number): Grain => (b <= 0 ? 'off' : b === 1 ? 'fine' : b === 6 ? 'standard' : b > 6 ? 'off' : 'film');
export const grainFromName = (v: string): Grain | undefined =>
  (GRAINS as readonly string[]).includes(v) ? (v as Grain) : v === 'med' ? 'film'
    : v === 'global' ? 'off'
    : (LEGACY_GRAINS as readonly string[]).includes(v) ? grainFromByte(LEGACY_GRAINS.indexOf(v as never)) : undefined;
export const EFFECTS = ['none', 'bloom', 'halation', 'clarity'] as const;
export const TINTS = ['neutral', 'red', 'amber', 'warm', 'cool'] as const;
// art_effect +46 (patches/bundles ART). 4/5 (white edge, frame) are legacy values the v0.15+ camera treats as Off.
export const ARTS = ['off', 'star_light', 'pin_hole', 'blur', 'white_edge', 'frame'] as const;
export const MONO_FILTERS = ['none', 'yellow', 'orange', 'red', 'green', 'blue'] as const;
export const SLOT_NAMES = ['COLOR1', 'COLOR2', 'COLOR3', 'COLOR4', 'MONO1', 'MONO2', 'MONO3', 'MONO4'] as const;
export const MAX_LOOKS = 32;
export const NAME_MAX = 12;
export const NOTE_MAX = 200;
export const PACK_SCHEMA = 'caduceus-pack/1';

export type Grain = (typeof GRAINS)[number];
export type EffectType = (typeof EFFECTS)[number];
export type Tint = (typeof TINTS)[number];
export type Art = (typeof ARTS)[number];
export type MonoFilter = (typeof MONO_FILTERS)[number];
export type SlotName = (typeof SLOT_NAMES)[number];

export interface Effect { type: Exclude<EffectType, 'none'>; strength: number; tint?: Tint }
export interface Advice {
  tone?: { highlights: number; shadows: number; midtones: number };
  contrast?: number;
  sharpness?: number;  // OM-3 (Caduceus for OM-3): the look's Sharp, -5 (Off)..+2 from v0.22 (-2..2 before); advice here
  mono_filter?: { colour: MonoFilter; strength: number };
}
/** Per-look tone (LOOKS.BIN v0.19 tone block, colour looks only). H/S/M -7..7: the Film pick writes them to the profile's stock tone settings.
 *  Blacks/Whites -7..7 (v0.28; -5..5 before): the two curve ends, placed into COLOR slots of BUNDLES.BIN (+47/+48). 0 = stock. */
export interface Tone { highlights: number; shadows: number; midtones: number; blacks: number; whites: number }
export const TONE_KEYS = ['highlights', 'shadows', 'midtones', 'blacks', 'whites'] as const;
export const TONE_HSM_MAX = 7, TONE_BW_MAX = 7;   // OM-3 v0.28: Blacks / Whites -7..7 (the same step; -5..5 before)
export const toneLimit = (k: keyof Tone) => (k === 'blacks' || k === 'whites' ? TONE_BW_MAX : TONE_HSM_MAX);
export const zeroTone = (): Tone => ({ highlights: 0, shadows: 0, midtones: 0, blacks: 0, whites: 0 });
export const toneIsZero = (t: Tone) => TONE_KEYS.every((k) => t[k] === 0);

/** OM-3 v0.28 film WB: the camera's 13 WB modes in its own order (LOOKS.BIN +61 / +62 = the index; 0 Auto = none). */
export const WB_MODES = ['auto', 'sunny', 'shade', 'cloudy', 'incandescent', 'fluorescent', 'underwater', 'flash',
  'one_touch_1', 'one_touch_2', 'one_touch_3', 'one_touch_4', 'custom'] as const;
export type WbMode = (typeof WB_MODES)[number];
/** Custom WB Kelvin: the camera's own range and step. */
export const KELVIN = { lo: 2000, hi: 14000, step: 100, dflt: 5400 } as const;
export interface FilmWb { mode: Exclude<WbMode, 'auto'>; kelvin?: number }

export interface Look {
  filmEffects?: FilmEffect[];
  boxLabel?: BoxLabel;
  name: string;
  notes: string;
  kind: 'colour' | 'mono';
  hue: number[];       // 12, UI sector order, -7..7
  light: number[];     // 12, -7..7
  sat: number[];       // 12, -5..5 (advice: the camera's own per-profile saturation; stored for MONO colour slots)
  grain: Grain;
  wb: { a_b: number; g_m: number } | null;
  effect: Effect | null;
  vignette: number;    // -5..5 (stored only)
  art_effect: Art;     // COLOR slots of BUNDLES.BIN only: LOOKS.BIN has no field for it
  tone: Tone;          // LOOKS.BIN tone block when non-zero (H/S/M/B/W); B/W also go into COLOR slots of BUNDLES.BIN
  advice: Advice;      // camera settings the look recommends (preview only; not in any card file)
  lens_correction?: boolean;   // Caduceus v0.25 / OM-3 v0.21: true = keep the camera's lens vignette correction (default: off)
  film_grain?: number;         // OM-3 v0.21: the camera's grain 1 Low, 2 Med, 3 High (absent = off); not the E-P7 grain field
  split?: Split;               // OM-3 v0.26: split toning, Shadows / Highlights colour 0..11 and strength 0..5 in half steps (v0.28; absent = off)
  tone_balance?: number;       // OM-3 v0.28: Tone Balance -5..5 (- the shadow tint reaches further, + the highlight tint; absent = 0)
  halation?: number;           // OM-3 v0.28: Halation 1..5 (absent = off)
  border?: number;             // OM-3 v0.40: Border -5..5 (1..5 white, -1..-5 black; absent = none), LOOKS.BIN +48
  grain_size?: number;         // OM-3 v0.40: Grain Size 1 Fine, 3 Coarse (absent = 2 Medium); not in any card file: set on the camera
  grain_strength?: number;     // OM-3 v0.40: Film Grain 1 or 4 (absent = film_grain's 2 / 3 / 5); not in any card file: set on the camera
  film_wb?: FilmWb;            // OM-3 v0.28: the WB the camera switches to with this film (absent = Auto)
  rgb?: RgbCurves;             // OM-3 RGB curves (feature/rgb-curves): R / G / B, 5 points each, -7..7 (absent = flat); preview only, not in LOOKS.BIN yet
  mix?: number[];              // OM-3 colour mix (feature/rgb-curves): hue, strength for R, G, B, -7..7 (absent = none); preview only, not in LOOKS.BIN yet
  physical?: PhysicalParams;   // OM-3 Physical Film Engine (PHYS.BIN v1 + P{00..19}.Y33): full 81-band / isp_equiv / Instant film params
  origin?: string;     // app-only: the built-in library look this one came from (for Reset look); not exported
  lib?: string;        // app-only: fingerprint of the library values it was copied from (unmodified = still equal)
}
export interface Pack {
  schema: typeof PACK_SCHEMA;
  name: string;
  looks: Look[];
  slots: Partial<Record<SlotName, number>>;   // starter BUNDLES.BIN: slot -> look index
}

export const zeros12 = () => new Array<number>(12).fill(0);

export function blankLook(kind: 'colour' | 'mono' = 'colour', name = kind === 'mono' ? 'New Mono' : 'New Look'): Look {
  return {
    name, notes: '', kind, hue: zeros12(), light: zeros12(), sat: zeros12(), grain: 'off', wb: null, effect: null,
    vignette: 0, art_effect: 'off', tone: zeroTone(), advice: kind === 'mono' ? { mono_filter: { colour: 'none', strength: 1 } } : {},
  };
}

export const cloneLook = (l: Look): Look => JSON.parse(JSON.stringify(l));

const isObj = (v: unknown): v is Record<string, unknown> => typeof v === 'object' && v !== null && !Array.isArray(v);
const intArr = (v: unknown, what: string): number[] => {
  if (!Array.isArray(v) || v.length !== 12 || !v.every((x) => Number.isInteger(x)))
    throw new Error(`${what}: need 12 integers`);
  return [...v] as number[];
};
const int = (v: unknown, what: string, dflt = 0): number => {
  if (v === undefined) return dflt;
  if (!Number.isInteger(v)) throw new Error(`${what}: need an integer`);
  return v as number;
};
function oneOf<T extends readonly string[]>(v: unknown, list: T, what: string, dflt: T[number]): T[number] {
  if (v === undefined || v === null) return dflt;
  if (typeof v === 'string' && list === (GRAINS as readonly string[]) && grainFromName(v)) return grainFromName(v) as T[number];
  if (typeof v !== 'string' || !list.includes(v)) throw new Error(`${what}: ${JSON.stringify(v)} (use ${list.join(', ')})`);
  return v as T[number];
}

/** Structural parse of one look (types and shapes; value ranges are checked by format.validateLook). */
/** The version of one look's JSON (in share links and files, from 2026-11-09). Raised only if a setting's meaning ever
 *  changes; a new setting is just a new field (older looks read without it as off / 0). Looks without the field are 1. */
export const LOOK_SCHEMA = 'caduceus-om3-look/1';
export const LOOK_SCHEMA_V = 1;

export function parseLook(v: unknown, what = 'look'): Look {
  if (!isObj(v)) throw new Error(`${what}: must be an object`);
  if (v.schema !== undefined) {
    const m = typeof v.schema === 'string' ? /^caduceus-om3-look\/(\d+)$/.exec(v.schema) : null;
    if (!m) throw new Error(`${what}: unknown format ${JSON.stringify(v.schema)} (this app reads ${LOOK_SCHEMA})`);
    if (Number(m[1]) > LOOK_SCHEMA_V) throw new Error(`${what} was made with a newer version of the Control Panel (format ${m[1]}): reload the page to update it.`);
  }
  const kind = v.kind === 'mono' ? 'mono' : v.kind === undefined || v.kind === 'colour' ? 'colour' : null;
  if (!kind) throw new Error(`${what}: kind must be "colour" or "mono"`);
  if (typeof v.name !== 'string') throw new Error(`${what}: name must be a string`);
  let wb: Look['wb'] = null;
  if (v.wb !== undefined && v.wb !== null) {
    if (!isObj(v.wb)) throw new Error(`${what}: wb must be {"a_b": n, "g_m": n} or null`);
    wb = { a_b: int(v.wb.a_b, `${what} wb a_b`), g_m: int(v.wb.g_m, `${what} wb g_m`) };
  }
  let effect: Effect | null = null;
  if (v.effect !== undefined && v.effect !== null) {
    if (!isObj(v.effect)) throw new Error(`${what}: effect must be an object or null`);
    const type = oneOf(v.effect.type, EFFECTS, `${what} effect type`, 'none');
    if (type !== 'none') {
      effect = { type, strength: int(v.effect.strength, `${what} effect strength`, -1) };
      if (v.effect.tint !== undefined) effect.tint = oneOf(v.effect.tint, TINTS, `${what} effect tint`, 'neutral');
    }
  }
  const tone = zeroTone();
  if (v.tone !== undefined && v.tone !== null) {
    if (!isObj(v.tone)) throw new Error(`${what}: tone must be {"highlights", "shadows", "midtones", "blacks", "whites"}`);
    for (const k of Object.keys(v.tone)) if (!(TONE_KEYS as readonly string[]).includes(k)) throw new Error(`${what}: unknown tone field ${k}`);
    for (const k of TONE_KEYS) tone[k] = int(v.tone[k], `${what} tone ${k}`);
  }
  const adv: Advice = {};
  if (isObj(v.advice)) {
    const a = v.advice;
    if (isObj(a.tone)) adv.tone = { highlights: int(a.tone.highlights, 'tone'), shadows: int(a.tone.shadows, 'tone'), midtones: int(a.tone.midtones, 'tone') };
    if (a.contrast !== undefined) adv.contrast = int(a.contrast, 'contrast');
    if (a.sharpness !== undefined) adv.sharpness = int(a.sharpness, 'sharpness');
    if (isObj(a.mono_filter)) adv.mono_filter = { colour: oneOf(a.mono_filter.colour, MONO_FILTERS, 'mono filter', 'none'), strength: int(a.mono_filter.strength, 'mono filter strength', 1) };
  }
  return {
    name: v.name,
    ...(v.filmEffects !== undefined ? { filmEffects: parseFilmEffects(v.filmEffects) } : {}),
    ...(v.boxLabel !== undefined ? { boxLabel: parseLabel(v.boxLabel) } : {}),
    notes: typeof v.notes === 'string' ? v.notes : '',
    kind,
    hue: intArr(v.hue ?? zeros12(), `${what} hue`),
    light: intArr(v.light ?? zeros12(), `${what} light`),
    sat: intArr(v.sat ?? zeros12(), `${what} sat`),
    grain: oneOf(v.grain, GRAINS, `${what} grain`, 'off'),
    wb,
    effect,
    vignette: int(v.vignette, `${what} vignette`),
    art_effect: oneOf(v.art_effect, ARTS, `${what} art_effect`, 'off'),
    tone,
    advice: adv,
    ...(v.lens_correction === true ? { lens_correction: true } : {}),
    ...(Number.isInteger(v.film_grain) && (v.film_grain as number) > 0 ? { film_grain: Math.min(3, v.film_grain as number) } : {}),
    ...(parseSplit(v.split) ? { split: parseSplit(v.split) } : {}),
    ...(Number.isInteger(v.tone_balance) && v.tone_balance !== 0 ? { tone_balance: Math.max(-5, Math.min(5, v.tone_balance as number)) } : {}),
    ...(Number.isInteger(v.halation) && (v.halation as number) > 0 ? { halation: Math.min(5, v.halation as number) } : {}),
    ...(Number.isInteger(v.border) && v.border !== 0 ? { border: Math.max(-5, Math.min(5, v.border as number)) } : {}),
    ...(v.grain_size === 1 || v.grain_size === 3 ? { grain_size: v.grain_size } : {}),
    ...(v.grain_strength === 1 || v.grain_strength === 4 ? { grain_strength: v.grain_strength } : {}),
    ...(parseFilmWb(v.film_wb) ? { film_wb: parseFilmWb(v.film_wb) } : {}),
    ...(parseCurves(v.rgb) ? { rgb: parseCurves(v.rgb) } : {}),
    ...(parseMix(v.mix) ? { mix: parseMix(v.mix) } : {}),
    ...(parsePhysicalParams(v.physical) ? { physical: parsePhysicalParams(v.physical) } : {}),
    ...(typeof v.origin === 'string' ? { origin: v.origin } : {}),
    ...(typeof v.lib === 'string' ? { lib: v.lib } : {}),
  };
}

/** A `film_wb` field, or undefined when missing, Auto or malformed (Kelvin kept to the camera's range and step). */
export function parseFilmWb(v: unknown): FilmWb | undefined {
  if (!isObj(v) || typeof v.mode !== 'string' || v.mode === 'auto' || !(WB_MODES as readonly string[]).includes(v.mode)) return undefined;
  const mode = v.mode as FilmWb['mode'];
  if (mode !== 'custom') return { mode };
  const k = Number(v.kelvin);
  return { mode, kelvin: Number.isFinite(k) ? Math.max(KELVIN.lo, Math.min(KELVIN.hi, Math.round(k / KELVIN.step) * KELVIN.step)) : KELVIN.dflt };
}

/** The pack without app-only bookkeeping (Look.origin / Look.lib), for files and share links. */
export const exportable = (p: Pack): Pack => ({ ...p, looks: p.looks.map(({ origin: _o, lib: _l, ...l }) => l) });

/** Structural parse of a pack file (JSON object). Throws with a readable message. */
export function parsePack(v: unknown): Pack {
  if (!isObj(v)) throw new Error('pack: not a JSON object');
  if (v.schema !== PACK_SCHEMA) throw new Error(`pack: schema ${JSON.stringify(v.schema)} (this app reads ${PACK_SCHEMA})`);
  if (!Array.isArray(v.looks)) throw new Error('pack: "looks" must be a list');
  const looks = v.looks.map((l, i) => parseLook(l, `look ${i + 1}`));
  const slots: Pack['slots'] = {};
  if (isObj(v.slots)) {
    for (const [k, i] of Object.entries(v.slots)) {
      if (!(SLOT_NAMES as readonly string[]).includes(k)) throw new Error(`pack: unknown slot ${k}`);
      if (i === null || i === undefined) continue;
      if (!Number.isInteger(i) || (i as number) < 0 || (i as number) >= looks.length) throw new Error(`pack: slot ${k} -> bad look index`);
      slots[k as SlotName] = i as number;
    }
  }
  return { schema: PACK_SCHEMA, name: typeof v.name === 'string' ? v.name : 'My pack', looks, slots };
}
