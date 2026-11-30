"""Compare one scene-linear ORF development with a neutral JPEG made from it.

Run from the repo with the RAW developer's dependencies plus SciPy for --sensor-region.
The optional region is a JPEG centre in original unrotated coordinates, as reported
by research/rgbcurves/paired_highlights.py. The camera JPEG may be supplied separately
with --camera-jpeg, or have the same stem as the ORF in the same directory.
Example: python research/film-grading/raw_film_comparison.py P2992075.ORF comparison
         --film "CineStill 800T" --sensor-region 1800 624
"""
import argparse
import functools
import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageCms, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/raw_film"))
sys.path.insert(0, str(ROOT / "research/rgbcurves"))
SRGB = ImageCms.ImageCmsProfile(ImageCms.createProfile("sRGB")).tobytes()


@functools.cache
def cjk_fonts():
    for faces in (("msyh.ttc", "msyhbd.ttc"), ("NotoSansCJK-Regular.ttc", "NotoSansCJK-Bold.ttc")):
        try:
            for face in faces:
                ImageFont.truetype(face, 12)
            return faces
        except OSError:
            continue
    return None


def tr(en, zh):
    return zh if cjk_fonts() else en


@functools.cache
def font(size, bold=False):
    if cjk_fonts():
        return ImageFont.truetype(cjk_fonts()[int(bold)], size)
    for name in (("Arial Bold.ttf", "arialbd.ttf", "DejaVuSans-Bold.ttf") if bold
                 else ("Arial.ttf", "arial.ttf", "DejaVuSans.ttf")):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            continue
    return ImageFont.load_default(size=size)


def neutral_codes(linear):
    x = np.clip(linear, 0, 1)
    srgb = np.where(x <= .0031308, 12.92 * x, 1.055 * x ** (1 / 2.4) - .055)
    return np.rint(255 * srgb).astype(np.uint8)


def label(draw, xy, text, size, bold=False, colour="#27323a"):
    draw.text(xy, text, font=font(size, bold), fill=colour)


