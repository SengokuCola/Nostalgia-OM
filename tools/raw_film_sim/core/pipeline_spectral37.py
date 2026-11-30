"""Backwards-compatible alias forwarding to `pipeline_instant` (一次成像 / 拍立得管线)."""

from .pipeline_instant import develop_instant_film as develop_spectral37
from .pipeline_instant import estimate_semantic_masks

__all__ = ["develop_spectral37", "estimate_semantic_masks"]
