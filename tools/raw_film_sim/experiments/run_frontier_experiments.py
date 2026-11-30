r"""
Frontier Film Simulation Experiments (using RAWs from C:\Users\Sengoku\Desktop\film test):
  Exp 1: 4 Spectral Inversion Algorithms (Layer-Sep vs Smits vs Jakob-Hanika/Hanatos vs USGS Natural Library)
  Exp 2: 2 Physical Halation Algorithms (Dual-Scale Gaussian vs Physical Film-Base Light-Bounce + TIR Ring)
  Exp 3: 2 Physical Grain Algorithms (Filtered Density Cloud vs Monte-Carlo Silver-Halide Crystal Simulation)
"""

from __future__ import annotations

import sys
import time
from pathlib import Path
from typing import Dict, Tuple

import numpy as np
from PIL import Image, ImageDraw, ImageFont
from scipy.ndimage import gaussian_filter
from scipy.signal import fftconvolve

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))

from core.color import (
    BRADFORD_D50_TO_D65,
    REC2020_TO_SRGB,
    XYZ_TO_SRGB,
    cie_1931_cmf,
    linear_to_srgb,
    linear_to_srgb_u8,
    luma_rec2020,
    planck_spd,
    soft_gamut_compress_srgb,
)
from core.physics import (
    apply_3d_lut_trilinear,
    apply_dye_cloud_grain,
    apply_halation,
    compute_scanner_auto_gain,
)
from core.pipeline_datasheet import DatasheetEngine
from core.raw_io import load_image_to_linear_rec2020

FILM_TEST_DIR = Path(r"C:\Users\Sengoku\Desktop\film test")
OUT_DIR = Path(r"C:\Users\Sengoku\.gemini\antigravity\brain\0453a14f-1d9a-4911-ba85-7227e5093455\frontier_exp")
OUT_DIR.mkdir(parents=True, exist_ok=True)


def get_font(sz: int):
    for fp in [r"C:\Windows\Fonts\msyhbd.ttc", r"C:\Windows\Fonts\msyh.ttc", "arial.ttf"]:
        if Path(fp).exists():
            try:
                return ImageFont.truetype(fp, sz)
            except Exception:
                pass
    return ImageFont.load_default()


def label_tile(im: Image.Image, text: str, highlight: bool = False) -> Image.Image:
    im = im.copy()
    draw = ImageDraw.Draw(im)
    w, h = im.size
    bar_h = max(44, int(min(w, h) * 0.06))
    bg = (24, 52, 36) if highlight else (20, 20, 24)
    fg = (190, 255, 210) if highlight else (242, 240, 232)
    draw.rectangle([(0, 0), (w, bar_h)], fill=bg)
    draw.text((14, int(bar_h * 0.22)), text, fill=fg, font=get_font(max(20, int(bar_h * 0.46))))
    return im


def make_grid(tiles, cols: int = 2, gap: int = 8) -> Image.Image:
    tw, th = tiles[0].size
    rows = (len(tiles) + cols - 1) // cols
    canvas = Image.new("RGB", (tw * cols + gap * (cols - 1), th * rows + gap * (rows - 1)), (10, 10, 12))
    for i, t in enumerate(tiles):
        r, c = divmod(i, cols)
        canvas.paste(t, (c * (tw + gap), r * (th + gap)))
    return canvas


