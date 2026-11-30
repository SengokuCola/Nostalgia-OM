"""
Unified image & camera RAW I/O:
  - Decodes camera RAW (.ORF/.ARW/.DNG/.CR2/.CR3/.NEF/...) to scene-linear Rec.2020 (D65, no gamma)
  - Extracts embedded camera SOOC JPEG for fair visual comparison
  - Supports standard JPG/PNG inputs as well
"""

from __future__ import annotations

import io
import os
import tempfile
from pathlib import Path
from typing import Tuple

import numpy as np
import rawpy
from PIL import Image, ImageOps

from .color import SRGB_TO_REC2020, srgb_to_linear

RAW_EXTENSIONS = {".orf", ".arw", ".dng", ".cr2", ".cr3", ".nef", ".raf", ".rw2", ".pef", ".srw"}


def load_image_to_linear_rec2020(
    path: str | Path,
    max_long_edge: int | None = 1600,
    extract_sooc_jpg: bool = True,
) -> Tuple[np.ndarray, np.ndarray]:
    """
    Load a camera RAW or standard image file.
    Returns:
      - lin_rec2020: float32 array (H, W, 3) in Scene-Linear Rec.2020 (D65)
      - reference_srgb: uint8 array (H, W, 3) — camera SOOC JPG when available, else standard sRGB
    """
    p = Path(path)
    ext = p.suffix.lower()
    if ext in RAW_EXTENSIONS:
        return _decode_raw_path(p, max_long_edge=max_long_edge, extract_sooc_jpg=extract_sooc_jpg)
    return _decode_standard_image(Image.open(p).convert("RGB"), max_long_edge=max_long_edge)


def load_bytes_to_linear_rec2020(
    raw_bytes: bytes,
    filename: str,
    max_long_edge: int | None = 1600,
    extract_sooc_jpg: bool = True,
) -> Tuple[np.ndarray, np.ndarray]:
    """Decode uploaded file bytes (RAW or JPG/PNG) into (lin_rec2020, reference_srgb)."""
    ext = Path(filename).suffix.lower()
    if ext in RAW_EXTENSIONS:
        with tempfile.NamedTemporaryFile(suffix=ext, delete=False) as tmp:
            tmp.write(raw_bytes)
            tmp_path = Path(tmp.name)
        try:
            return _decode_raw_path(tmp_path, max_long_edge=max_long_edge, extract_sooc_jpg=extract_sooc_jpg)
        finally:
            try:
                os.unlink(tmp_path)
            except OSError:
                pass
    return _decode_standard_image(Image.open(io.BytesIO(raw_bytes)).convert("RGB"), max_long_edge=max_long_edge)


def _decode_standard_image(im: Image.Image, max_long_edge: int | None) -> Tuple[np.ndarray, np.ndarray]:
    im = ImageOps.exif_transpose(im).convert("RGB")
    if max_long_edge is not None and max_long_edge > 0 and max(im.size) > max_long_edge:
        im.thumbnail((max_long_edge, max_long_edge), Image.Resampling.LANCZOS)
    ref = np.array(im, dtype=np.uint8)
    lin_srgb = srgb_to_linear(ref.astype(np.float32) / 255.0)
    lin_rec2020 = np.maximum(np.einsum("ij,...j->...i", SRGB_TO_REC2020, lin_srgb), 0.0)
    return lin_rec2020, ref


def _decode_raw_path(
    raw_path: Path,
    max_long_edge: int | None,
    extract_sooc_jpg: bool,
) -> Tuple[np.ndarray, np.ndarray]:
    with rawpy.imread(str(raw_path)) as raw:
        lin_srgb_16 = raw.postprocess(
            use_camera_wb=True,
            no_auto_bright=True,
            gamma=(1, 1),
            output_bps=16,
            output_color=rawpy.ColorSpace.sRGB,
            demosaic_algorithm=rawpy.DemosaicAlgorithm.AHD,
            highlight_mode=rawpy.HighlightMode.Blend,
        )
        ref_fallback = raw.postprocess(
            use_camera_wb=True,
            no_auto_bright=True,
            output_bps=8,
            output_color=rawpy.ColorSpace.sRGB,
            demosaic_algorithm=rawpy.DemosaicAlgorithm.AHD,
            highlight_mode=rawpy.HighlightMode.Blend,
        )
        thumb_bytes = None
        if extract_sooc_jpg:
            try:
                thumb = raw.extract_thumb()
                if thumb.format == rawpy.ThumbFormat.JPEG:
                    thumb_bytes = thumb.data
            except Exception:
                thumb_bytes = None

    lin_srgb = lin_srgb_16.astype(np.float32) / 65535.0

    # Downsample cleanly in linear space if requested
    if max_long_edge is not None and max_long_edge > 0:
        h, w = lin_srgb.shape[:2]
        long_edge = max(h, w)
        if long_edge > max_long_edge:
            scale = max_long_edge / long_edge
            new_w, new_h = int(round(w * scale)), int(round(h * scale))
            lin_srgb = np.stack([
                np.array(Image.fromarray(lin_srgb[:, :, c]).resize((new_w, new_h), Image.Resampling.BILINEAR), dtype=np.float32)
                for c in range(3)
            ], axis=-1)
            ref_fallback = np.array(
                Image.fromarray(ref_fallback).resize((new_w, new_h), Image.Resampling.LANCZOS),
                dtype=np.uint8,
            )

    ref = ref_fallback
    if thumb_bytes is not None:
        try:
            sooc = ImageOps.exif_transpose(Image.open(io.BytesIO(thumb_bytes))).convert("RGB")
            target_size = (ref_fallback.shape[1], ref_fallback.shape[0])
            if sooc.size != target_size:
                sooc = sooc.resize(target_size, Image.Resampling.LANCZOS)
            ref = np.array(sooc, dtype=np.uint8)
        except Exception:
            ref = ref_fallback

    lin_rec2020 = np.maximum(np.einsum("ij,...j->...i", SRGB_TO_REC2020, lin_srgb), 0.0)
    return lin_rec2020, ref
