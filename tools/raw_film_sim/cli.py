"""
Unified CLI for the Modular 3-Stage RAW Physics-Based Film Simulation Workflow.

Examples:
  # Full 3-stage physical develop (Stage 1 Exposure -> Stage 2 Develop -> Stage 3 Print)
  python cli.py develop photo.ORF -m datasheet --combo gold_ultra --inversion hanatos --halation-mode fft_tir -o out.jpg

  # Fast Sandwich LUT develop (~0.2s, supports layer_sep / hanatos / usgs inversion!)
  python cli.py develop photo.ORF -m datasheet_fast --combo ektar_ultra --inversion usgs -o out_fast.jpg

  # Standalone Instant Film / 一次成像 (Fujifilm Instax-like broad-dye diffusion)
  python cli.py develop photo.ORF -m instant -o out_instant.jpg

  # Render a 2x2 comparison board (SOOC JPG + RGB v2 + Instant Film + 3-Stage 81-Band Datasheet)
  python cli.py compare photo.ORF -o compare_2x2.jpg

  # Bake any official 81-band Datasheet combo + inversion scheme into a standard 33^3 .cube 3D LUT
  python cli.py bake-lut --combo gold_ultra --inversion hanatos -o luts/gold_200_hanatos.cube
"""

from __future__ import annotations

import argparse
import time
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

from core.pipeline_datasheet import DATASHEET_COMBOS, INVERSION_METHODS, DatasheetEngine
from core.pipeline_instant import develop_instant_film
from core.pipeline_rgb import FILM_STOCKS, develop_rgb
from core.raw_io import load_image_to_linear_rec2020


def _label_tile(im: Image.Image, text: str, highlight: bool = False) -> Image.Image:
    im = im.copy()
    draw = ImageDraw.Draw(im)
    w, h = im.size
    bar_h = max(44, int(min(w, h) * 0.06))
    draw.rectangle([(0, 0), (w, bar_h)], fill=(24, 52, 36) if highlight else (20, 20, 24))
    font = ImageFont.load_default()
    for fp in [r"C:\Windows\Fonts\msyhbd.ttc", r"C:\Windows\Fonts\msyh.ttc", "arial.ttf"]:
        if Path(fp).exists():
            try:
                font = ImageFont.truetype(fp, max(20, int(bar_h * 0.48)))
                break
            except Exception:
                pass
    draw.text((14, int(bar_h * 0.22)), text, fill=(190, 255, 210) if highlight else (242, 240, 232), font=font)
    return im


def cmd_develop(args: argparse.Namespace) -> None:
    t0 = time.time()
    max_edge = None if args.max_edge <= 0 else args.max_edge
    lin, _ = load_image_to_linear_rec2020(args.input, max_long_edge=max_edge)

    method = args.method
    if method in ("rgb", "m2"):
        out = develop_rgb(
            lin,
            stock_key=args.stock,
            exposure_ev=args.ev,
            auto_exposure=not args.no_auto_exp,
            dir_scale=args.dir_scale,
            enable_halation=not args.no_halation,
            enable_grain=not args.no_grain,
        )
    elif method in ("instant", "m3"):
        out = develop_instant_film(
            lin,
            exposure_ev=args.ev,
            auto_exposure=not args.no_auto_exp,
            use_semantic_prior=args.semantic,
            enable_halation=not args.no_halation,
            enable_grain=not args.no_grain,
        )
    else:
        combo = DATASHEET_COMBOS[args.combo]
        eng = DatasheetEngine(combo.neg_profile, combo.print_profile)
        if method in ("datasheet_fast", "m6_fast"):
            lut = eng.build_lut(lut_size=33, dir_scale=args.dir_scale, inversion_method=args.inversion)
            out = eng.develop_sandwich_fast(
                lin,
                lut=lut,
                exposure_ev=args.ev,
                auto_exposure=not args.no_auto_exp,
                enable_mtf=not args.no_mtf,
                enable_halation=not args.no_halation,
                enable_grain=not args.no_grain,
                hal_stock_key=combo.halation_stock,
            )
        else:
            out = eng.develop(
                lin,
                inversion_method=args.inversion,
                exposure_ev=args.ev,
                auto_exposure=not args.no_auto_exp,
                dir_scale=args.dir_scale,
                enable_halation=not args.no_halation,
                enable_mtf=not args.no_mtf,
                enable_adjacency=not args.no_adjacency,
                enable_grain=not args.no_grain,
                hal_stock_key=combo.halation_stock,
            )

    args.output.parent.mkdir(parents=True, exist_ok=True)
    Image.fromarray(out).save(args.output, quality=95)
    print(f"Saved [{method} | inv={args.inversion}] -> {args.output} ({out.shape[1]}x{out.shape[0]}, {time.time() - t0:.2f}s)")


