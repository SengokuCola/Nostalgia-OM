"""Scene-linear development of RGB Bayer RAWs and Spectra colour recipes."""
import argparse
import hashlib
import importlib.util
import io
import json
import math
import mmap
import re
import struct
import tempfile
import zlib
from pathlib import Path

import numpy as np
from PIL import Image, ImageCms, ImageOps
from scipy.interpolate import CubicSpline
from scipy.ndimage import convolve, map_coordinates, uniform_filter


ROOT = Path(__file__).resolve().parents[2]
DATA = ROOT / "spectra/src/data"
FIT = ROOT / "research/film-grading/preview-fit"
XYZ_FROM_SRGB = np.array([[.4124564, .3575761, .1804375],
                          [.2126729, .7151522, .0721750],
                          [.0193339, .1191920, .9503041]])


def project_module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


# Use the existing camera measurements, 12-sector response and firmware models.
port = project_module("om3_sector_fit", FIT / "port.py")
curves = project_module("om3_rgb_curves", ROOT / "research/rgbcurves/model.py")
mix = project_module("om3_colour_mix", ROOT / "research/colourmix/model.py")
spatial = project_module("om3_spatial", Path(__file__).with_name("finish.py"))
grain_model = project_module("om3_grain", ROOT / "research/grain/tile_model.py")
gold_model = project_module("om3_gold_model", Path(__file__).with_name("gold_model.py"))
halation_model = project_module("om3_halation", ROOT / "firmware/halation.py")
CAL = {k: np.asarray(v) for k, v in json.loads((FIT / "om3_cal.json").read_text()).items()}


def load_film(name):
    """Look up a built-in recipe. Neutral is a control with no film adjustments."""
    if name.casefold() == "neutral":
        return {"name": "Neutral"}
    catalog = json.loads((DATA / "om3films.json").read_text(encoding="utf-8"))
    films = {film["name"].casefold(): film for film in catalog["films"]}
    aliases = {k.casefold(): v.casefold() for k, v in catalog["aliases"].items()}
    film = films.get(aliases.get(name.casefold(), name.casefold()))
    if film is None:
        raise ValueError(f"Unknown film {name!r}. Use --list-films to see the library.")
    if film.get("filmEffects"):
        raise ValueError(f"{name} requires a dedicated spatial effect and has no supported colour recipe.")
    return film


def illuminant_xyz(kelvin):
    """Approximate Planckian xy at a chosen white balance, Y=1."""
    if not 1667 <= kelvin <= 25000:
        raise ValueError("Kelvin must be between 1667 and 25000")
    t = 1000 / kelvin
    x = (np.polyval([-.2661239, -.2343589, .8776956, .17991], t) if kelvin <= 4000
         else np.polyval([-3.0258469, 2.1070379, .2226347, .24039], t))
    if kelvin <= 2222:
        coeff = [-1.1063814, -1.3481102, 2.18555832, -.20219683]
    elif kelvin <= 4000:
        coeff = [-.9549476, -1.37418593, 2.09137015, -.16748867]
    else:
        coeff = [3.081758, -5.8733867, 3.75112997, -.37001483]
    y = np.polyval(coeff, x)
    return np.array([x / y, 1, (1 - x - y) / y])


def resized(image, max_size):
    if max_size is None:
        return image
    if max_size <= 0:
        raise ValueError("max_size must be positive")
    h, w = image.shape[:2]
    if max(h, w) <= max_size:
        return image
    size = (max(1, round(w * max_size / max(h, w))), max(1, round(h * max_size / max(h, w))))
    return np.stack([np.asarray(Image.fromarray(image[..., c]).resize(size, Image.Resampling.BOX))
                     for c in range(3)], axis=-1)


def oriented(image, flip):
    # LibRaw's dcraw flip bits are output-coordinate -> source-coordinate flags.
    if flip & 2:
        image = image[::-1]
    if flip & 1:
        image = image[:, ::-1]
    if flip & 4:
        image = image.swapaxes(0, 1)
    return image


