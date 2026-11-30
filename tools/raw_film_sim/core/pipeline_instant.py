"""
Instant Film Pipeline (一次成像 / 拍立得风格模拟 — 原方案 3 独立模块)

Uses broad-band unmasked dye diffusion curves (37 bands, 380-740nm) that naturally
reproduce the characteristic pastel chroma, lifted milky shadows, and soft highlight
roll-off of Fujifilm Instax / Polaroid instant diffusion print packs.
"""

from __future__ import annotations

from typing import Tuple

import numpy as np
from scipy.ndimage import gaussian_filter

from .color import REC2020_TO_SRGB, XYZ_TO_SRGB, cie_1931_cmf, linear_to_srgb_u8, planck_spd
from .physics import apply_dye_cloud_grain, apply_halation, compute_scanner_auto_gain

WAVELENGTHS = np.linspace(380.0, 740.0, 37, dtype=np.float32)


def _gauss(x: np.ndarray, mu: float, sigma: float) -> np.ndarray:
    return np.exp(-0.5 * ((x - mu) / sigma) ** 2).astype(np.float32)


D65 = planck_spd(WAVELENGTHS, 6504.0, uv_taper=True)
ENLARGER_LAMP = planck_spd(WAVELENGTHS, 3200.0)
_cmf_raw = cie_1931_cmf(WAVELENGTHS)
CMF_NORM = _cmf_raw * (
    np.array([0.95047, 1.00000, 1.08883], dtype=np.float32)
    / np.maximum(np.einsum("l,lc->c", D65, _cmf_raw), 1e-6)
)[None, :]


def _build_basis() -> np.ndarray:
    raw_b = np.stack([
        0.95 / (1.0 + np.exp(-(WAVELENGTHS - 585.0) / 16.0)),
        _gauss(WAVELENGTHS, 540.0, 42.0),
        0.95 / (1.0 + np.exp((WAVELENGTHS - 490.0) / 16.0)),
    ], axis=0).astype(np.float32)
    b_xyz = np.einsum("kl,l,lc->kc", raw_b, D65, CMF_NORM)
    b_srgb = np.einsum("ij,kj->ki", XYZ_TO_SRGB, b_xyz)
    return (np.linalg.inv(b_srgb).astype(np.float32)) @ raw_b


SPECTRAL_BASIS = _build_basis()

# Broad-band unmasked diffusion emulsion & dye curves (signature Instax pastel & milky shadows)
_s_r = 0.96 * _gauss(WAVELENGTHS, 642.0, 32.0) + 0.16 * _gauss(WAVELENGTHS, 412.0, 16.0)
_s_g = 0.96 * _gauss(WAVELENGTHS, 548.0, 29.0)
_s_b = 0.98 * _gauss(WAVELENGTHS, 444.0, 27.0)
INSTANT_SENS = np.stack([_s_r, _s_g, _s_b], axis=0)
INSTANT_SENS /= np.sum(INSTANT_SENS * D65[None, :], axis=1, keepdims=True)

INSTANT_NEG_DYES = np.stack([
    1.00 * _gauss(WAVELENGTHS, 665.0, 48.0) + 0.05 * _gauss(WAVELENGTHS, 535.0, 38.0) + 0.03 * _gauss(WAVELENGTHS, 430.0, 34.0),
    1.00 * _gauss(WAVELENGTHS, 545.0, 40.0) + 0.06 * _gauss(WAVELENGTHS, 435.0, 32.0) + 0.02 * _gauss(WAVELENGTHS, 650.0, 34.0),
    1.00 * _gauss(WAVELENGTHS, 440.0, 38.0) + 0.03 * _gauss(WAVELENGTHS, 525.0, 26.0),
], axis=0).astype(np.float32)

INSTANT_RECEIVER_SENS = np.stack([
    _gauss(WAVELENGTHS, 670.0, 24.0),
    _gauss(WAVELENGTHS, 548.0, 22.0),
    _gauss(WAVELENGTHS, 450.0, 22.0),
], axis=0).astype(np.float32)

INSTANT_RECEIVER_DYES = np.stack([
    1.00 * _gauss(WAVELENGTHS, 655.0, 50.0) + 0.05 * _gauss(WAVELENGTHS, 540.0, 35.0) + 0.03 * _gauss(WAVELENGTHS, 430.0, 30.0),
    1.00 * _gauss(WAVELENGTHS, 542.0, 42.0) + 0.06 * _gauss(WAVELENGTHS, 435.0, 30.0) + 0.02 * _gauss(WAVELENGTHS, 645.0, 30.0),
    1.00 * _gauss(WAVELENGTHS, 442.0, 42.0) + 0.03 * _gauss(WAVELENGTHS, 525.0, 25.0),
], axis=0).astype(np.float32)


def estimate_semantic_masks(lin_srgb: np.ndarray) -> Tuple[np.ndarray, np.ndarray]:
    """Lightweight color-structure detector for foliage & deep violet petals."""
    r, g, b = lin_srgb[:, :, 0], lin_srgb[:, :, 1], lin_srgb[:, :, 2]
    luma = 0.2126 * r + 0.7152 * g + 0.0722 * b

    fol_raw = (
        np.power(np.clip((g - b * 1.18) / (g + b + 0.02), 0.0, 1.0) * np.clip((1.18 * g - r) / (g + 0.03), 0.0, 1.0), 0.75)
        * np.clip((0.55 - luma) / 0.35, 0.0, 1.0)
    )
    foliage = np.clip(gaussian_filter(fol_raw, sigma=3.5) * 1.35, 0.0, 1.0).astype(np.float32)

    rb_min = np.minimum(r, b)
    vio_raw = (
        np.power(np.clip((rb_min - g * 1.15) / (rb_min + g + 0.015), 0.0, 1.0) * np.clip((b - 0.55 * r) / (b + r + 0.015), 0.0, 1.0), 0.65)
        * np.clip((0.45 - g) / 0.30, 0.0, 1.0)
    )
    violet = np.clip(gaussian_filter(vio_raw, sigma=2.5) * 1.8, 0.0, 1.0).astype(np.float32)
    return foliage, violet


