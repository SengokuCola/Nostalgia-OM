#!/usr/bin/env python3
"""Exercise S2 on om-emu, the A53 JPEG in QEMU and the MN worker on an emulated SD card.

    python3 tests/a53_timing.py BUILD --raw PATH_TO_PACKED_BAYER12 --out NEW_DIR

The simulator does not run the A53 on a captured sensor frame. At the handoff,
call the real latch and acknowledgement routines with a synthetic control page
and put QEMU's JPEG on a virtual card. Replay the same press with the correct
cookie after testing the mismatched one. No timing from this test is a benchmark.
"""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess

from PIL import Image

import a53_film as film
import emu_test as emu


def word(n):
    return struct.pack("<I", n).hex()


def exercise(build, raw, out, simulator):
    out.mkdir(parents=True)
    sy = emu.elf_symbols(build / "p.elf")
    job, armed, edge = (sy[k] + 0x40000000 for k in ("a53_job_ready", "a53_armed", "a53_edge"))
    ctrl, diag = "B+0x1000", sy["A53_DIAG_UC"]
    ticket, state = sy["A53_S2_START"], sy["A53_S2_STATE"]
    pending = sy["A53_S2_PENDING"]
    card = out / "card.omsd"
    emu.make_card(simulator, build, build / "LOOKS.BIN", card)
    for name in ("DCIM", "DCIM/299OMSYS"):
        emu.card_tool(simulator, "mkdir", card, name)
    for p in (film.CARD / "PHYS.BIN", film.ENGINE / "A53BENCH.DAT"):
        emu.card_tool(simulator, "put", card, p, "OM3MOD/" + p.name)

    def case(label, fn, frame=0, regs=None, mem=(), read=()):
        # A native CALL at scratch B, using each routine's actual register mask.
        flags = {0: 0, 16: 0xc0, 24: 0xf0}[frame]
        code = [["B", "dd"], ["B+1", f"={sy[fn]}-B"], ["B+5", bytes([flags, frame]).hex()]]
        return dict(name=label, pc="B", stop=["B+7"], regs=regs or {}, max=2000,
                    mem=code + list(mem), read=[[addr, size] for addr, size in read])

    def render(path, *opts):
        film.launch(film.ENGINE / "a53raw64.elf", raw, path, (21719, 17109), film.CARD / "P03.PHF", *opts)
        return path.read_bytes()

    plain = render(out / "plain.jpg")
    jpeg_path = "DCIM/299OMSYS/P2999001.JPG"
    cookie = 0
    for attempt in ("wrong-shot", "matching-shot"):
        d = out / attempt
        d.mkdir()
        photo = render(d / "input.jpg", "s2time", str(cookie))
        film.check_timing_slot(plain, photo, cookie)
        shutil.copyfile(card, d / "in.omsd")
        emu.card_tool(simulator, "put", d / "in.omsd", d / "input.jpg", jpeg_path)
        length = len(photo)
        ptr = {"a0": ctrl, "a3": diag}
        spec = [
            case("S2", "sdk_darkroom_busy", read=[(pending, 4), (sy["A53_S2_TICK"], 4),
                                                  (edge, 4), (sy["ph_cur_slot"], 4)]),
            case("latch", "a53_latch_press", mem=[(armed, word(0))],
                 read=[(pending, 4), (state, 4), (ticket, 4)]),
            case("request", "a53_request_time", regs=ptr, read=[(ctrl + "+160", 8)]),
            case("duplicate", "a53_press_event", regs={"d0": 0x02000101}, mem=[(edge, word(77))],
                 read=[(pending, 4), (ticket, 4)]),
            case("legacy", "a53_time_saved", regs=ptr, read=[(state, 4)],
                 mem=[(diag + 108, word(length)), (diag + 124, word(length))]),
            case("short", "a53_time_saved", regs=ptr, read=[(state, 4)],
                 mem=[(ctrl + "+160", b"S2OK".hex()), (diag + 124, word(length - 1))]),
            case("saved", "a53_time_saved", regs=ptr, mem=[(diag + 124, word(length))], read=[(state, 4)]),
            case("absent", "a53_time_elapsed", 24, {"d3": 0}),
            case("wrap", "a53_time_elapsed", 24, {"d2": 2, "d0": 0x7ffffff0, "d3": 1}),
        ]
        for us in (0, 1, 999999, 1000000, 6123004, 0x7fffffff):
            spec.append(case(str(us), "a53_format_time", 16, {"d0": us, "a1": "B+512"},
                             [("B+512", "cc" * 33)], [("B+512", 33)]))
        # As after a deferred display release, no pool remains and the GUI is clear.
        spec.append(case("draining", "sdk_darkroom_busy", mem=[(job, word(2))],
                         read=[(sy["A53_DEFERRED"], 4), (sy["A53_PROG"], 4)]))
        (d / "spec.json").write_text(json.dumps(spec))
        tokens = (f"s1 pokep:{sy['LIDX']}=04040404 key-down:s1 elapse:180 expect:mem:{pending:x}=00000000 "
                  f"key-down:s2 elapse:140 ncall key-up:s2 key-up:s1 wait expect:mem:{job:x}=00000000 "
                  f"expect:mem:{armed:x}=01000000 expect:mem:{state:x}=00000000 "
                  f"key-down:s1 elapse:150 key-down:s2 elapse:150 expect:mem:{pending:x}=01000000 "
                  "key-up:s2 key-up:s1 wait")
        watch = ["a53_rearm", "a53_time_elapsed", "a53_update_time", "a53_format_time"]
        env = {**os.environ, **emu.writer_env(build), "OM_EMU_MODEL": emu.MODEL,
               "NCALL": str(d / "spec.json"), "NOUT": str(d / "calls.json"),
               "TRACE": ",".join(f"{sy[k]:x}" for k in watch)}
        cmd = ["node", emu.DRIVER, simulator, build / "main.bin", d / "in.omsd", d / "boot.json",
               d / "card.omsd", tokens]
        with (d / "boot.log").open("w") as log:
            subprocess.run(cmd, cwd=d, env=env, stdout=log, stderr=log, timeout=300, check=True)
        results = json.loads((d / "calls.json").read_text())
        calls = {r["name"]: r for r in results["out"]}
        for r in calls.values():
            assert int(r["regs"]["pc"], 16) == int(results["B"], 16) + 7, r
        key, start_hex, captured, slot = calls["S2"]["mem"]
        start = int.from_bytes(bytes.fromhex(start_hex), "little")
        assert key == word(1) and captured == start_hex and slot == word(3)
        assert calls["latch"]["mem"] == [word(0), word(1), start_hex]
        assert calls["request"]["mem"] == [b"S2T1".hex() + start_hex]
        assert calls["duplicate"]["mem"] == [word(0), start_hex]
        for k, expected in (("legacy", 1), ("short", 1), ("saved", 2)):
            assert calls[k]["mem"] == [word(expected)], k
        for k, expected in (("absent", 0xffffffff), ("wrap", 18), ("draining", 2)):
            assert int(calls[k]["regs"]["d0"], 16) == expected, k
        assert calls["draining"]["mem"] == [word(0), word(0)]
        for k in calls:
            if k.isdigit():
                sec, fraction = divmod(int(k), 1000000)
                value = f"{sec}.{fraction:06d} s".encode()
                assert calls[k]["mem"] == [value.ljust(32, b"\0").hex() + "cc"], k

        trace = [json.loads(s) for s in (d / "trace.jsonl").read_text().splitlines()]
        ready, = [i for i, r in enumerate(trace) if int(r["pc"], 16) == sy["a53_rearm"]]
        end, = [r["d0"] for r in trace[ready:] if int(r["pc"], 16) == sy["a53_time_elapsed"]]
        us = (start - end) & 0x7fffffff
        assert (start == cookie) == (attempt == "matching-shot"), "replay clock changed"
        emu.card_tool(simulator, "get", d / "card.omsd", jpeg_path, d / "readback.jpg")
        emu.card_tool(simulator, "get", d / "card.omsd", "OM3MOD/A53BENCH.TXT", d / "report.txt")
        report = (d / "report.txt").read_text()
        assert re.search(rf"^S2_TO_READY_US={us}$", report, re.M)
        assert f"S2_EXIF_OK={int(start == cookie)}\n" in report
        final = (d / "readback.jpg").read_bytes()
        if start != cookie:
            assert final == photo, "mismatched photo must never be touched"
        else:
            value = f"{us // 1000000}.{us % 1000000:06d} s".encode()
            assert final == photo[:552] + value.ljust(32, b"\0") + photo[584:]
            with Image.open(d / "readback.jpg") as im, Image.open(out / "plain.jpg") as original:
                tags = im.getexif()
                assert tags[270].rstrip("\0") == "FILM gold_ultra"
                assert tags.get_ifd(0x8769)[0x9286].rstrip(b"\0") == photo[512:552] + value
                assert im.convert("RGB").tobytes() == original.convert("RGB").tobytes()
        print(f"PASS {attempt}, S2/rearm, next press, simulated card, {us} simulated us", flush=True)
        cookie = start


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("--raw", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--emu", type=Path, default=os.environ.get("OM3_EMU"))
    args = parser.parse_args()
    if not args.emu:
        parser.error("set OM3_EMU or pass --emu")
    exercise(args.build.resolve(), args.raw.resolve(), args.out.resolve(), args.emu.resolve())
