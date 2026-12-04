#!/usr/bin/env python3
"""High-DPI Dual-Style Camera UI Asset & RLE Canvas Generator (`ui_hud_gen.py`).

Generates `ui_hud_assets.inc` for `.ext13` (~24 KB total):
  1. Two 32-entry VSC `OSD1` YCbCr+Alpha palettes (`indices 48..79`, `(tra<<24)|(Cr<<16)|(Cb<<8)|Y`):
       - `hud_pal_leica`: Wetzlar Minimalist (`#0A0A0C`, `#E2001A`, `#28CD56`, 38%/68%/13% alpha layers, AA ramps)
       - `hud_pal_film`:  Tactile Mechanical Film (`#1C1E1A` vulcanite, `#C4C5B8` titanium, `#9A7B42` brass,
                          `#85E085` Zuiko green, `#E04F2E` cinnabar, `#FFDCA2` 2700K tungsten, frosted cutouts)
  2. Six lossless PackBits + Row-Repeat Byte-RLE `OSD1` base canvases:
       - `hud_s1_lv_rle`       (900x600): Style 1 Rear LCD Live View (`800x600` clean 4:3 + `100x600` Right Tower)
       - `hud_s1_mat_rle`      (900x600): Style 1 Rear LCD `2x4` Quick Status Matrix (`OK` panel)
       - `hud_s1_evf_rle`      (800x600): Style 1 EVF Optical Brightline (38% margin + 2px Leica frame + OLED trough)
       - `hud_s1_evf_xpan_rle` (800x600): Style 1 EVF 65:24 XPan Panoramic Brightline
       - `hud_s2_lv_rle`       (900x600): Style 2 Rear LCD Form B Mechanical Drum Live View (`768x576` + `126x600` drums)
       - `hud_s2_evf_rle`      (800x600): Style 2 EVF Classic OM-1 Match-Needle + 1-13 Microprism + 1984 OM-3 Bar
  3. Supersampled 2-bit anti-aliased bitmap fonts (`font_din_22`, `font_serif_22`, `font_micro_11`) &
     compact CJK Matrix stamps (`hud_cjk_stamps`).
"""
from __future__ import annotations
import math
import struct
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw, ImageFont


FONT_SANS_BOLD = '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf'
FONT_COND_BOLD = '/usr/share/fonts/truetype/dejavu/DejaVuSansCondensed-Bold.ttf'
FONT_SERIF_BLD = '/usr/share/fonts/truetype/dejavu/DejaVuSerif-Bold.ttf'
FONT_MONO_BOLD = '/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf'


def rgb_to_vsc_pal_word(r: int, g: int, b: int, tra: int = 31) -> int:
    """Convert `(R, G, B)` + 5-bit VSC opacity `tra` (`0..31`) to `(tra<<24)|(Cr<<16)|(Cb<<8)|Y`."""
    y  = max(0, min(255, (19595 * r + 38470 * g + 7471 * b + 32768) >> 16))
    cb = max(0, min(255, ((-11056 * r - 21712 * g + 32768 * b + 32768) >> 16) + 128))
    cr = max(0, min(255, ((32768 * r - 27440 * g - 5328 * b + 32768) >> 16) + 128))
    return ((tra & 0x1F) << 24) | (cr << 16) | (cb << 8) | y


def _hex_rgb(h: str) -> tuple[int, int, int]:
    h = h.lstrip('#')
    return int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16)


def _lerp_rgb(c0: str, c1: str, t: float) -> tuple[int, int, int]:
    r0, g0, b0 = _hex_rgb(c0)
    r1, g1, b1 = _hex_rgb(c1)
    return (round(r0 + (r1 - r0) * t), round(g0 + (g1 - g0) * t), round(b0 + (b1 - b0) * t))


