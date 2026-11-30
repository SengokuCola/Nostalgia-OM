"""Fit Gold 200 scanner-density and print responses, holding out whole scenes."""
import argparse
import csv
import json
from pathlib import Path

import numpy as np
from PIL import Image
from scipy.ndimage import map_coordinates
from scipy.optimize import least_squares
from scipy.stats import spearmanr

from gold_model import SCHEMA, negative_density, print_srgb, render, validate_profile


FRAMES = (13, 17, 18)
LUMA = np.array([.2126, .7152, .0722])
OFF_DIAGONAL = ~np.eye(3, dtype=bool)
DATASET = "https://github.com/DhaliwalX/gold200-dataset"
PRINT_SOURCE = "https://discuss.pixls.us/t/fotufilm-an-open-source-film-simulation-engine/60539/32"


def linear_srgb(rgb):
    return np.where(rgb <= .04045, rgb / 12.92, ((rgb + .055) / 1.055) ** 2.4)


def lab(rgb):
    xyz = linear_srgb(rgb) @ np.array([[.4124564, .3575761, .1804375],
                                       [.2126729, .7151522, .0721750],
                                       [.0193339, .1191920, .9503041]]).T
    xyz /= np.array([.95047, 1., 1.08883])
    k = 6 / 29
    f = np.where(xyz > k**3, np.cbrt(xyz), xyz / (3*k*k) + 4/29)
    return np.stack((116*f[:, 1]-16, 500*(f[:, 0]-f[:, 1]), 200*(f[:, 1]-f[:, 2])), axis=-1)


def scene_patches(inputs, densities, frame):
    stem = inputs / "renders" / str(frame)
    linear = np.load(f"{stem}-linear.npy", mmap_mode="r")
    match = json.loads(Path(f"{stem}-match.json").read_text(encoding="utf-8"))
    inv = np.linalg.inv(match["homography"])
    with np.load(densities / f"frame{frame}-density.npz", allow_pickle=False) as data:
        density, valid = data["density"], data["mask"].astype(bool)
    with Image.open(inputs / f"frame{frame}-real.jpeg") as reference:
        if density.shape != (*reference.size[::-1], 3) or valid.shape != density.shape[:2]:
            raise ValueError(f"Frame {frame} needs a density raster registered to the author's positive")
    yy, xx = np.mgrid[-12:12, -12:12]
    fields = ("source_pixels", "density", "real", "old", "real_xy", "source_xy", "ncc")
    rows = {name: [] for name in fields}
    for point in match["sample_points"]:
        x, y = point["real_xy"]
        u, v = point["aligned_digital_xy"]
        block = np.s_[y-12:y+12, x-12:x+12]
        good = valid[block] & np.isfinite(density[block]).all(axis=-1)
        if good.shape != (24, 24) or good.mean() < .97:
            continue
        # Same 24 x 24 pixels as both medians in the geometry manifest. The
        # digital coordinate contains its geometry-only local parallax shift.
        coords = inv @ np.stack((xx.ravel()+u, yy.ravel()+v, np.ones(xx.size)))
        sx, sy = coords[:2] / coords[2]
        if min(sx.min(), sy.min()) < 0 or sx.max() >= linear.shape[1]-1 or sy.max() >= linear.shape[0]-1:
            continue
        sample = np.stack([map_coordinates(linear[..., c], (sy, sx), order=1)
                           for c in range(3)], axis=-1)
        if not np.isfinite(sample).all():
            continue
        values = (sample, np.median(density[block][good], axis=0),
                  np.asarray(point["real_RGB"])/255, np.asarray(point["gold_RGB"])/255,
                  (x, y), (u, v), point["ncc"])
        for key, value in zip(fields, values):
            rows[key].append(value)
    if len(rows["old"]) < 15:
        raise ValueError(f"Too few valid optical measurements in frame {frame}")
    result = {k: np.asarray(v) for k, v in rows.items()}
    result["source"] = np.median(result["source_pixels"], axis=1).astype(float)
    result["registration"] = match["registration"]
    return result