def compare(args):
    from develop import film_kelvin, load_display, load_film, load_raw, render

    film = load_film(args.film)
    kelvin = args.wb_kelvin if args.wb_kelvin is not None else film_kelvin(film)
    linear, metadata = load_raw(args.orf, max_size=args.max_size, wb_kelvin=kelvin)
    jpeg = args.out / "neutral-input.jpg"
    Image.fromarray(neutral_codes(linear)).save(jpeg, quality=95, subsampling=0, icc_profile=SRGB)
    display, _ = load_display(jpeg)
    if display.shape != linear.shape:
        raise ValueError("Neutral JPEG dimensions changed")

    # Both branches use the same decoder output, WB, output profile and exposure.
    # Only the JPEG branch has a hard white point and an 8-bit JPEG round trip.
    def finish(data, name):
        result = np.asarray(render(data, film, exposure_ev=args.exposure, shoulder=args.shoulder))
        Image.fromarray(result).save(args.out / name, icc_profile=SRGB)
        return result

    raw_film = finish(linear, "raw-film.png")
    jpeg_film = finish(display, "jpeg-film.png")
    height, width = linear.shape[:2]
    box = tuple(round(v * n) for v, n in zip(args.detail, (width, height, width, height)))
    x0, y0, x1, y1 = box
    if not (0 <= x0 < x1 <= width and 0 <= y0 < y1 <= height):
        raise ValueError("Invalid normalised detail box")
    sheet = Image.new("RGB", (1460, 1050), "#f5f4f0")
    draw = ImageDraw.Draw(sheet)
    label(draw, (30, 20), f"{args.film}  /  " + tr("RAW and JPEG development", "同一次曝光，两种显影结果"), 39, True)
    wb_text = f"{kelvin} K" if kelvin else tr("As-shot WB", "拍摄白平衡")
    label(draw, (32, 77), f"{args.orf.stem}   |   {wb_text}   |   " + tr("Film colour and tone", "胶卷色彩与阶调") +
          f"   |   {args.exposure:+g} EV   |   " + tr("Shoulder", "高光压缩参数") + f" {args.shoulder:g}", 20)
    for left, pixels, title in [(30, jpeg_film, tr("Neutral 8-bit JPEG to film", "中性 8 位 JPEG → 胶卷")),
                                (744, raw_film, tr("Scene-linear ORF to film", "场景线性 ORF → 胶卷"))]:
        label(draw, (left, 128), title, 25, True)
        pic = Image.fromarray(pixels)
        thumb = pic.copy()
        thumb.thumbnail((686, 480), Image.Resampling.LANCZOS)
        sheet.paste(thumb, (left, 170))
        coords = [(left + round(x0 * thumb.width / width), 170 + round(y0 * thumb.height / height)),
                  (left + round(x1 * thumb.width / width), 170 + round(y1 * thumb.height / height))]
        draw.rectangle(coords, outline="#ffaf39", width=3)
        crop = pic.crop(box)
        scale = min(686 / crop.width, 267 / crop.height)
        size = tuple(max(1, round(length * scale)) for length in crop.size)
        crop = crop.resize(size, Image.Resampling.BILINEAR if scale > 1 else Image.Resampling.LANCZOS)
        label(draw, (left, 668), tr("Marked area", "橙框局部"), 20)
        sheet.paste(crop, (left, 705))
    label(draw, (30, 997), tr("JPEG: same ORF, sRGB transfer, clipped at 1.0, Q95, 4:4:4. Both paths receive the recipe once.",
          "左图的中性 JPEG 来自同一 ORF，显示白点为 1.0，使用标准 sRGB、质量 95、4:4:4 编码。两边均只应用一次胶卷配方。"), 19)
    sheet.save(args.out / "comparison.jpg", quality=95, subsampling=0, icc_profile=SRGB)

    def metrics(orig, after_raw, after_jpeg):
        delta = np.abs(after_raw.astype(np.int16) - after_jpeg.astype(np.int16))
        return {
            "above_display_white_any_channel_percent": round(100 * float((orig > 1).any(axis=-1).mean()), 3),
            "above_display_white_all_channels_percent": round(100 * float((orig > 1).all(axis=-1).mean()), 3),
            "mean_abs_output_difference_8bit_per_channel": round(float(delta.mean()), 3),
        }

    region = np.s_[y0:y1, x0:x1]
    light = linear @ np.array([.2126, .7152, .0722], dtype=np.float32)
    low, high = np.percentile(light, [5, 95])
    dark, bright = light <= low, light >= high
    return {
        "orf": args.orf.name, "look": args.film, "linear_dimensions": [width, height],
        "decoder": metadata,
        "white_balance_kelvin": kelvin or "as-shot", "exposure_ev": args.exposure,
        "shoulder": args.shoulder, "early_srgb_jpeg_quality": 95, "early_srgb_subsampling": "4:4:4",
        "early_srgb_white_point": 1.0, "detail_box_xyxy": box,
        "whole_image": metrics(linear, raw_film, jpeg_film),
        "darkest_5_percent_linear_luma": metrics(linear[dark], raw_film[dark], jpeg_film[dark]),
        "brightest_5_percent_linear_luma": metrics(linear[bright], raw_film[bright], jpeg_film[bright]),
        "detail": metrics(linear[region], raw_film[region], jpeg_film[region]),
    }