def om_processing(path):
    """Read OM SYSTEM WB calibration and eligibility for this capture's display-tone reference."""
    temperatures = [3000, 3300, 3600, 3900, 4000, 4300, 4500, 4800, 5300, 6000, 6600, 7500]
    with open(path, "rb") as file, mmap.mmap(file.fileno(), 0, access=mmap.ACCESS_READ) as data:
        def field(start, tag, end):
            if start < 0 or start + 2 > end:
                return None
            count, = struct.unpack_from("<H", data, start)
            if start + 2 + 12 * count > end:
                return None
            for i in range(count):
                key, typ, num, value = struct.unpack_from("<HHII", data, start + 2 + 12*i)
                if key == tag:
                    return typ, num, value
            return None

        if len(data) < 8 or data[:4] != b"IIRO":
            return {}, None
        root = struct.unpack_from("<I", data, 4)[0]
        exif = field(root, 0x8769, len(data))
        maker = field(exif[2], 0x927c, len(data)) if exif else None
        if maker is None:
            return {}, None
        base, end = maker[2], min(len(data), maker[2] + maker[1])
        if base + 16 > end or data[base:base+9] != b"OM SYSTEM" or data[base+12:base+14] != b"II":
            return {}, None
        processing = field(base + 16, 0x2040, end)
        if not processing:
            return {}, None
        presets = {}
        for i, kelvin in enumerate(temperatures):
            value = field(base + processing[2], 0x102 + i, end)
            if value and value[:2] == (3, 4) and base + value[2] + 8 <= end:
                r, b, g1, g2 = struct.unpack_from("<4H", data, base + value[2])
                if min(r, b, g1, g2) > 0:
                    g = (g1 + g2) / 2
                    presets[kelvin] = [r/g, 1, b/g]
        settings = field(base + 16, 0x2020, end)
        if not settings:
            return presets, None

        def first_short(tag):
            record = field(base + settings[2], tag, end)
            if not record or record[0] != 3 or not 1 <= record[1] <= 4:
                return None
            _, count, value = record
            if count <= 2:
                return value & 0xffff
            if base + value + 2*count <= end:
                return struct.unpack_from("<H", data, base + value)[0]
            return None

        def text(directory, tag):
            record = field(directory, tag, len(data))
            if not record or record[0] not in (2, 7):
                return b""
            _, count, value = record
            if count <= 4:
                return struct.pack("<I", value)[:count]
            return data[value:value+min(2048, count)] if value + count <= len(data) else b""

        label = text(root, 0x10e) + b" " + text(exif[2], 0x9286)
        mode = {1: "Vivid", 2: "Natural", 3: "Muted", 4: "Portrait"}.get(first_short(0x520))
        ordinary = (first_short(0x529) == 0 and first_short(0x507) == 0 and first_short(0x509) == 0
                    and not re.search(rb"\b(?:FILM\s+\d+|Caduceus|om3\.1\.)", label, re.I))
        return presets, mode if ordinary else None


def om_white_balances(path):
    """Return the camera's measured white-balance presets."""
    return om_processing(path)[0]


def embedded_reference(raw, raw_shape):
    """Read only this RAW's embedded ordinary colour JPEG. A missing thumbnail is optional."""
    import rawpy
    try:
        thumb = raw.extract_thumb()
        if thumb.format != rawpy.ThumbFormat.JPEG:
            return None
        with Image.open(io.BytesIO(thumb.data)) as im:
            im.thumbnail((320, 320), Image.Resampling.LANCZOS)
            h, w = raw_shape
            raw_aspect, jpg_aspect = min(w, h)/max(w, h), min(im.size)/max(im.size)
            if min(im.size) < 64 or abs(raw_aspect/jpg_aspect-1) > .02:
                return None
            return np.array(im.convert("RGB"), dtype=np.float32) / 255
    except (rawpy.LibRawError, OSError, ValueError, Image.DecompressionBombError):
        return None


def fit_camera_tone(as_shot_linear, reference):
    """Share the workbench's quantiles, fixed endpoints and 5% minimum slope."""
    q = [.005, .02, .05, .1, .2, .3, .4, .5, .6, .7, .8, .9, .95, .98, .995]
    luma = np.array([.2126, .7152, .0722], dtype=np.float32)
    source = np.quantile(port.enc(highlight_shoulder(as_shot_linear, .65)) @ luma, q)
    target = np.quantile(reference @ luma, q)
    if source[12]-source[2] < .10 or target[12]-target[2] < .10:
        return None
    knots = [[0., 0.]]
    for x, y in zip(source, target):
        if x-knots[-1][0] >= 2/255 and x <= 1-2/255:
            knots.append([float(x), float(y)])
    knots.append([1., 1.])
    return knots


def smoothstep(low, high, value):
    t = np.clip((value-low) / (high-low), 0, 1)
    return t*t*(3-2*t)


