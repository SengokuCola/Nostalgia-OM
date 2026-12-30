#!/usr/bin/env python3
"""OM-3 film regression and optional paired timing, Linux/WSL with NumPy.

python3 tests/a53_film.py
python3 tests/a53_film.py --baseline /tmp/before.elf --samples /tmp/packed --repeat 3
python3 tests/a53_film.py --samples /tmp/packed --matrix reference.json --jobs 4

The second command also benchmarks the *packaged* ELF. For that command
--samples takes packed BAYER12 files named after the four sample ORFs.
Use --pack DIR with rawpy on the machine containing the ORFs to make them.
"""
import argparse
import binascii
from concurrent.futures import ThreadPoolExecutor
import hashlib
import io
import json
from pathlib import Path
import re
import shutil
import statistics
import struct
import subprocess
import sys
import tarfile
import tempfile
import zlib

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
ENGINE = ROOT / "modules/film-engine"
CARD = ROOT / "card/standard"
SAMPLES = [
    ("P2991956", 21719, 17109, "P03"),
    ("P1288264", 23438, 15156, "P09"),
    ("P2991796", 22734, 16641, "P08"),
    ("P2991963", 21719, 18828, "P18"),
]


def sha(data):
    return hashlib.sha256(data).hexdigest()


def pack(mosaic, path):
    # The last 16-byte group has two spare pixels outside the 5208px row.
    cells = mosaic[:3912, :5210].astype(np.uint16).reshape(3912, 521, 5, 2)
    rows = np.zeros((3912, 8576), np.uint8)
    data = rows[:, :521 * 16].reshape(3912, 521, 16)[:, :, :15].reshape(3912, 521, 5, 3)
    data[..., 0] = cells[..., 0] & 255
    data[..., 1] = (cells[..., 0] >> 8) | ((cells[..., 1] & 15) << 4)
    data[..., 2] = cells[..., 1] >> 4
    rows.tofile(path)


def check_package():
    dat = (ENGINE / "A53BENCH.DAT").read_bytes()
    assert len(dat) <= 98304
    for other in ("spectra/public", "spectra/dist"):
        assert dat == (ROOT / other / "A53BENCH.DAT").read_bytes(), other
    lines = dat.translate(bytes.maketrans(b"jkvw", b"%'\n\\")).splitlines()
    assert lines[0] == b"begin 644 /tmp/b.gz" and lines[-1] == b"end"
    blob = b"".join(binascii.a2b_uu(line) for line in lines[1:-2])
    with tarfile.open(fileobj=io.BytesIO(blob), mode="r:gz") as archive:
        for name in ("a53raw64", "a53send"):
            assert archive.extractfile(name).read() == (ENGINE / (name + ".elf")).read_bytes()
    print(f"PASS package {len(dat)} B, three identical copies, SHA256 {sha(dat)}", flush=True)


def launch(elf, raw, out, wb, phf, *extra):
    qemu = shutil.which("qemu-aarch64-static") or shutil.which("qemu-aarch64")
    run = [qemu, "-cpu", "cortex-a53"] if qemu else []
    result = subprocess.check_output([*run, elf, "rawfile", raw, out, *map(str, wb), phf, *extra],
                                     timeout=120, text=True)
    assert "RAWFILE_READ: 33549312B" in result and "[PHF" in result, result
    assert out.stat().st_size == int(re.search(r"JPG=(\d+)B", result)[1]) > 0
    return float(re.search(r"TOTAL_END2END: ([\d.]+)ms", result)[1])


def check_timing_slot(plain, timed, cookie):
    """Walk both TIFF directories. Only UserComment and storage offsets may change."""
    def jpeg_parts(jpg):
        assert jpg[:4] == b"\xff\xd8\xff\xe1" and jpg[6:12] == b"Exif\0\0"
        end = 4 + int.from_bytes(jpg[4:6], "big")
        tiff = jpg[12:end]
        assert tiff[:4] == b"II*\0"

        def word(off):
            return struct.unpack_from("<I", tiff, off)[0]

        def entries(off):
            count, = struct.unpack_from("<H", tiff, off)
            fields = {}
            pos = off + 2
            for _ in range(count):
                tag, typ, n, val = struct.unpack_from("<HHII", tiff, pos)
                assert not fields or tag > max(fields)
                length = n * {2: 1, 3: 2, 4: 4, 5: 8, 7: 1}[typ]
                start = pos + 8 if length <= 4 else val
                assert start + length <= len(tiff)
                fields[tag] = typ, tiff[start:start + length]
                pos += 12
            return fields, word(pos)

        main, next_ifd = entries(word(4))
        exif, last = entries(int.from_bytes(main.pop(0x8769)[1], "little"))
        assert last == 0
        comment = exif.pop(0x9286, None)
        thumb, pixels = {}, b""
        if next_ifd:
            thumb, last = entries(next_ifd)
            start = int.from_bytes(thumb.pop(0x0201)[1], "little")
            size = int.from_bytes(thumb[0x0202][1], "little")
            pixels = tiff[start:start + size]
            assert last == 0 and len(pixels) == size and pixels[:2] == b"\xff\xd8"
        return comment, (main, exif, thumb, pixels, jpg[end:])

    before, data = jpeg_parts(plain)
    after, result = jpeg_parts(timed)
    assert before is None and data == result, "timing altered EXIF, thumbnail or JPEG scan"
    assert after == (7, b"ASCII\0\0\0OM3 Film development (S2-ready) n/a".ljust(64, b"\0"))
    assert timed[512:1024] == (after[1] + b"S2T1" + struct.pack("<I", cookie)).ljust(512, b"\0")


