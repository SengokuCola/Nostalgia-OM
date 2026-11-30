"""
Shared physical spatial & chemical film operators:
  - Highlight-aware lab scanner auto-exposure metering
  - Scene-linear physical Halation (dual-scale film-base scatter)
  - Tri-pack emulsion optical MTF scattering (per-layer PSF)
  - Darkroom chemical developer diffusion / adjacency effect (Eberhard acutance)
  - Density-dependent dye-cloud film grain
  - 3D LUT trilinear lookup & Adobe/DaVinci .cube reader/writer
"""

from __future__ import annotations

from pathlib import Path
from typing import Tuple

import numpy as np
from scipy.ndimage import gaussian_filter

from .color import luma_rec2020


def compute_scanner_auto_gain(
    img_lin_rec2020: np.ndarray,
    target_mid_luma: float = 0.135,
    max_p98_luma: float = 1.15,
) -> float:
    """
    Noritsu/Frontier-style dual-anchor (midtone + highlight) scanner density metering.
    Lifts underexposed digital RAWs (including sky-dominated frames where p50 sits on bright sky)
    while strictly capping P98 highlights so speculars and night scenes never blow out.
    """
    luma = luma_rec2020(img_lin_rec2020)
    p50 = float(np.percentile(luma, 50))
    p95 = float(np.percentile(luma, 95))
    p98 = float(np.percentile(luma, 98))

    gain_mid = target_mid_luma / max(p50, 0.015)
    gain_hi = max_p98_luma / max(p98, 0.05)

    # Highlight floor: if p95 is still dim after midtone gain (e.g., heavily underexposed
    # low-contrast or sky-dominated RAW), gently lift so bright tones reach ~0.48 linear
    min_p95_luma = 0.48
    if p95 * gain_mid < min_p95_luma and p98 > 0.03:
        gain_floor = min_p95_luma / max(p95, 0.02)
        gain_mid = 0.35 * gain_mid + 0.65 * gain_floor

    return float(np.clip(min(gain_mid, gain_hi), 0.55, 7.5))


def apply_halation(
    img_lin: np.ndarray,
    strength: float = 0.06,
    threshold: float = 0.82,
    radius_px: float = 12.0,
    tint: Tuple[float, float, float] = (1.0, 0.26, 0.03),
) -> np.ndarray:
    """Dual-scale physical halation in scene-linear space (film-base back reflection)."""
    if strength <= 0.0:
        return img_lin

    h, w = img_lin.shape[:2]
    scale = max(h, w) / 2000.0
    r_inner = max(1.2, radius_px * 0.30 * scale)
    r_outer = max(3.5, radius_px * 1.45 * scale)

    luma = luma_rec2020(img_lin)
    excess = np.maximum(luma - threshold, 0.0)
    excess = excess / (1.0 + 0.30 * excess)

    glow = 0.55 * gaussian_filter(excess, sigma=r_inner) + 0.45 * gaussian_filter(excess, sigma=r_outer)
    tint_arr = np.array(tint, dtype=np.float32)
    return img_lin + glow[:, :, None] * tint_arr[None, None, :] * strength


def apply_emulsion_mtf(emulsion_exp: np.ndarray, strength: float = 1.0) -> np.ndarray:
    """
    Tri-pack emulsion optical MTF scattering in linear exposure space:
      - Top Blue layer: sharpest
      - Middle Green layer: moderate scatter
      - Bottom Red layer: softest scatter
    """
    if strength <= 0.0 or emulsion_exp.ndim != 3:
        return emulsion_exp

    h, w = emulsion_exp.shape[:2]
    res_scale = max(h, w) / 1400.0
    sigmas_core = (0.85 * res_scale * strength, 0.55 * res_scale * strength, 0.35 * res_scale * strength)
    sigmas_skirt = (2.40 * res_scale * strength, 1.60 * res_scale * strength, 1.10 * res_scale * strength)

    out = np.empty_like(emulsion_exp)
    for c in range(3):
        core = gaussian_filter(emulsion_exp[:, :, c], sigma=max(0.2, sigmas_core[c]))
        skirt = gaussian_filter(emulsion_exp[:, :, c], sigma=max(0.5, sigmas_skirt[c]))
        out[:, :, c] = 0.82 * core + 0.18 * skirt
    return out