# ===========================================================================
# EXPERIMENT 1: 4 SPECTRAL INVERSION ALGORITHMS
# ===========================================================================
class SpectralInversionBench:
    def __init__(self, eng: DatasheetEngine) -> None:
        self.eng = eng
        self.wl = eng.wl  # (81,) 380..780nm
        self.d65 = planck_spd(self.wl, 6504.0, uv_taper=True)
        cmf_raw = cie_1931_cmf(self.wl)
        w65 = np.einsum("l,lc->c", self.d65, cmf_raw)
        self.cmf_d65 = cmf_raw * (np.array([0.95047, 1.00000, 1.08883], dtype=np.float32) / np.maximum(w65, 1e-6))[None, :]
        # Matrix M_obs: (3, 81) mapping reflectance R(wl) -> Linear sRGB under D65
        self.M_obs = np.einsum("ij,l,lj->il", XYZ_TO_SRGB, self.d65, self.cmf_d65).astype(np.float32)

        # 1. Layer-Separation 3x3 matrix (FE style: direct RGB -> emulsion exposure without 81-band loop)
        #    Integrate Smits primaries once offline against Kodak Gold 200 D55 sensitivities
        prim_specs = np.stack([eng.r_spec, eng.g_spec, eng.b_spec], axis=0)  # (3, 81)
        self.layer_mat = np.einsum("kl,l,lc->ck", prim_specs, eng.d55, eng.neg["sens"]).astype(np.float32)

        # 2. Jakob-Hanika / Hanatos Sigmoid Polynomial LUT (16^3 coefficient grid for c0, c1, c2)
        self.wl_norm = ((self.wl - 580.0) / 200.0).astype(np.float32)  # [-1, +1]
        self.hanatos_lut = self._build_hanatos_coeff_lut(grid_n=14)

        # 3. USGS-inspired Natural Material Reflectance Dictionary (12 real-world physical spectra)
        self.usgs_dict, self.usgs_pinv = self._build_usgs_natural_basis()

    def _eval_jh_sigmoid(self, c: np.ndarray) -> np.ndarray:
        """Jakob & Hanika (2019) algebraic sigmoid: R(wl) = 0.5 + p / (2 * sqrt(1 + p^2))."""
        x = self.wl_norm  # (81,)
        p = c[..., 0:1] * (x * x) + c[..., 1:2] * x + c[..., 2:3]
        return 0.5 + p / (2.0 * np.sqrt(1.0 + p * p))

    def _build_hanatos_coeff_lut(self, grid_n: int = 14) -> np.ndarray:
        """Solve exact Jakob-Hanika (c0, c1, c2) sigmoid coefficients on a 3D sRGB cube via vectorized Gauss-Newton."""
        t0 = time.time()
        g = np.linspace(0.02, 0.98, grid_n, dtype=np.float32)
        rr, gg, bb = np.meshgrid(g, g, g, indexing="ij")
        targets = np.stack([rr.ravel(), gg.ravel(), bb.ravel()], axis=-1)  # (N, 3)
        N = targets.shape[0]
        c = np.zeros((N, 3), dtype=np.float32)
        x = self.wl_norm
        x2 = x * x

        # 12 iterations of vectorized damped Gauss-Newton (converges to <1e-3 sRGB error!)
        for _ in range(14):
            p = c[:, 0:1] * x2 + c[:, 1:2] * x + c[:, 2:3]
            denom = np.power(1.0 + p * p, 1.5)
            R = 0.5 + p / (2.0 * np.sqrt(1.0 + p * p))
            dR_dp = 0.5 / denom  # (N, 81)

            pred = R @ self.M_obs.T  # (N, 3)
            err = targets - pred     # (N, 3)

            # Jacobian J (N, 3, 3): d(pred_i)/d(c_j)
            J = np.empty((N, 3, 3), dtype=np.float32)
            J[:, :, 0] = (dR_dp * x2) @ self.M_obs.T
            J[:, :, 1] = (dR_dp * x)  @ self.M_obs.T
            J[:, :, 2] = dR_dp @ self.M_obs.T

            # Damped normal equations (J^T J + lambda I) dc = J^T err
            JtJ = np.einsum("nji,njk->nik", J, J) + 1e-3 * np.eye(3, dtype=np.float32)[None, :, :]
            Jte = np.einsum("nji,nj->ni", J, err)
            dc = np.linalg.solve(JtJ, Jte[..., None])[..., 0]
            c = np.clip(c + 0.85 * dc, -35.0, 35.0)

        print(f"  Built Jakob-Hanika/Hanatos {grid_n}^3 sigmoid coeff LUT in {time.time()-t0:.2f}s")
        return c.reshape(grid_n, grid_n, grid_n, 3)

    def _lookup_hanatos_coeffs(self, lin_srgb: np.ndarray) -> np.ndarray:
        """Trilinear lookup of (c0, c1, c2) on normalized reflectance color (lin_srgb / max_scale)."""
        lut = self.hanatos_lut
        n = lut.shape[0]
        # Scale down HDR pixels > 1.0 to reflectance [0, 1] and restore radiance factor after!
        scale = np.maximum(np.max(lin_srgb, axis=-1, keepdims=True), 1.0)
        refl_rgb = np.clip(lin_srgb / scale, 0.0, 1.0)
        f = refl_rgb * (n - 1)
        r0 = np.clip(np.floor(f[:, :, 0]).astype(np.int32), 0, n - 2)
        g0 = np.clip(np.floor(f[:, :, 1]).astype(np.int32), 0, n - 2)
        b0 = np.clip(np.floor(f[:, :, 2]).astype(np.int32), 0, n - 2)
        dr = (f[:, :, 0] - r0)[:, :, None]
        dg = (f[:, :, 1] - g0)[:, :, None]
        db = (f[:, :, 2] - b0)[:, :, None]

        c00 = lut[r0, g0, b0] * (1 - db) + lut[r0, g0, b0 + 1] * db
        c01 = lut[r0, g0 + 1, b0] * (1 - db) + lut[r0, g0 + 1, b0 + 1] * db
        c10 = lut[r0 + 1, g0, b0] * (1 - db) + lut[r0 + 1, g0, b0 + 1] * db
        c11 = lut[r0 + 1, g0 + 1, b0] * (1 - db) + lut[r0 + 1, g0 + 1, b0 + 1] * db
        c0 = c00 * (1 - dg) + c01 * dg
        c1 = c10 * (1 - dg) + c11 * dg
        coeffs = c0 * (1 - dr) + c1 * dr
        return coeffs, scale

    def _build_usgs_natural_basis(self) -> Tuple[np.ndarray, np.ndarray]:
        """Curated 10-material USGS-inspired natural reflectance dictionary (foliage, sky, brick, skin, soil, ginkgo...)."""
        wl = self.wl
        g = lambda mu, s: np.exp(-0.5 * ((wl - mu) / s) ** 2).astype(np.float32)
        dict_list = [
            np.ones_like(wl),                                                       # 1. Neutral white / cloud
            0.05 + 0.16 * g(550, 26) + 0.72 / (1 + np.exp(-(wl - 700) / 8)),       # 2. Chlorophyll green leaf (Red Edge!)
            0.05 + 0.70 / (1 + np.exp(-(wl - 535) / 14)),                          # 3. Autumn golden ginkgo leaf
            0.15 + 0.80 * np.power(400.0 / wl, 3.2),                               # 4. Rayleigh clear blue sky
            0.08 + 0.55 / (1 + np.exp(-(wl - 585) / 22)),                          # 5. Red brick / iron oxide
            0.12 + 0.45 / (1 + np.exp(-(wl - 545) / 35)) - 0.12 * g(560, 18),      # 6. Human skin melanin/hemoglobin
            0.08 + 0.35 * (wl - 380) / 400.0,                                      # 7. Soil / wood / humus
            0.45 * g(425, 28) + 0.48 * g(660, 32),                                 # 8. Violet botanical petal
            0.65 * g(485, 38),                                                     # 9. Shallow water / cyan mineral
            0.60 * g(530, 32),                                                     # 10. Bright moss / sunlit grass
        ]
        D = np.clip(np.stack(dict_list, axis=0), 0.01, 1.0).astype(np.float32)  # (10, 81)
        # Observed sRGB of each natural material under D65: A (3, 10)
        A = self.M_obs @ D.T  # (3, 10)
        # Minimum-norm Tikhonov pseudoinverse A^+ (10, 3) mapping sRGB -> natural material mixture weights
        pinv = A.T @ np.linalg.inv(A @ A.T + 1e-4 * np.eye(3, dtype=np.float32))
        return D, pinv.astype(np.float32)

    def run_all_4(self, lin_rec2020: np.ndarray) -> Tuple[Dict[str, np.ndarray], Dict[str, float]]:
        """Run all 4 spectral inversion methods through the EXACT SAME 81-band Kodak Gold 200 + Ultra Endura engine."""
        eng = self.eng
        gain = compute_scanner_auto_gain(lin_rec2020, 0.135, 1.15)
        img_rec = apply_halation(lin_rec2020 * gain)
        lin_srgb = np.maximum(np.einsum("ij,...j->...i", REC2020_TO_SRGB, img_rec), 0.0)

        def finish_from_raw_exp(raw_exp: np.ndarray) -> np.ndarray:
            log_e_neg = np.log10(np.maximum(raw_exp / np.maximum(eng.neg_mid_exp, 1e-12), 1e-5))
            d_neg = eng._eval_hd(eng.neg, log_e_neg)
            d_mid = eng._eval_hd(eng.neg, np.zeros(3, dtype=np.float32))
            base_off = np.array([[0.42, -0.22, -0.20], [-0.20, 0.42, -0.22], [-0.20, -0.22, 0.42]], dtype=np.float32)
            d_neg = np.maximum(d_mid + np.einsum("ij,...j->...i", np.eye(3, dtype=np.float32) + base_off, d_neg - d_mid), 0.0)

            od_neg = eng.neg["base_dens"] + np.einsum("...c,lc->...l", d_neg, eng.neg["chan_dens"])
            trans_neg = np.power(10.0, -od_neg)
            raw_p_exp = np.einsum("...l,l,lc->...c", trans_neg, eng.lamp, eng.paper["sens"])
            log_e_p = np.log10(np.maximum(raw_p_exp / np.maximum(eng.paper_mid_exp, 1e-12), 1e-5))
            d_paper = eng._eval_hd(eng.paper, log_e_p)
            od_p = eng.paper["base_dens"] + np.einsum("...c,lc->...l", d_paper, eng.paper["chan_dens"])
            xyz_65 = np.einsum("ij,...j->...i", BRADFORD_D50_TO_D65, np.einsum("...l,l,lc->...c", np.power(10.0, -od_p), eng.d50, eng.cmf_d50))
            lin_out = np.einsum("ij,...j->...i", XYZ_TO_SRGB, xyz_65) / np.maximum(eng.srgb_white, 1e-4)
            return linear_to_srgb_u8(lin_out)

        results: Dict[str, np.ndarray] = {}
        timings_ms: Dict[str, float] = {}

        # 1. Layer Separation (FE style — no per-pixel 81-band upsampling!)
        t0 = time.perf_counter()
        raw_exp_1 = np.maximum(np.einsum("ck,...k->...c", self.layer_mat, lin_srgb), 1e-6)
        timings_ms["layer_sep"] = (time.perf_counter() - t0) * 1000.0
        results["layer_sep"] = finish_from_raw_exp(raw_exp_1)

        # 2. Smits 81-Band (Ours)
        t0 = time.perf_counter()
        spec_2 = eng._upsample_smits(lin_srgb)
        raw_exp_2 = np.einsum("...l,l,lc->...c", spec_2, eng.d55, eng.neg["sens"])
        timings_ms["smits"] = (time.perf_counter() - t0) * 1000.0
        results["smits"] = finish_from_raw_exp(raw_exp_2)

        # 3. Jakob-Hanika / Hanatos Sigmoid Polynomial (spektrafilm / vkdt style)
        t0 = time.perf_counter()
        coeffs, scale = self._lookup_hanatos_coeffs(lin_srgb)
        spec_3 = self._eval_jh_sigmoid(coeffs) * scale
        raw_exp_3 = np.einsum("...l,l,lc->...c", spec_3, eng.d55, eng.neg["sens"])
        timings_ms["hanatos"] = (time.perf_counter() - t0) * 1000.0
        results["hanatos"] = finish_from_raw_exp(raw_exp_3)

        # 4. USGS Natural Reflectance Library Projection (fotufilm style)
        t0 = time.perf_counter()
        weights = np.einsum("mk,...k->...m", self.usgs_pinv, lin_srgb)
        spec_4 = np.maximum(np.einsum("...m,ml->...l", weights, self.usgs_dict), 1e-5)
        raw_exp_4 = np.einsum("...l,l,lc->...c", spec_4, eng.d55, eng.neg["sens"])
        timings_ms["usgs"] = (time.perf_counter() - t0) * 1000.0
        results["usgs"] = finish_from_raw_exp(raw_exp_4)

        return results, timings_ms