def regression(tmp):
    elf = tmp / "pixels.elf"
    subprocess.run([sys.executable, ENGINE / "build_a53raw64.py", "--test-pixels", elf], check=True)
    y, x = np.ogrid[:3912, :5210]
    # Exercise both edges, clipped primaries, the worker seam, the last
    # incomplete Bayer group and the first/last rows of each MCU strip.
    grid = 230 + ((x // 2) * 3 + (y // 2) * 5) % 2250
    grid[431:497] = 4095
    grid[1800:2450, 1700:3100] = 4095
    grid[140:151, :700] = 4090
    grid[:120, -800:] = 4095
    grid[2480:2600, ::2] = 3999
    grid[3780:, 3900:] = 4095
    grid[3710:, -3:] = 0
    grid[3300:3460, ::2] = 150
    pack(grid, tmp / "grid.bin")
    pack(260 + ((x // 2) * 7 + (y // 2) * 19) % 280, tmp / "dark.bin")
    original = (CARD / "P03.PHF").read_bytes()
    assert sha(original) == "00f85b28c82b5f72f2aa6a7e4f8a71fa02ed60f16968000dc8f2e0f0f4f468b4", "P03 fixture changed"
    # Captured from the pre-optimization source using GCC 11.4, -mcpu=cortex-a53.
    # Hash the planes in MCU-row order, followed by PRV2 and any native stills.
    cases = [
        ("wide", (0, 0), 63, "626951e30c2d5314fd7df6198c3b00085c8028ea1d043a50e1e917a091ca0ad0",
         "08004070d500ea47938bb94ff9141f74f0c970c2fc63be748ce45eb4523f1593"),
        ("dark", (0, 0), original[15], "c5253a353fc408dd2b3233379be225113c86d2e8921f800da584c84a9613d0aa",
         "1c42d1ef08a5a7be52672d1ec4d6bd059bff6932d68e7d47e8624627bce05d1b"),
        ("off", (20000, 22000), 32, "70f30473f5f752b24ab0e3f84483cda107942a79bed80748c6e3d6f0c7090211",
         "643831c52308928bb0e2aeeb8eb95d56735ae1d2f5adf800dd60631e6b887b15"),
        ("mtf", (19999, 15000), 34, "689dbf3a9beec77c8d185a986213860276ce3df7ad2e53afd7cf8218330eb236",
         "50eb709ae220cdf27570513d0db5e932a39b20819f4d48b77872c6d9472260cb"),
        ("adj", (19500, 18000), 40, "e49d8e6fd7ecfc4e14e86c8008a7fa753dfd54de5f5415a664f5245532a8a54a",
         "2a8d279fd9ec81fa97ce6d4933b308075c92b90a7fe68f44ce87dacf306957af"),
        ("noadj", (22000, 15000), 55, "c89c6562e4a016761f2db7ec44220de9041fcde2b00e5425dcd0be22c702bcf9",
         "80cd76a2225238a0f2d3b617e70a12ac737ff75fae41535498ffd80ea0d7a0f6"),
        ("legacy", (19300, 17000), 63, "e3fec77b3c9e117a8319df1bed13fd19528d8bf940ec7bf2708a7f26cd4befea",
         "82e786e89d0c67ae6d5df5f77f95cdb893356e835cb20860e71d24d27e54acd9"),
    ]
    for name, wb, flags, pixel_hash, jpeg_hash in cases:
        phf = bytearray(original)
        phf[15] = flags
        if name == "legacy":
            phf = phf[:10240]
            phf[4] = 1
        if name == "wide":
            struct.pack_into("<f", phf, 52, 28.0)
        struct.pack_into("<I", phf, 8, zlib.crc32(phf[12:]))
        (tmp / "film.PHF").write_bytes(phf)
        raw = tmp / ("dark.bin" if name == "dark" else "grid.bin")
        jpg, planes = tmp / "out.jpg", tmp / "frame.yuv"
        launch(elf, raw, jpg, wb, tmp / "film.PHF", planes, *(["panels"] if name == "wide" else []))
        assert sha(planes.read_bytes()) == pixel_hash, f"{name} pre-JPEG or preview mismatch"
        assert sha(jpg.read_bytes()) == jpeg_hash, f"{name} JPEG mismatch"
        if name == "wide":
            timed = tmp / "with-time.jpg"
            launch(elf, raw, timed, wb, tmp / "film.PHF", planes, "panels", "s2time", "0")
            check_timing_slot(jpg.read_bytes(), timed.read_bytes(), 0)
            assert sha(planes.read_bytes()) == pixel_hash, "timing changed date back or preview"
            print("PASS S2 timing EXIF slot, date back, preview and zero cookie", flush=True)
        print(f"PASS {name} pre-JPEG pixels, preview and JPEG", flush=True)
    return elf


def matrix(tmp, elf, samples, manifest, jobs):
    """Check every sample/stock pair, including the binary inside the DAT."""
    ref = json.loads(manifest.read_text(encoding="utf-8"))
    films = {p.stem: p for p in sorted(CARD.glob("P*.PHF"))}
    assert ref["film"] == {k: sha(v.read_bytes()) for k, v in films.items()}, "PHF fixtures changed"
    raw = {name: samples / (name + ".bin") for name, *_ in SAMPLES}
    assert ref["raw"] == {k: sha(v.read_bytes()) for k, v in raw.items()}, "RAW fixtures changed"
    hashes = {case["case"]: case for case in ref["results"]}
    pairs = [(name, (r, b), film) for film in films for name, r, b, _ in SAMPLES]
    assert len(hashes) == len(pairs) > 0

    def check(pair):
        name, wb, film = pair
        key = name + "-" + film
        with tempfile.TemporaryDirectory(dir=tmp) as folder:
            jpg, planes = Path(folder) / "test.jpg", Path(folder) / "frame.yuv"
            launch(elf, raw[name], jpg, wb, films[film], planes)
            assert sha(planes.read_bytes()) == hashes[key]["yuv"], key + " pixel mismatch"
            assert sha(jpg.read_bytes()) == hashes[key]["jpeg"], key + " test JPEG mismatch"
            packed = Path(folder) / "packed.jpg"
            launch(ENGINE / "a53raw64.elf", raw[name], packed, wb, films[film])
            assert packed.read_bytes() == jpg.read_bytes(), key + " packaged JPEG mismatch"
            timed = Path(folder) / "timed.jpg"
            launch(ENGINE / "a53raw64.elf", raw[name], timed, wb, films[film], "s2time", "123456789")
            check_timing_slot(packed.read_bytes(), timed.read_bytes(), 123456789)
        return key

    with ThreadPoolExecutor(max_workers=jobs) as pool:
        for i, key in enumerate(pool.map(check, pairs), 1):
            print(f"PASS {i}/{len(pairs)} {key} pixels, preview, packaged JPEG, S2 EXIF and thumbnail", flush=True)


def benchmark(tmp, baseline, samples, repeat):
    engines = [baseline.resolve(), ENGINE / "a53raw64.elf"]
    totals = [0, 0]
    for raw, r, b, roll in SAMPLES:
        times = [[], []]
        outputs = [tmp / "before.jpg", tmp / "after.jpg"]
        for n in range(repeat):
            for i in (n % 2, 1 - n % 2):
                elapsed = launch(engines[i], samples / (raw + ".bin"), outputs[i], (r, b), CARD / (roll + ".PHF"))
                times[i].append(elapsed)
            assert outputs[0].read_bytes() == outputs[1].read_bytes(), f"{raw} {roll} JPEG mismatch"
        old, new = map(statistics.median, times)
        totals[0] += old
        totals[1] += new
        print(f"PASS {raw} {roll} {old:.1f} -> {new:.1f} ms ({old/new:.3f}x) {times}", flush=True)
    print(f"Ratio of summed medians {totals[0]/totals[1]:.3f}x. rawfile excludes native panel publication.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pack", type=Path)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--samples", type=Path)
    parser.add_argument("--matrix", type=Path, help="pre-optimization SHA256 manifest for all RAW and PHF pairs")
    parser.add_argument("--jobs", type=int, default=1, help="parallel correctness checks only")
    parser.add_argument("--repeat", type=int, default=3)
    args = parser.parse_args()
    if args.pack:
        import rawpy
        args.pack.mkdir(parents=True, exist_ok=True)
        for name, *_ in SAMPLES:
            with rawpy.imread(str(ROOT / "spectra/public/samples/raw" / (name + ".ORF"))) as raw:
                pack(raw.raw_image, args.pack / (name + ".bin"))
        sys.exit(0)
    if bool(args.baseline or args.matrix) != bool(args.samples) or min(args.repeat, args.jobs) < 1:
        parser.error("use --samples with --baseline or --matrix, and positive --repeat / --jobs")
    check_package()
    with tempfile.TemporaryDirectory() as work:
        engine = regression(Path(work))
        if args.matrix:
            matrix(Path(work), engine, args.samples, args.matrix, args.jobs)
        if args.baseline:
            benchmark(Path(work), args.baseline, args.samples, args.repeat)
