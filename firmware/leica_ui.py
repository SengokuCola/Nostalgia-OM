"""Dual-Style UI Theme Adapter (Leica Wetzlar Black/Red + Nostalgia Skeuomorphic Film).

Delegates 130-palette Genifa CLUT verification, color-wheel protection, and
dictionary-compressed 3-theme MN103E assembly generation (`ui_pal.inc`) to `om3_sdk.clut`.
"""
from om3_sdk.clut import LEICA_WETZLAR_THEME, NOSTALGIA_FILM_THEME, PAL_BASE, PaletteEngine

__all__ = ['PAL_BASE', 'LEICA_WETZLAR_THEME', 'NOSTALGIA_FILM_THEME', 'apply', 'pal_inc']


def apply(m, o):
    """Apply `LEICA_WETZLAR_THEME` to `m` and compute `NOSTALGIA_FILM_THEME` delta entries."""
    return PaletteEngine.apply_multi(m, o, LEICA_WETZLAR_THEME, NOSTALGIA_FILM_THEME)


def pal_inc(diffs):
    """Emit `.ext13` compact dictionary-compressed MN103E table (`ui_pal_colors` + `ui_pal_tab`)."""
    return PaletteEngine.emit_multi_pal_inc(diffs)
