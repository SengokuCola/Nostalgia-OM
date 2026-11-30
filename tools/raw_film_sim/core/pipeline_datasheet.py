"""
Main Physical Film Pipeline — 81-Band Official Kodak/Fuji Datasheet Engine + Sandwich 3D LUT Baker

Strictly follows the modular 3-stage physical workflow:
  Stage 1 (Optical Exposure):      RGB -> Spectral Inversion (layer_sep / hanatos / usgs)
                                   -> Film Datasheet Sens -> Emulsion MTF -> Physical Halation (FFT TIR / Gaussian)
  Stage 2 (Chemical Development):  Latent Exposure -> H&D Curves -> DIR Couplers -> Eberhard Adjacency -> Dye-Cloud Grain
  Stage 3 (Optical Printing):      Negative Dye Density -> Enlarger -> Paper Datasheet -> sRGB
"""

from __future__ import annotations

import json
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, Tuple

import numpy as np

from .color import (
    BRADFORD_D50_TO_D65,
    REC2020_TO_SRGB,
    XYZ_TO_SRGB,
    cie_1931_cmf,
    linear_to_srgb,
    planck_spd,
    srgb_to_linear,
)
from .physics import (
    apply_3d_lut_trilinear,
    apply_emulsion_mtf,
    compute_scanner_auto_gain,
    save_cube_lut,
)
from .pipeline_rgb import FILM_STOCKS
from .stages import (
    INVERSION_METHODS,
    SpectralInverter,
    eval_hd_curves,
    run_stage1_exposure,
    run_stage2_develop,
    run_stage3_print,
)
from .stages.stage1_exposure import apply_exposure_halation

PROFILES_DIR = Path(__file__).resolve().parent.parent / "profiles"


@dataclass(frozen=True)
class DatasheetCombo:
    key: str
    label: str
    neg_profile: str
    print_profile: str
    halation_stock: str = "gold_200"


DATASHEET_COMBOS: Dict[str, DatasheetCombo] = {
    "ektar_ultra": DatasheetCombo("ektar_ultra", "Kodak Ektar 100 + Ultra Endura", "kodak_ektar_100.json", "kodak_ultra_endura.json", "gold_200"),
    "gold_ultra": DatasheetCombo("gold_ultra", "Kodak Gold 200 + Ultra Endura", "kodak_gold_200.json", "kodak_ultra_endura.json", "gold_200"),
    "gold_portra": DatasheetCombo("gold_portra", "Kodak Gold 200 + Portra Endura", "kodak_gold_200.json", "kodak_portra_endura.json", "gold_200"),
    "portra400_portra": DatasheetCombo("portra400_portra", "Kodak Portra 400 + Portra Endura", "kodak_portra_400.json", "kodak_portra_endura.json", "portra_400"),
    "vision3_500t_2383": DatasheetCombo("vision3_500t_2383", "Kodak Vision3 500T + 2383", "kodak_vision3_500t.json", "kodak_2383.json", "cinestill_800t"),
    "fuji_c200_ca": DatasheetCombo("fuji_c200_ca", "Fujifilm C200 + Crystal Archive", "fujifilm_c200.json", "fujifilm_crystal_archive_typeii.json", "gold_200"),
}


def _load_profile(filename: str) -> Dict[str, np.ndarray]:
    with open(PROFILES_DIR / filename, "r", encoding="utf-8") as f:
        raw = json.load(f)["data"]
    return {
        "wl": np.array(raw["wavelengths"], dtype=np.float32),
        "sens": np.power(10.0, np.nan_to_num(np.array(raw["log_sensitivity"], dtype=np.float32), nan=-10.0)).astype(np.float32),
        "chan_dens": np.maximum(np.nan_to_num(np.array(raw["channel_density"], dtype=np.float32), nan=0.0), 0.0),
        "base_dens": np.maximum(np.nan_to_num(np.array(raw["base_density"], dtype=np.float32), nan=0.0), 0.0),
        "log_exp": np.array(raw["log_exposure"], dtype=np.float32),
        "dens_curves": np.array(raw["density_curves"], dtype=np.float32),
    }