def highlight_estimates(sensor, pattern, channels, black, white, as_shot):
    """Additional linear signal per Bayer cell; estimate missing colours from local ratios."""
    # The final incomplete row/column, if any, is still demosaiced normally.
    h, w = sensor.shape[0] // 2, sensor.shape[1] // 2
    cell = np.zeros((h, w, 3), dtype=np.float32)
    green_peak = np.zeros((h, w), dtype=np.float32)
    green_floor = np.full((h, w), np.inf, dtype=np.float32)
    for y in range(2):
        for x in range(2):
            i = pattern[y, x]
            sample = sensor[y:2*h:2, x:2*w:2].astype(np.float32)
            sample -= black[i]
            sample /= white[i]-black[i]
            c = "RGB".index(channels[y, x])
            if c == 1:
                cell[..., 1] += .5*sample
                np.maximum(green_peak, sample, out=green_peak)
                np.minimum(green_floor, sample, out=green_floor)
            else:
                cell[..., c] = sample
    clip_levels = [cell[..., 0], green_peak, cell[..., 2]]
    if not any(np.any(level > .985) for level in clip_levels):
        return None, {"estimated_cells": 0, "fully_clipped_cells": 0, "all_channels_near_white_cells": 0}

    # Collect sums for 8×8 CFA cells. Each ratio field uses the closest box
    # containing at least 8 usable samples. Interpolate between bin centres.
    def bins(values):
        rows = np.add.reduceat(values, np.arange(0, h, 8), axis=0, dtype=np.float32)
        return np.add.reduceat(rows, np.arange(0, w, 8), axis=1, dtype=np.float32)

    extra = np.zeros_like(cell)
    minimum = np.minimum(np.minimum(cell[..., 0], green_floor), cell[..., 2])
    # With only one usable channel, ratios borrowed across a sky/leaf or a
    # specular edge can introduce strong false colours. Carry the last measured
    # channel's brightness along the scene illuminant's neutral axis. Use the
    # as-shot WB for this estimate, so changing film WB never changes the CFA.
    red, blue = cell[..., 0], cell[..., 2]
    second = np.maximum(np.minimum(red, green_floor), np.minimum(np.maximum(red, green_floor), blue))
    neutral_weight = smoothstep(.92, .992, second)
    as_shot = np.asarray(as_shot, dtype=np.float32)
    neutral_level = cell[..., 0] * as_shot[0]
    for c in (1, 2):
        np.maximum(neutral_level, cell[..., c] * as_shot[c], out=neutral_level)
    full = int(np.count_nonzero(minimum >= 1))
    near = int(np.count_nonzero(minimum >= .998))
    for c in range(3):
        yy, xx = np.nonzero(clip_levels[c] > .985)
        if not len(yy):
            continue
        target = cell[..., c]
        pred = np.zeros(len(yy), dtype=np.float32)
        reliability = np.zeros_like(pred)
        coords = np.stack([(yy-3.5)/8, (xx-3.5)/8])
        for ref in range(3):
            if ref == c:
                continue
            guide = cell[..., ref]
            valid = ((target >= .5) & (clip_levels[c] <= .965) &
                     (guide >= .08) & (clip_levels[ref] <= .965))
            if not valid.any():
                continue
            count, numerator, denominator = bins(valid), bins(target*valid), bins(guide*valid)
            ratio = np.zeros_like(count)
            for size in (1, 3, 5, 9, 17):
                supported = (ratio == 0) & (uniform_filter(count, size, mode="constant") * size**2 >= 7.99)
                if supported.any():
                    a = uniform_filter(numerator, size, mode="constant")[supported]
                    b = uniform_filter(denominator, size, mode="constant")[supported]
                    ratio[supported] = a / b
            samples = map_coordinates(ratio, coords, order=1, mode="nearest")
            support = map_coordinates((ratio > 0).astype(np.float32), coords, order=1, mode="nearest")
            np.divide(samples, support, out=samples, where=support > 0)
            values = guide[yy, xx]
            weight = (values * smoothstep(.02, .08, values) *
                      (1-smoothstep(.965, .998, clip_levels[ref][yy, xx])) * support)
            pred += weight * values * samples
            reliability += weight
        np.divide(pred, reliability, out=pred, where=reliability > 0)
        observed = target[yy, xx]
        estimate = np.clip(np.maximum(pred, observed), 0, 4)
        fade = neutral_weight[yy, xx]
        neutral = neutral_level[yy, xx] / as_shot[c]
        estimate = estimate * (1-fade) + neutral * fade
        extra[yy, xx, c] = np.maximum(0, estimate-observed)
    return extra, {"estimated_cells": int(np.count_nonzero(np.any(extra > 0, axis=-1))),
                   "fully_clipped_cells": full, "all_channels_near_white_cells": near}


