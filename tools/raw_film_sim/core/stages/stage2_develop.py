"""
Stage 2 — Chemical Development (化学显影阶段):
  Relative Latent Emulsion Exposure (rel_exp)
    -> log10 Exposure -> Official Film Datasheet H&D Density Curves
    -> DIR (Developer Inhibitor Releasing) Interlayer Chemical Color Matrix
    -> [3] Darkroom Developer Adjacency Effect (Eberhard Acutance)
    -> [4] Physical Dye-Cloud Film Grain
    -> Developed Negative CMY Dye Density (d_neg)
"""

from __future__ import annotations

from typing import Dict

import numpy as np

from ..physics import apply_developer_adjacency, apply_dye_cloud_grain


def eval_hd_curves(profile: Dict[str, np.ndarray], log_e: np.ndarray) -> np.ndarray:
    """Interpolate official Datasheet H&D sensitometric curves (log10 exposure -> dye density)."""
    le_axis, curves = profile["log_exp"], profile["dens_curves"]
    out = np.empty_like(log_e, dtype=np.float32)
    for c in range(3):
        out[..., c] = np.interp(log_e[..., c], le_axis, curves[:, c])
    return out


def run_stage2_develop(
    rel_exp: np.ndarray,
    neg_profile: Dict[str, np.ndarray],
    dir_scale: float = 1.0,
    enable_adjacency: bool = True,
    enable_grain: bool = True,
    grain_amount: float = 0.028,
    seed: int = 42,
) -> np.ndarray:
    """
    Execute Stage 2 (Chemical Development):
      Relative Latent Exposure -> Negative CMY Dye Density (d_neg).
    Works for both 2D images (H, W, 3) and 1D LUT point grids (N, 3).
    """
    log_e_neg = np.log10(np.maximum(rel_exp, 1e-5))
    d_neg = eval_hd_curves(neg_profile, log_e_neg)
    d_neg_mid = eval_hd_curves(neg_profile, np.zeros(3, dtype=np.float32))

    # DIR Couplers: balanced interlayer chemical inhibition (gentle at 1.0x, strong up to 3.0x)
    base_off = np.array(
        [[0.22, -0.11, -0.11], [-0.11, 0.22, -0.11], [-0.11, -0.11, 0.22]],
        dtype=np.float32,
    )
    dir_mat = np.eye(3, dtype=np.float32) + base_off * float(dir_scale)
    d_neg = np.maximum(d_neg_mid + np.einsum("ij,...j->...i", dir_mat, d_neg - d_neg_mid), 0.0)

    # [3] Eberhard Developer Diffusion / Adjacency Effect
    if enable_adjacency and d_neg.ndim == 3:
        d_neg = apply_developer_adjacency(d_neg, strength=1.0)

    # [4] Density-Dependent Dye-Cloud Film Grain
    if enable_grain and d_neg.ndim == 3:
        d_neg = apply_dye_cloud_grain(d_neg, grain_amount=grain_amount, seed=seed)

    return d_neg
