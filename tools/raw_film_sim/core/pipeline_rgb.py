"""
Method 2 — Fast RGB Physics Pipeline v2
Scene-Linear Rec.2020 -> Scanner Metering -> Emulsion Crosstalk & 6-Sector Hue -> Halation
-> H&D Curve + DIR + Adjacency -> Dye-Cloud Grain -> Beer-Lambert Print Paper -> sRGB.
"""

from __future__ import annotations

from dataclasses import dataclass
from typing import Dict, Tuple

import numpy as np
from scipy.ndimage import gaussian_filter

from .color import REC2020_TO_SRGB, linear_to_srgb_u8, luma_rec2020
from .physics import apply_dye_cloud_grain, apply_halation, compute_scanner_auto_gain


@dataclass(frozen=True)
class FilmStock:
    name: str
    label: str
    is_slide: bool = False
    target_mid_luma: float = 0.165
    max_p98_luma: float = 1.45
    wb_shift: Tuple[float, float, float] = (1.0, 1.0, 1.0)
    emulsion_matrix: Tuple[Tuple[float, float, float], ...] = (
        (1.0, 0.0, 0.0),
        (0.0, 1.0, 0.0),
        (0.0, 0.0, 1.0),
    )
    halation_strength: float = 0.06
    halation_threshold: float = 0.82
    halation_radius_px: float = 14.0
    halation_tint: Tuple[float, float, float] = (1.0, 0.22, 0.02)
    gamma: Tuple[float, float, float] = (0.64, 0.64, 0.64)
    d_min: Tuple[float, float, float] = (0.08, 0.08, 0.08)
    d_max: Tuple[float, float, float] = (2.35, 2.35, 2.35)
    log_e_mid: Tuple[float, float, float] = (-0.745, -0.745, -0.745)
    shoulder_asymmetry: float = 0.96
    dir_strength: float = 0.11
    adjacency_strength: float = 0.05
    midtone_tint: Tuple[float, float, float] = (0.0, 0.0, 0.0)
    shadow_tint: Tuple[float, float, float] = (0.0, 0.0, 0.0)
    print_gamma: Tuple[float, float, float] = (2.10, 2.10, 2.10)
    print_exposure: float = 0.0
    paper_d_min: Tuple[float, float, float] = (0.018, 0.016, 0.018)
    paper_d_max: Tuple[float, float, float] = (2.65, 2.68, 2.65)
    highlight_desat: float = 0.35
    hue_shifts_deg: Tuple[float, float, float, float, float, float] = (0.0, 0.0, 0.0, 0.0, 0.0, 0.0)
    sat_scales: Tuple[float, float, float, float, float, float] = (1.0, 1.0, 1.0, 1.0, 1.0, 1.0)
    luma_gains: Tuple[float, float, float, float, float, float] = (1.0, 1.0, 1.0, 1.0, 1.0, 1.0)
    grain_amount: float = 0.032
    grain_size: float = 0.85
    mtf_sigma: float = 0.28


