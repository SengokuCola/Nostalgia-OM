"""Prepare registered scene/print patch pairs for the three-frame Gold 200 study."""
import argparse
import hashlib
import json
import shutil
import zipfile
from pathlib import Path

import cv2 as cv
import numpy as np
from PIL import Image

import develop


# The real-film positives are the author's third attachment in each group of
# PIXLS.US post 60539/32. Other attachments are simulations of the same frame.
FRAMES = {
    13: ("UPS02715", "0e70353dc65b4da7317b7ba7a66ebef8fab2c56292859322c69e2b92d1a09775"),
    17: ("UPS02735", "4d6428b474134f2c3163b246ce20352fb34767452e6ae0db5ba1e445bcb0855e"),
    18: ("UPS02736", "e65511bf1722d65a2d38711e2a33ba0630247bdc715cc442985bf85d85a5fa22"),
}


def register(source, target):
    """Estimate digital-to-print geometry using image features, independent of film fitting."""
    detector = cv.SIFT_create(nfeatures=6000, contrastThreshold=.012)
    enhance = cv.createCLAHE(clipLimit=2.0, tileGridSize=(12, 12))
    points, descriptors = [], []
    for image in (source, target):
        gray = cv.cvtColor(image, cv.COLOR_RGB2GRAY)
        keys, desc = detector.detectAndCompute(enhance.apply(gray), None)
        if desc is None or len(keys) < 4:
            raise ValueError("Insufficient image features for registration")
        points.append(np.float32([key.pt for key in keys]))
        descriptors.append(desc)
    matcher = cv.BFMatcher(cv.NORM_L2)
    pairs = []
    for a, b in (descriptors, descriptors[::-1]):
        matches = matcher.knnMatch(a, b, k=2)
        pairs.append({(m.queryIdx, m.trainIdx) for m, n in matches if m.distance < .8*n.distance})
    mutual = sorted(pairs[0] & {(b, a) for a, b in pairs[1]})
    if len(mutual) < 4:
        raise ValueError("Insufficient mutual image features")
    i, j = np.array(mutual).T
    transform, mask = cv.findHomography(points[0][i], points[1][j], cv.RANSAC, 5,
                                        maxIters=10000, confidence=.999)
    if transform is None or mask is None or mask.sum() < 8:
        raise ValueError("Could not align digital capture and reference print")
    errors = cv.perspectiveTransform(points[0][i, None], transform)[:, 0] - points[1][j]
    return transform, {
        "sift_mutual": len(mutual), "ransac_inliers": int(mask.sum()),
        "median_reprojection_px": float(np.median(np.linalg.norm(errors[mask.ravel() > 0], axis=1))),
    }


def texture(image):
    gray = cv.cvtColor(image, cv.COLOR_RGB2GRAY).astype(np.float32)
    return cv.GaussianBlur(gray, (0, 0), 1) - cv.GaussianBlur(gray, (0, 0), 5)


def median_rgb(image, x, y):
    return np.median(image[y-12:y+12, x-12:x+12].reshape(-1, 3), axis=0).tolist()


def measure_positions(target, neutral, old_gold, coverage):
    """Refine local correspondences to reduce hand-held parallax and plant motion."""
    ref_texture, src_texture = texture(target), texture(neutral)
    positions = []
    eligible = 0
    h, w = coverage.shape
    for y in range(44, h-44, 44):
        for x in range(44, w-44, 44):
            if not coverage[y-40:y+40, x-40:x+40].all():
                continue
            eligible += 1
            patch = ref_texture[y-22:y+22, x-22:x+22]
            if patch.std() < 1.3:
                continue
            nearby = src_texture[y-38:y+38, x-38:x+38]
            corr = cv.matchTemplate(nearby, patch, cv.TM_CCOEFF_NORMED)
            _, score, _, (i, j) = cv.minMaxLoc(corr)
            dx, dy = i-16, j-16
            if score < .63 or max(abs(dx), abs(dy)) >= 16:
                continue
            positions.append({
                "real_xy": [x, y], "aligned_digital_xy": [x+dx, y+dy], "ncc": round(score, 3),
                "real_RGB": median_rgb(target, x, y), "gold_RGB": median_rgb(old_gold, x+dx, y+dy),
            })
    if len(positions) < 15:
        raise ValueError("Insufficient matching patches in the common area")
    return positions, eligible


def prepare(archive, references, output, frame):
    camera_id, expected = FRAMES[frame]
    print_name = f"frame{frame}-real.jpeg"
    source_print = references / print_name
    if hashlib.sha256(source_print.read_bytes()).hexdigest() != expected:
        raise ValueError(f"Expected the author's original, full-size {print_name}")
    if source_print.resolve() != (output / print_name).resolve():
        shutil.copyfile(source_print, output / print_name)
    name = f"frame{frame}-{camera_id}.ARW"
    raw = output / "digital" / name
    matches = [n for n in archive.namelist() if n.endswith("/digital/" + name)]
    if len(matches) != 1:
        raise ValueError(f"Expected one digital/{name} in the archive")
    archive_name, = matches
    with archive.open(archive_name) as compressed, raw.open("wb") as stream:
        shutil.copyfileobj(compressed, stream)
    linear, metadata = develop.load_raw(raw, max_size=1850)
    stem = output / "renders" / str(frame)
    np.save(f"{stem}-linear.npy", linear)
    Path(f"{stem}-meta.json").write_text(json.dumps(metadata, indent=2), encoding="utf-8")
    ref = np.asarray(Image.open(source_print).convert("RGB"))
    neutral = develop.render(linear, develop.load_film("Neutral"), finish=True)
    gold = develop.render(linear, develop.load_film("Gold 200"), finish=True)
    Image.fromarray(neutral).save(f"{stem}-Neutral.png")
    Image.fromarray(gold).save(f"{stem}-Gold.png")
    transform, stats = register(neutral, ref)
    size = ref.shape[1::-1]
    coverage = cv.warpPerspective(np.full(neutral.shape[:2], 255, np.uint8), transform, size) == 255
    aligned_neutral = cv.warpPerspective(neutral, transform, size)
    aligned_gold = cv.warpPerspective(gold, transform, size)
    positions, eligible = measure_positions(ref, aligned_neutral, aligned_gold, coverage)
    stats.update(common_area_fraction=float(coverage.mean()), eligible_grid_windows=eligible,
                 matched_windows=len(positions), median_local_ncc=float(np.median([p["ncc"] for p in positions])))
    report = {"id": str(frame), "registration": stats, "homography": transform.tolist(), "sample_points": positions}
    Path(f"{stem}-match.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"Frame {frame}: {len(positions)} registered patches", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path, help="DhaliwalX gold200-dataset v1.0 ZIP")
    parser.add_argument("references", type=Path, help="directory with frame13/17/18-real.jpeg from the author")
    parser.add_argument("output", type=Path, help="study inputs directory")
    args = parser.parse_args()
    for folder in ("digital", "renders"):
        (args.output / folder).mkdir(parents=True, exist_ok=True)
    cv.setNumThreads(2)
    cv.setRNGSeed(0)
    with zipfile.ZipFile(args.archive) as archive:
        for frame in FRAMES:
            prepare(archive, args.references, args.output, frame)


if __name__ == "__main__":
    main()