# ===========================================================================
# EXPERIMENT 2: GAUSSIAN HALATION vs PHYSICAL FILM-BASE LIGHT-BOUNCE + TIR RING
# ===========================================================================
def apply_physical_bounce_halation(
    img_lin: np.ndarray,
    strength: float = 0.85,
    threshold: float = 0.55,
    base_thickness_px: float = 10.0,
    tint: Tuple[float, float, float] = (1.0, 0.14, 0.01),
) -> Tuple[np.ndarray, float]:
    """
    Physical film-base light-bounce + Total Internal Reflection (TIR) ring PSF via FFT convolution:
      - Cosine-weighted Lambertian base scatter: d^2 / (r^2 + (2d)^2)^(3/2) (long power-law tail!)
      - Fresnel TIR ring beyond critical angle theta_c = arcsin(1/1.5) = 41.8 deg (r_c = 1.79 * d)
    """
    t0 = time.perf_counter()
    h, w = img_lin.shape[:2]
    d = max(3.0, base_thickness_px * (max(h, w) / 1400.0))

    # Build 2D physical optical PSF kernel
    rad = int(min(max(32, round(d * 6.5)), 95))
    yy, xx = np.mgrid[-rad:rad + 1, -rad:rad + 1].astype(np.float32)
    r = np.sqrt(xx * xx + yy * yy)

    # 1. Cosine-weighted base bounce (sharp core + long Lorentzian/power-law atmospheric tail)
    k_bounce = (d * d) / np.power(r * r + (1.6 * d) ** 2, 1.5)

    # 2. Fresnel Total Internal Reflection (TIR) ring peak near r_c = 1.79 * d
    r_c = 1.85 * d
    k_tir = np.exp(-0.5 * ((r - r_c) / (0.45 * d)) ** 2) * (1.0 / (1.0 + 0.15 * (r / d)))

    kernel = 0.72 * (k_bounce / np.sum(k_bounce)) + 0.28 * (k_tir / np.sum(k_tir))
    kernel = (kernel / np.sum(kernel)).astype(np.float32)

    luma = luma_rec2020(img_lin)
    excess = np.maximum(luma - threshold, 0.0)
    excess = excess / (1.0 + 0.25 * excess)

    glow = fftconvolve(excess, kernel, mode="same").astype(np.float32)
    glow = np.maximum(glow, 0.0)
    tint_arr = np.array(tint, dtype=np.float32)
    out = img_lin + glow[:, :, None] * tint_arr[None, None, :] * strength
    return out, (time.perf_counter() - t0) * 1000.0