FILM_STOCKS: Dict[str, FilmStock] = {
    "gold_200": FilmStock(
        name="gold_200",
        label="Kodak Gold 200",
        target_mid_luma=0.135,
        max_p98_luma=1.15,
        emulsion_matrix=((0.95, 0.06, -0.01), (0.03, 0.95, 0.02), (-0.01, 0.04, 0.97)),
        halation_strength=0.06,
        halation_threshold=0.82,
        halation_radius_px=12.0,
        halation_tint=(1.0, 0.26, 0.03),
        gamma=(0.62, 0.63, 0.62),
        d_min=(0.07, 0.07, 0.07),
        d_max=(2.40, 2.40, 2.40),
        shoulder_asymmetry=0.90,
        dir_strength=0.06,
        adjacency_strength=0.04,
        midtone_tint=(-0.045, -0.010, 0.042),
        shadow_tint=(-0.060, 0.028, 0.012),
        print_gamma=(1.96, 1.98, 1.95),
        print_exposure=0.01,
        paper_d_min=(0.024, 0.018, 0.019),
        paper_d_max=(2.75, 2.85, 2.82),
        highlight_desat=0.48,
        hue_shifts_deg=(2.0, -2.0, -8.0, -2.0, -5.0, 24.0),
        sat_scales=(0.88, 1.04, 0.80, 0.88, 0.92, 1.18),
        luma_gains=(1.00, 1.08, 0.94, 1.02, 1.04, 1.24),
        grain_amount=0.036,
        grain_size=0.92,
        mtf_sigma=0.25,
    ),
    "portra_400": FilmStock(
        name="portra_400",
        label="Kodak Portra 400",
        target_mid_luma=0.180,
        max_p98_luma=1.50,
        wb_shift=(1.01, 1.00, 0.99),
        emulsion_matrix=((0.94, 0.07, -0.01), (0.03, 0.93, 0.04), (-0.01, 0.05, 0.96)),
        halation_strength=0.05,
        halation_threshold=0.85,
        halation_radius_px=11.0,
        halation_tint=(1.0, 0.28, 0.04),
        gamma=(0.56, 0.57, 0.56),
        d_min=(0.09, 0.09, 0.09),
        d_max=(2.35, 2.35, 2.35),
        shoulder_asymmetry=0.88,
        dir_strength=0.08,
        adjacency_strength=0.04,
        midtone_tint=(-0.032, -0.006, 0.028),
        shadow_tint=(-0.018, 0.002, 0.012),
        print_gamma=(1.78, 1.80, 1.76),
        print_exposure=0.08,
        paper_d_min=(0.020, 0.019, 0.022),
        paper_d_max=(2.25, 2.28, 2.24),
        highlight_desat=0.48,
        hue_shifts_deg=(3.0, 2.0, -3.0, -2.0, -5.0, 6.0),
        sat_scales=(0.92, 0.96, 0.88, 0.92, 0.94, 1.04),
        luma_gains=(1.04, 1.06, 1.00, 1.03, 1.04, 1.08),
        grain_amount=0.028,
        grain_size=0.80,
        mtf_sigma=0.28,
    ),
    "cinestill_800t": FilmStock(
        name="cinestill_800t",
        label="CineStill 800T",
        target_mid_luma=0.145,
        max_p98_luma=1.15,
        wb_shift=(0.90, 1.01, 1.15),
        emulsion_matrix=((0.96, 0.07, -0.03), (-0.02, 0.97, 0.05), (-0.01, 0.04, 0.97)),
        halation_strength=1.25,
        halation_threshold=0.42,
        halation_radius_px=28.0,
        halation_tint=(1.0, 0.11, 0.005),
        gamma=(0.64, 0.65, 0.66),
        d_min=(0.07, 0.08, 0.09),
        d_max=(2.38, 2.38, 2.38),
        log_e_mid=(-0.750, -0.745, -0.730),
        shoulder_asymmetry=0.95,
        dir_strength=0.15,
        adjacency_strength=0.06,
        midtone_tint=(0.018, -0.008, -0.022),
        shadow_tint=(0.045, -0.012, -0.030),
        print_gamma=(2.05, 2.08, 2.02),
        print_exposure=0.02,
        paper_d_min=(0.016, 0.020, 0.024),
        paper_d_max=(2.60, 2.45, 2.35),
        highlight_desat=0.30,
        hue_shifts_deg=(-2.0, 2.0, 4.0, 2.0, -4.0, 4.0),
        sat_scales=(1.12, 1.04, 0.96, 1.08, 1.06, 1.08),
        luma_gains=(1.02, 1.02, 0.98, 1.02, 1.00, 1.04),
        grain_amount=0.040,
        grain_size=1.00,
        mtf_sigma=0.32,
    ),
    "velvia_50": FilmStock(
        name="velvia_50",
        label="Fujichrome Velvia 50",
        is_slide=True,
        target_mid_luma=0.165,
        max_p98_luma=1.40,
        wb_shift=(1.00, 1.00, 1.01),
        emulsion_matrix=((1.02, -0.01, -0.01), (-0.02, 1.04, -0.02), (0.01, -0.02, 1.01)),
        halation_strength=0.04,
        halation_threshold=0.90,
        halation_radius_px=9.0,
        halation_tint=(1.0, 0.22, 0.04),
        gamma=(0.73, 0.75, 0.74),
        d_min=(0.05, 0.05, 0.05),
        d_max=(2.50, 2.50, 2.50),
        shoulder_asymmetry=1.02,
        dir_strength=0.15,
        adjacency_strength=0.07,
        midtone_tint=(-0.008, 0.006, -0.010),
        shadow_tint=(0.005, 0.005, -0.010),
        print_gamma=(2.20, 2.24, 2.20),
        print_exposure=0.02,
        paper_d_min=(0.014, 0.014, 0.014),
        paper_d_max=(2.90, 2.90, 2.85),
        highlight_desat=0.28,
        hue_shifts_deg=(-2.0, 1.0, 6.0, -2.0, 2.0, 8.0),
        sat_scales=(1.14, 1.12, 1.18, 1.10, 1.16, 1.22),
        luma_gains=(1.00, 1.04, 0.96, 1.00, 0.98, 1.10),
        grain_amount=0.016,
        grain_size=0.65,
        mtf_sigma=0.16,
    ),
}