def load_raw(path, *, max_size=None, wb_kelvin=None, for_gold_profile=False):
    """Decode Bayer CFA values to floating point linear sRGB; whites can exceed one."""
    import rawpy

    if for_gold_profile and wb_kelvin is not None:
        raise ValueError("Gold profile input requires capture white balance")
    with rawpy.imread(str(path)) as raw:
        sensor = raw.raw_image_visible
        sizes = raw.sizes
        if raw.raw_pattern is None or raw.raw_pattern.shape != (2, 2) or sensor.ndim != 2:
            raise ValueError("This renderer requires a single-shot RGB Bayer mosaic.")
        cw, ch = sizes.crop_width, sizes.crop_height
        left, top = sizes.crop_left_margin, sizes.crop_top_margin
        if cw > 0 and ch > 0 and left >= 0 and top >= 0 and top + ch <= sensor.shape[0] and left + cw <= sensor.shape[1]:
            sensor = sensor[top:top+ch, left:left+cw]
        else:
            left = top = 0
        crop_origin = [left, top]
        pattern = np.array([[raw.raw_color(sizes.top_margin + top + y, sizes.left_margin + left + x)
                             for x in range(2)] for y in range(2)])
        desc = raw.color_desc.decode("ascii")
        channels = np.array([list(desc)[i] for i in pattern.flat]).reshape(2, 2)
        if sorted(channels.flat) != list("BGGR"):
            raise ValueError(f"Unsupported CFA colours {channels.tolist()}")
        black = np.asarray(raw.black_level_per_channel, dtype=np.float64)
        white = np.full(4, raw.white_level, dtype=np.float64)
        camera_white = raw.camera_white_level_per_channel
        if camera_white is not None:
            valid = np.asarray(camera_white) > black
            white[valid] = np.asarray(camera_white)[valid]
        if np.any(white[pattern] <= black[pattern]):
            raise ValueError("Invalid sensor black and white levels")
        primary = [desc.index(c) for c in "RGB"]
        if for_gold_profile:
            # The fitted input space uses one green plane. A zero fourth WB
            # value on the OM or an identical gain on the Sony means shared G.
            # A distinct fourth spectral channel needs its own characterization.
            for i in set(pattern.flat) - set(primary):
                green_gains = np.asarray(raw.camera_whitebalance)[[primary[1], i]]
                if ((green_gains[1] > 0 and not np.isclose(*green_gains))
                        or np.any(raw.color_matrix[:, i]) or np.any(raw.rgb_xyz_matrix[i])):
                    raise ValueError("Gold profile input requires two green sites sharing WB and characterization")
        xyz_to_camera = raw.rgb_xyz_matrix[primary].astype(np.float64)
        rgb_to_camera = xyz_to_camera @ XYZ_FROM_SRGB
        sums = rgb_to_camera.sum(axis=1)
        xyz_valid = (np.all(np.isfinite(rgb_to_camera)) and np.all(sums > 0)
                     and np.linalg.matrix_rank(rgb_to_camera) == 3)
        embedded = raw.color_matrix[:, primary].astype(np.float64)
        if (Path(path).suffix.lower() == ".orf" and np.all(np.isfinite(embedded))
                and np.allclose(embedded.sum(axis=1), 1, atol=.03) and np.linalg.matrix_rank(embedded) == 3):
            matrix_source = "embedded OM camera matrix"
            camera_to_rgb = embedded
        elif xyz_valid:
            matrix_source = "LibRaw XYZ-to-camera characterization"
            camera_to_rgb = np.linalg.inv(rgb_to_camera / sums[:, None])
        else:
            raise ValueError("LibRaw has no usable colour matrix for this camera.")
        presets, reference_mode = om_processing(path) if Path(path).suffix.lower() == ".orf" else ({}, None)
        if wb_kelvin is not None and not 1667 <= wb_kelvin <= 25000:
            raise ValueError("Kelvin must be between 1667 and 25000")
        as_shot = np.asarray(raw.camera_whitebalance, dtype=np.float64)[primary]
        as_shot_source = "as shot"
        if not np.all(np.isfinite(as_shot) & (as_shot > 0)):
            if for_gold_profile:
                raise ValueError("Gold profile input requires valid capture white balance")
            as_shot = np.asarray(raw.daylight_whitebalance, dtype=np.float64)[primary]
            as_shot_source = "LibRaw daylight fallback"
        if not np.all(np.isfinite(as_shot) & (as_shot > 0)):
            if not xyz_valid:
                raise ValueError("No usable camera white balance or daylight characterization.")
            as_shot = 1 / sums
            as_shot_source = "camera characterization daylight fallback"
        as_shot = as_shot / as_shot[1]
        if wb_kelvin is not None and presets:
            keys = sorted(presets, reverse=True)
            mired = [1e6 / k for k in keys]
            gains = np.array([np.interp(1e6/wb_kelvin, mired, [presets[k][c] for k in keys]) for c in range(3)])
            effective = max(min(keys), min(max(keys), wb_kelvin))
            wb_source = f"OM MakerNote, {effective} K"
        elif wb_kelvin is not None and xyz_valid:
            response = xyz_to_camera @ illuminant_xyz(wb_kelvin)
            if np.any(response <= 0):
                raise ValueError("The camera matrix is invalid at this white balance")
            gains = 1 / response
            wb_source = f"{wb_kelvin} K"
        else:
            gains = as_shot
            wb_source = as_shot_source if wb_kelvin is None else f"{as_shot_source} (camera Kelvin calibration unavailable)"
        gains = gains / gains[1]
        extra, highlight_report = highlight_estimates(sensor, pattern, channels, black, white, as_shot)

        stats = []
        for y in range(2):
            for x in range(2):
                i = pattern[y, x]
                plane = sensor[y::2, x::2]
                peak = (float(plane.max()) - black[i]) / (white[i] - black[i])
                stats.append({"site": [y, x], "channel": str(channels[y, x]),
                              "black": int(black[i]), "white": int(white[i]), "max_dn": int(plane.max()),
                              "sensor_white_fraction": float(np.mean(plane >= white[i])),
                              "headroom_ev_to_sensor_white_at_peak": -math.log2(peak) if peak > 0 else None})
        # Bilinear interpolation in camera space. Demosaic stripes with a halo so that
        # rows at stripe joins have exactly the same neighbours as interior rows.
        h, w = sensor.shape
        reference = (embedded_reference(raw, (h, w))
                     if not for_gold_profile and reference_mode and as_shot_source == "as shot" else None)
        if reference is not None:
            # Gather the same demosaiced scene at as-shot WB even if the output
            # requests tungsten. No second decode or full-frame calibration buffer.
            nw = max(1, round(320*w/max(w, h)))
            nh = max(1, round(320*h/max(w, h)))
            xs = ((np.arange(nw) + .5)*w/nw).astype(int)
            ys = ((np.arange(nh) + .5)*h/nh).astype(int)
            probe = np.empty((nh, nw, 3), dtype=np.float32)
        image = np.empty((h, w, 3), dtype=np.float32)
        kernel = np.array([[1, 2, 1], [2, 4, 2], [1, 2, 1]], dtype=np.float32)
        for start in range(0, h, 128):
            end = min(h, start + 128)
            top, bottom = max(0, start - 2), min(h, end + 2)
            tile = sensor[top:bottom]
            camera = np.empty((*tile.shape, 3), dtype=np.float32)
            if reference is not None:
                y0, y1 = np.searchsorted(ys, [start, end])
                sample = np.ix_(ys[y0:y1]-top, xs)
            for c, letter in enumerate("RGB"):
                values = np.zeros(tile.shape, dtype=np.float32)
                mask = np.zeros_like(values)
                for y, x in zip(*np.where(channels == letter)):
                    i = pattern[y, x]
                    at = np.s_[y::2, x::2]
                    values[at] = (tile[at].astype(np.float32) - black[i]) / (white[i] - black[i])
                    if extra is not None:
                        offsets = extra[top//2:bottom//2, :, c]
                        rows, cols = offsets.shape
                        sites = values[at][:rows, :cols]
                        sites += offsets * smoothstep(.985, .998, sites)
                    mask[at] = 1
                estimate = convolve(values, kernel, mode="mirror") / convolve(mask, kernel, mode="mirror")
                signal = np.where(mask, values, estimate)
                if reference is not None:
                    probe[y0:y1, :, c] = signal[sample] * as_shot[c]
                camera[..., c] = signal * gains[c]
            image[start:end] = camera[start-top:end-top] @ camera_to_rgb.T.astype(np.float32)
        metadata = {"source": "RAW CFA", "dimensions_visible": [w, h], "libraw_flip": sizes.flip,
                    "active_crop_xy": crop_origin, "matrix_source": matrix_source, "requested_kelvin": wb_kelvin,
                    "highlight_estimation": highlight_report,
                    "highlight_reference_wb": as_shot_source, "as_shot_gains_rgb": as_shot.tolist(),
                    "cfa": channels.tolist(), "channel_levels": stats, "wb_source": wb_source,
                    "wb_gains_rgb": gains.tolist(), "camera_to_linear_srgb": camera_to_rgb.tolist(),
                    "rawpy": rawpy.__version__, "libraw": list(rawpy.libraw_version),
                    "linear_rgb_max": [float(image[..., i].max()) for i in range(3)]}
        metadata["camera_tone"] = {"source": "bypassed for Gold density model" if for_gold_profile else "standard RAW"}
        if for_gold_profile:
            metadata["camera_whitebalance_channels"] = list(raw.camera_whitebalance)
            metadata["libraw_color_desc"] = desc
            metadata["libraw_color_matrix"] = raw.color_matrix.tolist()
            metadata["libraw_rgb_xyz_matrix"] = raw.rgb_xyz_matrix.tolist()
        if reference is not None:
            knots = fit_camera_tone(probe @ camera_to_rgb.T.astype(np.float32), reference)
            if knots:
                metadata["camera_tone"] = {"source": "embedded camera JPEG", "picture_mode": reference_mode,
                                           "reference_wb": "as shot", "reference_ev": 0, "knots": knots}
        if hasattr(raw, "other"):
            for field in ("iso_speed", "shutter_speed", "aperture", "focal_length"):
                value = getattr(raw.other, field, None)
                if value is not None:
                    metadata[field] = float(value)
        return resized(oriented(image, sizes.flip), max_size), metadata


def load_display(path, *, max_size=None):
    """Read a display JPEG, honour EXIF orientation and embedded ICC, then linearize."""
    with Image.open(path) as source:
        tags = source.getexif()
        comment = tags.get_ifd(0x8769).get(37510, b"")
        is_film_jpeg = "om3.1." in str(comment).lower() or "om3.1." in str(tags.get(270, "")).lower()
        image = ImageOps.exif_transpose(source)
        icc = source.info.get("icc_profile")
        if icc:
            image = ImageCms.profileToProfile(image, ImageCms.ImageCmsProfile(io.BytesIO(icc)),
                                              ImageCms.createProfile("sRGB"), outputMode="RGB")
        else:
            image = image.convert("RGB")
        values = np.asarray(image, dtype=np.float32) / 255
        linear = np.where(values <= .04045, values / 12.92, ((values + .055) / 1.055) ** 2.4)
        return resized(linear, max_size), {"source": "display RGB", "dimensions_visible": list(image.size),
                                           "camera_film_code": is_film_jpeg,
                                           "profile": "embedded ICC" if icc else "assumed sRGB"}


def film_kelvin(film):
    setting = film.get("film_wb") or {}
    if setting.get("mode") == "custom":
        return setting["kelvin"]
    return {"sunny": 5300, "cloudy": 6000, "shade": 7500, "incandescent": 3000,
            "fluorescent": 4000, "flash": 5500}.get(setting.get("mode"))


def highlight_shoulder(rgb, knee):
    """Map scene highlights into sRGB headroom, keeping their hue direction."""
    peak = np.max(rgb, axis=-1)
    room = 1 - knee
    def shoulder(value):
        tail = np.maximum(0, value-knee)
        return np.where(value <= knee, value, knee + room*tail/(room+tail))

    mapped = shoulder(peak)
    gain = np.ones_like(peak)
    np.divide(mapped, peak, out=gain, where=peak > knee)
    base = rgb * gain[..., None]
    # For a bright reflection with several strong channels, peak-only scaling
    # makes its colour progressively denser. Roll its luminance too, contracting
    # chroma along the same hue until its brightest channel reaches mapped peak.
    y = rgb @ np.array([.2126, .7152, .0722], dtype=rgb.dtype)
    mid = np.maximum(np.minimum(rgb[..., 0], rgb[..., 1]), np.minimum(
        np.maximum(rgb[..., 0], rgb[..., 1]), rgb[..., 2]))
    weight = smoothstep(knee, 1.5, y) * smoothstep(.08, .4, mid / np.maximum(peak, 1e-8))
    lum = shoulder(y)
    slope = np.zeros_like(peak)
    np.divide(mapped-lum, peak-y, out=slope, where=peak-y > 1e-6)
    multi = lum[..., None] + (rgb-y[..., None])*slope[..., None]
    return base + (multi-base)*weight[..., None]


def display_gamut(rgb, y):
    """Keep the recipe's luma and chroma direction as colours reach the sRGB boundary."""
    # A channel-by-channel clamp flattens the first channels that reach white
    # and rotates the hue (e.g. a magenta-to-white step at a blue specular edge).
    # Project along the hue ray, easing the outer 5% of available chroma.
    y = np.clip(y, 0, 1)[..., None]
    delta = rgb - y
    extent = np.maximum(delta.max(axis=-1, keepdims=True)/np.maximum(1-y, 1e-6),
                        -delta.min(axis=-1, keepdims=True)/np.maximum(y, 1e-6))
    tail = np.maximum(extent-.95, 0)
    mapped = .95 + .05 * tail / (.05+tail)
    scale = np.ones_like(extent)
    np.divide(mapped, extent, out=scale, where=extent > .95)
    return np.clip(y + delta*scale, 0, 1)


def tone_table(film):
    # Spectra tone.ts: approximate the fixed-point splines in floating point on the same ROM knots.
    data = json.loads((DATA / "tone_hsm.json").read_text())
    base = np.array(data["base_lut"], dtype=float)
    tone = film.get("tone") or {}
    weights = sum(np.array(data["gains"][key]) * tone.get(key, 0) / 7
                  for key in ("highlights", "shadows", "midtones"))
    if weights[5] == 0:
        xs = np.array(data["curve_b_x"], dtype=float)
        ys = xs.copy()
        ys[[1, 6]] += weights[[3, 4]]
    else:
        xs = np.array(data["curve_c_x"], dtype=float)
        ys = xs.copy()
        ys[[1, 2, 3]] += weights[[6, 5, 7]]
    samples = np.array(data["samples_k"])
    bent = np.maximum.accumulate(np.clip(CubicSpline(xs, ys, bc_type="natural")(base[samples]), 0, 1023))
    lut = np.maximum.accumulate(np.clip(CubicSpline(samples, bent, bc_type="natural")(np.arange(256)), 0, 1023))
    if not np.any(weights):
        lut = base.copy()
    black, white = tone.get("blacks", 0), tone.get("whites", 0)
    y = lut / 1023
    y = np.maximum(0, y - max(0, -12 * black) / 1023 * (1 - y)**3)
    y = np.minimum(1, y + max(0, 12 * white) / 1023 * y**3)
    lo, hi = max(0, 8 * black) / 1023, 1 + min(0, 10 * white) / 1023
    x = np.linspace(0, 1, 4096)
    contrast_delta = np.interp(x, [0, .15, .3, .45, .6, .75, .85, .92, 1],
                               [0, -.0042, -.0216, -.0039, .0053, .0265, .0442, .0684, 0])
    return np.interp(x + film.get("contrast", 0) * contrast_delta, base / 1023, lo + (hi - lo) * y)


def channel_tables(film):
    t = np.arange(4096)
    split = film.get("split") or {}
    pivot = 2048 - 256 * film.get("tone_balance", 0)
    u = np.where(t < pivot, t * 2048 / pivot, 2048 + (t - pivot) * 2047 / (4095 - pivot))
    rest = 4095 - u
    shadow = port.SPLIT_K[split.get("sh_color", 0)] * split.get("sh", 0) * CAL["split"]
    light = port.SPLIT_K[split.get("hl_color", 0)] * split.get("hl", 0) * CAL["split"]
    tables = []
    for i, channel in enumerate("rgb"):
        offsets = (film.get("rgb") or {}).get(channel, [0] * 5)
        params = curves.prm([offsets[0], 0, *offsets[1:]])
        delta = np.array([curves.d_at(params, v) for v in range(4096)])
        change = (shadow[i] * u * rest**2 + light[i] * u**2 * rest) / (256 * 4096**2)
        tables.append(np.maximum.accumulate(np.clip((t + delta + change) / 4095, 0, 1)))
    return tables


def render(linear, film, *, exposure_ev=0.0, shoulder=.65, bits=8, finish=False, camera_tone=None):
    """Quantize the final floating point render directly to 8- or 16-bit sRGB."""
    if bits not in (8, 16):
        raise ValueError("bits must be 8 or 16")
    if not 0 < shoulder < 1 or not np.isfinite(exposure_ev) or abs(exposure_ev) > 20:
        raise ValueError("shoulder must be between 0 and 1 (exclusive), exposure within ±20 EV")
    if linear.ndim != 3 or linear.shape[-1] != 3:
        raise ValueError("Expected H × W × 3 linear RGB")
    wb = film.get("wb") or {}
    gain = (1 + CAL["wab"] * wb.get("a_b", 0) + CAL["wgm"] * wb.get("g_m", 0)) * 2**exposure_ev
    matrix = np.array(mix.matrix(film.get("mix", [0]*6)), dtype=np.float32) / 256
    tone, tables = tone_table(film), channel_tables(film)
    camera_lut = None
    if camera_tone and camera_tone.get("knots"):
        knots = np.asarray(camera_tone["knots"], dtype=np.float64)
        camera_axis = np.linspace(0, 1, 1025)
        camera_lut = (.05*camera_axis + .95*np.interp(camera_axis, knots[:, 0], knots[:, 1])).astype(np.float32)
    axis = np.linspace(0, 1, 4096)
    zeros = [0] * 12
    sat, angle, light = port.sector(-np.asarray(film.get("hue", zeros)), film.get("light", zeros),
                                    film.get("sat", zeros), CAL)
    cosine, sine = sat * np.cos(angle), sat * np.sin(angle)
    output = np.empty(linear.shape, dtype=np.uint8 if bits == 8 else np.uint16)
    finish = finish and any(film.get(k) for k in ("sharp", "film_grain", "halation"))
    base = np.empty(linear.shape, dtype=np.float32) if finish else None
    for start in range(0, linear.shape[0], 128):
        sl = slice(start, start + 128)
        balanced = (linear[sl] * gain.astype(np.float32)) @ matrix.T
        display = port.enc(highlight_shoulder(balanced, shoulder))
        if camera_lut is not None:
            display = np.interp(display, camera_axis, camera_lut)
        # Gamma curves/split precede the 12-sector colour stage on the camera.
        r, g, b = [np.interp(display[..., c], axis, tables[c]) for c in range(3)]
        y = .299*r + .587*g + .114*b
        cb, cr = (b-y) / 1.772, (r-y) / 1.402
        index = (np.mod(np.arctan2(cr, cb), 2*np.pi) * port.BINS / (2*np.pi)).astype(int) % port.BINS
        y = np.interp(y, axis, tone) + light[index] * np.minimum(1, np.hypot(cb, cr) / .25)
        cb, cr = cb*cosine[index] - cr*sine[index], cb*sine[index] + cr*cosine[index]
        rgb = np.stack([y + 1.402*cr, y - .344136*cb - .714136*cr, y + 1.772*cb], axis=-1)
        display_rgb = display_gamut(rgb, y)
        if finish:
            base[sl] = display_rgb
        else:
            output[sl] = np.rint(display_rgb * ((1 << bits)-1))
    if finish:
        if film.get("sharp"):
            spatial.sharpness(base, film["sharp"])
        if film.get("film_grain"):
            spatial.film_grain(base, film, grain_model)
        if film.get("halation"):
            spatial.halation(base, film["halation"], halation_model)
        for start in range(0, len(base), 128):
            sl = slice(start, start+128)
            output[sl] = np.rint(base[sl] * ((1 << bits)-1))
    return output


def png16(file, rgb):
    """Stream 16-bit RGB PNG scanlines with an explicit IEC 61966-2-1 sRGB tag."""
    def chunk(kind, data):
        file.write(struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(data, zlib.crc32(kind))))

    h, w = rgb.shape[:2]
    file.write(bytes.fromhex("89504e470d0a1a0a"))
    chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 16, 2, 0, 0, 0))
    chunk(b"sRGB", bytes([0]))
    compressor = zlib.compressobj(4)
    for row in rgb:
        packed = row.astype(">u2").view(np.uint8).reshape(-1, 6)
        packed[1:] = packed[1:] - packed[:-1]
        data = compressor.compress(bytes([1]) + packed.tobytes())
        if data:
            chunk(b"IDAT", data)
    chunk(b"IDAT", compressor.flush())
    chunk(b"IEND", b"")