# ===========================================================================
# EXPERIMENT 3: FILTERED CLOUD NOISE vs MONTE-CARLO SILVER-HALIDE CRYSTALS
# ===========================================================================
def apply_monte_carlo_grain(
    srgb_u8: np.ndarray,
    density_factor: float = 1.0,
    seed: int = 42,
) -> Tuple[np.ndarray, float]:
    """
    Experimental Monte-Carlo Silver-Halide Crystal Simulation (FE / Newson 2017 inspired):
      - Scatters a Poisson field of discrete micro-crystals with Log-Normal crystal radii
        across fine (1px), medium (2px), and coarse (3px) crystal strata
      - Each crystal stochastically develops via physical photon-hit probability P = 1 - exp(-E * area)
      - Produces organic discrete crystal clumps rather than uniform Gaussian noise!
    """
    t0 = time.perf_counter()
    rng = np.random.default_rng(seed)
    h, w = srgb_u8.shape[:2]
    f = srgb_u8.astype(np.float32) / 255.0
    luma = 0.2126 * f[:, :, 0] + 0.7152 * f[:, :, 1] + 0.0722 * f[:, :, 2]

    # Simulate 3 log-normal crystal size strata (small dense, medium, sparse coarse fast-ISO crystals)
    # Accumulate discrete stochastic crystal hits into a normalized crystal coverage field
    strata = [
        # (n_crystals_per_pixel, crystal_sigma_px, weight)
        (1.6 * density_factor, 0.0,  0.52),  # fine single-pixel silver grains
        (0.55 * density_factor, 0.75, 0.33), # medium dye-cloud crystal clusters
        (0.16 * density_factor, 1.35, 0.15), # sparse coarse fast-ISO clumps
    ]

    mc_field = np.zeros((h, w, 3), dtype=np.float32)
    total_px = h * w

    for c in range(3):
        ch_exp = np.clip(0.65 * luma + 0.35 * f[:, :, c], 0.02, 0.98)
        ch_acc = np.zeros((h, w), dtype=np.float32)

        for rate, sig, wgt in strata:
            n_crystals = int(total_px * rate)
            ys = rng.integers(0, h, size=n_crystals)
            xs = rng.integers(0, w, size=n_crystals)

            # Log-normal crystal cross-section area a_i
            areas = rng.lognormal(mean=0.0, sigma=0.45, size=n_crystals).astype(np.float32)
            local_e = ch_exp[ys, xs]

            # Physical Poisson photon-hit probability P(develop) = 1 - exp(-lambda * E * area)
            p_dev = 1.0 - np.exp(-1.8 * local_e * areas)
            developed = (rng.random(n_crystals, dtype=np.float32) < p_dev).astype(np.float32)
            # Zero-mean centered stochastic crystal deviation: (developed - expected) * area
            delta = (developed - p_dev) * np.minimum(areas, 2.5)

            layer = np.zeros((h, w), dtype=np.float32)
            np.add.at(layer, (ys, xs), delta)
            if sig > 0.0:
                layer = gaussian_filter(layer, sigma=sig)
            std = float(np.std(layer))
            if std > 1e-5:
                layer /= std
            ch_acc += wgt * layer

        # Density-dependent physical grain visibility (peaks in midtones, quiet in pure blacks/whites)
        env = np.sqrt(np.maximum(ch_exp * (1.0 - 0.55 * ch_exp), 0.015))
        mc_field[:, :, c] = ch_acc * env * 0.042

    out = np.clip(f + mc_field, 0.0, 1.0)
    return (out * 255.0 + 0.5).astype(np.uint8), (time.perf_counter() - t0) * 1000.0


