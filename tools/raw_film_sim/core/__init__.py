"""
Modular RAW Physics-Based Film Simulation Package.

Architecture:
  - stages/:            3-stage physical pipeline (Stage 1 Exposure, Stage 2 Develop, Stage 3 Print)
                        with pluggable spectral inversion (layer_sep / hanatos / usgs) & FFT TIR Halation
  - pipeline_datasheet: Main 81-band Official Kodak/Fuji Datasheet Engine + Sandwich LUT Baker
  - pipeline_instant:   Standalone Instant Film / 一次成像 (Fujifilm Instax-like broad-dye diffusion)
  - pipeline_rgb:       Legacy fast RGB Physics Pipeline v2 (4 classic stocks)
"""
