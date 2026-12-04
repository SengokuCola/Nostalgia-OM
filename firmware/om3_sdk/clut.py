"""Genifa 256-Entry ARGB CLUT Theme Engine for OM SYSTEM OM-3 (E147 v1.1).

Reverse-engineered layout in `main.bin`:
  - 130 256-color ARGB8888 palettes live in `0x61497208 .. 0x614b7608`.
  - Each 1,024-byte palette `P` is immediately followed at `P + 1024` by an
    8-byte Genifa CLUT descriptor `{u32 count = 256, u32 data_ptr = P}`
    (stride `0x408 = 1032` bytes per palette bank).
  - Sentinel value `0x01010101` marks unused/transparent slots and must never be overwritten.
  - Indices `20..24, 34..42, 86..90, 122..126` in `SCP_PM` hold the 12-sector
    Picture Mode Color Wheel rainbow hues and must remain untouched.
"""
from __future__ import annotations
from dataclasses import dataclass
import struct
from typing import Callable

PAL_BASE      = 0x61497208
PAL_SCAN_START = 0x61497200
PAL_SCAN_END   = 0x614b7a0c
PAL_DATA_MAX   = 0x614b7608
PAL_SENTINEL   = 0x01010101

# Menu background & foreground CLUT families (8 top tabs each: Cam1, Cam2, AF, Video, Play, Custom, Wrench, My)
MENU_BG_1 = tuple(0x614a7c18 + 0xc18 * k for k in range(8))
MENU_FG_1 = tuple(0x614a8020 + 0xc18 * k for k in range(8))
MENU_FG_2 = tuple(0x614ae0e0 + 0x408 * k for k in range(8))
MENU_BG_3 = tuple(0x614b3990 + 0x810 * k for k in range(8))
MENU_FG_3 = tuple(0x614b3d98 + 0x810 * k for k in range(8))

# Super Control Panel (SCP) & Picture Mode strip palettes (TFT / EVF / HDMI)
SCP_PM = (0x614a67f0, 0x614ad8d0, 0x614b2d78)

# Protected rainbow slices used by the 12-hue Color Creator / Color Wheel icon in SCP_PM
SCP_PROTECTED_COLOR_WHEEL_INDICES: frozenset[int] = frozenset(
    (*range(20, 25), 34, 35, 36, *range(38, 43), *range(86, 91), *range(122, 127))
)

# Stock OM-3 fluorescent lime-yellow HUD accent RGB values (distinct from AF-confirm pure green #00FF00/#00E000)
LIME_HI: frozenset[int] = frozenset({
    0xe5ff00, 0xd5ff00, 0xd6fe02, 0xceef01, 0xfdff00, 0xd1fb00,
    0xdbfe0e, 0xc7ef00, 0xc0ff00, 0xbee500, 0xbfe600, 0xe4fd7c,
})
LIME_MID: frozenset[int] = frozenset({
    0xacbf00, 0x8eab00, 0x8eaa00, 0xafd002, 0xb9d007, 0xa3bf10,
    0xc7f00e, 0xbde31a, 0xbfe32c, 0xa8f800, 0x97df01, 0x96b300,
    0xd7f182, 0xd2f16c, 0xccf155, 0xc7f041, 0xc1ef2a, 0xbaed12,
    0xa7d507, 0xadd81c, 0xb5db34, 0xbfe04e, 0xddf297,
})
LIME_LO: frozenset[int] = frozenset({
    0x738000, 0x738005, 0x465400, 0x475500, 0x627116, 0x37411d,
    0x373e00, 0x8ea00e, 0x8fac2c, 0x80a10e, 0xa0b45b, 0x99ab4b,
    0xb1bc81, 0x9da839, 0x515438, 0x627328,
})


