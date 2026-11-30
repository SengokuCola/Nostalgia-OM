"""Empirical Gold 200 negative and print model, operating on scene-linear RGB."""
import json
from pathlib import Path

import numpy as np
from scipy.special import expit


SCHEMA = "looklab.gold200-density-print.v1"


def validate_profile(profile):
    """Validate both calibrated stages once, before opening a RAW input."""
    if not isinstance(profile, dict) or profile.get("schema") != SCHEMA:
        raise ValueError(f"Expected a Gold 200 profile with schema {SCHEMA!r}")
    for stage, fields in {
        "negative": {"mix": (3, 3), "half_exposure": (3,), "gamma": (3,), "dmax": (3,)},
        "print": {"matrix": (3, 3), "bias": (3,), "dmax": ()},
    }.items():
        if not isinstance(profile.get(stage), dict):
            raise ValueError(f"Missing profile stage: {stage}")
        for key, shape in fields.items():
            try:
                value = np.asarray(profile[stage][key])
            except (KeyError, TypeError, ValueError) as error:
                raise ValueError(f"Invalid profile parameter {stage}.{key}") from error
            if value.dtype.kind not in "fiu" or value.shape != shape or not np.all(np.isfinite(value)):
                raise ValueError(f"{stage}.{key} must be finite and have shape {shape}")
            if key in ("half_exposure", "gamma", "dmax") and np.any(value <= 0):
                raise ValueError(f"{stage}.{key} must be positive")
    return profile


def load_profile(path):
    return validate_profile(json.loads(Path(path).read_text(encoding="utf-8")))


def _rgb(values):
    values = np.asarray(values)
    if values.ndim == 0 or values.shape[-1] != 3:
        raise ValueError("Expected RGB values with three channels")
    return values.astype(np.float64 if values.dtype == np.float64 else np.float32, copy=False)


def negative_density(scene, profile):
    """Predict the negative's effective RGB LED densities above clear film base."""
    scene = _rgb(scene)
    settings = profile["negative"]
    mix = np.asarray(settings["mix"], dtype=scene.dtype)
    half = np.asarray(settings["half_exposure"], dtype=scene.dtype)
    gamma = np.asarray(settings["gamma"], dtype=scene.dtype)
    dmax = np.asarray(settings["dmax"], dtype=scene.dtype)
    exposure = np.maximum(scene @ mix.T, 1e-12)
    return dmax * expit(gamma * (np.log(exposure) - np.log(half)))


def print_srgb(density, profile):
    """Render the predicted negative through the profile's print response."""
    density = _rgb(density)
    settings = profile["print"]
    matrix = np.asarray(settings["matrix"], dtype=density.dtype)
    bias = np.asarray(settings["bias"], dtype=density.dtype)
    paper_density = settings["dmax"] * expit(-(density @ matrix.T + bias))
    linear = np.power(10., -paper_density)
    return np.where(linear <= .0031308, 12.92 * linear, 1.055 * linear ** (1 / 2.4) - .055)


def render(scene, profile, *, exposure_ev=0.0, bits=16):
    """Map a RAW scene to integer sRGB without the camera or legacy recipe curves."""
    validate_profile(profile)
    scene = _rgb(scene)
    if bits not in (8, 16) or scene.ndim != 3:
        raise ValueError("Expected H × W × 3 scene RGB and either 8 or 16 output bits")
    if not np.isfinite(exposure_ev) or abs(exposure_ev) > 20:
        raise ValueError("Exposure must be finite and within ±20 EV")
    scale = 2.0 ** exposure_ev
    output = np.empty(scene.shape, dtype=np.uint16 if bits == 16 else np.uint8)
    for start in range(0, scene.shape[0], 128):
        rows = slice(start, start + 128)
        density = negative_density(scene[rows] * scale, profile)
        display = print_srgb(density, profile)
        output[rows] = np.rint(np.clip(display, 0, 1) * ((1 << bits) - 1))
    return output