def save_image(path, rgb):
    profile = ImageCms.ImageCmsProfile(ImageCms.createProfile("sRGB")).tobytes()
    suffix = path.suffix.lower()
    temp = tempfile.NamedTemporaryFile(dir=path.parent, suffix=suffix, delete=False)
    staged = Path(temp.name)
    try:
        with temp:
            if suffix in (".tif", ".tiff"):
                import tifffile
                tifffile.imwrite(temp, rgb, photometric="rgb", metadata=None,
                                 extratags=[(34675, "B", len(profile), profile, False)])
            elif suffix == ".png" and rgb.dtype == np.uint16:
                png16(temp, rgb)
            else:
                opts = {"quality": 95, "subsampling": 0} if suffix != ".png" else {}
                Image.fromarray(rgb).save(temp, "PNG" if suffix == ".png" else "JPEG", icc_profile=profile, **opts)
        staged.replace(path)
    finally:
        staged.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", nargs="?", type=Path)
    parser.add_argument("output", nargs="?", type=Path, help="JPEG, PNG or TIFF")
    preset = parser.add_mutually_exclusive_group()
    preset.add_argument("--film", help="Spectra library recipe (default: Neutral)")
    preset.add_argument("--gold-profile", type=Path, help="Experimental Gold 200 negative/print JSON profile for RAW")
    parser.add_argument("--exposure", type=float, default=0.0, help="Scene-linear exposure offset in EV")
    parser.add_argument("--shoulder", type=float, help="Recipe shoulder knee, strictly between 0 and 1 (default: 0.65)")
    parser.add_argument("--max-size", type=int, help="Limit the long edge, in pixels")
    parser.add_argument("--wb-kelvin", type=int, help="Override the camera/film white balance on RAW input")
    parser.add_argument("--metadata", type=Path, help="Write sensor levels, clipping, colour matrix and render settings to JSON")
    parser.add_argument("--bits", type=int, choices=[8, 16], help="Output precision (default: 16 for TIFF, 8 for PNG/JPEG)")
    parser.add_argument("--finish", action="store_true", help="Apply the film recipe's sharpness, grain and halation")
    parser.add_argument("--list-films", action="store_true")
    args = parser.parse_args()
    if args.list_films:
        catalog = json.loads((DATA / "om3films.json").read_text(encoding="utf-8"))
        print("\n".join(["Neutral"] + [f["name"] for f in catalog["films"] if not f.get("filmEffects")]))
        return
    if not args.input or not args.output:
        parser.error("input and output are required")
    suffix = args.output.suffix.lower()
    if suffix not in (".png", ".jpg", ".jpeg", ".tif", ".tiff"):
        parser.error("choose a .png, .jpg or .tiff output")
    bits = args.bits or (16 if suffix in (".tif", ".tiff") else 8)
    if suffix in (".jpg", ".jpeg") and bits != 8:
        parser.error("use TIFF or PNG for 16-bit output")
    paths = [p.resolve() for p in (args.input, args.output, args.metadata, args.gold_profile) if p]
    if len(set(paths)) != len(paths):
        parser.error("input, output, metadata and profile paths must be different")
    is_display = args.input.suffix.lower() in (".jpg", ".jpeg", ".png")
    if args.gold_profile and (is_display or args.wb_kelvin is not None or args.shoulder is not None or args.finish):
        parser.error("--gold-profile requires scene-linear RAW with capture WB; --wb-kelvin, --shoulder and --finish are recipe options")
    shoulder = args.shoulder if args.shoulder is not None else .65
    try:
        profile_bytes = args.gold_profile.read_bytes() if args.gold_profile else None
        profile = gold_model.validate_profile(json.loads(profile_bytes)) if profile_bytes is not None else None
        film = load_film(args.film or "Neutral")
        if is_display:
            if args.wb_kelvin:
                parser.error("--wb-kelvin requires a RAW input")
            linear, metadata = load_display(args.input, max_size=args.max_size)
            if metadata["camera_film_code"]:
                parser.error("this JPEG already contains an OM-3 film recipe; use it as a direct reference")
            kelvin = film_kelvin(film)
            if kelvin:
                # The scene illuminant was baked into a JPEG. Reproduce Spectra's
                # explicit daylight assumption here and report it to the caller.
                a, b = [np.linalg.solve(XYZ_FROM_SRGB, illuminant_xyz(k)) for k in (5300, kelvin)]
                ratios = a / b
                linear *= (ratios / ratios[1]).astype(np.float32)
                metadata["wb_source"] = f"display daylight assumption 5300 K to {kelvin} K"
        else:
            kelvin = args.wb_kelvin if args.wb_kelvin is not None else film_kelvin(film)
            linear, metadata = load_raw(args.input, max_size=args.max_size, wb_kelvin=kelvin,
                                        for_gold_profile=profile is not None)
        if profile is not None:
            output = gold_model.render(linear, profile, exposure_ev=args.exposure, bits=bits)
            metadata.update(film="Gold 200 density/print prototype", profile_schema=profile["schema"],
                            profile_file=args.gold_profile.name,
                            profile_sha256=hashlib.sha256(profile_bytes).hexdigest())
        else:
            output = render(linear, film, exposure_ev=args.exposure, shoulder=shoulder, bits=bits, finish=args.finish,
                            camera_tone=metadata.get("camera_tone"))
            metadata.update(film=film["name"], shoulder=shoulder)
        save_image(args.output, output)
        spatial_fields = [k for k in ("sharp", "film_grain", "halation") if film.get(k)]
        metadata.update(exposure_ev=args.exposure,
                        output_size=[output.shape[1], output.shape[0]], bits_per_channel=bits,
                        output_encoding="sRGB IEC 61966-2-1", spatial_settings=spatial_fields if args.finish else [],
                        omitted_spatial_settings=[] if args.finish else spatial_fields)
        report = json.dumps(metadata, indent=2)
        if args.metadata:
            args.metadata.write_text(report + "\n", encoding="utf-8")
        print(report)
    except (ValueError, RuntimeError, OSError, ImportError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