@dataclass(frozen=True)
class ThemeSpec:
    """Declarative RGB/ARGB palette specification for an OM-3 UI theme."""
    name: str
    accent_hi: int         # Primary highlight RGB (e.g. Leica Red 0xE2001A)
    accent_mid: int        # Mid-tone accent / anti-aliased edge RGB
    accent_dark: int       # Deep shadow accent RGB
    crimson: int           # Tab bar / secondary active RGB
    crimson_lo: int        # Dimmed tab ramp RGB
    tab_grad_hi: int       # Tab ramp upper stop RGB
    tab_grad_lo: int       # Tab ramp lower stop RGB
    tab_glow: int          # Tab specular rim RGB
    velvet: int            # Selected cell fill RGB (SCP / Picture Mode)
    velvet_hi: int         # Selected cell inner bevel RGB
    velvet_lo: int         # Selected cell deep fill RGB
    scp_bevel_a: int       # SCP active frame mid bevel RGB
    scp_bevel_b: int       # SCP active frame outer bevel RGB
    graphite: int          # Inactive tab / divider RGB
    slate_lo: int          # Subdued chrome RGB
    bg_panel_a: int = 0x18181B
    bg_panel_b: int = 0x101012
    bg_row_hi: int = 0x222226
    bg_row_lo: int = 0x1C1C20
    bg_modal: int = 0x161618
    fg_plate: int = 0x17171A
    fg_row: int = 0x18181B
    fg_border: int = 0x26262A
    fg_dim: int = 0x1A1A1E
    scp_bg_a: int = 0x131316
    scp_bg_b: int = 0x17171A
    scp_cell_a: int = 0x28282D
    scp_cell_b: int = 0x2A2A2F
    scp_cell_c: int = 0x2D2D32
    scp_slate: int = 0x222226
    scp_panel: int = 0x0F0F12
    scp_rim: int = 0x26262B
    scp_deep: int = 0x0D0D10


LEICA_WETZLAR_THEME = ThemeSpec(
    name='Leica Wetzlar Black/Red',
    accent_hi=0xE2001A,
    accent_mid=0xA40013,
    accent_dark=0x58000A,
    crimson=0xB40016,
    crimson_lo=0x860010,
    tab_grad_hi=0xC82436,
    tab_grad_lo=0x941A28,
    tab_glow=0xFF5A6B,
    velvet=0x3E050B,
    velvet_hi=0x4E070F,
    velvet_lo=0x280307,
    scp_bevel_a=0x62121B,
    scp_bevel_b=0x7A1824,
    graphite=0x3A3A40,
    slate_lo=0x222226,
)


NOSTALGIA_FILM_THEME = ThemeSpec(
    name='Nostalgia Skeuomorphic Film (2700K Tungsten & Seasoned Brass)',
    accent_hi=0xF0B849,
    accent_mid=0xBD872E,
    accent_dark=0x5E4012,
    crimson=0xD4532A,
    crimson_lo=0x963618,
    tab_grad_hi=0xD69B3A,
    tab_grad_lo=0x996A20,
    tab_glow=0xFFE09E,
    velvet=0x362712,
    velvet_hi=0x4A3518,
    velvet_lo=0x24190B,
    scp_bevel_a=0x705122,
    scp_bevel_b=0x946C2E,
    graphite=0x3D3B32,
    slate_lo=0x24241E,
    bg_panel_a=0x1A1B16,
    bg_panel_b=0x12130F,
    bg_row_hi=0x25261F,
    bg_row_lo=0x1E1F19,
    bg_modal=0x171813,
    fg_plate=0x181915,
    fg_row=0x1A1B16,
    fg_border=0x2C2B22,
    fg_dim=0x1D1E18,
    scp_bg_a=0x151612,
    scp_bg_b=0x191A15,
    scp_cell_a=0x2B2B23,
    scp_cell_b=0x2E2E25,
    scp_cell_c=0x333228,
    scp_slate=0x24251E,
    scp_panel=0x10110D,
    scp_rim=0x2A2A21,
    scp_deep=0x0E0F0B,
)


def _with_alpha(orig: int, rgb: int) -> int:
    return (orig & 0xFF000000) | (rgb & 0xFFFFFF)