class DatasheetEngine:
    """3-stage 81-band physical film + paper engine driven directly by digitized official Datasheets."""

    def __init__(self, neg_profile: str, print_profile: str) -> None:
        self.neg_name = neg_profile
        self.print_name = print_profile
        self.neg = _load_profile(neg_profile)
        self.paper = _load_profile(print_profile)
        self.wl = self.neg["wl"]

        self.d55 = planck_spd(self.wl, 5503.0, uv_taper=True)
        self.d50 = planck_spd(self.wl, 5003.0, uv_taper=True)
        self.lamp = planck_spd(self.wl, 3200.0)

        cmf = cie_1931_cmf(self.wl)
        w50 = np.einsum("l,lc->c", self.d50, cmf)
        self.cmf_d50 = cmf * (
            np.array([0.96422, 1.00000, 0.82521], dtype=np.float32) / np.maximum(w50, 1e-6)
        )[None, :]

        # Pluggable spectral inverter + pre-integrated stock-specific 3x3 layer-separation matrix
        self.inverter = SpectralInverter(self.wl, self.d55)
        self.layer_mat = self.inverter.build_layer_separation_matrix(self.neg["sens"])

        # Calibrate neutral 18% gray anchor on negative & enlarger
        self.neg_mid_exp = np.einsum("l,lc->c", 0.18 * self.d55, self.neg["sens"])
        d_neg_mid = eval_hd_curves(self.neg, np.zeros(3, dtype=np.float32))
        od_neg_mid = self.neg["base_dens"] + np.einsum("c,lc->l", d_neg_mid, self.neg["chan_dens"])
        self.paper_mid_exp = np.einsum("l,l,lc->c", self.lamp, np.power(10.0, -od_neg_mid), self.paper["sens"])

        refl_white = np.power(10.0, -self.paper["base_dens"])
        xyz_w65 = BRADFORD_D50_TO_D65 @ np.einsum("l,l,lc->c", refl_white, self.d50, self.cmf_d50)
        self.srgb_white = XYZ_TO_SRGB @ xyz_w65

    def develop_linear_srgb(
        self,
        lin_srgb: np.ndarray,
        inversion_method: str = "layer_sep",
        print_ev: float = 0.0,
        enlarger_ym: Tuple[float, float] = (0.0, 0.0),
        dir_scale: float = 1.0,
        enable_mtf: bool = False,
        enable_adjacency: bool = False,
        enable_grain: bool = True,
        seed: int = 42,
    ) -> np.ndarray:
        """Pointwise / spatial 3-stage develop on Linear sRGB -> float32 sRGB [0, 1] (used for LUT baking too)."""
        raw_exp = self.inverter.compute_emulsion_exposure(
            lin_srgb,
            film_sens=self.neg["sens"],
            method=inversion_method,
            layer_mat=self.layer_mat,
        )
        rel_exp = np.maximum(raw_exp / np.maximum(self.neg_mid_exp, 1e-12), 1e-5)

        if enable_mtf and rel_exp.ndim == 3:
            from .physics import apply_emulsion_mtf
            rel_exp = apply_emulsion_mtf(rel_exp, strength=1.0)

        d_neg = run_stage2_develop(
            rel_exp,
            neg_profile=self.neg,
            dir_scale=dir_scale,
            enable_adjacency=enable_adjacency,
            enable_grain=enable_grain,
            seed=seed,
        )
        return run_stage3_print(
            d_neg,
            neg_profile=self.neg,
            paper_profile=self.paper,
            lamp_spd=self.lamp,
            paper_mid_exp=self.paper_mid_exp,
            d50_spd=self.d50,
            cmf_d50=self.cmf_d50,
            srgb_white=self.srgb_white,
            print_ev=print_ev,
            enlarger_ym=enlarger_ym,
        )

    def develop(
        self,
        lin_rec2020: np.ndarray,
        inversion_method: str = "layer_sep",
        exposure_ev: float = 0.0,
        auto_exposure: bool = True,
        dir_scale: float = 1.0,
        enable_halation: bool = True,
        enable_mtf: bool = True,
        enable_adjacency: bool = True,
        enable_grain: bool = True,
        hal_stock_key: str = "gold_200",
        seed: int = 42,
    ) -> np.ndarray:
        """
        Full modular 3-stage physical develop from Scene-Linear Rec.2020 -> uint8 sRGB:
          Stage 1 (Optical Exposure)     -> Metering, Spectral Inversion, Datasheet Sens, MTF, Halation
          Stage 2 (Chemical Development) -> H&D Curves, DIR Couplers, Eberhard Adjacency, Dye-Cloud Grain
          Stage 3 (Optical Printing)     -> Negative Dye Transmission, Enlarger, Paper Datasheet -> sRGB
        """
        st = FILM_STOCKS.get(hal_stock_key, FILM_STOCKS["gold_200"])
        is_cinestill = hal_stock_key == "cinestill_800t"
        hal_thresh_ev = 1.9 if is_cinestill else 2.4
        hal_rad = 10.0 if is_cinestill else 7.5

        # Stage 1: Optical Exposure (Spectral Inversion -> Sens -> MTF -> Halation)
        rel_exp = run_stage1_exposure(
            lin_rec2020,
            inverter=self.inverter,
            neg_sens=self.neg["sens"],
            neg_mid_exp=self.neg_mid_exp,
            layer_mat=self.layer_mat,
            inversion_method=inversion_method,
            exposure_ev=exposure_ev,
            auto_exposure=auto_exposure,
            target_mid_luma=st.target_mid_luma,
            max_p98_luma=st.max_p98_luma,
            enable_mtf=enable_mtf,
            enable_halation=enable_halation,
            halation_strength=st.halation_strength,
            halation_threshold_ev=hal_thresh_ev,
            halation_radius_px=hal_rad,
            halation_tint=st.halation_tint,
        )

        # ISO-aware grain strength: Ektar 100 finest, Gold 200/C200 medium, Portra 400/500T coarser
        if "ektar" in self.neg_name:
            grain_amt = 0.018
        elif "400" in self.neg_name or "500t" in self.neg_name:
            grain_amt = 0.034
        else:
            grain_amt = 0.026

        # Stage 2: Chemical Development (H&D -> DIR -> Eberhard Adjacency -> Dye-Cloud Grain)
        d_neg = run_stage2_develop(
            rel_exp,
            neg_profile=self.neg,
            dir_scale=dir_scale,
            enable_adjacency=enable_adjacency,
            enable_grain=enable_grain,
            grain_amount=grain_amt,
            seed=seed,
        )

        # Stage 3: Optical Printing (Negative Trans -> Enlarger -> Paper Datasheet -> sRGB)
        srgb_01 = run_stage3_print(
            d_neg,
            neg_profile=self.neg,
            paper_profile=self.paper,
            lamp_spd=self.lamp,
            paper_mid_exp=self.paper_mid_exp,
            d50_spd=self.d50,
            cmf_d50=self.cmf_d50,
            srgb_white=self.srgb_white,
        )
        return (np.clip(srgb_01, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)

    def build_lut(
        self,
        lut_size: int = 33,
        dir_scale: float = 1.0,
        inversion_method: str = "layer_sep",
    ) -> np.ndarray:
        """Bake the 81-band pointwise color chemistry into a 33x33x33 float32 sRGB 3D LUT."""
        grid = np.linspace(0.0, 1.0, lut_size, dtype=np.float32)
        rr, gg, bb = np.meshgrid(grid, grid, grid, indexing="ij")
        lin_pts = srgb_to_linear(np.stack([rr.ravel(), gg.ravel(), bb.ravel()], axis=-1))
        out_pts = self.develop_linear_srgb(
            lin_pts,
            inversion_method=inversion_method,
            dir_scale=dir_scale,
            enable_mtf=False,
            enable_adjacency=False,
            enable_grain=False,
        )
        return out_pts.reshape(lut_size, lut_size, lut_size, 3)

    def develop_sandwich_fast(
        self,
        lin_rec2020: np.ndarray,
        lut: np.ndarray,
        exposure_ev: float = 0.0,
        auto_exposure: bool = True,
        enable_mtf: bool = True,
        enable_halation: bool = True,
        enable_grain: bool = True,
        hal_stock_key: str = "gold_200",
        seed: int = 42,
    ) -> np.ndarray:
        """
        Accelerated 3D LUT Sandwich Mode (~0.35s):
          Stage 1 Optical (Metering -> MTF -> FFT TIR / Gaussian Halation)
          -> 33^3 Baked 81-Band Datasheet Color LUT
          -> Lightweight Grain
        """
        st = FILM_STOCKS.get(hal_stock_key, FILM_STOCKS["gold_200"])
        is_cinestill = hal_stock_key == "cinestill_800t"
        gain = compute_scanner_auto_gain(lin_rec2020, st.target_mid_luma, st.max_p98_luma) if auto_exposure else 1.0
        img_rec = lin_rec2020 * gain * (2.0 ** exposure_ev)
        lin_srgb = np.maximum(np.einsum("ij,...j->...i", REC2020_TO_SRGB, img_rec), 0.0)

        # Normalize to relative exposure (~1.0 = 18% mid-gray) so MTF & Halation match full Stage 1 physics
        rel_exp = lin_srgb / 0.18
        if enable_mtf and rel_exp.ndim == 3:
            rel_exp = apply_emulsion_mtf(rel_exp, strength=1.0)
        if enable_halation and rel_exp.ndim == 3:
            rel_exp = apply_exposure_halation(
                rel_exp,
                strength=st.halation_strength,
                threshold_ev_above_mid=1.9 if is_cinestill else 2.4,
                base_thickness_px=10.0 if is_cinestill else 7.5,
                tint=st.halation_tint,
            )

        lin_srgb = np.clip(rel_exp * 0.18, 0.0, 1.0)
        u8_in = (linear_to_srgb(lin_srgb) * 255.0 + 0.5).astype(np.uint8)
        out = apply_3d_lut_trilinear(u8_in, lut)

        if enable_grain:
            rng = np.random.default_rng(seed)
            f = out.astype(np.float32) / 255.0
            env = np.sqrt(np.maximum(f * (1.0 - 0.55 * f), 0.02))
            noise = rng.standard_normal(f.shape[:2], dtype=np.float32)[:, :, None] * 0.022
            out = (np.clip(f + noise * env, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)
        return out

    def export_cube(
        self,
        out_path: Path,
        lut_size: int = 33,
        dir_scale: float = 1.0,
        inversion_method: str = "layer_sep",
    ) -> None:
        lut = self.build_lut(lut_size=lut_size, dir_scale=dir_scale, inversion_method=inversion_method)
        save_cube_lut(lut, out_path, title=f"{self.neg_name} + {self.print_name} ({inversion_method})")


__all__ = [
    "DATASHEET_COMBOS",
    "DatasheetCombo",
    "DatasheetEngine",
    "INVERSION_METHODS",
]
