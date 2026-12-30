#!/usr/bin/env python3
"""Generate the classic black/red OSD palette, canvases and fonts."""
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


def build_palette() -> tuple[bytes, list[tuple[int, int, int, int]]]:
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

    b1 = b''.join(struct.pack('<I', rgb_to_vsc_pal_word(r, g, b, t)) for r, g, b, t in p1)
    return b1, p1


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


def _stamp_1bit_bmp(c: np.ndarray, x0: int, y0: int, rows: tuple[str, ...], idx: int) -> None:
    """Stamp a crisp pixel-aligned 1-bit icon bitmap onto indexed OSD1 canvas `c`."""
    for dy, row in enumerate(rows):
        for dx, ch in enumerate(row):
            if ch == 'X':
                c[y0 + dy, x0 + dx] = idx


WIFI_ICON_BMP = (
    '....XXXXXXX....',
    '..XX.......XX..',
    '.X...........X.',
    '...............',
    '.....XXXXX.....',
    '...XX.....XX...',
    '...............',
    '......XXX......',
    '...............',
    '......XXX......',
    '......XXX......',
)

BT_ICON_BMP = (
    '....X....',
    '....XX...',
    '....X.X..',
    '.X..X..X.',
    '..X.X.X..',
    '...XXX...',
    '....X....',
    '...XXX...',
    '..X.X.X..',
    '.X..X..X.',
    '....X.X..',
    '....XX...',
    '....X....',
)