def _apply_spectral_hue_response(img_lin: np.ndarray, stock: FilmStock) -> np.ndarray:
    if (
        all(abs(x) < 1e-4 for x in stock.hue_shifts_deg)
        and all(abs(x - 1.0) < 1e-4 for x in stock.sat_scales)
        and all(abs(x - 1.0) < 1e-4 for x in stock.luma_gains)
    ):
        return img_lin

    r, g, b = img_lin[:, :, 0], img_lin[:, :, 1], img_lin[:, :, 2]
    luma = luma_rec2020(img_lin)
    c_x = r - 0.5 * g - 0.5 * b
    c_y = 0.8660254 * (g - b)
    chroma = np.sqrt(c_x * c_x + c_y * c_y)
    hue = np.arctan2(c_y, c_x)

    sector_centers = np.deg2rad([0.0, 60.0, 120.0, 180.0, 240.0, 300.0]).astype(np.float32)
    d_hue = np.zeros_like(hue)
    s_scale = np.zeros_like(hue)
    l_gain = np.zeros_like(hue)
    w_sum = np.zeros_like(hue)

    for idx, center in enumerate(sector_centers):
        diff = np.arctan2(np.sin(hue - center), np.cos(hue - center))
        w = np.exp(-0.5 * (diff / np.deg2rad(38.0)) ** 2).astype(np.float32)
        d_hue += w * np.deg2rad(stock.hue_shifts_deg[idx])
        s_scale += w * stock.sat_scales[idx]
        l_gain += w * stock.luma_gains[idx]
        w_sum += w

    w_sum = np.maximum(w_sum, 1e-5)
    rel_chroma = chroma / (luma + 0.04)
    chroma_mask = np.clip(rel_chroma / (0.35 + rel_chroma), 0.0, 1.0)

    eff_dh = (d_hue / w_sum) * chroma_mask
    eff_s = 1.0 + ((s_scale / w_sum) - 1.0) * chroma_mask
    eff_l = 1.0 + ((l_gain / w_sum) - 1.0) * chroma_mask

    cos_dh, sin_dh = np.cos(eff_dh), np.sin(eff_dh)
    new_cx = (c_x * cos_dh - c_y * sin_dh) * eff_s
    new_cy = (c_x * sin_dh + c_y * cos_dh) * eff_s

    dr = (2.0 / 3.0) * new_cx
    dg = -(1.0 / 3.0) * new_cx + (1.0 / 1.7320508) * new_cy
    db = -(1.0 / 3.0) * new_cx - (1.0 / 1.7320508) * new_cy

    offset = luma * eff_l - (0.2627 * dr + 0.6780 * dg + 0.0593 * db)
    return np.maximum(np.stack([dr + offset, dg + offset, db + offset], axis=-1), 0.0)