def cmd_compare(args: argparse.Namespace) -> None:
    t0 = time.time()
    lin, ref = load_image_to_linear_rec2020(args.input, max_long_edge=args.max_edge)
    m_rgb = develop_rgb(lin, stock_key=args.stock, exposure_ev=args.ev, dir_scale=args.dir_scale)
    m_inst = develop_instant_film(lin, exposure_ev=args.ev)

    combo = DATASHEET_COMBOS[args.combo]
    eng = DatasheetEngine(combo.neg_profile, combo.print_profile)
    m_ds = eng.develop(
        lin,
        inversion_method=args.inversion,
        exposure_ev=args.ev,
        dir_scale=args.dir_scale,
        hal_stock_key=combo.halation_stock,
    )

    tiles = [
        _label_tile(Image.fromarray(ref), "相机直出 JPG / 原片"),
        _label_tile(Image.fromarray(m_rgb), f"RGB 物理 v2 ({args.stock})"),
        _label_tile(Image.fromarray(m_inst), "一次成像 / 拍立得 (独立方案)"),
        _label_tile(Image.fromarray(m_ds), f"3 阶段 81 波段 Datasheet ({combo.label} · {args.inversion})", highlight=True),
    ]
    tw, th = tiles[0].size
    gap = 8
    canvas = Image.new("RGB", (tw * 2 + gap, th * 2 + gap), (10, 10, 12))
    for i, t in enumerate(tiles):
        r, c = divmod(i, 2)
        canvas.paste(t, (c * (tw + gap), r * (th + gap)))

    args.output.parent.mkdir(parents=True, exist_ok=True)
    canvas.save(args.output, quality=93)
    print(f"Saved 2x2 comparison -> {args.output} ({canvas.size[0]}x{canvas.size[1]}, {time.time() - t0:.2f}s)")


def cmd_bake_lut(args: argparse.Namespace) -> None:
    t0 = time.time()
    combo = DATASHEET_COMBOS[args.combo]
    eng = DatasheetEngine(combo.neg_profile, combo.print_profile)
    eng.export_cube(args.output, lut_size=args.size, dir_scale=args.dir_scale, inversion_method=args.inversion)
    print(f"Baked {args.size}^3 .cube LUT [{combo.label} | {args.inversion}] -> {args.output} ({time.time() - t0:.2f}s)")


def main() -> None:
    parser = argparse.ArgumentParser(description="Modular 3-Stage RAW Physics-Based Film Simulation CLI")
    sub = parser.add_subparsers(dest="cmd", required=True)

    p_dev = sub.add_parser("develop", help="Develop a single RAW/JPG photo")
    p_dev.add_argument("input", type=Path)
    p_dev.add_argument(
        "-m", "--method",
        choices=["datasheet", "datasheet_fast", "instant", "rgb", "m6", "m6_fast", "m3", "m2"],
        default="datasheet",
    )
    p_dev.add_argument("--inversion", choices=list(INVERSION_METHODS.keys()), default="layer_sep")
    p_dev.add_argument("--stock", choices=list(FILM_STOCKS.keys()), default="gold_200")
    p_dev.add_argument("--combo", choices=list(DATASHEET_COMBOS.keys()), default="ektar_ultra")
    p_dev.add_argument("--ev", type=float, default=0.0)
    p_dev.add_argument("--dir-scale", type=float, default=1.0)
    p_dev.add_argument("--max-edge", type=int, default=2000, help="0 = full original resolution")
    p_dev.add_argument("--no-auto-exp", action="store_true")
    p_dev.add_argument("--no-halation", action="store_true")
    p_dev.add_argument("--no-grain", action="store_true")
    p_dev.add_argument("--no-mtf", action="store_true")
    p_dev.add_argument("--no-adjacency", action="store_true")
    p_dev.add_argument("--semantic", action="store_true")
    p_dev.add_argument("-o", "--output", type=Path, required=True)
    p_dev.set_defaults(func=cmd_develop)

    p_cmp = sub.add_parser("compare", help="Generate a 2x2 comparison board (SOOC + RGB + Instant + Datasheet)")
    p_cmp.add_argument("input", type=Path)
    p_cmp.add_argument("--inversion", choices=list(INVERSION_METHODS.keys()), default="layer_sep")
    p_cmp.add_argument("--stock", choices=list(FILM_STOCKS.keys()), default="gold_200")
    p_cmp.add_argument("--combo", choices=list(DATASHEET_COMBOS.keys()), default="ektar_ultra")
    p_cmp.add_argument("--ev", type=float, default=0.0)
    p_cmp.add_argument("--dir-scale", type=float, default=1.0)
    p_cmp.add_argument("--max-edge", type=int, default=1200)
    p_cmp.add_argument("-o", "--output", type=Path, required=True)
    p_cmp.set_defaults(func=cmd_compare)

    p_lut = sub.add_parser("bake-lut", help="Bake an official 81-band Datasheet combo to a .cube 3D LUT")
    p_lut.add_argument("--combo", choices=list(DATASHEET_COMBOS.keys()), default="ektar_ultra")
    p_lut.add_argument("--inversion", choices=list(INVERSION_METHODS.keys()), default="layer_sep")
    p_lut.add_argument("--size", type=int, default=33)
    p_lut.add_argument("--dir-scale", type=float, default=1.0)
    p_lut.add_argument("-o", "--output", type=Path, required=True)
    p_lut.set_defaults(func=cmd_bake_lut)

    args = parser.parse_args()
    args.func(args)


if __name__ == "__main__":
    main()
