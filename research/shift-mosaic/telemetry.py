"""Read OM-3 1.1 single-shot or tripod High Res position feedback.

Example: python telemetry.py P1288130.ORF P2991346.ORI
Prints JSON. An unsupported or malformed input gets an explanation and exit 1.
The signed controller readings have no established conversion to pixels here.
"""

import argparse
import json
import mmap
import struct
from pathlib import Path


class Unavailable(ValueError):
    """No verified position data can be reported for this file."""


def checked_span(data, offset, length):
    if offset < 0 or length < 0 or offset + length > len(data):
        raise Unavailable("truncated TIFF field or invalid offset")
    return data[offset:offset + length]


def field(data, directory, tag, kind):
    count, = struct.unpack("<H", checked_span(data, directory, 2))
    table = checked_span(data, directory + 2, 12 * count)
    for number, data_type, size, value in struct.iter_unpack("<HHII", table):
        if number == tag:
            if data_type != kind:
                raise Unavailable(f"unexpected TIFF type for tag 0x{tag:04x}")
            return size, value
    raise Unavailable(f"missing TIFF tag 0x{tag:04x}")


def directory_pointer(data, directory, tag, kind):
    size, value = field(data, directory, tag, kind)
    if size != 1:
        raise Unavailable(f"unexpected TIFF pointer count for tag 0x{tag:04x}")
    return value


def ascii_field(data, directory, tag):
    size, value = field(data, directory, tag, 2)
    raw = struct.pack("<I", value)[:size] if size <= 4 else checked_span(data, value, size)
    return raw.partition(b"\0")[0].rstrip().decode("ascii", errors="replace")


def read_positions(data):
    if checked_span(data, 0, 4) != b"IIRO":
        raise Unavailable("expected an Olympus little-endian ORF/ORI")
    root, = struct.unpack("<I", checked_span(data, 4, 4))
    make = ascii_field(data, root, 0x010F)
    model = ascii_field(data, root, 0x0110)
    firmware = ascii_field(data, root, 0x0131)
    if (make, model, firmware) != ("OM Digital Solutions", "OM-3", "Version 1.1"):
        raise Unavailable(f"unverified camera or firmware: {make} {model} {firmware}")
    exif = directory_pointer(data, root, 0x8769, 4)
    size, offset = field(data, exif, 0x927C, 7)
    maker = checked_span(data, offset, size)
    if maker[:16] != b"OM SYSTEM\0\0\0II\x04\0":
        raise Unavailable("unrecognized OM SYSTEM MakerNote header")
    focus = directory_pointer(maker, 16, 0x2050, 13)
    size, offset = field(maker, focus, 0x1600, 7)
    if size != 1024:
        raise Unavailable(f"unverified IS telemetry length: {size}")
    block = checked_span(maker, offset, size)
    if block[0] == 11:
        # The tripod packer 0x6016858e selects a 16-byte record by the
        # 0-based continue_count. At record+4 it writes GET-list elements
        # 3..5 (0x6023e36e), the same START_Y/X1/X2 registers as v13.
        # The blob has no per-slot completion flags verified here.
        slots = []
        for slot in range(8):
            y, x1, x2 = struct.unpack_from("<3h", block, 16 + slot * 16)
            slots.append({"slot": slot, "start_counts": {"y": y, "x1": x1, "x2": x2}})
        return {"model": model, "firmware": firmware, "is_telemetry_version": 11,
                "tripod_slots": slots}
    if block[0] != 13:
        raise Unavailable(f"unverified IS telemetry version: {block[0]} (supported: 11, 13)")

    # Stock 1.1: the IS-Exif field walker at 0x6017691b advances by byte
    # width; 0x601768b2 reads signed little-endian words. START_Y through
    # CURRENT_POS_X2 occupy 0x45..0x50 of this specific layout.
    start_y, start_x1, start_x2, y, x1, x2 = struct.unpack_from("<6h", block, 0x45)
    return {
        "model": model,
        "firmware": firmware,
        "is_telemetry_version": block[0],
        "start_counts": {"y": start_y, "x1": start_x1, "x2": start_x2},
        "current_counts": {"y": y, "x1": x1, "x2": x2},
    }


def inspect_file(path):
    with path.open("rb") as source:
        if not source.read(1):
            raise Unavailable("empty file")
        with mmap.mmap(source.fileno(), 0, access=mmap.ACCESS_READ) as mapped:
            return read_positions(mapped)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("files", nargs="+", type=Path)
    rows = []
    for path in parser.parse_args().files:
        try:
            rows.append({"file": str(path), "status": "ok", **inspect_file(path)})
        except (OSError, Unavailable) as exc:
            rows.append({"file": str(path), "status": "unavailable", "reason": str(exc)})
    print(json.dumps(rows, ensure_ascii=False, indent=2))
    return int(any(row["status"] != "ok" for row in rows))


if __name__ == "__main__":
    raise SystemExit(main())