def develop_instant_film(
    lin_rec2020: np.ndarray,
    exposure_ev: float = 0.0,
    auto_exposure: bool = True,
    use_semantic_prior: bool = False,
    enable_halation: bool = True,
    enable_grain: bool = True,
    seed: int = 42,
) -> np.ndarray:
    """Run Instant Film (一次成像 / 拍立得) 37-band broad-dye diffusion pipeline -> uint8 sRGB."""
    gain = compute_scanner_auto_gain(lin_rec2020) if auto_exposure else 1.0
    img_rec = lin_rec2020 * gain * (2.0 ** exposure_ev)
    if enable_halation:
        img_rec = apply_halation(img_rec)

    lin_srgb = np.maximum(np.einsum("ij,...j->...i", REC2020_TO_SRGB, img_rec), 0.0)
    spectrum = np.maximum(np.einsum("...c,cl->...l", lin_srgb, SPECTRAL_BASIS), 1e-5)

    if use_semantic_prior:
        fol_m, vio_m = estimate_semantic_masks(lin_srgb)
        red_edge = (0.75 / (1.0 + np.exp(-(WAVELENGTHS - 678.0) / 10.0))).astype(np.float32)
        vio_lobe = (1.45 * _gauss(WAVELENGTHS, 432.0, 22.0) + 1.15 * _gauss(WAVELENGTHS, 642.0, 28.0)).astype(np.float32)
        luma = 0.2126 * lin_srgb[:, :, 0] + 0.7152 * lin_srgb[:, :, 1] + 0.0722 * lin_srgb[:, :, 2]
        spectrum = (
            spectrum
            + (fol_m * (0.06 + 0.45 * luma))[:, :, None] * red_edge[None, None, :]
            + (vio_m * (0.045 + 1.40 * np.power(np.maximum(luma, 1e-4), 0.75)))[:, :, None] * vio_lobe[None, None, :]
        )

    emulsion_exp = np.maximum(np.einsum("...l,l,cl->...c", spectrum, D65, INSTANT_SENS), 1e-5)
    log_e = np.log10(emulsion_exp)
    gamma = np.array([0.52, 0.53, 0.52], dtype=np.float32)
    d_min = np.array([0.07, 0.07, 0.07], dtype=np.float32)
    d_max = np.array([2.35, 2.35, 2.35], dtype=np.float32)

    def neg_hd(le: np.ndarray) -> np.ndarray:
        z = np.clip(-gamma * 2.302585 * (le + 0.82), -20.0, 20.0)
        return d_min + (d_max - d_min) / np.power(1.0 + np.exp(z), 0.90)

    neg_cmy = neg_hd(log_e)
    d_mid = neg_hd(np.full(3, -0.7447275, dtype=np.float32))
    k = 0.07
    dir_mat = np.array([[1 + 2 * k, -k, -k], [-k, 1 + 2 * k, -k], [-k, -k, 1 + 2 * k]], dtype=np.float32)
    neg_cmy = np.clip(d_mid + np.einsum("ij,...j->...i", dir_mat, neg_cmy - d_mid), 0.0, 3.2)

    if enable_grain:
        neg_cmy = apply_dye_cloud_grain(neg_cmy, seed=seed)

    mid_od = np.einsum("c,cl->l", d_mid, INSTANT_NEG_DYES)
    enlarger_ref = np.einsum("l,l,cl->c", ENLARGER_LAMP, np.power(10.0, -mid_od), INSTANT_RECEIVER_SENS)

    neg_trans = np.power(10.0, -np.einsum("...c,cl->...l", neg_cmy, INSTANT_NEG_DYES))
    paper_exp = np.einsum("...l,l,cl->...c", neg_trans, ENLARGER_LAMP, INSTANT_RECEIVER_SENS) / np.maximum(enlarger_ref, 1e-6)

    log_e_p = np.log10(np.maximum(paper_exp, 1e-5))
    p_dmin = np.array([0.022, 0.018, 0.020], dtype=np.float32)
    p_dmax = np.array([2.45, 2.52, 2.50], dtype=np.float32)
    k_p = np.array([1.68, 1.70, 1.66], dtype=np.float32) * 2.302585
    s_mid = np.clip((0.7447275 - p_dmin) / (p_dmax - p_dmin), 0.05, 0.95)
    x0_p = np.log((1.0 - s_mid) / s_mid) / k_p

    base_sig = 1.0 / (1.0 + np.exp(np.clip(-k_p * (log_e_p - x0_p), -20.0, 20.0)))
    paper_cmy = p_dmin + (p_dmax - p_dmin) * base_sig
    t = np.mean(base_sig, axis=-1, keepdims=True)
    paper_cmy = np.clip(
        paper_cmy
        + 4.0 * t * (1.0 - t) * np.array([-0.032, -0.008, 0.030], dtype=np.float32)
        + np.power(t, 2.2) * (1.0 - 0.65 * np.power(t, 6.0)) * np.array([-0.040, 0.018, 0.010], dtype=np.float32),
        0.01,
        3.2,
    )

    paper_refl = np.power(10.0, -np.einsum("...c,cl->...l", paper_cmy, INSTANT_RECEIVER_DYES))
    xyz_out = np.einsum("...l,l,lc->...c", paper_refl, D65, CMF_NORM)
    lin_out = np.einsum("ij,...j->...i", XYZ_TO_SRGB, xyz_out)
    return linear_to_srgb_u8(lin_out)