def negative_parameters(p):
    mix = np.zeros((3, 3))
    mix[OFF_DIAGONAL] = p[:6]
    np.fill_diagonal(mix, 1 - mix.sum(axis=1))
    return dict(mix=mix.tolist(), half_exposure=np.exp(p[6:9]).tolist(),
                gamma=p[9:12].tolist(), dmax=p[12:15].tolist())


def fit_negative(source, density, weights):
    # The negative starts at the measured clear base. The asymptote, slope
    # and crossover have weak anchors because daylight scenes lack a step wedge.
    prior = np.repeat([.10, np.log(.45), .75, 2.2], [6, 3, 3, 3])
    scale = np.repeat([.22, 1.0, .40, .70], [6, 3, 3, 3])
    lower = np.repeat([0, np.log(.015), .25, .7], [6, 3, 3, 3])
    upper = np.repeat([.32, np.log(5), 2.5, 4.5], [6, 3, 3, 3])

    def residuals(p):
        predicted = negative_density(source, {"negative": negative_parameters(p)})
        error = (predicted - density) * weights[:, None]
        return np.r_[error.ravel(), .09*(p-prior)/scale]

    result = least_squares(residuals, prior, bounds=(lower, upper), loss="soft_l1",
                           f_scale=.065, max_nfev=400)
    if not result.success:
        raise RuntimeError(f"Negative response optimization failed: {result.message}")
    return negative_parameters(result.x)


def paper_activation(code):
    return np.log(3.0 / -np.log10(linear_srgb(np.asarray(code))) - 1)


def neutral_print(negative):
    # An explicit viewing convention for the scan-only profile. Choose two
    # achromatic anchors in input scene RGB, independently of all print pixels.
    profile = {"negative": negative}
    dark, light = negative_density(np.array([[.18]*3, [1.44]*3]), profile)
    gray = 1.055 * .18 ** (1/2.4) - .055
    slope = (paper_activation(.9) - paper_activation(gray)) / (light - dark)
    return dict(matrix=np.diag(slope).tolist(), bias=(paper_activation(gray)-slope*dark).tolist(), dmax=3.)


def print_parameters(p):
    # Row sums give a positive neutral density response. Subtractive terms
    # can compensate cross-channel sensitivity of the three scan bands.
    matrix = np.zeros((3, 3))
    matrix[OFF_DIAGONAL] = p[:6]
    np.fill_diagonal(matrix, p[6:9] - matrix.sum(axis=1))
    return dict(matrix=matrix.tolist(), bias=p[9:12].tolist(), dmax=3.)


def fit_print(density, positive, weights):
    # Fit to measured scanner density, so fitting the author's viewing
    # conditions can never feed back into the negative response.
    prior = np.repeat([0., 4.5, -3.], [6, 3, 3])
    scale = np.repeat([1.5, 2.5, 1.5], [6, 3, 3])
    lower = np.repeat([-7., .4, -18.], [6, 3, 3])
    upper = np.repeat([.15, 20., 5.], [6, 3, 3])

    def residuals(p):
        predicted = print_srgb(density, {"print": print_parameters(p)})
        error = (predicted - positive) * weights[:, None]
        return np.r_[error.ravel(), .055*(p-prior)/scale]

    result = least_squares(residuals, prior, bounds=(lower, upper), loss="soft_l1",
                           f_scale=.05, max_nfev=400)
    if not result.success:
        raise RuntimeError(f"Print response optimization failed: {result.message}")
    return print_parameters(result.x)


