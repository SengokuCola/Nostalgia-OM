"""
Color science primitives:
  - Exact D65/D50 transformation matrices (sRGB, Rec.2020, CIE XYZ, Bradford adaptation)
  - sRGB OETF / EOTF encoding & decoding
  - Hue-preserving soft gamut compression
  - Analytic CIE 1931 2-deg observer CMFs & Planckian illuminant SPDs
"""

from __future__ import annotations

import numpy as np


SRGB_TO_REC2020 = np.array([
    [0.6274039, 0.3292830, 0.0433131],
    [0.0690973, 0.9195404, 0.0113623],
    [0.0163914, 0.0880133, 0.8955953],
], dtype=np.float32)

REC2020_TO_SRGB = np.array([
    [ 1.6604910, -0.5876411, -0.0728499],
    [-0.1245505,  1.1328999, -0.0083494],
    [-0.0181508, -0.1005789,  1.1187297],
], dtype=np.float32)

XYZ_TO_SRGB = np.array([
    [ 3.2404542, -1.5371385, -0.4985314],
    [-0.9692660,  1.8760108,  0.0415560],
    [ 0.0556434, -0.2040259,  1.0572252],
], dtype=np.float32)

# Bradford chromatic adaptation: CIE XYZ D50 -> CIE XYZ D65
BRADFORD_D50_TO_D65 = np.array([
    [ 0.9555766, -0.0230393,  0.0631636],
    [-0.0282895,  1.0099416,  0.0210077],
    [ 0.0122982, -0.0204830,  1.3299098],
], dtype=np.float32)


def srgb_to_linear(srgb_01: np.ndarray) -> np.ndarray:
    """Decode sRGB [0, 1] -> Linear sRGB [0, 1]."""
    return np.where(
        srgb_01 <= 0.04045,
        srgb_01 / 12.92,
        np.power(np.maximum((srgb_01 + 0.055) / 1.055, 0.0), 2.4),
    ).astype(np.float32)


def linear_to_srgb(lin_01: np.ndarray) -> np.ndarray:
    """Encode Linear sRGB [0, 1] -> sRGB [0, 1]."""
    lin = np.clip(lin_01, 0.0, 1.0)
    return np.where(
        lin <= 0.0031308,
        12.92 * lin,
        1.055 * np.power(lin, 1.0 / 2.4) - 0.055,
    ).astype(np.float32)


def linear_to_srgb_u8(lin_srgb: np.ndarray) -> np.ndarray:
    """Soft gamut compression + sRGB OETF -> uint8 [0, 255]."""
    compressed = soft_gamut_compress_srgb(lin_srgb)
    srgb = linear_to_srgb(compressed)
    return (np.clip(srgb, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)


def soft_gamut_compress_srgb(lin_srgb: np.ndarray) -> np.ndarray:
    """Gently desaturate negative out-of-sRGB-gamut values toward luminance (hue-preserving)."""
    out = lin_srgb.copy()
    luma = 0.2126 * out[..., 0] + 0.7152 * out[..., 1] + 0.0722 * out[..., 2]
    min_ch = np.min(out, axis=-1)
    oob = min_ch < 0.0
    if np.any(oob):
        denom = np.maximum(luma[oob] - min_ch[oob], 1e-5)
        t = np.clip(luma[oob] / denom, 0.0, 1.0)
        out[oob] = luma[oob, None] * (1.0 - t[:, None]) + out[oob] * t[:, None]
    return np.clip(out, 0.0, 1.0)


def luma_rec2020(img_rec2020: np.ndarray) -> np.ndarray:
    return (
        0.2627 * img_rec2020[..., 0]
        + 0.6780 * img_rec2020[..., 1]
        + 0.0593 * img_rec2020[..., 2]
    ).astype(np.float32)


def cie_1931_cmf(wl: np.ndarray) -> np.ndarray:
    """Analytic approximation of CIE 1931 2-deg color matching functions (Wyman et al. 2013)."""
    def pw(x, mu, s1, s2):
        s = np.where(x < mu, s1, s2)
        return np.exp(-0.5 * ((x - mu) / s) ** 2)

    x_bar = (
        1.056 * pw(wl, 599.8, 37.9, 31.0)
        + 0.362 * pw(wl, 442.0, 16.0, 26.7)
        - 0.065 * pw(wl, 501.1, 20.4, 26.2)
    )
    y_bar = 0.821 * pw(wl, 568.8, 46.9, 40.5) + 0.286 * pw(wl, 530.9, 16.3, 31.1)
    z_bar = 1.217 * pw(wl, 437.0, 11.8, 36.0) + 0.681 * pw(wl, 459.0, 26.0, 13.8)
    return np.stack([np.maximum(x_bar, 0.0), np.maximum(y_bar, 0.0), np.maximum(z_bar, 0.0)], axis=-1).astype(np.float32)


def planck_spd(wl: np.ndarray, temp_k: float, uv_taper: bool = False) -> np.ndarray:
    """Normalized Planckian blackbody spectral power distribution."""
    h_c_k = 1.438777e7
    spd = (wl ** -5.0) / (np.exp(h_c_k / (wl * temp_k)) - 1.0)
    if uv_taper:
        spd = spd / (1.0 + np.exp(-(wl - 392.0) / 8.0))
    return (spd / np.max(spd)).astype(np.float32)
