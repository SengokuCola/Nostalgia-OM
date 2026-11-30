"""
Stage 1 — Optical Exposure (纯光学曝光阶段):
  Scene Linear Rec.2020
    -> Metering & EV Gain
    -> Spectral Inversion (layer_sep / hanatos / usgs) + Film Datasheet Sensitivity
    -> Relative Latent Emulsion Exposure (rel_exp, anchored at 1.0 = 18% mid-gray)
    -> [1] Tri-pack Emulsion Optical MTF Scattering (top blue sharpest -> bottom red softest)
    -> [2] Physical Halation (FFT Film-Base Light-Bounce + Fresnel TIR Ring OR Dual-Scale Gaussian)
"""

from __future__ import annotations

from typing import Tuple

import numpy as np
from scipy.signal import fftconvolve

from ..color import REC2020_TO_SRGB
from ..physics import apply_emulsion_mtf, compute_scanner_auto_gain
from .spectral_inversion import SpectralInverter


def apply_exposure_halation(
    rel_exp: np.ndarray,
    strength: float = 0.08,
    threshold_ev_above_mid: float = 2.4,
    base_thickness_px: float = 8.0,
    tint: Tuple[float, float, float] = (1.0, 0.22, 0.02),
) -> np.ndarray:
    """
    Apply physical film-base light-bounce + Fresnel Total Internal Reflection (TIR) ring halation
    directly in relative emulsion exposure space via FFT convolution.
    """
    if strength <= 0.0 or rel_exp.ndim != 3:
        return rel_exp

    h, w = rel_exp.shape[:2]
    threshold = float(2.0 ** threshold_ev_above_mid)

    luma_exp = 0.26 * rel_exp[:, :, 0] + 0.62 * rel_exp[:, :, 1] + 0.12 * rel_exp[:, :, 2]
    excess_luma = np.maximum(luma_exp - threshold, 0.0)
    excess_luma = excess_luma / (1.0 + 0.06 * excess_luma)

    r_excess = np.maximum(rel_exp[:, :, 0] - threshold * 0.85, 0.0)
    r_excess = r_excess / (1.0 + 0.06 * r_excess)
    g_excess = np.maximum(rel_exp[:, :, 1] - threshold * 0.95, 0.0)
    g_excess = g_excess / (1.0 + 0.06 * g_excess)
    b_excess = np.maximum(rel_exp[:, :, 2] - threshold * 1.05, 0.0)
    b_excess = b_excess / (1.0 + 0.06 * b_excess)

    # FFT Physical Film-Base Bounce + Fresnel Total Internal Reflection (TIR) Ring
    d = max(2.8, base_thickness_px * (max(h, w) / 1400.0))
    rad = int(min(max(28, round(d * 6.0)), 88))
    yy, xx = np.mgrid[-rad:rad + 1, -rad:rad + 1].astype(np.float32)
    r = np.sqrt(xx * xx + yy * yy)

    k_bounce = (d * d) / np.power(r * r + (1.6 * d) ** 2, 1.5)
    r_c = 1.80 * d
    k_tir = np.exp(-0.5 * ((r - r_c) / (0.45 * d)) ** 2) * (1.0 / (1.0 + 0.15 * (r / d)))
    kernel = 0.72 * (k_bounce / np.sum(k_bounce)) + 0.28 * (k_tir / np.sum(k_tir))
    kernel = (kernel / np.sum(kernel)).astype(np.float32)

    glow_r = np.maximum(fftconvolve(0.75 * r_excess + 0.25 * excess_luma, kernel, mode="same"), 0.0).astype(np.float32)
    glow_g = np.maximum(fftconvolve(0.70 * g_excess + 0.30 * excess_luma, kernel, mode="same"), 0.0).astype(np.float32)
    glow_b = np.maximum(fftconvolve(b_excess, kernel, mode="same"), 0.0).astype(np.float32)

    out = rel_exp.copy()
    gain = float(strength) * 1.45
    out[:, :, 0] += glow_r * tint[0] * gain
    out[:, :, 1] += glow_g * tint[1] * gain
    out[:, :, 2] += glow_b * max(tint[2], 0.04) * gain
    return out


def run_stage1_exposure(
    lin_rec2020: np.ndarray,
    inverter: SpectralInverter,
    neg_sens: np.ndarray,
    neg_mid_exp: np.ndarray,
    layer_mat: np.ndarray | None = None,
    inversion_method: str = "layer_sep",
    exposure_ev: float = 0.0,
    auto_exposure: bool = True,
    target_mid_luma: float = 0.135,
    max_p98_luma: float = 1.15,
    enable_mtf: bool = True,
    enable_halation: bool = True,
    halation_strength: float = 0.08,
    halation_threshold_ev: float = 2.4,
    halation_radius_px: float = 8.0,
    halation_tint: Tuple[float, float, float] = (1.0, 0.22, 0.02),
) -> np.ndarray:
    """
    Execute Stage 1 (Optical Exposure):
      Scene Linear Rec.2020 -> Relative Latent Emulsion Exposure (rel_exp, shape HxWx3).
    """
    gain = compute_scanner_auto_gain(lin_rec2020, target_mid_luma, max_p98_luma) if auto_exposure else 1.0
    img_rec = lin_rec2020 * gain * (2.0 ** exposure_ev)
    lin_srgb = np.maximum(np.einsum("ij,...j->...i", REC2020_TO_SRGB, img_rec), 0.0)

    raw_exp = inverter.compute_emulsion_exposure(
        lin_srgb,
        film_sens=neg_sens,
        method=inversion_method,
        layer_mat=layer_mat,
    )
    rel_exp = np.maximum(raw_exp / np.maximum(neg_mid_exp, 1e-12), 1e-5)

    # [1] Tri-pack Emulsion MTF Optical Scattering
    if enable_mtf and rel_exp.ndim == 3:
        rel_exp = apply_emulsion_mtf(rel_exp, strength=1.0)

    # [2] Physical Film-Base TIR Halation
    if enable_halation and rel_exp.ndim == 3:
        rel_exp = apply_exposure_halation(
            rel_exp,
            strength=halation_strength,
            threshold_ev_above_mid=halation_threshold_ev,
            base_thickness_px=halation_radius_px,
            tint=halation_tint,
        )

    return np.maximum(rel_exp, 1e-5)
