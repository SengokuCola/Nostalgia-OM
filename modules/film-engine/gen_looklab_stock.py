#!/usr/bin/env python3
"""Export an exact 81-band LookLab Datasheet physical film stock (Negative + Paper)
from spectra/src/physical/datasheet-profiles.json into modules/film-engine/looklab_stock.h.

Reproduces spectra/src/physical/engine.ts + spectral.ts equations 1:1 (zero compromise).
"""
import json, math, sys
from pathlib import Path
import numpy as np

REPO = Path(__file__).resolve().parents[2]
BUNDLE = json.loads((REPO / "spectra/src/physical/datasheet-profiles.json").read_text())

XYZ_TO_SRGB = np.array([
    [3.2404542, -1.5371385, -0.4985314],
    [-0.9692660, 1.8760108,  0.0415560],
    [0.0556434, -0.2040259,  1.0572252],
], dtype=np.float64)

BRADFORD_D50_TO_D65 = np.array([
    [0.9555766, -0.0230393,  0.0631636],
    [-0.0282895, 1.0099416,  0.0210077],
    [0.0122982, -0.0204830,  1.3299098],
], dtype=np.float64)

def planck_spd(wl, temp_k, uv_taper=False):
    spd = np.zeros(len(wl), dtype=np.float64)
    for i, w in enumerate(wl):
        lam = w * 1e-9
        v = (1.0 / (lam ** 5)) / (math.exp(1.4388e-2 / (lam * temp_k)) - 1.0)
        if uv_taper and w < 410.0:
            v *= 0.35 + 0.65 * max(0.0, min(1.0, (w - 380.0) / 30.0))
        spd[i] = v
    ref_idx = int(np.argmin(np.abs(wl - 560.0)))
    return spd / max(spd[ref_idx], 1e-12)

def cie1931_cmf(wl):
    out = np.zeros((len(wl), 3), dtype=np.float64)
    def g(w, mu, s1, s2):
        t = (w - mu) / (s1 if w < mu else s2)
        return math.exp(-0.5 * t * t)
    for i, w in enumerate(wl):
        out[i, 0] = 1.056 * g(w, 599.8, 37.9, 31.0) + 0.362 * g(w, 442.0, 16.0, 26.7) - 0.065 * g(w, 501.1, 20.4, 26.2)
        out[i, 1] = 0.821 * g(w, 568.8, 46.9, 40.5) + 0.286 * g(w, 530.9, 16.3, 31.1)
        out[i, 2] = 1.217 * g(w, 437.0, 11.8, 36.0) + 0.681 * g(w, 459.0, 26.0, 13.8)
    return out

def interp_hd(xs, ys, log_e, ch):
    if log_e <= xs[0]: return float(ys[0, ch])
    if log_e >= xs[-1]: return float(ys[-1, ch])
    lo, hi = 0, len(xs) - 1
    while hi - lo > 1:
        mid = (lo + hi) >> 1
        if xs[mid] <= log_e: lo = mid
        else: hi = mid
    t = (log_e - xs[lo]) / max(xs[hi] - xs[lo], 1e-8)
    return float(ys[lo, ch] + t * (ys[hi, ch] - ys[lo, ch]))

