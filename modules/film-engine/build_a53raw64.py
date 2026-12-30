#!/usr/bin/env python3
"""Build OM-3 Round 4 payload: native 64-bit aarch64 Plan B RAW engine (a53raw64)
+ tiny 32-bit armhf ISC Port 47 reporter (a53send) -> tar.gz -> jkvw-safe A53BENCH.DAT."""
import argparse, binascii, gzip, io, subprocess, tarfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
RFS = Path("/tmp/om3_rfs")
RAW64 = HERE / "a53raw64.elf"
SEND32 = HERE / "a53send.elf"
DAT = HERE / "A53BENCH.DAT"

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--test-pixels", type=Path, metavar="ELF",
                    help="build only an instrumented host test binary, never a card payload")
args = parser.parse_args()
if args.test_pixels and args.test_pixels.resolve() in (RAW64, SEND32, DAT):
    parser.error("choose a temporary path outside the packaged engine files")

# 1. Compile native 64-bit aarch64 -nostdlib -static Multi-Roll Alg C + Q23 RAW engine!
# (-Os for cold setup/formatting + HOT_O3 on all compute kernels!)
subprocess.run([
    "aarch64-linux-gnu-gcc", "-Os", "-mcpu=cortex-a53",
    "-nostdlib", "-static", "-fno-stack-protector",
    "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
    "-fno-tree-loop-distribute-patterns", "-ffunction-sections", "-fdata-sections",
    "-Wl,--gc-sections", "-Wl,--build-id=none", "-Wl,-e,_start",
    "-Wall", "-Wextra",
    "-DOPT_PASS1_2C", "-DOPT_S1_SLIDE", "-DOPT_S23_LEAN", "-DOPT_JPG_NEON", "-DOPT_ALG_C",
    *(["-DA53_TEST_PIXELS"] if args.test_pixels else []),
    str(HERE / "a53raw64.c"), "-o", str(args.test_pixels or RAW64)
], check=True)
if args.test_pixels:
    raise SystemExit(0)
subprocess.run(["aarch64-linux-gnu-strip", "--strip-all", str(RAW64)], check=True)

# Verify pure static ELF64 aarch64 with ZERO dynamic interpreter or undefined symbols!
hdr = subprocess.check_output(["aarch64-linux-gnu-readelf", "-hl", str(RAW64)], text=True)
assert "ELF64" in hdr and "AArch64" in hdr, "Not an ELF64 AArch64 binary!"
assert "INTERP" not in hdr and "DYNAMIC" not in hdr, "a53raw64 must be 100% static (-nostdlib)!"
print(f"a53raw64.elf: {RAW64.stat().st_size} B (pure static ELF64 AArch64 VERIFIED)")

# 2. Compile tiny 32-bit armhf ISC Port 47 reporter (or reuse verified prebuilt a53send.elf if /tmp/om3_rfs absent)
if (RFS / "usr/lib/libisyscomm.so").exists():
    OBJ32 = Path("/tmp/a53send.o")
    subprocess.run([
        "arm-linux-gnueabihf-gcc", "-Os", "-mcpu=cortex-a53", "-mfloat-abi=hard",
        "-fno-stack-protector", "-U_FORTIFY_SOURCE", "-D_FORTIFY_SOURCE=0", "-Wall", "-Wextra",
        "-c", str(HERE / "a53send.c"), "-o", str(OBJ32)
    ], check=True)
    subprocess.run([
        "arm-linux-gnueabihf-gcc", "-nodefaultlibs",
        "-Wl,--dynamic-linker=/lib/ld-linux-armhf.so.3", "-Wl,--no-as-needed",
        "-Wl,--build-id=none",
        str(OBJ32),
        str(RFS / "usr/lib/libisyscomm.so"),
        str(RFS / "lib/libc.so.6"),
        str(RFS / "lib/ld-linux-armhf.so.3"),
        "-lgcc", "-o", str(SEND32)
    ], check=True)
    subprocess.run(["arm-linux-gnueabihf-strip", "--strip-all", str(SEND32)], check=True)
else:
    assert SEND32.exists(), f"Missing {SEND32} and {RFS}"
    print(f"a53send.elf:  {SEND32.stat().st_size} B (reusing verified prebuilt armhf binary)")

ver = subprocess.check_output(["arm-linux-gnueabihf-readelf", "-V", str(SEND32)], text=True)
for line in ver.splitlines():
    if "Name: GLIBC_" in line:
        v = line.split("GLIBC_")[1].split()[0]
        parts = tuple(int(x) for x in v.split("."))
        assert parts <= (2, 25), f"Incompatible GLIBC version in a53send: {v}"
print(f"a53send.elf:  {SEND32.stat().st_size} B (32-bit armhf GLIBC<=2.25 VERIFIED)")

# 3. Pack both executables into a deterministic minimal tar.gz!
tar_buf = io.BytesIO()
with tarfile.open(fileobj=tar_buf, mode="w", format=tarfile.USTAR_FORMAT) as tf:
    for arcname, path in [("a53raw64", RAW64), ("a53send", SEND32)]:
        data = path.read_bytes()
        ti = tarfile.TarInfo(name=arcname)
        ti.size = len(data)
        ti.mode = 0o755
        ti.uid = ti.gid = 0
        ti.mtime = 0
        tf.addfile(ti, io.BytesIO(data))
tar_bytes = tar_buf.getvalue()
gz = gzip.compress(tar_bytes, compresslevel=9, mtime=0)

# 4. Standard POSIX uuencode -> jkvw-safe transform (ZERO %, ', \, \n)!
lines = ["begin 644 /tmp/b.gz\n"]
for i in range(0, len(gz), 45):
    lines.append(binascii.b2a_uu(gz[i:i+45]).decode("ascii"))
lines.append("`\nend\n")
uu_text = "".join(lines)

for ch in "jkvw":
    assert ch not in uu_text, f"Unexpected {ch!r} in uuencode!"
safe_text = (uu_text
             .replace("%", "j")
             .replace("'", "k")
             .replace("\n", "v")
             .replace("\\", "w"))
assert not any(c in safe_text for c in "%'\n\r\\")
if len(safe_text) > 96 * 1024:
    raise SystemExit(f"Engine is {len(safe_text)} B, exceeds firmware A53_UU_MAX (96 KiB)")

# 5. Self-verify POSIX tr + uudecode + gzip + tar extraction!
restored = subprocess.check_output(
    ["tr", "jkvw", r"\045\047\012\134"], input=safe_text.encode("ascii")
).decode("ascii")
assert restored == uu_text
dec = bytearray()
for ln in restored.splitlines()[1:-2]:
    dec.extend(binascii.a2b_uu(ln + "\n"))
assert gzip.decompress(bytes(dec)) == tar_bytes
DAT.write_bytes(safe_text.encode("ascii"))

print(f"tar={len(tar_bytes)} B -> gzip={len(gz)} B -> {DAT.name}={len(safe_text)} B (tr jkvw VERIFIED)")