def build_palettes() -> tuple[bytes, bytes, list[tuple[int, int, int, int]], list[tuple[int, int, int, int]]]:
    """Build 32-entry VSC OSD1 palettes (`indices 48..79`) for Style 1 (Leica) and Style 2 (Film)."""
    p1: list[tuple[int, int, int, int]] = [
        (*_hex_rgb('#030305'), 31),  # 48: EVF OLED pure-black bottom trough / M11 Status jet black
        (*_hex_rgb('#0A0A0C'), 31),  # 49: Rear LCD Right Telemetry Tower & M11 tile interior matte black
        (*_hex_rgb('#2E333A'), 31),  # 50: Leica M11 Status Screen frosted gunmetal-slate card
        (*_hex_rgb('#23272E'), 31),  # 51: Leica M11 EV pill box subtle recessed slate
        (*_hex_rgb('#222229'), 31),  # 52: Hairline border / grid divider
        (*_hex_rgb('#32323C'), 31),  # 53: Minor tick / battery shell
        (*_hex_rgb('#26090F'), 31),  # 54: Active M11 Tile dark-crimson fill
        (*_hex_rgb('#4A525E'), 31),  # 55: Leica M11 Slate Card subtle bevel highlight
        (*_lerp_rgb('#0C0C10', '#F5F5F7', 0.35), 31),  # 56: White AA 1
        (*_lerp_rgb('#0C0C10', '#F5F5F7', 0.70), 31),  # 57: White AA 2
        (*_hex_rgb('#F5F5F7'), 31),                    # 58: White AA 3 (full ink)
        (*_lerp_rgb('#0C0C10', '#767682', 0.35), 31),  # 59: Grey AA 1
        (*_lerp_rgb('#0C0C10', '#767682', 0.70), 31),  # 60: Grey AA 2
        (*_hex_rgb('#767682'), 31),                    # 61: Grey AA 3 (full ink)
        (*_lerp_rgb('#0C0C10', '#E2001A', 0.36), 31),  # 62: Red AA 1
        (*_lerp_rgb('#0C0C10', '#E2001A', 0.72), 31),  # 63: Red AA 2
        (*_hex_rgb('#E2001A'), 31),                    # 64: Red AA 3 (full ink)
        (*_lerp_rgb('#060608', '#28CD56', 0.36), 31),  # 65: Green AA 1
        (*_lerp_rgb('#060608', '#28CD56', 0.72), 31),  # 66: Green AA 2
        (*_hex_rgb('#28CD56'), 31),                    # 67: Green AA 3 (full ink)
        (*_lerp_rgb('#F5F5F7', '#0A0A0C', 0.50), 31),  # 68: Dark-on-white AA mid
        (*_hex_rgb('#0A0A0C'), 31),                    # 69: Dark-on-white full
        (0, 0, 0, 12),                                 # 70: 38.7% EVF rangefinder outer dim margin
        (0, 0, 0, 21),                                 # 71: 67.7% XPan 65:24 mask
        (245, 245, 247, 4),                            # 72: 12.9% rule-of-thirds subtle hairline
        (0, 0, 0, 11),                                 # 73: 35.5% micro-histogram translucent backing
        (*_hex_rgb('#F5F5F7'), 29),                    # 74: 93.5% optical brightline white
        (*_lerp_rgb('#22090D', '#F06470', 0.45), 31),  # 75: Coral AA 1
        (*_hex_rgb('#F06470'), 31),                    # 76: Coral AA 3 (active crimson subtitle)
        (*_lerp_rgb('#22090D', '#F5F5F7', 0.55), 31),  # 77: White-on-crimson AA mid
        (*_hex_rgb('#F0AE2C'), 31),                    # 78: Leica M11 Warm Amber (EV needle & battery fill)
        (*_hex_rgb('#A6A6B2'), 31),                    # 79: Secondary bright silver label & M11 tile outline
    ]
    assert len(p1) == 32

    p2: list[tuple[int, int, int, int]] = [
        (*_hex_rgb('#090A08'), 31),  # 48: Deep mechanical drum recess / EVF prism housing
        (*_hex_rgb('#131511'), 31),  # 49: Drum curvature shadow
        (*_hex_rgb('#1C1E1A'), 31),  # 50: Vulcanite leatherette base
        (*_hex_rgb('#272A24'), 31),  # 51: Vulcanite highlight / outer bevel
        (*_hex_rgb('#3B3E36'), 31),  # 52: Machined window inner rim / LCD segment off
        (*_hex_rgb('#7C8076'), 31),  # 53: Brushed titanium / knurled grip mid-silver
        (*_hex_rgb('#C4C5B8'), 31),  # 54: Champagne-titanium crest / knurled highlight
        (*_hex_rgb('#5E4A25'), 31),  # 55: Seasoned brass shadow chamfer
        (*_hex_rgb('#94763E'), 31),  # 56: Seasoned brass mid-bevel
        (*_hex_rgb('#CBA65C'), 31),  # 57: Seasoned brass specular crest
        (*_lerp_rgb('#0B0C0A', '#F5EEDC', 0.35), 31),  # 58: Ivory AA 1
        (*_lerp_rgb('#0B0C0A', '#F5EEDC', 0.70), 31),  # 59: Ivory AA 2
        (*_hex_rgb('#F5EEDC'), 31),                    # 60: Ivory AA 3 (full ink)
        (*_lerp_rgb('#121310', '#858378', 0.48), 31),  # 61: Muted AA mid
        (*_hex_rgb('#858378'), 31),                    # 62: Muted full
        (*_lerp_rgb('#0B0C0A', '#85E085', 0.36), 31),  # 63: Zuiko Green AA 1
        (*_lerp_rgb('#0B0C0A', '#85E085', 0.72), 31),  # 64: Zuiko Green AA 2
        (*_hex_rgb('#85E085'), 31),                    # 65: Zuiko Green AA 3
        (*_lerp_rgb('#0B0C0A', '#E04F2E', 0.36), 31),  # 66: Cinnabar AA 1
        (*_lerp_rgb('#0B0C0A', '#E04F2E', 0.72), 31),  # 67: Cinnabar AA 2
        (*_hex_rgb('#E04F2E'), 31),                    # 68: Cinnabar AA 3
        (*_hex_rgb('#241B0E'), 31),                    # 69: 2700K tungsten backlit window base
        (*_lerp_rgb('#241B0E', '#FFDCA2', 0.52), 31),  # 70: 2700K tungsten AA mid
        (*_hex_rgb('#FFDCA2'), 31),                    # 71: 2700K tungsten full glow
        (*_hex_rgb('#DF8C34'), 31),                    # 72: Film rebate / spot amber
        (18, 20, 18, 18),                              # 73: 58% frosted OM-1 left match-needle cutout
        (14, 15, 13, 23),                              # 74: 74% frosted darkroom pill backing
        (245, 238, 220, 15),                           # 75: 48% OM 1-13 optical reticle etching light
        (0, 0, 0, 11),                                 # 76: 35% OM 1-13 optical reticle shadow rim
        (*_hex_rgb('#3A2C17'), 31),                    # 77: Prism window inner warm bevel
        (*_lerp_rgb('#241B0E', '#FFDCA2', 0.25), 31),  # 78: 2700K tungsten AA low
        (*_hex_rgb('#B5B2A2'), 31),                    # 79: Bright engraved titanium ink
    ]
    assert len(p2) == 32

    b1 = b''.join(struct.pack('<I', rgb_to_vsc_pal_word(r, g, b, t)) for r, g, b, t in p1)
    b2 = b''.join(struct.pack('<I', rgb_to_vsc_pal_word(r, g, b, t)) for r, g, b, t in p2)
    return b1, b2, p1, p2


