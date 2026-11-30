"""
Pluggable Spectral Inversion (RGB -> 81-Band Reflectance Spectrum) Module.

Supports 3 distinct physical spectral-guessing schemes:
  1. "layer_sep" — Physical Layer Separation (Smits 81-band partition-of-unity equivalent 3x3 matrix; ~100x faster, mathematically identical)
  2. "hanatos"   — Jakob-Hanika / Hanatos 14^3 Sigmoid Polynomial LUT (smooth, bounded [0,1], cleanest high-chroma/neon handling)
  3. "usgs"      — USGS-Inspired Natural Reflectance Library (chlorophyll 700nm red edge, Rayleigh sky, skin, mineral brick prior)
"""

from __future__ import annotations

import threading
from typing import Dict, Tuple

import numpy as np

from ..color import XYZ_TO_SRGB, cie_1931_cmf, planck_spd

INVERSION_METHODS: Dict[str, str] = {
    "layer_sep": "物理层分离 (Smits 81段等价极速)",
    "hanatos": "Hanatos 精密表 (14³ Sigmoid 多项式)",
    "usgs": "USGS 自然光谱库 (自然材质先验)",
}

_CACHE_LOCK = threading.Lock()
_HANATOS_LUT_CACHE: Dict[Tuple[int, int], np.ndarray] = {}


