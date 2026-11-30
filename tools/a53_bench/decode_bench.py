#!/usr/bin/env python3
"""Decode 128-byte OM-3 A53BENCH.BIN telemetry (v4 / v5)."""
import struct, sys

p = sys.argv[1]
d = open(p, "rb").read()
w = struct.unpack("<32I", d[:128])
s = struct.unpack("<32i", d[:128])
names = [
    (0, "magic", lambda i: f"0x{w[i]:08x} ({d[0:4]!r})"),
    (1, "version", lambda i: str(w[i])),
    (2, "init_flags", lambda i: f"0x{w[i]:08x}"),
    (3, "us_mn_100k", lambda i: f"{w[i]} us"),
    (4, "us_a53_boot", lambda i: f"{w[i]} us ({w[i]/1e6:.3f} s)"),
    (5, "pwr_on_ret", lambda i: f"{s[i]} (0x{w[i]:08x})"),
    (6, "post_flags", lambda i: f"0x{w[i]:08x}"),
    (7, "rpc_ret", lambda i: str(s[i])),
    (8, "c1_timeout", lambda i: str(w[i])),
    (9, "us_ipc_10", lambda i: f"{w[i]} us"),
    (10, "ipc_err", lambda i: str(s[i])),
    (11, "us_dma_33mb", lambda i: f"{w[i]} us ({w[i]/1e3:.1f} ms)"),
    (12, "ntest_err", lambda i: str(s[i])),
    (13, "us_custom", lambda i: f"{w[i]} us ({w[i]/1e6:.3f} s)"),
    (14, "custom_err", lambda i: str(s[i])),
    (15, "us_a53_off", lambda i: f"{w[i]} us"),
    (16, "mn_chk", lambda i: f"0x{w[i]:08x}"),
    (17, "c1_core_id", lambda i: f"0x{w[i]:08x}"),
    (18, "uu_len", lambda i: f"{w[i]} B"),
    (19, "rep_len", lambda i: f"{w[i]} B"),
    (20, "c1_done", lambda i: str(w[i])),
    (21, "uu_open_ok", lambda i: str(w[i])),
    (22, "chunks_sent", lambda i: str(w[i])),
    (23, "p47_ret", lambda i: str(s[i])),
    (24, "p47_magic", lambda i: f"0x{w[i]:08x}"),
    (25, "pool3_raw", lambda i: f"0x{w[i]:08x}"),
    (26, "wb_magic", lambda i: f"0x{w[i]:08x} ({d[104:108]!r})"),
    (27, "jpg_len", lambda i: f"{w[i]} B ({w[i]/1024:.1f} KB)"),
    (28, "jpg_chk", lambda i: f"0x{w[i]:08x}"),
    (29, "us_jpg_save", lambda i: f"{w[i]} us ({w[i]/1e3:.1f} ms)"),
    (30, "cvac_magic", lambda i: f"0x{w[i]:08x} ({d[120:124]!r})"),
    (31, "jpg_written", lambda i: f"{w[i]} B"),
]
for i, k, fn in names:
    print(f"  [{i*4:3d}] {k:14s} = {fn(i)}")