def sensor_example(args):
    import rawpy
    from paired_highlights import inspect

    cx, cy = args.sensor_region
    jpeg = args.camera_jpeg
    rows = inspect(args.orf, jpeg)
    for row, tiles in rows:
        if (row["jpeg_x"], row["jpeg_y"]) == (cx, cy):
            break
    else:
        raise ValueError("No registered flat-white region at that centre. See paired_highlights.py.")
    side = row["side"]
    x = cx - (side // 4 // 2) * 4
    y = cy - (side // 4 // 2) * 4
    with Image.open(jpeg) as camera:
        scene = camera.convert("RGB")
        description = str(camera.getexif().get(270, "")).strip("\x00 ")
    crop = scene.crop((x, y, x + side, y + side))
    if crop.getextrema() != ((255, 255),) * 3:
        raise ValueError("The JPEG patch is not fully white")
    with rawpy.imread(str(args.orf)) as src:
        white = int(src.white_level)
    sheet = Image.new("RGB", (1460, 674), "#f5f4f0")
    draw = ImageDraw.Draw(sheet)
    label(draw, (30, 18), tr("Highlight detail in the camera JPEG and the ORF", "机内 JPEG 的纯白区域，ORF 里还剩什么？"), 38, True)
    label(draw, (32, 76), f"{args.orf.stem}   |   {description}   |   " +
          tr("Registered region", "配准区域") + f" {side} × {side}   |   " +
          tr("Local rank correlation", "邻域秩相关系数") + f" {row['rank_corr']:.3f}", 21)
    cell, gap, top = 254, 30, 188
    context_size = max(200, side * 6)
    half = context_size // 2
    context = scene.crop((cx-half, cy-half, cx-half+context_size, cy-half+context_size)).resize((cell, cell), Image.Resampling.LANCZOS)
    d = ImageDraw.Draw(context)
    scale = cell / context_size
    d.rectangle(tuple(round(v * scale) for v in (x-cx+half, y-cy+half, x+side-cx+half, y+side-cy+half)), outline="#ff9933", width=2)
    images = [(tr("Camera context", "取样位置"), context), (tr("Camera JPEG", "机内 JPEG"), crop)]
    report = {}
    for channel in "RGB":
        block = tiles[channel]
        # A single shared linear scale for all three planes; no per-plane stretch.
        grey = Image.fromarray(np.rint(255 * np.clip(block / white, 0, 1)).astype(np.uint8)).convert("RGB")
        images.append((f"ORF  /  {channel}", grey))
        report[channel] = [round(float(row[channel+"_dn_p10"])), round(float(row[channel+"_dn_p90"]))]
    for index, (title, im) in enumerate(images):
        left = 30 + index * (cell + gap)
        label(draw, (left, 141), title, 23, True)
        sheet.paste(im.resize((cell, cell), Image.Resampling.NEAREST), (left, top))
        draw.rectangle((left, top, left+cell, top+cell), outline="#a2a7a9", width=1)
        caption = [tr("Box marks sample", "橙框为取样范围"), "R / G / B = 255", *[f"P10–P90   {a}–{b} DN" for a,b in report.values()]][index]
        label(draw, (left, top+cell+14), caption, 18)
    label(draw, (30, 521), tr(f"Raw planes are 4 × 4 block means on a shared linear scale of 0–{white}.",
          f"右侧每个方格是 4 × 4 像素内同色感光点的均值。三个通道都按 0–{white} 的同一线性灰度显示。"), 19)
    label(draw, (30, 560), tr("P10–P90 are the 10th and 90th percentiles of individual photosite readings before white balance and demosaicing.",
          "P10–P90 指原始感光点读数的第 10 和第 90 百分位；测量发生在白平衡和去马赛克之前。"), 19)
    label(draw, (30, 614), tr("The original camera JPEG is shown without reapplying the film recipe.",
          "机内 JPEG 保留拍摄时的胶卷效果，图中直接展示原始像素。"), 18, colour="#586268")
    sheet.save(args.out / "sensor-detail.png", icc_profile=SRGB)
    return {"jpeg_file": jpeg.name, "jpeg_film_tag": description, "jpeg_box_xywh": [x,y,side,side],
            "matched_raw_offset": [row["raw_offset_x"],row["raw_offset_y"]],
            "jpeg_rgb_extrema": crop.getextrema(), "raw_white": white,
            "matching_rank_correlation": row["rank_corr"], "raw_photosites_p10_p90": report}


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("orf", type=Path)
    ap.add_argument("out", type=Path)
    ap.add_argument("--film", required=True)
    ap.add_argument("--wb-kelvin", type=int, default=None)
    ap.add_argument("--exposure", type=float, default=0.)
    ap.add_argument("--shoulder", type=float, default=.65)
    ap.add_argument("--max-size", type=int, default=1800)
    ap.add_argument("--detail", type=float, nargs=4, default=(.18, .06, .48, .22),
                    metavar=("LEFT", "TOP", "RIGHT", "BOTTOM"), help="crop as fractions of image dimensions")
    ap.add_argument("--sensor-region", type=int, nargs=2, metavar=("X", "Y"))
    ap.add_argument("--camera-jpeg", type=Path, help="original JPEG photographed with the ORF, for --sensor-region")
    args = ap.parse_args()
    if args.camera_jpeg and not args.sensor_region:
        ap.error("--camera-jpeg requires --sensor-region")
    if args.sensor_region:
        from paired_highlights import paired_jpeg
        args.camera_jpeg = args.camera_jpeg or paired_jpeg(args.orf)
        outputs = ("neutral-input.jpg", "raw-film.png", "jpeg-film.png", "comparison.jpg",
                   "sensor-detail.png", "measurements.json")
        if args.camera_jpeg.resolve() in {(args.out / name).resolve() for name in outputs}:
            ap.error("choose an output directory separate from the supplied JPEG")
    args.out.mkdir(parents=True, exist_ok=True)
    report = compare(args)
    if args.sensor_region:
        report["original_camera_pair"] = sensor_example(args)
    (args.out / "measurements.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
