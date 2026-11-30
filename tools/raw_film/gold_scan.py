"""Extract net transmission densities from DhaliwalX's Gold 200 RGB-LED RAW scans.

Research utility for the published v1.0 rig and its observed film aperture.
Requires numpy, rawpy, Pillow and opencv-python-headless. Pass either the release
ZIP or the extracted scan directory. --positives points to frameNN-real.jpeg
from the author's comparison. Only geometry is estimated from those positives.
Outputs are float32 NPZ arrays (density[..., RGB], mask), in optical density
above clear processed base, D = log10(base signal / measured signal).
"""

import argparse
import io
import json
import zipfile
from pathlib import Path

import cv2
import numpy as np
import rawpy
from PIL import Image

COLOURS = ("red", "green", "blue")
SPECTRAL_NM = [625, 522, 455]


def scanner_channel(source, prefix, colour, long_edge):
    pattern = f"{prefix}-{colour}-"
    if isinstance(source, zipfile.ZipFile):
        names = [
            n
            for n in source.namelist()
            if Path(n).name.startswith(pattern) and n.lower().endswith(".arw")
        ]
        if len(names) != 1:
            raise ValueError(
                f"Expected exactly one original for {pattern}, found {len(names)}"
            )
        file = io.BytesIO(source.read(names[0]))
    else:
        files = list(source.rglob(f"{pattern}*.ARW"))
        if len(files) != 1:
            raise ValueError(
                f"Expected exactly one original for {pattern}, found {len(files)}"
            )
        file = str(files[0])
    with rawpy.imread(file) as raw:
        # The flat and its scene must retain the same sensor-coordinate system.
        if (
            raw.sizes.flip != 0
            or raw.raw_pattern is None
            or raw.raw_pattern.shape != (2, 2)
        ):
            raise ValueError(
                "The published scans have unrotated 2×2 Bayer sensor coordinates"
            )
        mosaic = raw.raw_image_visible
        h, w = mosaic.shape
        target = ord(colour[0].upper())
        photo = np.zeros((h // 2, w // 2), np.float32)
        valid = np.ones_like(photo)
        sites = 0
        white_levels = raw.camera_white_level_per_channel
        for y, x in np.ndindex(2, 2):
            idx = raw.raw_color(raw.sizes.top_margin + y, raw.sizes.left_margin + x)
            if raw.color_desc[idx] != target:
                continue
            black = raw.black_level_per_channel[idx]
            white = white_levels[idx] if white_levels and idx < len(white_levels) else 0
            if not np.isfinite(white) or white <= black:
                white = raw.white_level
            if not np.isfinite(white) or white <= black:
                raise ValueError(f"No usable white level for the {colour} LED")
            data = (
                mosaic[y : h // 2 * 2 : 2, x : w // 2 * 2 : 2].astype(np.float32)
                - black
            )
            photo += data
            valid *= (data > 8) & (data < (white - black) * 0.985)
            sites += 1
        if sites != (2 if colour == "green" else 1):
            raise ValueError(f"Unexpected photosites for the {colour} LED")
        photo /= sites
    ratio = min(1.0, long_edge / max(photo.shape))
    size = (round(photo.shape[1] * ratio), round(photo.shape[0] * ratio))
    return cv2.resize(photo, size, interpolation=cv2.INTER_AREA), cv2.resize(
        valid, size, interpolation=cv2.INTER_AREA
    )


def poly_terms(x, y):
    return np.stack(
        [x**i * y ** (deg - i) for deg in range(5) for i in range(deg + 1)], axis=-1
    )


def fit_flat(flat, valid):
    # Fit cell medians, excluding the opaque holder and sprockets at the
    # outside edge. Smooth illumination only; do not imprint reference dust
    # or emulsion texture on the scan. Use log signal for multiplicative falloff.
    h, w = flat.shape
    ys = np.linspace(0.035, 0.965, 23)
    xs = np.linspace(0.025, 0.975, 31)
    ticks = []
    for ry in ys:
        for rx in xs:
            x, y = round(rx * (w - 1)), round(ry * (h - 1))
            sx, sy = max(2, round(w * 0.006)), max(2, round(h * 0.008))
            block = np.s_[y - sy : y + sy + 1, x - sx : x + sx + 1]
            pts = flat[block][valid[block] >= 0.99]
            if len(pts) > sx * sy * 2:
                ticks.append(
                    (2 * x / (w - 1) - 1, 2 * y / (h - 1) - 1, np.log(np.median(pts)))
                )
    if len(ticks) < 400:
        raise ValueError("Too few unsaturated clear-film reference patches")
    x, y, z = np.array(ticks).T
    design = poly_terms(x, y)
    good = np.ones(len(z), bool)
    for _ in range(4):
        coeff = np.linalg.lstsq(design[good], z[good], rcond=None)[0]
        residual = z - design @ coeff
        sigma = 1.4826 * np.median(np.abs(residual[good] - np.median(residual[good])))
        good = np.abs(residual - np.median(residual[good])) < max(0.012, 4 * sigma)
    u = np.linspace(-1, 1, w, dtype=np.float32)[None, :]
    v = np.linspace(-1, 1, h, dtype=np.float32)[:, None]
    shape = np.zeros((h, w), np.float32)
    k = 0
    for deg in range(5):
        for i in range(deg + 1):
            shape += coeff[k] * u**i * v ** (deg - i)
            k += 1
    shape = np.exp(shape - shape[h // 2, w // 2])
    rms = float(np.sqrt(np.mean(residual[good] ** 2)) / np.log(10))
    if rms > 0.025 or not (0.35 < shape.min() <= 1 <= shape.max() < 2.5):
        raise ValueError(f"Unreliable illumination field (patch RMS {rms:.3f} D)")
    return shape, {
        "patches_used": int(good.sum()),
        "patch_rms_D": rms,
        "min_max_relative_intensity": [float(shape.min()), float(shape.max())],
    }


def base_signal(corrected, valid):
    # Widths are measured from the public v1.0 scans. Bottom margin contains
    # sprocket holes. Reject isolated leaking light, dust and clipped samples.
    h, w = corrected.shape
    bands = {
        "left": (0.005, 0.12, 0.016, 0.88),
        "right": (0.987, 0.12, 0.994, 0.88),
        "top": (0.15, 0.004, 0.85, 0.010),
    }
    results = {}
    for name, (x, y, x1, y1) in bands.items():
        box = np.s_[round(h * y) : round(h * y1), round(w * x) : round(w * x1)]
        values = corrected[box][valid[box] >= 0.99]
        if len(values) < 200:
            continue
        centre = np.median(values)
        mad = 1.4826 * np.median(np.abs(values - centre))
        kept = values[np.abs(values - centre) <= max(3.5 * mad, 0.02 * centre)]
        if len(kept) < len(values) * 0.55 or mad / centre > 0.12:
            continue
        results[name] = {
            "median": float(np.median(kept)),
            "kept": len(kept),
            "scatter_D": float(mad / centre / np.log(10)),
        }
    if len(results) < 2:
        raise ValueError("Cannot identify two separate clear-film edges")
    medians = np.array([v["median"] for v in results.values()])
    base = float(np.median(medians))
    spread = float(np.log10(medians.max() / medians.min()))
    if spread > 0.08:
        raise ValueError(f"Disagreement between clear-film edges: {spread:.3f} D")
    return base, {
        "bands": results,
        "base_ADU_after_flat_field": base,
        "max_edge_disagreement_D": spread,
    }


def detail_channel(a):
    low, high = np.percentile(a[np.isfinite(a)], [2, 98])
    u = np.uint8(255 * np.clip((np.nan_to_num(a, nan=low) - low) / (high - low), 0, 1))
    return cv2.createCLAHE(clipLimit=2.2, tileGridSize=(8, 8)).apply(u)


def matched_geometry(moving, reference, mask=None, mirror=False):
    """SIFT geometry only; symmetric photometric differences are admissible."""
    moving = np.ascontiguousarray(moving[:, ::-1] if mirror else moving)
    if mask is not None:
        mask = np.ascontiguousarray(mask[:, ::-1] if mirror else mask)
    sift = cv2.SIFT_create(nfeatures=8000, contrastThreshold=0.012)
    a, da = sift.detectAndCompute(moving, mask)
    b, db = sift.detectAndCompute(reference, None)
    if da is None or db is None:
        return None
    knn = cv2.BFMatcher().knnMatch(da, db, k=2)
    pairs = [m for m, n in knn if m.distance < 0.77 * n.distance]
    if len(pairs) < 12:
        return None
    p = np.float32([a[m.queryIdx].pt for m in pairs])
    q = np.float32([b[m.trainIdx].pt for m in pairs])
    H, inside = cv2.findHomography(
        p, q, cv2.RANSAC, 2.6, maxIters=4000, confidence=0.999
    )
    if H is None:
        return None
    ok = inside.ravel().astype(bool)
    predicted = cv2.perspectiveTransform(p[ok, None, :], H)[:, 0]
    err = np.linalg.norm(predicted - q[ok], axis=1)
    hull = cv2.contourArea(cv2.convexHull(q[ok])) / (
        reference.shape[0] * reference.shape[1]
    )
    if mirror:
        H = H @ np.array([[-1, 0, moving.shape[1] - 1], [0, 1, 0], [0, 0, 1]], float)
        p[:, 0] = moving.shape[1] - 1 - p[:, 0]
    return (
        H,
        {
            "mirror_hypothesis": mirror,
            "matches": len(pairs),
            "inliers": int(ok.sum()),
            "inlier_hull_fraction": float(hull),
            "median_reprojection_px": float(np.median(err)),
            "p95_reprojection_px": float(np.percentile(err, 95)),
        },
        p[ok],
        q[ok],
    )


def warp(a, H, shape):
    return cv2.warpPerspective(a, H, (shape[1], shape[0]), flags=cv2.INTER_LINEAR)


def channels_to_green(density, valid, inner):
    shape = density[1].shape
    ref = detail_channel(density[1])
    measures = {}
    for k in (0, 2):
        fit = matched_geometry(
            detail_channel(density[k]), ref, inner.astype(np.uint8) * 255
        )
        if fit is None:
            raise ValueError(f"Cannot align {COLOURS[k]} LED")
        _, quality, p, q = fit
        shifts = q - p
        delta = np.median(shifts, axis=0)
        residual = np.linalg.norm(shifts - delta, axis=1)
        quality["translation_xy"] = delta.tolist()
        quality["translation_p95_px"] = float(np.percentile(residual, 95))
        if (
            len(p) < 16
            or quality["inlier_hull_fraction"] < 0.12
            or max(abs(delta)) > 12
            or np.median(residual) > 1.2
        ):
            raise ValueError(
                f"LED translation inconsistent for {COLOURS[k]}: {quality}"
            )
        trans = np.array([[1, 0, delta[0]], [0, 1, delta[1]], [0, 0, 1.0]])
        density[k] = warp(density[k], trans, shape)
        valid[k] = warp(valid[k], trans, shape)
        measures[COLOURS[k]] = quality
    return (
        np.stack(density, axis=-1),
        inner & np.all(np.stack(valid) >= 0.99, axis=0),
        measures,
    )


def save_map(path, data, mask):
    result = data.copy()
    result[~mask] = np.nan
    np.savez_compressed(path, density=result.astype("float32"), mask=mask)


def extract(source, out, n, flats, edge, positives):
    channels = []
    valid = []
    metadata = {
        "frame": n,
        "channel_order": list(COLOURS),
        "approximate_LED_nm": SPECTRAL_NM,
        "channels": {},
    }
    for c in COLOURS:
        values, v = scanner_channel(source, f"frame{n}", c, edge)
        shape, flat_q = flats[c]
        if shape.shape != values.shape:
            raise ValueError("Flat and negative have different sensor geometry")
        corrected = values / shape
        base, bq = base_signal(corrected, v)
        channels.append(np.log10(base / np.maximum(corrected, 1)).astype(np.float32))
        valid.append(v)
        metadata["channels"][c] = {"illumination": flat_q, "clear_border": bq}
    h, w = channels[0].shape
    # Conservative common interior for these three mounted negatives; panel
    # boundaries and perforations are for calibration only.
    inner = np.zeros((h, w), bool)
    inner[round(0.038 * h) : round(0.95 * h), round(0.041 * w) : round(0.953 * w)] = (
        True
    )
    native, mask, registration = channels_to_green(channels, valid, inner)
    metadata["channel_registration"] = registration
    metadata["native_shape_hw"] = list(native.shape[:2])
    metadata["native_valid_fraction"] = float(mask.mean())
    metadata["density_p01_p50_p99_RGB"] = np.percentile(
        native[mask], [1, 50, 99], axis=0
    ).tolist()
    save_map(out / f"frame{n}-scan-native.npz", native, mask)
    if positives is not None:
        name = positives / f"frame{n}-real.jpeg"
        ref = np.asarray(Image.open(name).convert("RGB"))
        ref = detail_channel(ref @ np.array([0.2126, 0.7152, 0.0722]))
        # Use density as a monotone feature image, never fit density to the JPEG.
        proxy = detail_channel(native @ np.array([0.22, 0.63, 0.15]))
        opts = [
            matched_geometry(proxy, ref, mask.astype(np.uint8) * 255, mirrored)
            for mirrored in [False, True]
        ]
        good = [o for o in opts if o is not None]
        if not good:
            raise ValueError(f"No match to {name.name}; native map remains available")
        H, quality, _, _ = max(good, key=lambda a: a[1]["inliers"])
        if (
            quality["inliers"] < 30
            or quality["inlier_hull_fraction"] < 0.18
            or quality["p95_reprojection_px"] > 2.7
        ):
            raise ValueError(
                f"Weak registration to {name.name}: {quality}; native map remains available"
            )
        aligned = warp(native, H, ref.shape)
        footprint = warp(mask.astype("float32"), H, ref.shape) >= 0.999
        save_map(out / f"frame{n}-density.npz", aligned, footprint)
        metadata["positive_alignment"] = {
            **quality,
            "native_to_positive": H.tolist(),
            "positive_shape_hw": list(ref.shape),
            "valid_fraction": float(footprint.mean()),
        }
    (out / f"frame{n}-scan-qc.json").write_text(
        json.dumps(metadata, indent=2), encoding="utf-8"
    )
    print(
        f"Frame {n}: {metadata.get('positive_alignment', {}).get('inliers', 0)} positive inliers; saved to {out}",
        flush=True,
    )


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("source", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--positives", type=Path)
    p.add_argument("--long-edge", type=int, default=1600)
    p.add_argument("--frames", type=int, nargs="+", default=[13, 17, 18])
    a = p.parse_args()
    if a.long_edge < 640:
        p.error(
            "The edge and registration checks need at least 640 pixels along the long side."
        )
    a.out.mkdir(parents=True, exist_ok=True)
    source = zipfile.ZipFile(a.source) if a.source.is_file() else a.source
    try:
        flats = {
            c: fit_flat(*scanner_channel(source, "clear-base", c, a.long_edge))
            for c in COLOURS
        }
        for n in a.frames:
            extract(source, a.out, n, flats, a.long_edge, a.positives)
    finally:
        if isinstance(source, zipfile.ZipFile):
            source.close()


if __name__ == "__main__":
    main()
