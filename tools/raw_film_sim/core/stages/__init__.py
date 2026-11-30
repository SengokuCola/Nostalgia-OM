"""
Modular 3-Stage Physical Film Pipeline:
  - spectral_inversion: Pluggable RGB -> 81-band spectral upsampling (layer_sep / hanatos / usgs)
  - stage1_exposure:    Stage 1 (Optical Exposure): Metering -> Spectral Inversion -> Film Sens -> MTF -> Halation
  - stage2_develop:     Stage 2 (Chemical Development): H&D Curves -> DIR Interlayer -> Eberhard Adjacency -> Dye-Cloud Grain
  - stage3_print:       Stage 3 (Optical Printing): Negative Dye Transmission -> Enlarger -> Paper Datasheet -> sRGB
"""

from .spectral_inversion import INVERSION_METHODS, SpectralInverter
from .stage1_exposure import run_stage1_exposure
from .stage2_develop import eval_hd_curves, run_stage2_develop
from .stage3_print import run_stage3_print

__all__ = [
    "INVERSION_METHODS",
    "SpectralInverter",
    "eval_hd_curves",
    "run_stage1_exposure",
    "run_stage2_develop",
    "run_stage3_print",
]