def train(scenes, ids):
    # Every included scene contributes equal total quadratic weight, whatever
    # its number of locally consistent texture matches.
    counts = [len(scenes[i]["source"]) for i in ids]
    weights = np.concatenate([np.full(n, np.sqrt(sum(counts)/(len(counts)*n))) for n in counts])
    source, density, positive = (np.concatenate([scenes[i][key] for i in ids]).astype(float)
                                 for key in ("source", "density", "real"))
    negative = fit_negative(source, density, weights)
    graded = fit_print(density, positive, weights)
    origin = dict(creator="DhaliwalX", source=DATASET, license="CC BY-SA 4.0",
                  measurement="Relative negative density above film base, in three scanner LED bands.")
    common = dict(schema=SCHEMA, training_frames=list(ids), negative=negative, negative_source=origin,
                  input="Scene-linear sRGB, capture WB, before camera/legacy film terms. No per-frame exposure fit.",
                  scope="One Gold 200 roll, three daylight scenes. Lens, lighting, camera and scanner influence these fits.")
    scan = dict(common, print=neutral_print(negative), print_source=dict(
        kind="Analytic neutral viewing convention; no print color data in the fit",
        anchors="Neutral 0.18 linear input -> 0.46136 sRGB; 1.44 linear input -> 0.9 sRGB."))
    study = dict(common, print=graded, print_source=dict(
        kind="Fitted to author's digital interpretation of the real negatives", creator="DhaliwalX",
        source=PRINT_SOURCE, license="Forum contribution, CC BY-NC-SA 4.0",
        terms="https://discuss.pixls.us/tos", paper_density_limit="Viewing model fixed at 3.0, not measured paper."))
    return validate_profile(scan), validate_profile(study)


def tone_color(reference, rgb):
    difference = lab(rgb) - lab(reference)
    display_delta = 255*(rgb - reference) @ LUMA
    return dict(n=len(rgb), display_luma_mae=float(np.mean(abs(display_delta))),
                display_luma_median_bias=float(np.median(display_delta)),
                delta_E76_median=float(np.median(np.linalg.norm(difference, axis=1))),
                delta_ab_median=float(np.median(np.linalg.norm(difference[:, 1:], axis=1))))


def score(scene, scan_profile, study_profile, training_scenes, rows, frame):
    # Predict each pixel before reducing to the same support as the historic
    # recipe/print samples. Hold-out rendering has no access to measured density.
    pixel_density = negative_density(scene["source_pixels"], study_profile)
    predicted = np.median(pixel_density, axis=1)
    graded = np.median(print_srgb(pixel_density, study_profile), axis=1)
    analytic = np.median(print_srgb(pixel_density, scan_profile), axis=1)
    paper_only = print_srgb(scene["density"].astype(float), study_profile)
    reference = scene["real"]
    luminance = reference @ LUMA
    q20, q35, q65, q80 = np.quantile(luminance, [.2, .35, .65, .8])
    zones = dict(all=np.ones(len(luminance), bool), shadows=luminance <= q20,
                 middle=(luminance >= q35) & (luminance <= q65), highlights=luminance >= q80)
    difference = predicted - scene["density"]
    train_luma = np.concatenate([s["source"] @ LUMA for s in training_scenes])
    train_min, train_max = np.min(train_luma), np.max(train_luma)
    source_luma = scene["source"] @ LUMA
    # A training-only constant optical estimate is a deliberately simple
    # yardstick for whether responses track intensity at all.
    constant = np.mean([np.median(s["density"], axis=0) for s in training_scenes], axis=0)
    metrics = dict(
        negative_density_mae_rgb=np.mean(abs(difference), axis=0).tolist(),
        negative_density_mean_bias_rgb=np.mean(difference, axis=0).tolist(),
        negative_density_spearman_rgb=[float(spearmanr(p, t).statistic)
                                       for p, t in zip(predicted.T, scene["density"].T)],
        constant_training_density_mae=float(np.mean(abs(scene["density"] - constant))),
        source_luma_training_range=[float(train_min), float(train_max)],
        source_luma_holdout_p02_p50_p98=np.quantile(source_luma, [.02, .5, .98]).tolist(),
        n_outside_training_luma_range=int(np.count_nonzero((source_luma < train_min) | (source_luma > train_max))),
        negative_density_rmse=float(np.sqrt(np.mean(difference**2))),
        negative_density_mae=float(np.mean(abs(difference))), registration=scene["registration"],
        compared_patches=len(reference))
    for name, image in (("legacy_gold", scene["old"]), ("scan_analytic_print", analytic),
                        ("scan_fitted_print", graded), ("measured_density_fitted_print_diagnostic", paper_only)):
        metrics[name] = {z: tone_color(reference[idx], image[idx]) for z, idx in zones.items()}
    for j, (x, y) in enumerate(scene["real_xy"]):
        u, v = scene["source_xy"][j]
        row = dict(holdout=frame, real_x=x, real_y=y, aligned_digital_x=u, aligned_digital_y=v,
                   texture_ncc=scene["ncc"][j])
        for name, data in (("scene", scene["source"]), ("observed_D", scene["density"]),
                           ("predicted_D", predicted), ("author_srgb", reference), ("legacy_srgb", scene["old"]),
                           ("analytic_srgb", analytic), ("fitted_srgb", graded)):
            for channel, number in zip("RGB", data[j]):
                row[f"{name}_{channel}"] = float(number)
        rows.append(row)
    return metrics