class SpectralInverter:
    """Computes film tri-pack emulsion exposures from Linear sRGB using selectable spectral inversion."""

    def __init__(self, wl: np.ndarray, d55: np.ndarray) -> None:
        self.wl = wl.astype(np.float32)  # (81,) 380..780nm
        self.d55 = d55.astype(np.float32)
        self.wl_norm = ((self.wl - 580.0) / 200.0).astype(np.float32)

        # D65 observer matrix M_obs: (3, 81) mapping reflectance R(wl) -> Linear sRGB under D65
        d65 = planck_spd(self.wl, 6504.0, uv_taper=True)
        cmf_raw = cie_1931_cmf(self.wl)
        w65 = np.einsum("l,lc->c", d65, cmf_raw)
        cmf_d65 = cmf_raw * (
            np.array([0.95047, 1.00000, 1.08883], dtype=np.float32) / np.maximum(w65, 1e-6)
        )[None, :]
        self.M_obs = np.einsum("ij,l,lj->il", XYZ_TO_SRGB, d65, cmf_d65).astype(np.float32)

        # 1. Smits partition-of-unity smooth primaries (R + G + B = 1.0 across all wavelengths)
        s_r = 1.0 / (1.0 + np.exp(-(self.wl - 585.0) / 8.5))
        s_b = 1.0 / (1.0 + np.exp((self.wl - 492.0) / 8.5))
        s_g = np.maximum(1.0 - s_r - s_b, 0.0)
        self.smits_primaries = np.stack([s_r, s_g, s_b], axis=0).astype(np.float32)  # (3, 81)

        # 2. USGS-inspired 10-material natural reflectance dictionary + Tikhonov pseudoinverse
        self.usgs_dict, self.usgs_pinv = self._build_usgs_natural_basis()

        # 3. Cached Jakob-Hanika / Hanatos 14^3 sigmoid coefficient LUT (shared across film stocks)
        self._hanatos_lut: np.ndarray | None = None

    def _get_hanatos_lut(self, grid_n: int = 14) -> np.ndarray:
        if self._hanatos_lut is not None:
            return self._hanatos_lut
        key = (len(self.wl), grid_n)
        with _CACHE_LOCK:
            cached = _HANATOS_LUT_CACHE.get(key)
        if cached is None:
            cached = self._build_hanatos_coeff_lut(grid_n=grid_n)
            with _CACHE_LOCK:
                _HANATOS_LUT_CACHE[key] = cached
        self._hanatos_lut = cached
        return cached

    def _build_hanatos_coeff_lut(self, grid_n: int = 14) -> np.ndarray:
        """Solve Jakob-Hanika (c0, c1, c2) algebraic sigmoid coefficients on a 3D sRGB cube."""
        g = np.linspace(0.02, 0.98, grid_n, dtype=np.float32)
        rr, gg, bb = np.meshgrid(g, g, g, indexing="ij")
        targets = np.stack([rr.ravel(), gg.ravel(), bb.ravel()], axis=-1)
        n_pts = targets.shape[0]
        c = np.zeros((n_pts, 3), dtype=np.float32)
        x = self.wl_norm
        x2 = x * x

        for _ in range(14):
            p = c[:, 0:1] * x2 + c[:, 1:2] * x + c[:, 2:3]
            denom = np.power(1.0 + p * p, 1.5)
            r_spec = 0.5 + p / (2.0 * np.sqrt(1.0 + p * p))
            dr_dp = 0.5 / denom

            pred = r_spec @ self.M_obs.T
            err = targets - pred

            jac = np.empty((n_pts, 3, 3), dtype=np.float32)
            jac[:, :, 0] = (dr_dp * x2) @ self.M_obs.T
            jac[:, :, 1] = (dr_dp * x) @ self.M_obs.T
            jac[:, :, 2] = dr_dp @ self.M_obs.T

            jtj = np.einsum("nji,njk->nik", jac, jac) + 1e-3 * np.eye(3, dtype=np.float32)[None, :, :]
            jte = np.einsum("nji,nj->ni", jac, err)
            dc = np.linalg.solve(jtj, jte[..., None])[..., 0]
            c = np.clip(c + 0.85 * dc, -35.0, 35.0)

        return c.reshape(grid_n, grid_n, grid_n, 3)

    def _lookup_hanatos_coeffs(self, lin_srgb: np.ndarray) -> Tuple[np.ndarray, np.ndarray]:
        """Trilinear lookup of (c0, c1, c2) supporting both (H, W, 3) images and (N, 3) LUT grids."""
        lut = self._get_hanatos_lut()
        n = lut.shape[0]
        scale = np.maximum(np.max(lin_srgb, axis=-1, keepdims=True), 1.0)
        refl_rgb = np.clip(lin_srgb / scale, 0.0, 1.0)
        f = refl_rgb * (n - 1)

        r0 = np.clip(np.floor(f[..., 0]).astype(np.int32), 0, n - 2)
        g0 = np.clip(np.floor(f[..., 1]).astype(np.int32), 0, n - 2)
        b0 = np.clip(np.floor(f[..., 2]).astype(np.int32), 0, n - 2)
        dr = (f[..., 0] - r0)[..., None]
        dg = (f[..., 1] - g0)[..., None]
        db = (f[..., 2] - b0)[..., None]

        c00 = lut[r0, g0, b0] * (1.0 - db) + lut[r0, g0, b0 + 1] * db
        c01 = lut[r0, g0 + 1, b0] * (1.0 - db) + lut[r0, g0 + 1, b0 + 1] * db
        c10 = lut[r0 + 1, g0, b0] * (1.0 - db) + lut[r0 + 1, g0, b0 + 1] * db
        c11 = lut[r0 + 1, g0 + 1, b0] * (1.0 - db) + lut[r0 + 1, g0 + 1, b0 + 1] * db
        c0 = c00 * (1.0 - dg) + c01 * dg
        c1 = c10 * (1.0 - dg) + c11 * dg
        coeffs = c0 * (1.0 - dr) + c1 * dr
        return coeffs, scale

    def _build_usgs_natural_basis(self) -> Tuple[np.ndarray, np.ndarray]:
        """Curated 10-material USGS-inspired natural reflectance dictionary."""
        wl = self.wl
        g = lambda mu, s: np.exp(-0.5 * ((wl - mu) / s) ** 2).astype(np.float32)
        dict_list = [
            np.ones_like(wl),                                                      # 1. Neutral white / cloud
            0.05 + 0.16 * g(550, 26) + 0.72 / (1.0 + np.exp(-(wl - 700.0) / 8.0)), # 2. Chlorophyll leaf (700nm red edge)
            0.05 + 0.70 / (1.0 + np.exp(-(wl - 535.0) / 14.0)),                    # 3. Autumn ginkgo yellow
            0.15 + 0.80 * np.power(400.0 / wl, 3.2),                               # 4. Rayleigh clear blue sky
            0.08 + 0.55 / (1.0 + np.exp(-(wl - 585.0) / 22.0)),                    # 5. Red brick / iron oxide
            0.12 + 0.45 / (1.0 + np.exp(-(wl - 545.0) / 35.0)) - 0.12 * g(560, 18),# 6. Human skin melanin/hemoglobin
            0.08 + 0.35 * (wl - 380.0) / 400.0,                                    # 7. Dry soil / wood
            0.45 * g(425, 28) + 0.48 * g(660, 32),                                 # 8. Botanical violet petal
            0.65 * g(485, 38),                                                     # 9. Shallow water / cyan mineral
            0.60 * g(530, 32),                                                     # 10. Sunlit moss / grass
        ]
        d_mat = np.clip(np.stack(dict_list, axis=0), 0.01, 1.0).astype(np.float32)  # (10, 81)
        a_mat = self.M_obs @ d_mat.T  # (3, 10)
        pinv = a_mat.T @ np.linalg.inv(a_mat @ a_mat.T + 1e-4 * np.eye(3, dtype=np.float32))
        return d_mat, pinv.astype(np.float32)

    def build_layer_separation_matrix(self, film_sens: np.ndarray) -> np.ndarray:
        """Pre-integrate Smits 81-band primaries x D55 x Film Datasheet Sensitivity into a 3x3 matrix."""
        return np.einsum("kl,l,lc->ck", self.smits_primaries, self.d55, film_sens).astype(np.float32)

    def compute_emulsion_exposure(
        self,
        lin_srgb: np.ndarray,
        film_sens: np.ndarray,
        method: str = "layer_sep",
        layer_mat: np.ndarray | None = None,
    ) -> np.ndarray:
        """
        Convert Linear sRGB -> 81-band guessed spectrum -> Film tri-pack raw exposure (..., 3).
        Works on both 2D images (H, W, 3) and 1D LUT grids (N, 3).
        """
        if method == "layer_sep":
            mat = layer_mat if layer_mat is not None else self.build_layer_separation_matrix(film_sens)
            return np.maximum(np.einsum("ck,...k->...c", mat, lin_srgb), 1e-6)

        if method == "hanatos":
            coeffs, scale = self._lookup_hanatos_coeffs(lin_srgb)
            x = self.wl_norm
            p = coeffs[..., 0:1] * (x * x) + coeffs[..., 1:2] * x + coeffs[..., 2:3]
            spec = (0.5 + p / (2.0 * np.sqrt(1.0 + p * p))) * scale
            return np.maximum(np.einsum("...l,l,lc->...c", spec, self.d55, film_sens), 1e-6)

        if method == "usgs":
            weights = np.einsum("mk,...k->...m", self.usgs_pinv, lin_srgb)
            spec = np.maximum(np.einsum("...m,ml->...l", weights, self.usgs_dict), 1e-5)
            return np.maximum(np.einsum("...l,l,lc->...c", spec, self.d55, film_sens), 1e-6)

        raise ValueError(f"Unknown spectral inversion method: {method}. Expected one of {list(INVERSION_METHODS)}")
