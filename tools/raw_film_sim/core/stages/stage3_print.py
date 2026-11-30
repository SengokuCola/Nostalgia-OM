"""
Stage 3 — Optical Printing (光学印相转正片阶段):
  Developed Negative CMY Dye Density (d_neg)
    -> Negative Spectral Optical Density & Beer-Lambert Transmittance (10^-OD)
    -> Enlarger Tungsten Lamp (3200K) x Official Print Paper Datasheet Sensitivity
    -> Print Paper H&D Density Curves -> Paper Spectral Reflectance
    -> D50 Viewing Illuminant -> CIE 1931 XYZ -> Bradford D50->D65 -> Linear sRGB -> Gamut & sRGB OETF
"""

from __future__ import annotations

from typing import Dict, Tuple

import numpy as np

from ..color import (
    BRADFORD_D50_TO_D65,
    XYZ_TO_SRGB,
    linear_to_srgb,
    soft_gamut_compress_srgb,
)
from .stage2_develop import eval_hd_curves


def run_stage3_print(
    d_neg: np.ndarray,
    neg_profile: Dict[str, np.ndarray],
    paper_profile: Dict[str, np.ndarray],
    lamp_spd: np.ndarray,
    paper_mid_exp: np.ndarray,
    d50_spd: np.ndarray,
    cmf_d50: np.ndarray,
    srgb_white: np.ndarray,
    print_ev: float = 0.0,
    enlarger_ym: Tuple[float, float] = (0.0, 0.0),
) -> np.ndarray:
    """
    Execute Stage 3 (Optical Enlarger Printing):
      Negative CMY Dye Density -> float32 sRGB [0, 1].
    Works for both 2D images (H, W, 3) and 1D LUT point grids (N, 3).
    """
    od_neg = neg_profile["base_dens"] + np.einsum("...c,lc->...l", d_neg, neg_profile["chan_dens"])
    trans_neg = np.power(10.0, -od_neg)

    raw_paper_exp = np.einsum("...l,l,lc->...c", trans_neg, lamp_spd, paper_profile["sens"])
    y_filt, m_filt = enlarger_ym
    log_e_paper = (
        np.log10(np.maximum(raw_paper_exp / np.maximum(paper_mid_exp, 1e-12), 1e-5))
        - print_ev * 0.30103
        + np.array([0.0, -m_filt, -y_filt], dtype=np.float32)
    )
    d_paper = eval_hd_curves(paper_profile, log_e_paper)

    od_paper = paper_profile["base_dens"] + np.einsum("...c,lc->...l", d_paper, paper_profile["chan_dens"])
    refl_paper = np.power(10.0, -od_paper)
    xyz_65 = np.einsum(
        "ij,...j->...i",
        BRADFORD_D50_TO_D65,
        np.einsum("...l,l,lc->...c", refl_paper, d50_spd, cmf_d50),
    )
    lin_out = np.einsum("ij,...j->...i", XYZ_TO_SRGB, xyz_65) / np.maximum(srgb_white, 1e-4)
    return linear_to_srgb(soft_gamut_compress_srgb(lin_out))
