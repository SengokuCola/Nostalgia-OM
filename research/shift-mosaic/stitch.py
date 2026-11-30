"""Assemble translated OM-3 captures on their native pixel grid."""
import argparse
import json
import math
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageCms, ImageOps
from scipy import signal


FORMATS = {"apsc": (3, 2, 9), "xpan": (65, 24, 3)}


def srgb_linear(values):
    return np.where(values <= .04045, values / 12.92, ((values + .055) / 1.055) ** 2.4)


def luma(image):
    return image[..., 0] * .2126 + image[..., 1] * .7152 + image[..., 2] * .0722


def estimate_offset(reference, image):
    """Find where image[0, 0] belongs in reference coordinates, in native pixels."""
    if reference.shape != image.shape:
        raise ValueError("Frame sizes differ after orientation")
    height, width = reference.shape
    if min(width, height) < 120:
        raise ValueError("Too few pixels for registration")
    factor = max(1, math.ceil(max(height, width) / 768))
    thumb_size = (width // factor, height // factor)
    window = np.outer(np.hanning(thumb_size[1]), np.hanning(thumb_size[0]))

    def fft_thumbnail(gray):
        thumb = np.asarray(Image.fromarray(gray).resize(thumb_size, Image.Resampling.BOX))
        return np.fft.rfft2((thumb - thumb.mean()) * window)

    cross = fft_thumbnail(reference) * np.conj(fft_thumbnail(image))
    corr = np.fft.irfft2(cross / np.maximum(abs(cross), 1e-10), s=window.shape, axes=(0, 1))
    peak = np.array(np.unravel_index(corr.argmax(), corr.shape))
    peak = (peak + np.array(corr.shape) // 2) % corr.shape - np.array(corr.shape) // 2
    dy, dx = np.rint(peak * (np.array(reference.shape) / corr.shape)).astype(int)

    # Compare independent native-resolution patches across the common area.
    # A rotating camera, moving subject or repeating pattern can give a plausible FFT peak.
    half = min(42, max(12, min(height, width) // 16))
    radius = max(4, factor * 2)
    margin = half + radius + 2
    x0, x1 = max(dx, 0) + margin, min(width, width + dx) - margin
    y0, y1 = max(dy, 0) + margin, min(height, height + dy) - margin
    if x1 <= x0 or y1 <= y0:
        raise ValueError("Insufficient overlapping area")
    offsets = []
    quadrants = []
    for y in np.linspace(y0, y1, 4).astype(int):
        for x in np.linspace(x0, x1, 4).astype(int):
            patch = reference[y-half:y+half+1, x-half:x+half+1].astype(np.float64)
            patch -= patch.mean()
            norm = np.linalg.norm(patch)
            if norm < 1e-4:
                continue
            sy, sx = y - dy, x - dx
            block = image[sy-half-radius:sy+half+radius+1, sx-half-radius:sx+half+radius+1].astype(np.float64)
            # Correlate mean-free values and normalize each potential match by its local contrast.
            ones = np.ones_like(patch)
            total = signal.correlate(block, ones, mode="valid", method="fft")
            square = signal.correlate(block ** 2, ones, mode="valid", method="fft")
            var = np.maximum(0, square - total ** 2 / patch.size)
            scores = signal.correlate(block, patch, mode="valid", method="fft") / np.maximum(norm * np.sqrt(var), 1e-12)
            iy, ix = np.unravel_index(scores.argmax(), scores.shape)
            if scores[iy, ix] < .8 or not (0 < ix < 2 * radius and 0 < iy < 2 * radius):
                continue

            def fractional(left, mid, right):
                curvature = 2 * (left + right - 2 * mid)
                return float(np.clip((left - right) / curvature, -.5, .5)) if curvature < -1e-10 else 0.

            fx = fractional(scores[iy, ix-1], scores[iy, ix], scores[iy, ix+1])
            fy = fractional(scores[iy-1, ix], scores[iy, ix], scores[iy+1, ix])
            offsets.append((dx + radius - ix - fx, dy + radius - iy - fy))
            quadrants.append((x > (x0+x1)/2, y > (y0+y1)/2))
    offsets = np.asarray(offsets)
    if len(offsets) < 5:
        raise ValueError("Image registration failed: insufficient matching texture")
    med = np.median(offsets, axis=0)
    good = np.linalg.norm(offsets - med, axis=1) <= 1.1
    if good.sum() < max(5, .7 * len(offsets)) or len({q for q, ok in zip(quadrants, good) if ok}) < 3:
        raise ValueError("Frames do not agree on a translation across the image")
    best = np.median(offsets[good], axis=0)
    # Avoid dropping an edge pixel on numerically near-integer measurements.
    best = np.where(abs(best - np.rint(best)) < .04, np.rint(best), best)
    return best.tolist(), int(good.sum())


def validate_grid(offsets, mode):
    points = np.asarray(offsets)
    if len(points) != FORMATS[mode][2]:
        raise ValueError(f"{mode} requires {FORMATS[mode][2]} exposures")

    def levels(values):
        groups = np.sort(values).reshape(3, -1)
        centres = np.median(groups, axis=1)
        gap = np.min(np.diff(centres))
        if gap < 2 or np.max(abs(groups - centres[:, None])) > .30 * gap:
            raise ValueError("Capture positions do not form three distinct rows or columns")
        return np.argmin(abs(values[:, None] - centres), axis=1)

    columns = levels(points[:, 0])
    if mode == "xpan":
        if np.ptp(points[:, 1]) > max(2, .15 * np.ptp(points[:, 0])):
            raise ValueError("XPan frames must use horizontal translation")
    else:
        rows = levels(points[:, 1])
        if len(set(zip(columns, rows))) != 9:
            raise ValueError("A capture is missing from the 3 by 3 grid")


def footprint(x, y, width, height):
    return math.ceil(x), math.ceil(y), math.floor(x + width), math.floor(y + height)


def crop_bounds(offsets, width, height, mode):
    """Largest centred target-aspect crop entirely covered by measured source frames."""
    rects = [footprint(x, y, width, height) for x, y in offsets]
    xmin, ymin = min(r[0] for r in rects), min(r[1] for r in rects)
    xmax, ymax = max(r[2] for r in rects), max(r[3] for r in rects)
    covered = np.zeros((ymax-ymin, xmax-xmin), bool)
    for left, top, right, bottom in rects:
        covered[top-ymin:bottom-ymin, left-xmin:right-xmin] = True
    aw, ah, _ = FORMATS[mode]
    lo, hi = 1, min(xmax-xmin, math.ceil((ymax-ymin)*aw/ah))
    best = None
    while lo <= hi:
        w = (lo + hi) // 2
        h = max(1, round(w*ah/aw))
        l = (xmax-xmin-w)//2
        t = (ymax-ymin-h)//2
        if t >= 0 and covered[t:t+h, l:l+w].all():
            best = xmin+l, ymin+t, w, h
            lo = w + 1
        else:
            hi = w - 1
    if not best or best[2] <= width:
        raise ValueError("No fully covered crop extends the original frame width")
    return best


def read_linear(path):
    if path.suffix.lower() == ".orf":
        import sys
        raw_tools = str(Path(__file__).resolve().parents[2] / "tools/raw_film")
        if raw_tools not in sys.path:
            sys.path.insert(0, raw_tools)
        from develop import load_raw
        return load_raw(path)[0]
    if path.suffix.lower() not in {".jpg", ".jpeg", ".png"}:
        raise ValueError(f"Supported inputs are full-frame ORF, JPEG or RGB PNG: {path}")
    import io
    with Image.open(path) as source:
        if source.mode not in {"RGB", "L"}:
            raise ValueError(f"Use opaque 8-bit RGB images or original ORFs: {path}")
        icc = source.info.get("icc_profile")
        image = ImageOps.exif_transpose(source)
        if icc:
            image = ImageCms.profileToProfile(image, ImageCms.ImageCmsProfile(io.BytesIO(icc)),
                                               ImageCms.createProfile("sRGB"), outputMode="RGB")
        rgb = np.asarray(image.convert("RGB"))
        lut = srgb_linear(np.arange(256, dtype=np.float32) / 255)
        return lut[rgb]


def blend(cache, offsets, crop):
    left, top, width, height = crop
    # Strip processing caps working memory. Only source-covered samples contribute.
    result = np.empty((height, width, 3), np.float32)
    for row in range(0, height, 128):
        stop = min(height, row+128)
        rgb = np.zeros((stop-row, width, 3), np.float32)
        weights = np.zeros(rgb.shape[:2], np.float32)
        for source, (x, y) in zip(cache, offsets):
            sh, sw = source.shape[:2]
            l, t, r, b = footprint(x, y, sw, sh)
            l, t, r, b = max(l, left), max(t, row+top), min(r, left+width), min(b, stop+top)
            if r <= l or b <= t:
                continue
            sx, sy = l-x, t-y
            x0, y0 = math.floor(sx), math.floor(sy)
            xs, ys = np.arange(x0, x0+r-l), np.arange(y0, y0+b-t)
            fx, fy = sx-x0, sy-y0
            # Interpolate on the native grid only for measured fractional translations.
            patch = source[y0:y0+b-t, x0:x0+r-l]
            if fx or fy:
                x1, y1 = np.minimum(xs+1, sw-1), np.minimum(ys+1, sh-1)
                patch = ((1-fy)*((1-fx)*patch + fx*source[ys[:, None], x1]) +
                         fy*((1-fx)*source[y1[:, None], xs] + fx*source[y1[:, None], x1]))
            edge_x = np.minimum(xs+1, sw-xs)
            edge_y = np.minimum(ys+1, sh-ys)
            weight = np.minimum(64, np.minimum(edge_y[:, None], edge_x)).astype(np.float32)
            section = np.s_[t-row-top:b-row-top, l-left:r-left]
            rgb[section] += patch * weight[..., None]
            weights[section] += weight
        if np.any(weights <= 0):
            raise ValueError("Crop contains pixels without source data")
        result[row:stop] = rgb / weights[..., None]
    return result


def stitch(paths, mode):
    count = FORMATS[mode][2]
    if len(paths) != count:
        raise ValueError(f"{mode} requires {count} frames, received {len(paths)}")
    if len({p.suffix.lower() == ".orf" for p in paths}) != 1:
        raise ValueError("Use a consistent development for every exposure")
    with tempfile.TemporaryDirectory(prefix="om3-mosaic-") as folder:
        cache, offsets, scores = [], [], []
        try:
            for i, path in enumerate(paths):
                frame = read_linear(path)
                gray = luma(frame)
                if i == 0:
                    ref = gray
                    height, width = gray.shape
                    if width <= height:
                        raise ValueError("Use landscape, full-frame captures")
                    delta, n = [0., 0.], None
                else:
                    delta, n = estimate_offset(ref, gray)
                offsets.append(delta)
                scores.append(n)
                target = Path(folder) / f"{i}.npy"
                np.save(target, frame)
                cache.append(np.load(target, mmap_mode="r"))
                del frame, gray
            validate_grid(offsets, mode)
            crop = crop_bounds(offsets, width, height, mode)
            image = blend(cache, offsets, crop)
        finally:
            for mapped in cache:
                mapped._mmap.close()
    return image, {"mode": mode, "native_frame": [width, height], "output_size": list(crop[2:]),
                   "crop_in_first_frame_coordinates": list(crop),
                   "frames": [{"path": str(p), "measured_xy": off, "matching_patches": n}
                              for p, off, n in zip(paths, offsets, scores)]}


def save(path, image):
    if path.suffix.lower() in {".tif", ".tiff"}:
        import tifffile
        tifffile.imwrite(path, image, photometric="rgb", metadata=None,
                         description="Scene-linear sRGB primaries, floating point. OM-3 translated captures.")
    elif path.suffix.lower() in {".jpg", ".jpeg", ".png"}:
        output = np.empty(image.shape, np.uint8)
        for row in range(0, image.shape[0], 128):
            block = np.clip(image[row:row+128], 0, 1)
            code = np.where(block <= .0031308, 12.92 * block, 1.055 * block**(1/2.4) - .055)
            output[row:row+128] = np.rint(code*255).astype(np.uint8)
        icc = ImageCms.ImageCmsProfile(ImageCms.createProfile("sRGB")).tobytes()
        Image.fromarray(output).save(path, icc_profile=icc, **({"quality": 96, "subsampling": 0}
                                     if path.suffix.lower() != ".png" else {}))
    else:
        raise ValueError("Choose JPEG, PNG, or a scene-linear float TIFF for output")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=FORMATS)
    parser.add_argument("frames", type=Path, nargs="+")
    parser.add_argument("-o", "--out", type=Path, required=True)
    parser.add_argument("--report", type=Path, help="Write measured offsets and crop to JSON")
    args = parser.parse_args()
    if args.out.exists() or (args.report is not None and
         (args.report.exists() or args.report.resolve() == args.out.resolve())):
        parser.error("Choose unused output paths")
    try:
        image, report = stitch(args.frames, args.mode)
        save(args.out, image)
        info = json.dumps(report, ensure_ascii=False, indent=2)
        if args.report:
            args.report.write_text(info, encoding="utf-8")
        print(info)
    except (OSError, ValueError) as e:
        parser.exit(2, f"{e}\n")


if __name__ == "__main__":
    main()