def save(file, data):
    file.write_text(json.dumps(data, indent=2, ensure_ascii=False, allow_nan=False)+"\n", encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--inputs", type=Path, required=True, help="gold_prepare.py output")
    parser.add_argument("--densities", type=Path, required=True, help="registered frameNN-density.npz directory")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    scenes = {i: scene_patches(args.inputs, args.densities, i) for i in FRAMES}
    args.out.mkdir(parents=True, exist_ok=True)
    rows, folds = [], {}
    for withheld in FRAMES:
        training = [i for i in FRAMES if i != withheld]
        scan, study = train(scenes, training)
        save(args.out/f"fold-{withheld}.json", study)
        save(args.out/f"fold-{withheld}-scan.json", scan)
        folds[withheld] = score(scenes[withheld], scan, study, [scenes[t] for t in training], rows, withheld)
        linear = np.load(args.inputs/"renders"/f"{withheld}-linear.npy", mmap_mode="r")
        Image.fromarray(render(linear, study, bits=8)).save(args.out/f"{withheld}-heldout.png")
    scan, study = train(scenes, FRAMES)
    save(args.out/"profile-scan.json", scan)
    save(args.out/"profile-study-print.json", study)
    with (args.out/"patches.csv").open("w", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)
    names = ("legacy_gold", "scan_analytic_print", "scan_fitted_print", "measured_density_fitted_print_diagnostic")
    macro = {model: {zone: {k: float(np.mean([folds[i][model][zone][k] for i in FRAMES]))
                           for k in ("display_luma_mae", "display_luma_median_bias", "delta_E76_median", "delta_ab_median")}
                     for zone in folds[FRAMES[0]][model]} for model in names}
    save(args.out/"heldout-report.json", dict(
        protocol="Leave one whole scene out for both optical and print stages; no per-scene EV/WB/contrast. "
                 "Reference images used only to determine spatial correspondences and evaluation zones at test. "
                 "Comparisons use identical registered 24x24 patch medians; geometric selection favors stationary texture. "
                 "No independent roll/camera or calibrated exposure wedge. Three related scenes give no reliable population interval.",
        units="display luma: code levels in gamma-encoded sRGB, 0–255; color: CIE76 D65; negative: log10 relative optical D.",
        macro="Unweighted mean of the three scenes' reported statistics; not a pooled-pixel result.",
        folds=folds, scene_mean=macro, patch_total=len(rows)))
    print(f"{len(rows)} held-out patches across {len(FRAMES)} scenes. Results: {args.out}", flush=True)


if __name__ == "__main__":
    main()