def stamp_aa_text(
    canvas: np.ndarray,
    x: int,
    y: int,
    text: str,
    font_path: str,
    size_px: int,
    ramp: tuple[int, int, int],
    anchor: str = 'lt',
    font_index: int = 0,
) -> tuple[int, int]:
    """Render supersampled 4x text onto an 8-bit OSD1 index `canvas` using a 3-color AA `ramp`."""
    if not text:
        return (0, 0)
    S = 4
    f = ImageFont.truetype(font_path, size_px * S, index=font_index)
    text_w = int(math.ceil(f.getlength(text))) + size_px * S * 2
    tmp_w = max(512, text_w * 2)
    tmp_h = size_px * S * 4
    im = Image.new('L', (tmp_w, tmp_h), 0)
    d = ImageDraw.Draw(im)
    ox, oy = tmp_w // 2, tmp_h // 2
    d.text((ox, oy), text, font=f, fill=255, anchor=anchor)
    arr = np.asarray(im)
    ys, xs = np.nonzero(arr > 8)
    if len(xs) == 0:
        return (0, 0)
    x0 = (int(xs.min()) // S) * S
    y0 = (int(ys.min()) // S) * S
    x1 = ((int(xs.max()) + S) // S) * S
    y1 = ((int(ys.max()) + S) // S) * S
    crop = im.crop((x0, y0, x1, y1))
    dw, dh = (x1 - x0) // S, (y1 - y0) // S
    small = np.asarray(crop.resize((dw, dh), Image.Resampling.LANCZOS))
    dx = x + (x0 - ox) // S
    dy = y + (y0 - oy) // S
    H, W = canvas.shape
    for py in range(dh):
        cy = dy + py
        if not (0 <= cy < H):
            continue
        row = small[py]
        for px in range(dw):
            cx = dx + px
            if not (0 <= cx < W):
                continue
            v = int(row[px])
            if v >= 196:
                canvas[cy, cx] = ramp[2]
            elif v >= 112:
                canvas[cy, cx] = ramp[1]
            elif v >= 42:
                canvas[cy, cx] = ramp[0]
    return (dw, dh)


def _fill_rect(c: np.ndarray, x0: int, y0: int, x1: int, y1: int, idx: int) -> None:
    c[max(0, y0):min(c.shape[0], y1 + 1), max(0, x0):min(c.shape[1], x1 + 1)] = idx


def _stroke_rect(c: np.ndarray, x0: int, y0: int, x1: int, y1: int, idx: int, thick: int = 1) -> None:
    for t in range(thick):
        _fill_rect(c, x0 + t, y0 + t, x1 - t, y0 + t, idx)
        _fill_rect(c, x0 + t, y1 - t, x1 - t, y1 - t, idx)
        _fill_rect(c, x0 + t, y0 + t, x0 + t, y1 - t, idx)
        _fill_rect(c, x1 - t, y0 + t, x1 - t, y1 - t, idx)


def build_s1_lv_canvas() -> np.ndarray:
    """Screen 1A: Style 1 Rear LCD (`900 x 600`) Wetzlar Minimalist Live View."""
    c = np.zeros((600, 900), dtype=np.uint8)
    for gx in (266, 533):
        _fill_rect(c, gx, 20, gx, 579, 72)
    for gy in (200, 400):
        _fill_rect(c, 20, gy, 779, gy, 72)
    L = 16
    for cx, cy, sx, sy in ((20, 20, 1, 1), (779, 20, -1, 1), (20, 579, 1, -1), (779, 579, -1, -1)):
        x_a, x_b = sorted((cx, cx + sx * L))
        y_a, y_b = sorted((cy, cy + sy * 1))
        _fill_rect(c, x_a, y_a, x_b, y_b, 58)
        x_a, x_b = sorted((cx, cx + sx * 1))
        y_a, y_b = sorted((cy, cy + sy * L))
        _fill_rect(c, x_a, y_a, x_b, y_b, 58)
    # Bottom-left micro histogram frame (x=24..108, y=544..578)
    _fill_rect(c, 24, 544, 108, 578, 73)
    _fill_rect(c, 26, 548, 26, 575, 60)
    _fill_rect(c, 26, 575, 105, 575, 60)

    # Right 100x600 Independent Telemetry Tower (x=800..899)
    _fill_rect(c, 800, 0, 899, 599, 49)
    _fill_rect(c, 800, 0, 800, 599, 52)
    _fill_rect(c, 831, 22, 869, 52, 58)
    c[22, 831] = c[22, 869] = c[52, 831] = c[52, 869] = 56
    GREY_RAMP = (59, 60, 61)
    stamp_aa_text(c, 850, 160, 'APERTURE', FONT_COND_BOLD, 10, GREY_RAMP, anchor='mt')
    stamp_aa_text(c, 850, 242, 'SHUTTER',  FONT_COND_BOLD, 10, GREY_RAMP, anchor='mt')
    stamp_aa_text(c, 850, 324, 'ISO',      FONT_COND_BOLD, 10, GREY_RAMP, anchor='mt')

    for i in range(13):
        ty = 414 + i * 6
        major = (i % 3 == 0)
        w_tick = 11 if major else 6
        idx = 57 if i == 6 else (60 if major else 53)
        _fill_rect(c, 824, ty, 824 + w_tick - 1, ty + (1 if i == 6 else 0), idx)

    _fill_rect(c, 824, 554, 876, 554, 52)
    _stroke_rect(c, 835, 565, 862, 577, 60, 1)
    _fill_rect(c, 863, 568, 865, 574, 60)
    _fill_rect(c, 838, 568, 856, 574, 58)
    return c


def _draw_rounded_box(
    c: np.ndarray,
    x0: int,
    y0: int,
    x1: int,
    y1: int,
    r: int,
    fill_idx: int,
    border_idx: int | None = None,
    border_w: int = 1,
) -> None:
    """Draw a crisp rounded rectangle on an indexed 8-bit OSD1 canvas."""
    w = x1 - x0 + 1
    h = y1 - y0 + 1
    im = Image.new('L', (w, h), 0)
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([0, 0, w - 1, h - 1], radius=r, fill=255)
    mask = np.array(im) >= 128
    c[y0 : y1 + 1, x0 : x1 + 1][mask] = fill_idx
    if border_idx is not None and border_w > 0:
        im_b = Image.new('L', (w, h), 0)
        db = ImageDraw.Draw(im_b)
        db.rounded_rectangle([0, 0, w - 1, h - 1], radius=r, outline=255, width=border_w)
        bmask = np.array(im_b) >= 128
        c[y0 : y1 + 1, x0 : x1 + 1][bmask] = border_idx


def build_s1_mat_canvas(zh_font: str) -> np.ndarray:
    """Screen 1B: Style 1 Rear LCD (`900 x 600`) Leica M11-Inspired Super Control Panel.
    3-Zone Wetzlar Hierarchy:
      1) Top jet-black status strip (`y=0..62`): SD card icon + free shots + amber battery indicator
      2) Center frosted-slate telemetry card (`x=34..865, y=64..348`): `-3..0..+3` precision EV meter
         + 5 big exposure readouts (`MODE | F | S | ISO | [EV]`)
      3) Bottom `2 x 6` rounded-outline Leica quick-control tile grid (`y=370..556`)
    """
    c = np.full((600, 900), 48, dtype=np.uint8)  # Pure OLED jet black (#030305)

    # --- ZONE 1: Top Jet-Black Status Strip (y=0..62) ---
    # Miniature SD card icon (x=40..56, y=20..42, notched top-right)
    _stroke_rect(c, 40, 20, 56, 42, 58, 2)
    _fill_rect(c, 52, 20, 56, 24, 48)
    _fill_rect(c, 51, 20, 52, 21, 58)
    _fill_rect(c, 53, 22, 54, 23, 58)
    _fill_rect(c, 55, 24, 56, 25, 58)
    for px in (44, 48):
        _fill_rect(c, px, 24, px, 29, 79)
    # Miniature battery icon (top-right x=812..856, y=21..41, M11 warm amber charge bar)
    _draw_rounded_box(c, 812, 21, 855, 41, r=3, fill_idx=48, border_idx=58, border_w=2)
    _fill_rect(c, 856, 26, 860, 36, 58)
    _fill_rect(c, 817, 25, 845, 37, 78)  # Glowing Leica M11 warm amber fill!

    # --- ZONE 2: Center Frosted-Slate Exposure Card (x=34..865, y=64..348) ---
    _draw_rounded_box(c, 34, 64, 865, 348, r=12, fill_idx=50, border_idx=55, border_w=1)

    # Precision Leica Exposure Scale (-3 .. 0 .. +3 in 1/3 EV = 19 ticks, pitch=26px, 0 at x=450)
    SLATE_WHITE = (55, 57, 58)
    SLATE_SILVER = (55, 79, 79)
    for i in range(-9, 10):
        tx = 450 + i * 26
        major = (i % 3 == 0)
        if major:
            _fill_rect(c, tx - 1, 102, tx, 122, 58)
            _fill_rect(c, tx - 1, 126, tx, 130, 79)
        else:
            _fill_rect(c, tx - 1, 110, tx, 122, 79)
    for stop, lbl in ((-3, '-3'), (-2, '2'), (-1, '1'), (0, '0'), (1, '1'), (2, '2'), (3, '3+')):
        tx = 450 + stop * 78
        stamp_aa_text(c, tx, 148, lbl, FONT_COND_BOLD, 15, SLATE_WHITE, anchor='mt')

    # Iconic rounded-outline [ EV ] box on the right of the slate card (x=708..832, y=202..274)
    _draw_rounded_box(c, 708, 202, 832, 274, r=9, fill_idx=51, border_idx=79, border_w=2)

    # 5 Exposure captions under the live readouts
    for cx, cap in ((108, 'MODE'), (250, 'F'), (418, 'S'), (590, 'ISO'), (770, 'EV')):
        stamp_aa_text(c, cx, 294, cap, FONT_COND_BOLD, 13, SLATE_SILVER, anchor='mt')

    # --- ZONE 3: Bottom 2 x 6 Rounded-Outline Leica Quick Tile Grid (y=370..556) ---
    col_x = (36, 176, 316, 456, 596, 736)
    row_y = (370, 470)
    for ry in row_y:
        for rx in col_x:
            _draw_rounded_box(c, rx, ry, rx + 127, ry + 85, r=8, fill_idx=49, border_idx=79, border_w=1)

    # Subtle bottom control legend
    GREY = (59, 60, 61)
    stamp_aa_text(
        c, 450, 580,
        '方向 / 触摸 选格   ·   OK / 拨轮 改参   ·   INFO / 半按快门 / 点顶栏 退出',
        zh_font, 12, GREY, anchor='mm', font_index=2,
    )
    return c


def build_s2_mat_canvas(zh_font: str) -> np.ndarray:
    """Screen 2M: Style 2 Rear LCD (`900 x 600`) Skeuomorphic Mechanical Film Super Control Panel.
    Cohesive Vulcanite + Seasoned Brass + 2700K Tungsten aesthetic using `hud_pal_film` (`p2`),
    with the exact same 3-Zone & `2 x 6` tile hitboxes as Screen 1B so D-pad/OK/Dials/Touch match 1:1.
    """
    c = np.full((600, 900), 50, dtype=np.uint8)  # Vulcanite leatherette matte base (#1C1E1A)

    # --- ZONE 1: Top Anodized Obsidian-Brass Status Bar (y=0..60) ---
    _fill_rect(c, 0, 0, 899, 57, 48)
    _fill_rect(c, 0, 58, 899, 58, 56)   # Seasoned brass hairline
    _fill_rect(c, 0, 59, 899, 59, 55)   # Brass shadow bevel
    # Miniature ivory SD card icon (x=40..56, y=19..41)
    _stroke_rect(c, 40, 19, 56, 41, 60, 2)
    _fill_rect(c, 52, 19, 56, 23, 48)
    _fill_rect(c, 51, 19, 52, 20, 60)
    _fill_rect(c, 53, 21, 54, 22, 60)
    _fill_rect(c, 55, 23, 56, 24, 60)
    for px in (44, 48):
        _fill_rect(c, px, 23, px, 28, 79)
    # Miniature battery icon (top-right x=812..856, y=20..40, warm film-rebate amber fill)
    _draw_rounded_box(c, 812, 20, 855, 40, r=3, fill_idx=48, border_idx=60, border_w=2)
    _fill_rect(c, 856, 25, 860, 35, 60)
    _fill_rect(c, 817, 24, 845, 36, 72)  # Film rebate warm amber (#DF8C34)

    # --- ZONE 2: Center Warm Vulcanite-Brass Optical Meter Card (x=34..865, y=64..348) ---
    _draw_rounded_box(c, 34, 64, 865, 348, r=12, fill_idx=51, border_idx=56, border_w=2)
    _draw_rounded_box(c, 36, 66, 863, 346, r=10, fill_idx=51, border_idx=55, border_w=1)

    # Precision Mechanical Exposure Scale (-3 .. 0 .. +3 in 1/3 EV = 19 ticks, pitch=26px, 0 at x=450)
    IVORY = (58, 59, 60)
    TITAN = (61, 62, 79)
    for i in range(-9, 10):
        tx = 450 + i * 26
        major = (i % 3 == 0)
        if major:
            _fill_rect(c, tx - 1, 102, tx, 122, 60)
            _fill_rect(c, tx - 1, 126, tx, 130, 57 if i == 0 else 79)
        else:
            _fill_rect(c, tx - 1, 110, tx, 122, 79)
    for stop, lbl in ((-3, '-3'), (-2, '2'), (-1, '1'), (0, '0'), (1, '1'), (2, '2'), (3, '3+')):
        tx = 450 + stop * 78
        stamp_aa_text(c, tx, 148, lbl, FONT_SERIF_BLD, 15, IVORY, anchor='mt')

    # Recessed dark obsidian [ EV ] mechanical window with brass bezel (x=708..832, y=202..274)
    _draw_rounded_box(c, 708, 202, 832, 274, r=9, fill_idx=48, border_idx=57, border_w=2)

    # 5 Exposure captions under the live readouts
    for cx, cap in ((108, 'MODE'), (250, 'F'), (418, 'S'), (590, 'ISO'), (770, 'EV')):
        stamp_aa_text(c, cx, 294, cap, FONT_COND_BOLD, 13, TITAN, anchor='mt')

    # --- ZONE 3: Bottom 2 x 6 Tactile Mechanical Film Tiles (y=370..556, identical hitboxes!) ---
    col_x = (36, 176, 316, 456, 596, 736)
    row_y = (370, 470)
    for ry in row_y:
        for rx in col_x:
            _draw_rounded_box(c, rx, ry, rx + 127, ry + 85, r=8, fill_idx=49, border_idx=53, border_w=1)

    # Subtle bottom control legend
    stamp_aa_text(
        c, 450, 580,
        '方向 / 触摸 选格   ·   OK / 拨轮 改参   ·   INFO / 半按快门 / 点顶栏 退出',
        zh_font, 12, TITAN, anchor='mm', font_index=2,
    )
    return c


def build_s1_evf_canvas(xpan: bool = False) -> np.ndarray:
    """Screen 1C: Style 1 EVF (`800 x 600` -> `1024 x 768`) Optical Brightline + OLED Prism Trough."""
    c = np.zeros((600, 800), dtype=np.uint8)
    if not xpan:
        _fill_rect(c, 0,   0,   799, 35,  70)
        _fill_rect(c, 0,   520, 799, 555, 70)
        _fill_rect(c, 0,   36,  51,  519, 70)
        _fill_rect(c, 748, 36,  799, 519, 70)
        _stroke_rect(c, 52, 36, 747, 519, 74, 2)
        _fill_rect(c, 392, 36, 408, 37, 70)
        _fill_rect(c, 399, 38, 400, 45, 74)
        _fill_rect(c, 52, 271, 53, 285, 70)
        _fill_rect(c, 746, 271, 747, 285, 70)
        for gx in (72, 726):
            _fill_rect(c, gx, 36, gx + 3, 37, 70)
            _fill_rect(c, gx, 518, gx + 3, 519, 70)
        _fill_rect(c, 362, 518, 438, 519, 67)
        stamp_aa_text(c, 66, 498, '35mm · RAW', FONT_COND_BOLD, 11, (59, 60, 79), anchor='lt')
    else:
        _fill_rect(c, 0, 0,   799, 147, 71)
        _fill_rect(c, 0, 411, 799, 555, 71)
        _fill_rect(c, 0, 148, 27,  410, 70)
        _fill_rect(c, 772, 148, 799, 410, 70)
        _stroke_rect(c, 28, 148, 771, 410, 74, 2)
        _fill_rect(c, 399, 150, 400, 157, 74)
        _fill_rect(c, 362, 409, 438, 410, 67)
        _fill_rect(c, 28, 122, 186, 142, 64)
        stamp_aa_text(c, 107, 126, '65 : 24 · XPAN STITCH', FONT_COND_BOLD, 11, (63, 57, 58), anchor='mt')

    _fill_rect(c, 0, 556, 799, 599, 48)
    _fill_rect(c, 0, 556, 799, 556, 52)
    _stroke_rect(c, 72, 566, 98, 590, 57, 1)
    stamp_aa_text(c, 368, 573, '-2', FONT_COND_BOLD, 10, (59, 60, 61), anchor='rt')
    stamp_aa_text(c, 512, 573, '+2', FONT_COND_BOLD, 10, (59, 60, 61), anchor='lt')
    for i in range(13):
        tx = 376 + i * 10
        major = (i % 3 == 0)
        th = 10 if major else 4
        ty0 = 578 - th // 2
        _fill_rect(c, tx, ty0, tx, ty0 + th - 1, 58 if i == 6 else (60 if major else 53))
    return c


def build_s2_lv_canvas() -> np.ndarray:
    """Screen 2B: Style 2 Rear LCD (`900 x 600`) Form B Mechanical Drum Live View."""
    c = np.zeros((600, 900), dtype=np.uint8)
    # Left 774x600 Framed 4:3 Live View Bezel (live image at x=4..771, y=12..587)
    _fill_rect(c, 0, 0,   773, 10,  49)
    _fill_rect(c, 0, 589, 773, 599, 49)
    _fill_rect(c, 0, 11,  2,   588, 49)
    _fill_rect(c, 773, 11, 773, 588, 49)
    _stroke_rect(c, 3, 11, 772, 588, 56, 1)
    _fill_rect(c, 18, 550, 224, 576, 74)
    _stroke_rect(c, 18, 550, 224, 576, 55, 1)

    # Right 126x600 Mechanical Drum Sidebar (x=774..899) with clean vulcanite recessed trim
    _fill_rect(c, 774, 0, 899, 599, 50)
    _fill_rect(c, 774, 0, 774, 599, 48)
    _fill_rect(c, 775, 0, 775, 599, 56)
    _fill_rect(c, 776, 0, 776, 599, 49)
    _stroke_rect(c, 779, 6, 895, 593, 49, 1)

    def drum_housing(y0: int, y1: int, header: str, ptr_y: int | None) -> None:
        _fill_rect(c, 785, y0, 889, y1, 48)
        _stroke_rect(c, 784, y0 - 1, 890, y1 + 1, 52, 1)
        _fill_rect(c, 785, y1 + 1, 889, y1 + 1, 51)
        _fill_rect(c, 786, y0 + 18, 888, y0 + 28, 49)
        _fill_rect(c, 786, y1 - 12, 888, y1 - 2,  49)
        _fill_rect(c, 786, y0 + 17, 888, y0 + 17, 52)
        stamp_aa_text(c, 837, y0 + 4, header, FONT_COND_BOLD, 10, (61, 62, 79), anchor='mt')
        if ptr_y is not None:
            for dx in range(6):
                _fill_rect(c, 879 + dx, ptr_y - dx // 2, 879 + dx, ptr_y + dx // 2, 68)

    # Window 1: Knurled Mode Dial [ M ] (y=20..70)
    _fill_rect(c, 785, 20, 889, 70, 53)
    _stroke_rect(c, 784, 19, 890, 71, 48, 1)
    for kx in range(787, 803, 3):
        _fill_rect(c, kx, 22, kx, 68, 54)
        _fill_rect(c, kx + 1, 22, kx + 1, 68, 49)
    for kx in range(873, 888, 3):
        _fill_rect(c, kx, 22, kx, 68, 54)
        _fill_rect(c, kx + 1, 22, kx + 1, 68, 49)
    _fill_rect(c, 804, 23, 870, 67, 48)
    _stroke_rect(c, 804, 23, 870, 67, 52, 1)

    drum_housing(98,  208, 'APERTURE f/', 160)
    drum_housing(226, 336, 'SHUTTER SEC', 288)
    drum_housing(354, 430, 'ASA / ISO',   400)

    # Window 5: Galvanometer Needle Meter (y=448..540)
    _fill_rect(c, 785, 448, 889, 540, 48)
    _stroke_rect(c, 784, 447, 890, 541, 52, 1)
    stamp_aa_text(c, 837, 452, 'METER', FONT_COND_BOLD, 10, (61, 62, 79), anchor='mt')
    px_c, py_c, rad = 837, 534, 44
    for deg in range(-36, 37, 6):
        ang = math.radians(deg - 90)
        r_in = rad - (6 if deg % 18 == 0 else 3)
        for rr in range(r_in, rad + 1):
            ax = round(px_c + rr * math.cos(ang))
            ay = round(py_c + rr * math.sin(ang))
            if 788 <= ax <= 886 and 468 <= ay <= 536:
                c[ay, ax] = 68 if deg < -18 else (60 if deg == 0 else 62)
    stamp_aa_text(c, 797, 498, '+', FONT_COND_BOLD, 11, (66, 67, 68), anchor='mm')
    stamp_aa_text(c, 877, 498, '-', FONT_COND_BOLD, 11, (61, 62, 60), anchor='mm')
    for dy in range(-4, 5):
        for dx in range(-5, 6):
            if dx * dx + dy * dy <= 20 and 448 <= py_c + dy <= 539:
                c[py_c + dy, px_c + dx] = 57 if dy < 0 else 56

    stamp_aa_text(c, 786, 566, 'EXP', FONT_COND_BOLD, 11, (61, 62, 79), anchor='lt')
    _fill_rect(c, 832, 558, 888, 586, 48)
    _stroke_rect(c, 831, 557, 889, 587, 56, 2)
    return c


def build_s2_fback_canvas(zh_font: str) -> np.ndarray:
    """Screen 2A: Style 2 Rear LCD (`900 x 600`) Form A Film Gate & Memo Pocket (`OSD1` layer).
    Leaves TWO transparent (`0`) windows:
      - `(36, 102) .. (231, 311)` (`196 x 210` px): True-color `IMG2` Torn Cardboard Film Box Tab!
      - `(298, 94) .. (871, 523)` (`574 x 430` px): Live `IMG1` 4:3 Camera Sensor Feed!
    """
    c = np.full((600, 900), 50, dtype=np.uint8)  # Vulcanite leatherette base (#1C1E1A)

    # 1. Brushed Champagne-Titanium Top Plate (y=0..46)
    _fill_rect(c, 0, 0,  899, 1,  79)
    _fill_rect(c, 0, 2,  899, 38, 54)
    _fill_rect(c, 0, 39, 899, 44, 53)
    _fill_rect(c, 0, 45, 899, 47, 48)
    # Left & Right machined slotted screws (cx=24, cy=23 and cx=876, cy=23)
    for sx in (24, 876):
        for dy in range(-7, 8):
            for dx in range(-7, 8):
                d2 = dx * dx + dy * dy
                if d2 <= 49:
                    c[23 + dy, sx + dx] = 53 if d2 >= 34 else 54
        _fill_rect(c, sx - 5, 22, sx + 5, 24, 48)
    # Engraved top-plate inscriptions
    DARK_ENG = (52, 49, 48)
    stamp_aa_text(c, 44,  23, 'OM-3 · MECHANICAL FILM BACK', FONT_COND_BOLD, 13, DARK_ENG, anchor='lm')
    stamp_aa_text(c, 856, 23, '81-BAND C-41',                FONT_COND_BOLD, 11, DARK_ENG, anchor='rm')

    # Vertical seam between Left Door (0..265) and Right Film Transport Gate (266..899)
    _fill_rect(c, 265, 48, 265, 599, 48)
    _fill_rect(c, 266, 48, 266, 599, 52)
    _fill_rect(c, 0, 595, 899, 599, 48)

    # 2. Left Door: Brushed Stainless Steel FILM MEMO HOLDER (x=20..247, y=72..328)
    _fill_rect(c, 18, 70, 249, 330, 48)
    _fill_rect(c, 20, 72, 247, 328, 53)
    _stroke_rect(c, 20, 72, 247, 328, 54, 1)
    _fill_rect(c, 21, 327, 246, 328, 52)
    stamp_aa_text(c, 134, 86, 'FILM MEMO HOLDER', FONT_COND_BOLD, 10, (51, 49, 48), anchor='mm')
    # Inner dark pocket recess + transparent cutout (36..231, 102..311) for IMG2 true-color box tab!
    _fill_rect(c, 32, 98, 235, 315, 48)
    _fill_rect(c, 36, 102, 231, 311, 0)
    # Semicircular thumb-pull notch at bottom center of steel frame (cx=134, cy=324, r=14)
    for dy in range(-12, 5):
        for dx in range(-15, 16):
            if dx * dx + dy * dy <= 196 and 312 <= 324 + dy <= 328:
                c[324 + dy, 134 + dx] = 48

    # 3. Left Door: Brass Loupe Frame Counter (y=396..512)
    stamp_aa_text(c, 26, 422, 'FRAME',    FONT_COND_BOLD, 11, (61, 62, 79), anchor='lt')
    stamp_aa_text(c, 26, 440, '已拍张数', zh_font,        14, (58, 59, 60), anchor='lt', font_index=2)
    stamp_aa_text(c, 26, 466, 'EXP ·',    FONT_COND_BOLD, 11, (66, 67, 68), anchor='lt')
    # Circular Seasoned Brass Loupe Bezel (cx=190, cy=452, r=38)
    lx, ly = 190, 452
    for dy in range(-41, 42):
        for dx in range(-41, 42):
            d = math.hypot(dx, dy)
            if d <= 33.5:
                c[ly + dy, lx + dx] = 48
            elif d <= 36.5:
                c[ly + dy, lx + dx] = 57 if (dx + dy) < 0 else 55
            elif d <= 39.0:
                c[ly + dy, lx + dx] = 56
            elif d <= 40.5:
                c[ly + dy, lx + dx] = 48
    # Cinnabar top index triangle inside loupe
    for ty_i in range(6):
        _fill_rect(c, lx - (5 - ty_i), ly - 29 + ty_i, lx + (5 - ty_i), ly - 29 + ty_i, 68)
    stamp_aa_text(c, lx, ly + 18, 'S··12··36', FONT_COND_BOLD, 9, (61, 62, 79), anchor='mm')

    # Bottom Darkroom Ready Status Row (y=558..582)
    for dy in range(-4, 5):
        for dx in range(-4, 5):
            if dx * dx + dy * dy <= 18:
                c[569 + dy, 28 + dx] = 72
    stamp_aa_text(c, 38,  569, '暗房就绪',     zh_font, 12, (61, 62, 79), anchor='lm', font_index=2)
    stamp_aa_text(c, 244, 569, 'OK长按: 滤镜', zh_font, 12, (61, 62, 79), anchor='rm', font_index=2)

    # 4. Right Gate: 35mm Sprocket Holes + Amber Rebate + Seasoned Brass 4:3 Chamfer
    _fill_rect(c, 267, 48, 899, 594, 49)
    # 6 top & 6 bottom 35mm film perforations (centered over gate x=440..720)
    for k in range(6):
        px0 = 456 + k * 42
        for py0, py1 in ((60, 73), (544, 557)):
            _fill_rect(c, px0, py0, px0 + 18, py1, 48)
            _stroke_rect(c, px0, py0, px0 + 18, py1, 52, 1)
    # Bottom static film rebate markings
    AMBER = (78, 70, 72)
    stamp_aa_text(c, 300, 551, 'SAFETY FILM', FONT_MONO_BOLD, 11, AMBER, anchor='lm')
    stamp_aa_text(c, 870, 551, '> 81nm LUT',  FONT_MONO_BOLD, 11, AMBER, anchor='rm')

    # Multi-step Seasoned Brass Pressure-Plate Chamfer around live 4:3 window (298, 94 .. 871, 523)
    _stroke_rect(c, 290, 86, 879, 531, 48, 2)
    _stroke_rect(c, 292, 88, 877, 529, 55, 2)
    _stroke_rect(c, 294, 90, 875, 527, 57, 2)
    _stroke_rect(c, 296, 92, 873, 525, 56, 2)
    _fill_rect(c, 298, 94, 871, 523, 0)  # Transparent window for live 4:3 IMG1!
    return c


def add_procedural_1_13_reticle(c: np.ndarray) -> None:
    """Draw the exact procedural OM 1-13 dual-ring microprism reticle (matching `ui_hud.s` runtime loop)."""
    cx, cy = 400, 272
    # r_in = 42 (r^2 = 1764), r_out = 76 (r^2 = 5776)
    for dy in range(-78, 79):
        y = cy + dy
        for dx in range(-78, 79):
            x = cx + dx
            d2 = dx * dx + dy * dy
            if 1700 <= d2 <= 1830 or 5660 <= d2 <= 5895:
                c[y, x] = 75
            elif 5896 <= d2 <= 6040:
                c[y, x] = 76
            elif 1920 < d2 < 5520:
                if ((x + y) & 7) == 0 or ((x - y) & 7) == 0:
                    c[y, x] = 75 if ((x + y) & 15) == 0 else 76
    _fill_rect(c, cx - 40, cy, cx + 40, cy, 75)
    _fill_rect(c, cx - 40, cy + 1, cx + 40, cy + 1, 76)
    _fill_rect(c, cx, cy - 86, cx, cy - 78, 75)
    _fill_rect(c, cx, cy + 78, cx, cy + 86, 75)


def build_s2_evf_canvas(zh_font: str) -> np.ndarray:
    """Screen 2C: Style 2 EVF (`800 x 600` -> `1024 x 768`) OM-1 Match-Needle + 1984 OM-3 Bar.
    (Note: Center 1-13 microprism reticle is drawn procedurally by `hud_draw_1_13_reticle` after RLE unpack,
    saving ~24 KB of ROM while keeping pixel-identical output!)
    """
    c = np.zeros((600, 800), dtype=np.uint8)
    _fill_rect(c, 18, 132, 56, 416, 73)
    _stroke_rect(c, 18, 132, 56, 416, 76, 1)
    _fill_rect(c, 24, 140, 50, 168, 68)
    stamp_aa_text(c, 37, 154, '+', FONT_COND_BOLD, 14, (67, 59, 60), anchor='mm')
    stamp_aa_text(c, 37, 398, '-', FONT_COND_BOLD, 14, (58, 59, 60), anchor='mm')
    _fill_rect(c, 19, 265, 36, 270, 48)
    _fill_rect(c, 19, 278, 36, 283, 48)
    _fill_rect(c, 19, 265, 25, 283, 48)
    _stroke_rect(c, 19, 265, 36, 270, 60, 1)
    _stroke_rect(c, 19, 278, 36, 283, 60, 1)

    _fill_rect(c, 592, 16, 782, 42, 74)
    _stroke_rect(c, 592, 16, 782, 42, 52, 1)
    stamp_aa_text(c, 774, 29, '[MF 裂像]', zh_font, 12, (78, 70, 71), anchor='rm', font_index=2)

    _fill_rect(c, 0, 544, 799, 599, 48)
    _fill_rect(c, 0, 544, 799, 544, 55)
    for wx0, wx1 in ((18, 90), (98, 170)):
        _fill_rect(c, wx0, 554, wx1, 590, 69)
        _stroke_rect(c, wx0, 554, wx1, 590, 77, 1)
    stamp_aa_text(c, 180, 566, 'ASA', FONT_COND_BOLD, 11, (61, 62, 79), anchor='lt')

    for stop in range(-3, 4):
        sx = 400 + stop * 38
        lbl = f'+{stop}' if stop > 0 else str(stop)
        ramp = (58, 59, 60) if stop == 0 else (61, 62, 79)
        stamp_aa_text(c, sx, 549, lbl, FONT_MONO_BOLD, 10, ramp, anchor='mt')
    _fill_rect(c, 276, 568, 524, 588, 49)
    _stroke_rect(c, 276, 568, 524, 588, 52, 1)
    for seg in range(-9, 10):
        sx = 400 + seg * 12
        _fill_rect(c, sx - 4, 572, sx + 3, 584, 50)

    _stroke_rect(c, 604, 558, 676, 586, 67, 1)
    stamp_aa_text(c, 640, 566, 'H·SPOT', FONT_COND_BOLD, 11, (66, 67, 68), anchor='mt')
    _fill_rect(c, 688, 555, 782, 589, 69)
    _stroke_rect(c, 688, 555, 782, 589, 77, 1)
    stamp_aa_text(c, 696, 566, 'EXP', FONT_COND_BOLD, 11, (78, 70, 79), anchor='lt')
    return c


def encode_packbits_rows(canvas: np.ndarray) -> bytes:
    """Encode `(H, W)` uint8 canvas with Row-Repeat + Zero-Skip + PackBits byte-RLE:
      - `0x00`: end of row `y` (`y += 1`)
      - `0x80, count`: duplicate row `y - 1` `count` times (`1..255`, `y += count`)
      - `0x7f, skip4`: advance `x` by `skip4 * 4` (`4..1020` already-zeroed transparent pixels!)
      - `0x01..0x7e` (`n`): repeat next byte `n` times (`1..126`)
      - `0x81..0xff` (`0x80 + n`): copy next `n` literal bytes (`1..127`)
    """
    out = bytearray()
    H, W = canvas.shape
    y = 0
    while y < H:
        if y > 0 and np.array_equal(canvas[y], canvas[y - 1]):
            rep = 1
            while y + rep < H and rep < 255 and np.array_equal(canvas[y + rep], canvas[y - 1]):
                rep += 1
            out.append(0x80)
            out.append(rep)
            y += rep
            continue

        row = canvas[y]
        nz = np.nonzero(row)[0]
        end = int(nz[-1]) + 1 if len(nz) > 0 else 0
        i = 0
        while i < end:
            v = int(row[i])
            if v == 0:
                zrun = 1
                while i + zrun < end and int(row[i + zrun]) == 0:
                    zrun += 1
                if zrun >= 8:
                    q = min(255, zrun // 4)
                    out.append(0x7F)
                    out.append(q)
                    i += q * 4
                    continue
            run = 1
            while i + run < end and int(row[i + run]) == v and run < 126:
                run += 1
            if run >= 3:
                out.append(run)
                out.append(v)
                i += run
            else:
                lit_start = i
                i += run
                while i < end and (i - lit_start) < 127:
                    v2 = int(row[i])
                    r2 = 1
                    while i + r2 < end and int(row[i + r2]) == v2 and r2 < 3:
                        r2 += 1
                    if r2 >= 3 or (i + r2 - lit_start) > 127:
                        break
                    i += r2
                lit_len = i - lit_start
                out.append(0x80 | lit_len)
                out.extend(int(x) for x in row[lit_start:i])
        out.append(0)
        y += 1
    return bytes(out)


DIN_CHARSET   = ' 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz./-+:"·[]%'
SERIF_CHARSET = ' 0123456789PASMBCUTOf/."+-'
MICRO_CHARSET = ' 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ./-+:"·[]%'


def build_aa_font(charset: str, font_path: str, size_px: int, cell_h: int, baseline_y: int) -> tuple[bytes, bytes, bytes]:
    """Build 2-bit AA font `{u8 width_px, u8 advance_px, u16 data_offset}` + 128-byte ASCII map."""
    S = 4
    f = ImageFont.truetype(font_path, size_px * S)
    d_adv = max(round(f.getlength(ch) / S) for ch in '0123456789')
    meta = bytearray()
    data = bytearray()
    cmap = bytearray(128)
    for idx, ch in enumerate(charset):
        if ord(ch) < 128:
            cmap[ord(ch)] = idx
            if 'a' <= ch <= 'z' and cmap[ord(ch.upper())] == 0:
                cmap[ord(ch.upper())] = idx
            elif 'A' <= ch <= 'Z' and ch.lower() not in charset:
                cmap[ord(ch.lower())] = idx
        if ch == ' ':
            adv = max(3, size_px // 3)
            meta.extend(struct.pack('<BBH', 0, adv, 0))
            continue
        is_digit = '0' <= ch <= '9'
        raw_adv = d_adv if is_digit else max(3, round(f.getlength(ch) / S))
        im = Image.new('L', (max(64, (raw_adv + 8) * S), cell_h * S), 0)
        d = ImageDraw.Draw(im)
        tx = (raw_adv * S) // 2 if is_digit else S
        anch = 'ms' if is_digit else 'ls'
        d.text((tx, baseline_y * S), ch, font=f, fill=255, anchor=anch)
        small = np.asarray(im.resize((im.width // S, cell_h), Image.Resampling.LANCZOS))
        w_px = min(small.shape[1], raw_adv + 2)
        off = len(data)
        assert off <= 65535, f'Font glyph data overflow: {off}'
        row_bytes = (w_px + 3) // 4
        for y in range(cell_h):
            for bx in range(row_bytes):
                b_val = 0
                for sub in range(4):
                    px = bx * 4 + sub
                    cov = int(small[y, px]) if px < w_px else 0
                    q = 3 if cov >= 192 else (2 if cov >= 108 else (1 if cov >= 40 else 0))
                    b_val = (b_val << 2) | q
                data.append(b_val)
        meta.extend(struct.pack('<BBH', w_px, raw_adv, off))
    if '·' in charset:
        cmap[ord('*')] = charset.index('·')
    return bytes(cmap), bytes(meta), bytes(data)


# Compact 1-bit CJK value & subtitle stamps for Quick Status Matrix (tightly packed, crisp CJK at native size)
CJK_MATRIX_VALS = [
    'ESP 矩阵',    # 0
    '中央重点',    # 1
    '点测光',      # 2
    '高光点测',    # 3
    '单张机械',    # 4
    '连拍驱动',    # 5
    '静音快门',    # 6
    '旁轴亮线',    # 7
    '标准辅助',    # 8
]

CJK_MATRIX_SUBS = [
    '单点精细对焦',      # 0
    '连续追踪对焦',      # 1
    '手动裂像测距',      # 2
    '全域多分区测光',    # 3
    '中央重点平均测光',  # 4
    '2% 精细点测光',     # 5
    '自动环境白平衡',    # 6
    '固定色温预设',      # 7
    '20.4 MP 原生画幅',  # 8
    '画幅裁切与扩幅',    # 9
    '机身防抖已关闭',    # 10
    '五轴机身防抖开启',  # 11
    '机械快门单张释放',  # 12
    '高速连拍 / 静音',   # 13
    '旁轴重合对焦开启',  # 14
    '标准手动对焦辅助',  # 15
    '81波段物理暗房开启',# 16
    '机内胶片色彩曲线',  # 17
    '色彩滤镜已旁路',    # 18
]

CJK_CARD_HEADERS = [
    'AF MODE · 对焦',
    'METERING · 测光',
    'WHITE BAL · 白平衡',
    'FILM LOOK · 影调',
    'ASPECT · 画幅合成',
    'STABILIZER · 防抖',
    'DRIVE · 快门驱动',
    'ASSIST · 对焦辅助',
]


def build_1bit_stamps(strings: list[str], zh_font: str, size_px: int, w_px: int, h_px: int, bold: bool) -> bytes:
    """Pack crisp 1-bit MSB-first CJK stamps (`(w_px // 8) * h_px` bytes each)."""
    assert w_px % 8 == 0
    f = ImageFont.truetype(zh_font, size_px, index=4 if bold else 2)
    out = bytearray()
    for s in strings:
        im = Image.new('L', (w_px, h_px), 0)
        ImageDraw.Draw(im).text((0, h_px // 2), s, font=f, fill=255, anchor='lm')
        arr = np.asarray(im) > 108
        for y in range(h_px):
            for bx in range(w_px // 8):
                b = 0
                for bit in range(8):
                    if arr[y, bx * 8 + bit]:
                        b |= 0x80 >> bit
                out.append(b)
    return bytes(out)


def _db_asm(label: str, data: bytes) -> str:
    lines = [f' .balign 4\n{label}:']
    for i in range(0, len(data), 16):
        chunk = data[i:i + 16]
        lines.append(' .byte ' + ','.join(str(b) for b in chunk))
    return '\n'.join(lines) + '\n'


def generate_hud_assets_inc(zh_font: str, preview_dir: Path | None = None) -> str:
    """Generate complete `ui_hud_assets.inc` assembly source (~24 KB)."""
    pal_leica, pal_film, p1_rgba, p2_rgba = build_palettes()

    s1_lv       = build_s1_lv_canvas()
    s1_mat      = build_s1_mat_canvas(zh_font)
    s1_evf      = build_s1_evf_canvas(xpan=False)
    s1_evf_xpan = build_s1_evf_canvas(xpan=True)
    s2_lv       = build_s2_lv_canvas()
    s2_mat      = build_s2_mat_canvas(zh_font)
    s2_evf      = build_s2_evf_canvas(zh_font)

    rle_s1_lv       = encode_packbits_rows(s1_lv)
    rle_s1_mat      = encode_packbits_rows(s1_mat)
    rle_s1_evf      = encode_packbits_rows(s1_evf)
    rle_s1_evf_xpan = encode_packbits_rows(s1_evf_xpan)
    rle_s2_lv       = encode_packbits_rows(s2_lv)
    rle_s2_mat      = encode_packbits_rows(s2_mat)
    rle_s2_evf      = encode_packbits_rows(s2_evf)

    din_map,   din_meta,   din_data   = build_aa_font(DIN_CHARSET,   FONT_COND_BOLD, 21, 26, 21)
    serif_map, serif_meta, serif_data = build_aa_font(SERIF_CHARSET, FONT_SERIF_BLD, 21, 26, 21)
    micro_map, micro_meta, micro_data = build_aa_font(MICRO_CHARSET, FONT_COND_BOLD, 11, 14, 11)

    if preview_dir is not None:
        preview_dir.mkdir(parents=True, exist_ok=True)
        s2_evf_prev = s2_evf.copy()
        add_procedural_1_13_reticle(s2_evf_prev)
        for name, canv, pal in (
            ('base_s1_lv.png',    s1_lv,       p1_rgba),
            ('base_s1_mat.png',   s1_mat,      p1_rgba),
            ('base_s1_evf.png',   s1_evf,      p1_rgba),
            ('base_s2_lv.png',    s2_lv,       p2_rgba),
            ('base_s2_mat.png',   s2_mat,      p2_rgba),
            ('base_s2_evf.png',   s2_evf_prev, p2_rgba),
        ):
            H, W = canv.shape
            rgb = np.zeros((H, W, 3), dtype=np.uint8)
            rgb[:, :] = (36, 42, 48)
            for idx_k, (r, g, b, tra) in enumerate(pal, start=48):
                m = canv == idx_k
                if np.any(m):
                    a = tra / 31.0
                    rgb[m] = np.rint(rgb[m] * (1.0 - a) + np.array([r, g, b]) * a).astype(np.uint8)
            Image.fromarray(rgb, 'RGB').save(preview_dir / name)

    fb_rt_blobs = [
        ('hud_micro11_data',    micro_data),
    ]
    ext13_blobs = [
        ('hud_pal_leica',       pal_leica),
        ('hud_pal_film',        pal_film),
        ('hud_din22_map',       din_map),
        ('hud_din22_meta',      din_meta),
        ('hud_din22_data',      din_data),
        ('hud_serif22_map',     serif_map),
        ('hud_serif22_meta',    serif_meta),
        ('hud_serif22_data',    serif_data),
        ('hud_micro11_map',     micro_map),
        ('hud_micro11_meta',    micro_meta),
        ('hud_s1_lv_rle',       rle_s1_lv),
        ('hud_s1_mat_rle',      rle_s1_mat),
        ('hud_s1_evf_rle',      rle_s1_evf),
        ('hud_s1_evf_xpan_rle', rle_s1_evf_xpan),
        ('hud_s2_lv_rle',       rle_s2_lv),
        ('hud_s2_mat_rle',      rle_s2_mat),
        ('hud_s2_evf_rle',      rle_s2_evf),
    ]
    rt_bytes = sum(len(v) for _, v in fb_rt_blobs)
    e13_bytes = sum(len(v) for _, v in ext13_blobs)
    print(f'[ui_hud_gen] Payload: .ext13={e13_bytes:,} B, .fb_runtime={rt_bytes:,} B')
    return (
        ' .section .fb_runtime,"ax"\n' + ''.join(_db_asm(k, v) for k, v in fb_rt_blobs) +
        ' .section .ext13,"ax"\n' + ''.join(_db_asm(k, v) for k, v in ext13_blobs)
    )