def build_s1_lv_canvas() -> np.ndarray:
    """Screen 1A: Style 1 Rear LCD (`900 x 600`) Leica Minimalist 50px Pillar + Lightweight Bottom Bar.
      - Left 50px Pillar  (`x=0..49`,  pure OLED black idx 48): 0px over 4:3 IMG1!
        Mode badge, Leica dot + Film, Drive, AF, IS, WB, Metering, SD remaining shots.
      - Center 4:3 Frame  (`x=50..849`, `y=0..561`, 100% clear):
        Whisper-thin horizon wings + centered AF bracket.
      - Bottom 38px Bar   (`x=50..849`, `y=562..599`, 35% dark scrim idx 73):
        S / F / ISO large readouts + Horizontal `-2..0..+2` EV meter + numeric EV.
      - Right 50px Pillar (`x=850..899`, pure OLED black idx 48): 0px over 4:3 IMG1!
        Dynamic Battery, pixel-crafted Wi-Fi/BT touch pill, Focal Length (mm), E-SND, RAW/FINE, 4:3, FACE, OK SCP.
    """
    c = np.zeros((600, 900), dtype=np.uint8)
    GREY_RAMP = (59, 60, 61)
    SLV_RAMP  = (59, 61, 79)

    # Subtle center horizon wings (100% clear 4:3 viewfinder)
    _fill_rect(c, 298, 288, 382, 288, 72)
    _fill_rect(c, 518, 288, 602, 288, 72)

    # --- LEFT 50px PILLAR (x=0..49, cx=25): Pure OLED black (idx 48), zero 4:3 crop! ---
    _fill_rect(c, 0, 0, 49, 599, 48)
    # White Mode Badge (x=11..39, y=16..42)
    _draw_rounded_box(c, 11, 16, 39, 42, r=3, fill_idx=58)
    # Quiet hairline divider
    _fill_rect(c, 16, 98, 34, 98, 52)
    # Drive icon (shutter frame, amber 78) at y=118..129
    _stroke_rect(c, 17, 118, 33, 129, 78, 1)
    _fill_rect(c, 23, 122, 27, 125, 78)
    # AF icon (silver-grey brackets + white dot) at y=180..192
    for (x0, y0, x1, y1) in (
        (17, 180, 21, 180), (17, 180, 17, 184),
        (29, 180, 33, 180), (33, 180, 33, 184),
        (17, 192, 21, 192), (17, 188, 17, 192),
        (29, 192, 33, 192), (33, 188, 33, 192),
    ):
        _fill_rect(c, x0, y0, x1, y1, 79)
    _fill_rect(c, 24, 185, 26, 187, 58)
    # IS icon (stabilizer body + side waves) at y=244..254
    _stroke_rect(c, 21, 244, 29, 254, 79, 1)
    _fill_rect(c, 17, 246, 17, 252, 79)
    _fill_rect(c, 15, 248, 15, 250, 61)
    _fill_rect(c, 33, 246, 33, 252, 79)
    _fill_rect(c, 35, 248, 35, 250, 61)
    # WB icon (minimalist sun) at y=306..316
    _stroke_rect(c, 22, 308, 28, 314, 79, 1)
    for px, py in ((25, 305), (25, 317), (19, 311), (31, 311), (20, 306), (30, 306), (20, 316), (30, 316)):
        c[py, px] = 79
    # Metering icon (ESP matrix) at y=370..381
    _stroke_rect(c, 17, 370, 33, 381, 79, 1)
    _fill_rect(c, 23, 374, 27, 377, 79)
    # SD Card icon at y=532..548
    _stroke_rect(c, 19, 532, 31, 548, 79, 1)
    _fill_rect(c, 28, 532, 31, 535, 48)
    c[532, 27] = c[533, 28] = c[534, 29] = c[535, 30] = 79
    _fill_rect(c, 22, 535, 22, 539, 61)
    _fill_rect(c, 25, 535, 25, 539, 61)

    # --- RIGHT 50px PILLAR (x=850..899, cx=875): Pure OLED black (idx 48), zero 4:3 crop! ---
    _fill_rect(c, 850, 0, 899, 599, 48)
    # Battery shell (dynamic fill painted in hud_paint_s1_lv!)
    _stroke_rect(c, 862, 18, 886, 28, 79, 1)
    _fill_rect(c, 887, 21, 888, 25, 79)
    # Refined gunmetal-slate Wi-Fi + BT touch pill (x=855..895, y=48..76)
    _draw_rounded_box(c, 855, 48, 895, 76, r=4, fill_idx=51, border_idx=52, border_w=1)
    _stamp_1bit_bmp(c, 860, 57, WIFI_ICON_BMP, 61)
    _stamp_1bit_bmp(c, 881, 56, BT_ICON_BMP,   61)
    # Quiet hairline divider
    _fill_rect(c, 866, 90, 884, 90, 52)
    stamp_aa_text(c, 875, 126, 'LENS', FONT_COND_BOLD, 9, GREY_RAMP, anchor='mt')
    # E-SND Speaker icon (amber 78) at y=162..174
    _fill_rect(c, 868, 166, 871, 170, 78)
    _fill_rect(c, 872, 165, 873, 171, 78)
    _fill_rect(c, 874, 163, 875, 173, 78)
    _fill_rect(c, 878, 165, 878, 171, 78)
    _fill_rect(c, 881, 163, 881, 173, 78)
    # Aspect static quiet caption
    stamp_aa_text(c, 875, 310, 'CROP', FONT_COND_BOLD, 9, GREY_RAMP, anchor='mt')
    # Face detect quiet icon at y=352..366
    _stroke_rect(c, 871, 352, 879, 359, 79, 1)
    _fill_rect(c, 868, 362, 882, 362, 79)
    _fill_rect(c, 868, 362, 868, 366, 79)
    _fill_rect(c, 882, 362, 882, 366, 79)
    # Bottom quiet OK / SCP hint (tappable!)
    stamp_aa_text(c, 875, 540, 'OK',  FONT_COND_BOLD, 11, SLV_RAMP,  anchor='mt')
    stamp_aa_text(c, 875, 558, 'SCP', FONT_COND_BOLD, 9,  GREY_RAMP, anchor='mt')

    # --- LIGHTWEIGHT BOTTOM EXPOSURE BAR (x=50..849, y=562..599, 35% translucent dark scrim idx 73) ---
    _fill_rect(c, 50, 562, 849, 599, 73)
    stamp_aa_text(c, 84,  576, 'S',   FONT_COND_BOLD, 10, SLV_RAMP, anchor='mt')
    stamp_aa_text(c, 336, 576, 'ISO', FONT_COND_BOLD, 10, SLV_RAMP, anchor='mt')
    # Horizontal EV Ruler centered at x=626 (-2..0..+2, 13 ticks step 16px)
    for i in range(-6, 7):
        tx = 626 + i * 16
        major = (i % 3 == 0)
        h = 9 if i == 0 else (6 if major else 3)
        idx = 58 if i == 0 else (79 if major else 61)
        _fill_rect(c, tx, 583 - h, tx + (1 if i == 0 else 0), 583, idx)
    stamp_aa_text(c, 530, 586, '-2', FONT_COND_BOLD, 9, SLV_RAMP, anchor='mt')
    stamp_aa_text(c, 626, 586, '0',  FONT_COND_BOLD, 9, (56, 57, 58), anchor='mt')
    stamp_aa_text(c, 722, 586, '+2', FONT_COND_BOLD, 9, SLV_RAMP, anchor='mt')
    return c