class PaletteEngine:
    """Applies a `ThemeSpec` to `main.bin` and emits MN103E runtime switching tables."""

    def __init__(self, theme: ThemeSpec = LEICA_WETZLAR_THEME):
        self.theme = theme

    @staticmethod
    def _get(m: bytearray, base_off: int, idx: int) -> int:
        return struct.unpack_from('<I', m, base_off + 4 * idx)[0]

    @classmethod
    def _set_rec(
        cls,
        m: bytearray,
        base_off: int,
        ptr: int,
        idx: int,
        val: int,
        diffs: dict[int, tuple[int, int]],
    ) -> None:
        val &= 0xFFFFFFFF
        old = cls._get(m, base_off, idx)
        if old == val:
            return
        addr = ptr + 4 * idx
        stock = diffs[addr][0] if addr in diffs else old
        diffs[addr] = (stock, val)
        struct.pack_into('<I', m, base_off + 4 * idx, val)

    @staticmethod
    def verify_palette(m: bytearray, o: Callable[[int], int], ptr: int) -> int:
        cnt, target = struct.unpack_from('<II', m, o(ptr + 1024))
        if cnt != 256 or target != ptr:
            raise AssertionError(f'Genifa CLUT descriptor mismatch at {ptr:#x}: cnt={cnt}, target={target:#x}')
        return o(ptr)

    def _patch_menu_bg(self, m: bytearray, off: int, ptr: int, has_tab_ramp: bool, diffs: dict) -> None:
        t = self.theme
        if has_tab_ramp:
            tab_map = {
                1:  0xFF000000 | t.crimson,
                2:  0xFF000000 | t.crimson_lo,
                3:  0xFF000000 | t.accent_hi,
                4:  0xFF000000 | t.graphite,
                5:  0xAA000000 | t.accent_hi,
                6:  0xFF000000 | t.accent_hi,
                7:  0xFF000000 | t.tab_grad_hi,
                8:  0xFF000000 | t.tab_grad_lo,
                9:  0xFF000000 | t.accent_hi,
                10: 0xFF000000 | t.graphite,
                11: 0xAA000000 | t.accent_hi,
                12: 0xFF000000 | t.tab_glow,
            }
            for idx, val in tab_map.items():
                if self._get(m, off, idx) != PAL_SENTINEL:
                    self._set_rec(m, off, ptr, idx, val, diffs)

        bg_greys = {
            17: 0xBB000000 | t.bg_panel_a,
            19: 0xF4000000 | t.bg_panel_b,
            21: 0xFF000000 | t.bg_row_hi,
            24: 0xFF000000 | t.bg_row_lo,
            79: 0xFF000000 | t.accent_mid,
            80: 0xFF000000 | t.accent_hi,
            85: 0xF4000000 | t.bg_modal,
        }
        for idx, val in bg_greys.items():
            if self._get(m, off, idx) != PAL_SENTINEL:
                self._set_rec(m, off, ptr, idx, val, diffs)

    def _patch_menu_fg(self, m: bytearray, off: int, ptr: int, has_low_tab: bool, diffs: dict) -> None:
        t = self.theme
        if has_low_tab:
            low_map = {
                1: 0xFF000000 | t.accent_hi,
                2: 0xFF000000 | t.graphite,
                4: 0xFF000000 | t.graphite,
                5: 0xFF000000 | t.slate_lo,
            }
            for idx, val in low_map.items():
                if self._get(m, off, idx) != PAL_SENTINEL:
                    self._set_rec(m, off, ptr, idx, val, diffs)

        fg_common = {
            16: 0xFF000000 | t.accent_hi,
            17: 0xAA000000 | t.accent_hi,
            18: 0x55000000 | t.accent_hi,
            25: 0xFF000000 | t.fg_plate,
            26: 0xAA000000 | t.fg_plate,
            27: 0x55000000 | t.fg_plate,
            31: 0xFF000000 | t.accent_hi,
            34: 0xFF000000 | t.accent_hi,
            35: 0xFF000000 | t.accent_mid,
            36: 0xFF000000 | t.accent_dark,
            45: 0xFF000000 | t.fg_row,
            47: 0xFF000000 | t.fg_border,
            48: 0xFF000000 | t.fg_plate,
            52: 0x18000000 | t.accent_hi,
            55: 0xAA000000 | t.fg_dim,
            56: 0xFF000000 | t.fg_dim,
            57: 0x55000000 | t.fg_dim,
        }
        for idx, val in fg_common.items():
            if self._get(m, off, idx) != PAL_SENTINEL:
                self._set_rec(m, off, ptr, idx, val, diffs)

        for idx in (75, 76, 77):
            cur = self._get(m, off, idx)
            if cur not in (0, PAL_SENTINEL):
                self._set_rec(m, off, ptr, idx, _with_alpha(cur, t.accent_hi), diffs)
        for idx in (78, 79, 80):
            cur = self._get(m, off, idx)
            if cur not in (0, PAL_SENTINEL):
                self._set_rec(m, off, ptr, idx, _with_alpha(cur, t.crimson), diffs)

    def _patch_scp_pm(self, m: bytearray, off: int, ptr: int, diffs: dict) -> None:
        t = self.theme
        scp_map = {
            1:   0xFF000000 | t.accent_hi,
            19:  0xFF000000 | t.accent_hi,
            37:  0xFF000000 | t.accent_hi,
            69:  0xAA000000 | t.accent_hi,
            29:  0xFF000000 | t.velvet_lo,
            30:  0xFF000000 | t.velvet,
            68:  0xFF000000 | t.velvet,
            70:  0xFF000000 | t.scp_bevel_a,
            71:  0xFF000000 | t.velvet_hi,
            78:  0xFF000000 | t.accent_mid,
            79:  0xFF000000 | t.velvet_lo,
            82:  0xFF000000 | t.velvet_hi,
            83:  0xFF000000 | t.scp_bevel_b,
            92:  0xFF000000 | t.velvet_lo,
            103: 0xFF000000 | t.velvet,
            28:  0xFF000000 | t.scp_bg_a,
            45:  0xFF000000 | t.scp_bg_b,
            48:  0xFF000000 | t.scp_cell_a,
            51:  0xFF000000 | t.scp_cell_b,
            63:  0xFF000000 | t.scp_cell_c,
            65:  0xFF000000 | t.scp_slate,
            81:  0xF4000000 | t.scp_panel,
            84:  0xEE000000 | t.scp_slate,
            91:  0xFF000000 | t.scp_bg_a,
            93:  0xEE000000 | t.scp_rim,
            96:  0xFF000000 | t.scp_deep,
        }
        assert SCP_PROTECTED_COLOR_WHEEL_INDICES.isdisjoint(scp_map.keys())
        for idx, val in scp_map.items():
            if self._get(m, off, idx) != PAL_SENTINEL:
                self._set_rec(m, off, ptr, idx, val, diffs)

    def _patch_hud_and_overlays(
        self,
        m: bytearray,
        o: Callable[[int], int],
        handled: set[int],
        diffs: dict[int, tuple[int, int]],
    ) -> None:
        t = self.theme
        for addr in range(PAL_SCAN_START, PAL_SCAN_END, 4):
            cnt, ptr = struct.unpack_from('<II', m, o(addr))
            if cnt != 256 or not (PAL_BASE <= ptr <= PAL_DATA_MAX) or ptr in handled:
                continue
            handled.add(ptr)
            off = o(ptr)
            for i in range(256):
                e = self._get(m, off, i)
                if e in (0, PAL_SENTINEL):
                    continue
                rgb = e & 0xFFFFFF
                if rgb in LIME_HI:
                    self._set_rec(m, off, ptr, i, _with_alpha(e, t.accent_hi), diffs)
                elif rgb in LIME_MID:
                    self._set_rec(m, off, ptr, i, _with_alpha(e, t.accent_mid), diffs)
                elif rgb in LIME_LO:
                    self._set_rec(m, off, ptr, i, _with_alpha(e, t.accent_dark), diffs)

    def apply(self, m: bytearray, o: Callable[[int], int]) -> list[tuple[int, int, int]]:
        """Patch `m` in-place to `self.theme` and return sorted
        `[(byte_offset_from_PAL_BASE, stock_u32, themed_u32), ...]` for runtime toggling."""
        handled: set[int] = set()
        diffs: dict[int, tuple[int, int]] = {}
        for p in MENU_BG_1:
            self._patch_menu_bg(m, self.verify_palette(m, o, p), p, True, diffs)
            handled.add(p)
        for p in MENU_BG_3:
            self._patch_menu_bg(m, self.verify_palette(m, o, p), p, False, diffs)
            handled.add(p)
        for p in MENU_FG_1 + MENU_FG_2:
            self._patch_menu_fg(m, self.verify_palette(m, o, p), p, True, diffs)
            handled.add(p)
        for p in MENU_FG_3:
            self._patch_menu_fg(m, self.verify_palette(m, o, p), p, False, diffs)
            handled.add(p)
        for p in SCP_PM:
            self._patch_scp_pm(m, self.verify_palette(m, o, p), p, diffs)
            handled.add(p)
        self._patch_hud_and_overlays(m, o, handled, diffs)
        return [(addr - PAL_BASE, st, lc) for addr, (st, lc) in sorted(diffs.items())]

    @classmethod
    def apply_multi(
        cls,
        m: bytearray,
        o: Callable[[int], int],
        primary: ThemeSpec = LEICA_WETZLAR_THEME,
        secondary: ThemeSpec = NOSTALGIA_FILM_THEME,
    ) -> list[tuple[int, int, int, int]]:
        """Patch `m` in-place to `primary` (mode 1) and also compute `secondary` (mode 2)
        against unmodified stock palettes, returning `[(byte_off, stock, primary, secondary), ...]`."""
        lo, hi = o(PAL_SCAN_START), o(PAL_SCAN_END)
        stock_slice = bytes(m[lo:hi])
        d1 = {off: (st, v1) for off, st, v1 in cls(primary).apply(m, o)}
        m2 = bytearray(m)
        m2[lo:hi] = stock_slice
        d2 = {off: (st, v2) for off, st, v2 in cls(secondary).apply(m2, o)}
        out: list[tuple[int, int, int, int]] = []
        for off in sorted(set(d1) | set(d2)):
            st = d1[off][0] if off in d1 else d2[off][0]
            v1 = d1[off][1] if off in d1 else st
            v2 = d2[off][1] if off in d2 else st
            out.append((off, st, v1, v2))
        return out

    @staticmethod
    def emit_pal_inc(
        entries: list[tuple[int, int, int]],
        section: str = '.ext13',
        sym_prefix: str = 'UI_PAL',
        table_label: str = 'ui_pal_tab',
    ) -> str:
        """Emit MN103E assembly `.inc` delta table (`{u32 off, u32 stock, u32 themed}`)."""
        lines = [
            f'.section {section},"ax"',
            ' .balign 4',
            f' .set {sym_prefix}_BASE_C, 0x{PAL_BASE:08x}',
            f' .set {sym_prefix}_BASE_U, 0x{PAL_BASE + 0x40000000:08x}',
            f' .set {sym_prefix}_COUNT, {len(entries)}',
            f'{table_label}:',
        ]
        for off, st, lc in entries:
            assert 0 <= off < 0x30000 and off % 4 == 0
            lines.append(f' .long 0x{off:x}, 0x{st:08x}, 0x{lc:08x}')
        lines.append(f'{table_label}_end:')
        return '\n'.join(lines) + '\n'

    @staticmethod
    def emit_multi_pal_inc(
        entries: list[tuple[int, int, int, int]],
        section: str = '.ext13',
        sym_prefix: str = 'UI_PAL',
        table_label: str = 'ui_pal_tab',
        colors_label: str = 'ui_pal_colors',
    ) -> str:
        """Emit compact dictionary-compressed 3-theme CLUT table (`0=Stock, 1=Leica, 2=Film`)."""
        color_map: dict[tuple[int, int, int], int] = {}
        colors: list[tuple[int, int, int]] = []
        rows: list[tuple[int, int]] = []
        for off, st, v1, v2 in entries:
            assert 0 <= off < 0x30000 and off % 4 == 0
            word_off = off // 4
            assert word_off < 0xFFFF
            triple = (st, v1, v2)
            cidx = color_map.get(triple)
            if cidx is None:
                cidx = len(colors)
                color_map[triple] = cidx
                colors.append(triple)
            assert cidx < 0xFFFF
            rows.append((word_off, cidx))
        lines = [
            f'.section {section},"ax"',
            ' .balign 4',
            f' .set {sym_prefix}_BASE_C, 0x{PAL_BASE:08x}',
            f' .set {sym_prefix}_BASE_U, 0x{PAL_BASE + 0x40000000:08x}',
            f' .set {sym_prefix}_COUNT, {len(rows)}',
            f' .set {sym_prefix}_COLORS, {len(colors)}',
            f'{colors_label}:',
        ]
        for st, v1, v2 in colors:
            lines.append(f' .long 0x{st:08x}, 0x{v1:08x}, 0x{v2:08x}')
        lines.append(f'{table_label}:')
        for word_off, cidx in rows:
            lines.append(f' .hword {word_off}, {cidx}')
        lines.append(' .hword 0xffff, 0')
        lines.append(f'{table_label}_end:')
        return '\n'.join(lines) + '\n'