def develop_rgb(
    lin_rec2020: np.ndarray,
    stock_key: str = "gold_200",
    exposure_ev: float = 0.0,
    auto_exposure: bool = True,
    dir_scale: float = 1.0,
    enable_halation: bool = True,
    enable_grain: bool = True,
    seed: int = 42,
) -> np.ndarray:
    """Run Method 2 (RGB Physics Pipeline v2) -> uint8 sRGB."""
    stock = FILM_STOCKS.get(stock_key, FILM_STOCKS["gold_200"])
    gain = compute_scanner_auto_gain(lin_rec2020, stock.target_mid_luma, stock.max_p98_luma) if auto_exposure else 1.0
    img = lin_rec2020 * gain * (2.0 ** exposure_ev)

    img = img * np.array(stock.wb_shift, dtype=np.float32)[None, None, :]
    img = np.maximum(np.einsum("ij,...j->...i", np.array(stock.emulsion_matrix, dtype=np.float32), img), 0.0)
    img = _apply_spectral_hue_response(img, stock)

    if stock.mtf_sigma > 0.0:
        img = np.stack([gaussian_filter(img[:, :, c], sigma=stock.mtf_sigma) for c in range(3)], axis=-1)

    if enable_halation:
        img = apply_halation(img, stock.halation_strength, stock.halation_threshold, stock.halation_radius_px, stock.halation_tint)

    # Negative sensitometry (H&D + DIR + adjacency)
    log_e = np.log10(np.maximum(img, 1e-5))
    gamma = np.array(stock.gamma, dtype=np.float32)
    d_min = np.array(stock.d_min, dtype=np.float32)
    d_max = np.array(stock.d_max, dtype=np.float32)
    x0 = np.array(stock.log_e_mid, dtype=np.float32)

    def hd(le):
        z = np.clip(-gamma * 2.302585 * (le - x0), -20.0, 20.0)
        return d_min + (d_max - d_min) / np.power(1.0 + np.exp(z), stock.shoulder_asymmetry)

    density = hd(log_e)
    d_mid = hd(np.full(3, -0.7447275, dtype=np.float32))

    k = stock.dir_strength * float(dir_scale)
    dir_mat = np.array([[1 + 2 * k, -k, -k], [-k, 1 + 2 * k, -k], [-k, -k, 1 + 2 * k]], dtype=np.float32)
    density = d_mid + np.einsum("ij,...j->...i", dir_mat, density - d_mid)

    if stock.adjacency_strength > 0.0:
        rad = max(3.0, max(density.shape[:2]) * 0.008)
        local_avg = np.stack([gaussian_filter(density[:, :, c], sigma=rad) for c in range(3)], axis=-1)
        density = density + stock.adjacency_strength * (density - local_avg)

    density = np.clip(density, 0.0, 3.5)
    if enable_grain:
        density = apply_dye_cloud_grain(density, stock.d_min, stock.d_max, stock.grain_amount, stock.grain_size, seed=seed)

    # Beer-Lambert optical print paper
    p_dmin = np.array(stock.paper_d_min, dtype=np.float32)
    p_dmax = np.array(stock.paper_d_max, dtype=np.float32)
    p_gamma = np.array(stock.print_gamma, dtype=np.float32)

    s_mid = np.clip((0.7447275 - p_dmin) / np.maximum(p_dmax - p_dmin, 1e-4), 0.05, 0.95)
    k_slope = p_gamma * 2.302585
    x0_print = np.log((1.0 - s_mid) / s_mid) / k_slope

    z_p = np.clip(-k_slope * (-(density - d_mid) - stock.print_exposure - x0_print), -20.0, 20.0)
    base_sig = 1.0 / (1.0 + np.exp(z_p))
    d_print = p_dmin + (p_dmax - p_dmin) * base_sig

    t = np.mean(base_sig, axis=-1, keepdims=True)
    w_mid = 4.0 * t * (1.0 - t)
    w_shd = np.power(t, 2.2) * (1.0 - 0.65 * np.power(t, 6.0))
    d_print = np.clip(
        d_print
        + w_mid * np.array(stock.midtone_tint, dtype=np.float32)
        + w_shd * np.array(stock.shadow_tint, dtype=np.float32),
        p_dmin * 0.7,
        3.4,
    )

    print_rec = np.power(10.0, -d_print)
    if stock.highlight_desat > 0.0:
        lr = luma_rec2020(print_rec)
        hi_w = np.clip((lr - 0.35) / 0.60, 0.0, 1.0) ** 1.6 * stock.highlight_desat
        print_rec = print_rec * (1.0 - hi_w[:, :, None]) + lr[:, :, None] * hi_w[:, :, None]

    lin_srgb = np.einsum("ij,...j->...i", REC2020_TO_SRGB, print_rec)
    return linear_to_srgb_u8(lin_srgb)