def export_stock(stock_id="gold_ultra", neg_key="kodak_gold_200", paper_key="kodak_ultra_endura",
                 grain_amt=0.026, hal_str=0.06, hal_thresh_ev=2.4, hal_rad=7.5, hal_tint=(1.0, 0.26, 0.03),
                 dir_scale=1.0):
    wl = np.array(BUNDLE["wl"], dtype=np.float64)
    n = len(wl)
    d55 = planck_spd(wl, 5503.0, True)
    d50 = planck_spd(wl, 5003.0, True)
    lamp = planck_spd(wl, 3200.0, False)
    cmf = cie1931_cmf(wl)
    w50 = (d50[:, None] * cmf).sum(axis=0)
    tw = np.array([0.96422, 1.0, 0.82521])
    cmf_d50 = cmf * (tw / np.maximum(w50, 1e-6))[None, :]

    # Smits primaries (3 x n) matching BrowserSpectralInverter.smitsPrimaries
    smits = np.zeros((3, n), dtype=np.float64)
    for i, w in enumerate(wl):
        sr = 1.0 / (1.0 + math.exp(-(w - 585.0) / 8.5))
        sb = 1.0 / (1.0 + math.exp((w - 492.0) / 8.5))
        sg = max(0.0, 1.0 - sr - sb)
        smits[0, i], smits[1, i], smits[2, i] = sr, sg, sb

    neg = BUNDLE["profiles"][neg_key]
    pap = BUNDLE["profiles"][paper_key]
    neg_sens = np.array(neg["sens"], dtype=np.float64)         # (81, 3)
    neg_cd   = np.array(neg["chan_dens"], dtype=np.float64)    # (81, 3)
    neg_bd   = np.array(neg["base_dens"], dtype=np.float64)    # (81,)
    neg_lx   = np.array(neg["log_exp"], dtype=np.float64)
    neg_dc   = np.array(neg["dens_curves"], dtype=np.float64)

    pap_sens = np.array(pap["sens"], dtype=np.float64)         # (81, 3)
    pap_cd   = np.array(pap["chan_dens"], dtype=np.float64)    # (81, 3)
    pap_bd   = np.array(pap["base_dens"], dtype=np.float64)    # (81,)
    pap_lx   = np.array(pap["log_exp"], dtype=np.float64)
    pap_dc   = np.array(pap["dens_curves"], dtype=np.float64)

    # Exact buildLinearExposureMatrix(smitsPrimaries, neg.sens) from spectral.ts!
    # Check spectral.ts: rawExp[layer] = sum_i (sum_c linRgb[c]*basis[c,i]*d55[i]*sens[i,layer])
    # Notice layerMat[layer, c] = sum_i basis[c,i] * d55[i] * neg_sens[i, layer]
    layer_mat = np.zeros((3, 3), dtype=np.float64)
    for l in range(3):
        for c in range(3):
            layer_mat[l, c] = float(np.sum(smits[c] * d55 * neg_sens[:, l]))

    neg_mid_exp = np.array([float(np.sum(0.18 * d55 * neg_sens[:, c])) for c in range(3)])
    neg_mid_dens = np.array([interp_hd(neg_lx, neg_dc, 0.0, c) for c in range(3)])

    # Normalized layerMat: relExp = layer_mat_norm @ linSrgb * gain
    layer_mat_norm = layer_mat / np.maximum(neg_mid_exp[:, None], 1e-12)

    # Paper mid exposure
    od_mid = neg_bd + neg_mid_dens[0]*neg_cd[:,0] + neg_mid_dens[1]*neg_cd[:,1] + neg_mid_dens[2]*neg_cd[:,2]
    tr_mid = (10.0 ** (-od_mid)) * lamp
    paper_mid_exp = np.array([float(np.sum(tr_mid * pap_sens[:, c])) for c in range(3)])

    # Pre-multiply lamp * pap_sens / paper_mid_exp -> (81, 3) for fast Stage 3 LUT build on A53!
    lamp_pap_sens_norm = (lamp[:, None] * pap_sens) / np.maximum(paper_mid_exp[None, :], 1e-12)

    # Pre-multiply D50 * CMF_D50 -> Bradford D50->D65 -> XYZ_TO_SRGB / srgbWhite!
    rw = (10.0 ** (-pap_bd)) * d50
    xyz_w50 = (rw[:, None] * cmf_d50).sum(axis=0)
    xyz_w65 = BRADFORD_D50_TO_D65 @ xyz_w50
    srgb_white = np.maximum(XYZ_TO_SRGB @ xyz_w65, 1e-4)

    # Combined 81x3 spectral-to-linear-sRGB observer matrix:
    # For each wavelength i: M_spec_to_lin[i] = (XYZ_TO_SRGB @ BRADFORD_D50_TO_D65 @ cmf_d50[i]) * d50[i] / srgb_white
    M_xyz50_to_srgb = (XYZ_TO_SRGB @ BRADFORD_D50_TO_D65) / srgb_white[:, None]
    spec_to_lin = (cmf_d50 @ M_xyz50_to_srgb.T) * d50[:, None]  # (81, 3)

    # Emit compact C header
    def fmt_arr(arr, per_line=6):
        flat = [f"{float(x):.7e}f" for x in np.ravel(arr)]
        lines = []
        for i in range(0, len(flat), per_line):
            lines.append("    " + ", ".join(flat[i:i+per_line]))
        return ",\n".join(lines)

    out_path = Path(__file__).resolve().parent / "looklab_stock.h"
    hdr = f"""/* Auto-generated from spectra/src/physical/datasheet-profiles.json
 * Stock: {stock_id} ({neg_key} + {paper_key}) -- Exact 81-band LookLab Physics! */
#pragma once

#define LL_STOCK_NAME "{stock_id}"
#define LL_WL_N       {n}
#define LL_NEG_HD_N   {len(neg_lx)}
#define LL_PAP_HD_N   {len(pap_lx)}
#define LL_DIR_SCALE  {dir_scale:.6f}f
#define LL_GRAIN_AMT  {grain_amt:.6f}f
#define LL_HAL_STR    {hal_str:.6f}f
#define LL_HAL_THEV   {hal_thresh_ev:.6f}f
#define LL_HAL_RAD    {hal_rad:.6f}f
#define LL_HAL_TR     {hal_tint[0]:.6f}f
#define LL_HAL_TG     {hal_tint[1]:.6f}f
#define LL_HAL_TB     {hal_tint[2]:.6f}f

/* Normalized 3x3 layerMat / negMidExp (relExp = M * linSrgb * gain) */
static const float LL_LAYER_MAT[9] = {{
{fmt_arr(layer_mat_norm, 3)}
}};

static const float LL_NEG_MID_DENS[3] = {{
{fmt_arr(neg_mid_dens, 3)}
}};

/* Negative H-D curve ({len(neg_lx)} pts) */
static const float LL_NEG_LX[{len(neg_lx)}] = {{
{fmt_arr(neg_lx, 6)}
}};
static const float LL_NEG_DC[{len(neg_lx) * 3}] = {{
{fmt_arr(neg_dc, 6)}
}};

/* Paper H-D curve ({len(pap_lx)} pts) */
static const float LL_PAP_LX[{len(pap_lx)}] = {{
{fmt_arr(pap_lx, 6)}
}};
static const float LL_PAP_DC[{len(pap_lx) * 3}] = {{
{fmt_arr(pap_dc, 6)}
}};

/* 81-band Negative base + dye densities */
static const float LL_NEG_BD[81] = {{
{fmt_arr(neg_bd, 6)}
}};
static const float LL_NEG_CD[81 * 3] = {{
{fmt_arr(neg_cd, 6)}
}};

/* Pre-scaled 81-band LAMP * paper.sens / paperMidExp */
static const float LL_LAMP_PAP_SENS[81 * 3] = {{
{fmt_arr(lamp_pap_sens_norm, 6)}
}};

/* 81-band Paper base + dye densities */
static const float LL_PAP_BD[81] = {{
{fmt_arr(pap_bd, 6)}
}};
static const float LL_PAP_CD[81 * 3] = {{
{fmt_arr(pap_cd, 6)}
}};

/* Pre-combined 81-band D50 * CMF_D50 -> Bradford D65 -> linear sRGB / srgbWhite */
static const float LL_SPEC_TO_LIN[81 * 3] = {{
{fmt_arr(spec_to_lin, 6)}
}};
"""
    out_path.write_text(hdr, encoding="ascii")
    print(f"Wrote {out_path} ({out_path.stat().st_size} B)")
    print("  layer_mat_norm row sums:", np.round(layer_mat_norm.sum(axis=1), 5))
    print("  neg_mid_dens:", np.round(neg_mid_dens, 5))
    print("  srgb_white:", np.round(srgb_white, 5))

if __name__ == "__main__":
    export_stock()