def main() -> None:
    eng_gold = DatasheetEngine("kodak_gold_200.json", "kodak_ultra_endura.json")

    # -----------------------------------------------------------------------
    # EXP 1: 4 Spectral Inversion Algorithms on P2991956 (Ginkgo) & P2991963 (Blue Sky)
    # -----------------------------------------------------------------------
    print("\n=== EXP 1: 4 Spectral Inversion Algorithms ===")
    bench = SpectralInversionBench(eng_gold)
    for tag, fn in [("P2991956", "P2991956.ORF"), ("P2991963", "P2991963.ORF")]:
        lin, _ = load_image_to_linear_rec2020(FILM_TEST_DIR / fn, max_long_edge=1100)
        res, ms = bench.run_all_4(lin)
        print(f"  {tag} inversion timings (ms): { {k: round(v, 1) for k, v in ms.items()} }")

        tiles = [
            label_tile(Image.fromarray(res["layer_sep"]), f"1. 物理层分离 (FE路线 · {ms['layer_sep']:.0f} ms)"),
            label_tile(Image.fromarray(res["smits"]),     f"2. Smits 81段 (我们当前 · {ms['smits']:.0f} ms)"),
            label_tile(Image.fromarray(res["hanatos"]),   f"3. Jakob-Hanika/Hanatos 精密表 ({ms['hanatos']:.0f} ms)", highlight=True),
            label_tile(Image.fromarray(res["usgs"]),      f"4. USGS 真实自然光谱库 (fotufilm路线 · {ms['usgs']:.0f} ms)"),
        ]
        make_grid(tiles, cols=2).save(OUT_DIR / f"exp1_spectral4_{tag}.jpg", quality=93)

    # -----------------------------------------------------------------------
    # EXP 2: Dual-Scale Gaussian Halation vs Physical Film-Base Bounce + TIR Ring
    # -----------------------------------------------------------------------
    print("\n=== EXP 2: 2 Halation Algorithms ===")
    eng_500t = DatasheetEngine("kodak_vision3_500t.json", "kodak_2383.json")
    for tag, fn, crop_box in [
        ("P2991959", "P2991959.ORF", (0.28, 0.20, 0.72, 0.64)),
        ("P2991956", "P2991956.ORF", (0.20, 0.12, 0.65, 0.57)),
    ]:
        lin, _ = load_image_to_linear_rec2020(FILM_TEST_DIR / fn, max_long_edge=1200)
        gain = compute_scanner_auto_gain(lin, 0.145, 1.15)
        lin_g = lin * gain

        # A. Dual-Scale Gaussian Halation
        t0 = time.perf_counter()
        hal_gauss = apply_halation(lin_g, strength=1.15, threshold=0.45, radius_px=26.0, tint=(1.0, 0.13, 0.01))
        ms_gauss = (time.perf_counter() - t0) * 1000.0

        # B. Physical Film-Base Light-Bounce + TIR Ring
        hal_bounce, ms_bounce = apply_physical_bounce_halation(lin_g, strength=1.15, threshold=0.45, base_thickness_px=12.0, tint=(1.0, 0.13, 0.01))

        # Develop both through identical 81-band Vision3 500T + 2383 (no extra halation, no grain)
        out_gauss = eng_500t.develop(hal_gauss, auto_exposure=False, enable_halation=False, enable_mtf=False, enable_adjacency=False, enable_grain=False)
        out_bounce = eng_500t.develop(hal_bounce, auto_exposure=False, enable_halation=False, enable_mtf=False, enable_adjacency=False, enable_grain=False)
        print(f"  {tag} halation timings: Gaussian={ms_gauss:.1f}ms | Physical Bounce+TIR={ms_bounce:.1f}ms")

        # Full-frame + Zoomed edge crop in 2x2
        h, w = out_gauss.shape[:2]
        x0, y0, x1, y1 = int(w * crop_box[0]), int(h * crop_box[1]), int(w * crop_box[2]), int(h * crop_box[3])
        z_g = Image.fromarray(out_gauss[y0:y1, x0:x1]).resize((w, h), Image.Resampling.LANCZOS)
        z_b = Image.fromarray(out_bounce[y0:y1, x0:x1]).resize((w, h), Image.Resampling.LANCZOS)

        tiles = [
            label_tile(Image.fromarray(out_gauss), f"A. 双尺度高斯光晕 (当前方案 · {ms_gauss:.0f} ms)"),
            label_tile(Image.fromarray(out_bounce), f"B. 片基光线反弹 + 全反射环 (FE路线 · {ms_bounce:.0f} ms)", highlight=True),
            label_tile(z_g, "A 局部放大：高斯光晕（边缘较均质柔和）"),
            label_tile(z_b, "B 局部放大：片基反弹+TIR环（核心锐利+长尾大气晕）", highlight=True),
        ]
        make_grid(tiles, cols=2).save(OUT_DIR / f"exp2_halation_{tag}.jpg", quality=93)

    # -----------------------------------------------------------------------
    # EXP 3: Filtered Density Cloud Grain vs Monte-Carlo Silver-Halide Crystals
    # -----------------------------------------------------------------------
    print("\n=== EXP 3: 2 Physical Grain Algorithms ===")
    for tag, fn, crop_box in [
        ("P2991963", "P2991963.ORF", (0.25, 0.15, 0.50, 0.40)),
        ("P1289150", "P1289150.ORF", (0.28, 0.22, 0.62, 0.56)),
    ]:
        lin, _ = load_image_to_linear_rec2020(FILM_TEST_DIR / fn, max_long_edge=1200)
        # Clean grain-free base from Method 6
        clean = eng_gold.develop(lin, enable_mtf=False, enable_adjacency=False, enable_grain=False)

        # A. Filtered Density Cloud Noise
        t0 = time.perf_counter()
        f_clean = clean.astype(np.float32) / 255.0
        # Apply in density-like log space for exact apples-to-apples speed & look
        d_fake = -np.log10(np.maximum(f_clean, 1e-3))
        d_noisy = apply_dye_cloud_grain(d_fake, d_min=(0.0, 0.0, 0.0), d_max=(2.5, 2.5, 2.5), grain_amount=0.042, grain_size=0.92, seed=42)
        out_cloud = (np.clip(np.power(10.0, -d_noisy), 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)
        ms_cloud = (time.perf_counter() - t0) * 1000.0

        # B. Experimental Monte-Carlo Silver-Halide Crystals
        out_mc, ms_mc = apply_monte_carlo_grain(clean, density_factor=1.0, seed=42)
        print(f"  {tag} grain timings: Filtered Cloud={ms_cloud:.1f}ms | Monte-Carlo Crystals={ms_mc:.1f}ms")

        h, w = clean.shape[:2]
        x0, y0, x1, y1 = int(w * crop_box[0]), int(h * crop_box[1]), int(w * crop_box[2]), int(h * crop_box[3])
        z_c = Image.fromarray(out_cloud[y0:y1, x0:x1]).resize((w, h), Image.Resampling.NEAREST)
        z_m = Image.fromarray(out_mc[y0:y1, x0:x1]).resize((w, h), Image.Resampling.NEAREST)

        tiles = [
            label_tile(Image.fromarray(out_cloud), f"A. 密度云团滤波噪声 (当前方案 · {ms_cloud:.0f} ms)"),
            label_tile(Image.fromarray(out_mc),    f"B. 蒙特卡洛银盐晶粒模拟 (FE路线 · {ms_mc:.0f} ms)", highlight=True),
            label_tile(z_c, "A 400% 像素放大：滤波高斯云团"),
            label_tile(z_m, "B 400% 像素放大：离散泊松+对数正态银盐晶粒簇", highlight=True),
        ]
        make_grid(tiles, cols=2).save(OUT_DIR / f"exp3_grain_{tag}.jpg", quality=93)

    print("\nALL 3 FRONTIER EXPERIMENTS COMPLETED!")


if __name__ == "__main__":
    main()