def apply_developer_adjacency(d_neg: np.ndarray, strength: float = 1.0) -> np.ndarray:
    """
    Darkroom chemical developer diffusion / adjacency effect (Eberhard acutance)
    in negative density space: enhances organic edge micro-contrast while gently
    compressing large bright regions.
    """
    if strength <= 0.0 or d_neg.ndim != 3:
        return d_neg

    h, w = d_neg.shape[:2]
    r_edge = max(2.2, max(h, w) * 0.0032)
    r_macro = max(12.0, max(h, w) * 0.018)

    out = np.empty_like(d_neg)
    for c in range(3):
        ch = d_neg[:, :, c]
        diff_edge = gaussian_filter(ch, sigma=r_edge)
        diff_macro = gaussian_filter(ch, sigma=r_macro)
        out[:, :, c] = ch + strength * (0.24 * (ch - diff_edge) + 0.14 * (ch - diff_macro))
    return np.maximum(out, 0.0)


def apply_dye_cloud_grain(
    density: np.ndarray,
    d_min: Tuple[float, float, float] = (0.07, 0.07, 0.07),
    d_max: Tuple[float, float, float] = (2.40, 2.40, 2.40),
    grain_amount: float = 0.036,
    grain_size: float = 0.92,
    seed: int = 42,
) -> np.ndarray:
    """Density-dependent, spatially correlated dye-cloud grain in negative density space."""
    if grain_amount <= 0.0 or density.ndim != 3:
        return density

    rng = np.random.default_rng(seed)
    h, w = density.shape[:2]

    d_min_arr = np.array(d_min, dtype=np.float32)
    d_max_arr = np.array(d_max, dtype=np.float32)
    d_norm = np.clip((density - d_min_arr) / np.maximum(d_max_arr - d_min_arr, 1e-4), 0.0, 1.0)
    envelope = np.sqrt(np.maximum(d_norm * (1.0 - 0.50 * d_norm), 0.01))

    base_noise = rng.standard_normal((h, w), dtype=np.float32)
    layer_sigmas = (grain_size * 0.65, grain_size * 0.78, grain_size * 1.05)

    grain = np.empty_like(density)
    for c in range(3):
        ch_noise = 0.62 * base_noise + 0.38 * rng.standard_normal((h, w), dtype=np.float32)
        if layer_sigmas[c] > 0.25:
            ch_noise = gaussian_filter(ch_noise, sigma=layer_sigmas[c])
            ch_noise /= max(float(np.std(ch_noise)), 1e-4)
        grain[:, :, c] = ch_noise * envelope[:, :, c] * grain_amount

    return density + grain


def apply_3d_lut_trilinear(img_u8: np.ndarray, lut: np.ndarray) -> np.ndarray:
    """Fast vectorized trilinear 3D LUT lookup on uint8 sRGB image."""
    n = lut.shape[0]
    f = img_u8.astype(np.float32) / 255.0 * (n - 1)
    r0 = np.clip(np.floor(f[:, :, 0]).astype(np.int32), 0, n - 2)
    g0 = np.clip(np.floor(f[:, :, 1]).astype(np.int32), 0, n - 2)
    b0 = np.clip(np.floor(f[:, :, 2]).astype(np.int32), 0, n - 2)

    dr = (f[:, :, 0] - r0)[:, :, None]
    dg = (f[:, :, 1] - g0)[:, :, None]
    db = (f[:, :, 2] - b0)[:, :, None]

    c000 = lut[r0,     g0,     b0]
    c001 = lut[r0,     g0,     b0 + 1]
    c010 = lut[r0,     g0 + 1, b0]
    c011 = lut[r0,     g0 + 1, b0 + 1]
    c100 = lut[r0 + 1, g0,     b0]
    c101 = lut[r0 + 1, g0,     b0 + 1]
    c110 = lut[r0 + 1, g0 + 1, b0]
    c111 = lut[r0 + 1, g0 + 1, b0 + 1]

    c00 = c000 * (1 - db) + c001 * db
    c01 = c010 * (1 - db) + c011 * db
    c10 = c100 * (1 - db) + c101 * db
    c11 = c110 * (1 - db) + c111 * db

    c0 = c00 * (1 - dg) + c01 * dg
    c1 = c10 * (1 - dg) + c11 * dg
    out = c0 * (1 - dr) + c1 * dr
    return (np.clip(out, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)


def save_cube_lut(lut: np.ndarray, out_path: Path, title: str) -> None:
    """Export standard Adobe/DaVinci .cube 3D LUT (R fastest, G middle, B slowest)."""
    n = lut.shape[0]
    out_path.parent.mkdir(parents=True, exist_ok=True)
    with open(out_path, "w", encoding="utf-8") as f:
        f.write(f'TITLE "{title}"\n')
        f.write(f"LUT_3D_SIZE {n}\n")
        f.write("DOMAIN_MIN 0.0 0.0 0.0\n")
        f.write("DOMAIN_MAX 1.0 1.0 1.0\n")
        for b in range(n):
            for g in range(n):
                for r in range(n):
                    rgb = lut[r, g, b]
                    f.write(f"{rgb[0]:.6f} {rgb[1]:.6f} {rgb[2]:.6f}\n")