def build_s1_lv_right_canvas() -> np.ndarray:
    """Screen 1A-R: Style 1 Rear LCD (`900 x 600`) Classic Large-Font Right Sidebar (`x=796..899`, 104px wide).
      - Left Viewfinder (`x=0..795`, 100% clear): Whisper-thin horizon wings + centered AF bracket (400, 300).
      - Right 104px Sidebar (`x=796..899`, pure OLED black idx 48, cx=848):
        Big Mode badge + Dynamic Battery %, Film, Focal + Drive/E-SND,
        BIG DIN-22 Aperture / Shutter / ISO, Vertical EV Ruler + EV,
        2-col compact status (AF/IS, WB/QUAL), SD Remaining Shots, tappable OK · SCP.
    """
    c = np.zeros((600, 900), dtype=np.uint8)
    GREY_RAMP = (59, 60, 61)
    SLV_RAMP  = (59, 61, 79)

    # Whisper-thin horizon wings flanking center AF bracket at (400, 300)
    _fill_rect(c, 260, 300, 340, 300, 72)
    _fill_rect(c, 460, 300, 540, 300, 72)

    # Right 104px pure OLED black sidebar (x=796..899) + subtle hairline at x=796
    _fill_rect(c, 796, 0, 899, 599, 48)
    _fill_rect(c, 796, 0, 796, 599, 52)

    # Top row: White Mode Badge (x=808..842, y=14..42) + Battery shell (x=856..886, y=18..29)
    _draw_rounded_box(c, 808, 14, 842, 42, r=3, fill_idx=58)
    _stroke_rect(c, 856, 18, 885, 29, 79, 1)
    _fill_rect(c, 886, 21, 888, 26, 79)

    # Quiet horizontal dividers
    _fill_rect(c, 808, 118, 888, 118, 52)
    _fill_rect(c, 808, 314, 888, 314, 52)
    _fill_rect(c, 808, 420, 888, 420, 52)
    _fill_rect(c, 808, 514, 888, 514, 52)

    # Exposure labels (right sidebar, generous 104px width for BIG DIN-22 values!)
    stamp_aa_text(c, 848, 126, 'F',   FONT_COND_BOLD, 10, GREY_RAMP, anchor='mt')
    stamp_aa_text(c, 848, 188, 'S',   FONT_COND_BOLD, 10, GREY_RAMP, anchor='mt')
    stamp_aa_text(c, 848, 250, 'ISO', FONT_COND_BOLD, 10, GREY_RAMP, anchor='mt')

    # Vertical EV Ruler (center y=366, 13 ticks at x=812)
    for i in range(13):
        ty = 330 + i * 6
        major = (i % 3 == 0)
        w_tick = 11 if major else 6
        idx = 58 if i == 6 else (79 if major else 53)
        _fill_rect(c, 812, ty, 812 + w_tick - 1, ty + (1 if i == 6 else 0), idx)

    # SD Card icon at bottom-left of right sidebar (x=812..824, y=526..542)
    _stroke_rect(c, 812, 526, 824, 542, 79, 1)
    _fill_rect(c, 821, 526, 824, 529, 48)
    c[526, 820] = c[527, 821] = c[528, 822] = c[529, 823] = 79

    # Tappable OK · SCP hint at bottom
    stamp_aa_text(c, 848, 566, 'OK · SCP', FONT_COND_BOLD, 11, SLV_RAMP, anchor='mt')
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
    """Screen 1B: Style 1 Rear LCD (`900 x 600`) Stock-Inspired 3x6 Black-Red Super Control Panel.
    3-Zone Wetzlar Hierarchy:
      1) Top jet-black status strip (`y=0..54`): SD card icon + free shots + active film + battery
      2) Compact frosted-slate exposure card (`x=34..865, y=56..266`): `-3..0..+3` EV meter
         + 5 big exposure readouts (`MODE | F | S | ISO | [EV]`)
      3) Bottom `3 x 6` (18-tile) rounded-outline quick-control grid (`y=282..551`)
    """
    c = np.full((600, 900), 48, dtype=np.uint8)  # Pure OLED jet black (#030305)

    # --- ZONE 1: Top Jet-Black Status Strip (y=0..54) ---
    _stroke_rect(c, 40, 16, 56, 38, 58, 2)
    _fill_rect(c, 52, 16, 56, 20, 48)
    _fill_rect(c, 51, 16, 52, 17, 58)
    _fill_rect(c, 53, 18, 54, 19, 58)
    _fill_rect(c, 55, 20, 56, 21, 58)
    for px in (44, 48):
        _fill_rect(c, px, 20, px, 25, 79)
    _draw_rounded_box(c, 812, 17, 855, 37, r=3, fill_idx=48, border_idx=58, border_w=2)
    _fill_rect(c, 856, 22, 860, 32, 58)
    _fill_rect(c, 817, 21, 845, 33, 78)

    # --- ZONE 2: Compact Frosted-Slate Exposure Card (x=34..865, y=56..266) ---
    _draw_rounded_box(c, 34, 56, 865, 266, r=12, fill_idx=50, border_idx=55, border_w=1)

    SLATE_WHITE = (55, 57, 58)
    SLATE_SILVER = (55, 79, 79)
    for i in range(-9, 10):
        tx = 450 + i * 26
        major = (i % 3 == 0)
        if major:
            _fill_rect(c, tx - 1, 76, tx, 94, 58)
            _fill_rect(c, tx - 1, 98, tx, 102, 79)
        else:
            _fill_rect(c, tx - 1, 84, tx, 94, 79)
    for stop, lbl in ((-3, '-3'), (-2, '2'), (-1, '1'), (0, '0'), (1, '1'), (2, '2'), (3, '3+')):
        tx = 450 + stop * 78
        stamp_aa_text(c, tx, 114, lbl, FONT_COND_BOLD, 14, SLATE_WHITE, anchor='mt')

    # Recessed [ EV ] box (x=708..832, y=152..214)
    _draw_rounded_box(c, 708, 152, 832, 214, r=9, fill_idx=51, border_idx=79, border_w=2)

    for cx, cap in ((108, 'MODE'), (250, 'F'), (418, 'S'), (590, 'ISO'), (770, 'EV')):
        stamp_aa_text(c, cx, 228, cap, FONT_COND_BOLD, 12, SLATE_SILVER, anchor='mt')

    # --- ZONE 3: Bottom 3 x 6 (18-tile) Quick Control Grid (y=282..551, each 128x82) ---
    col_x = (36, 176, 316, 456, 596, 736)
    row_y = (282, 376, 470)
    for ry in row_y:
        for rx in col_x:
            _draw_rounded_box(c, rx, ry, rx + 127, ry + 81, r=8, fill_idx=49, border_idx=79, border_w=1)

    GREY = (59, 60, 61)
    stamp_aa_text(
        c, 450, 578,
        '方向 / 触摸 选格   ·   OK / 拨轮 改参   ·   长按OK / INFO / 点顶栏 退出',
        zh_font, 12, GREY, anchor='mm', font_index=2,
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
    pal_leica, p1_rgba = build_palette()

    s1_lv       = build_s1_lv_canvas()
    s1_lv_right = build_s1_lv_right_canvas()
    s1_mat      = build_s1_mat_canvas(zh_font)
    s1_evf      = build_s1_evf_canvas(xpan=False)
    s1_evf_xpan = build_s1_evf_canvas(xpan=True)

    rle_s1_lv       = encode_packbits_rows(s1_lv)
    rle_s1_lv_right = encode_packbits_rows(s1_lv_right)
    rle_s1_mat      = encode_packbits_rows(s1_mat)
    rle_s1_evf      = encode_packbits_rows(s1_evf)
    rle_s1_evf_xpan = encode_packbits_rows(s1_evf_xpan)

    din_map,   din_meta,   din_data   = build_aa_font(DIN_CHARSET,   FONT_COND_BOLD, 21, 26, 21)
    serif_map, serif_meta, serif_data = build_aa_font(SERIF_CHARSET, FONT_SERIF_BLD, 21, 26, 21)
    micro_map, micro_meta, micro_data = build_aa_font(MICRO_CHARSET, FONT_COND_BOLD, 11, 14, 11)

    if preview_dir is not None:
        preview_dir.mkdir(parents=True, exist_ok=True)
        for name, canv, pal in (
            ('base_s1_lv.png',    s1_lv,       p1_rgba),
            ('base_s1_mat.png',   s1_mat,      p1_rgba),
            ('base_s1_evf.png',   s1_evf,      p1_rgba),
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
        ('hud_din22_map',       din_map),
        ('hud_din22_meta',      din_meta),
        ('hud_din22_data',      din_data),
        ('hud_serif22_map',     serif_map),
        ('hud_serif22_meta',    serif_meta),
        ('hud_serif22_data',    serif_data),
        ('hud_micro11_map',     micro_map),
        ('hud_micro11_meta',    micro_meta),
        ('hud_s1_lv_rle',       rle_s1_lv),
        ('hud_s1_lv_right_rle', rle_s1_lv_right),
        ('hud_s1_mat_rle',      rle_s1_mat),
        ('hud_s1_evf_rle',      rle_s1_evf),
        ('hud_s1_evf_xpan_rle', rle_s1_evf_xpan),
    ]
    rt_bytes = sum(len(v) for _, v in fb_rt_blobs)
    e13_bytes = sum(len(v) for _, v in ext13_blobs)
    print(f'[ui_hud_gen] Payload: .ext13={e13_bytes:,} B, .fb_runtime={rt_bytes:,} B')
    return (
        ' .section .fb_runtime,"ax"\n' + ''.join(_db_asm(k, v) for k, v in fb_rt_blobs) +
        ' .section .ext13,"ax"\n' + ''.join(_db_asm(k, v) for k, v in ext13_blobs)
    )
