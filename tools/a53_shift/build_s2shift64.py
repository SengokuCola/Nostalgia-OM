#!/usr/bin/env python3
"""Build OM-3 V21 Pro Cortex-A53 payload: pure static 64-bit aarch64 s2shift64.elf
+ prebuilt 32-bit armhf Port 47 reporter (a53send.elf) -> tar.gz -> jkvw-safe S2SHIFT.DAT."""
import binascii, gzip, io, subprocess, tarfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ELF64 = HERE / "s2shift64.elf"
SEND32 = HERE.parent / "a53_bench" / "a53send.elf"
DAT = HERE / "S2SHIFT.DAT"

assert SEND32.exists(), f"Missing prebuilt {SEND32}"

# 1. Compile pure static ELF64 AArch64 V21 Pro engine!
subprocess.run([
    "aarch64-linux-gnu-gcc", "-O3", "-mcpu=cortex-a53",
    "-nostdlib", "-static", "-fno-stack-protector",
    "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
    "-fno-tree-loop-distribute-patterns", "-ffunction-sections", "-fdata-sections",
    "-Wl,--gc-sections", "-Wl,--build-id=none", "-Wl,-e,_start",
    "-Wall", "-Wextra",
    str(HERE / "s2shift64.c"), "-o", str(ELF64)
], check=True)
subprocess.run(["aarch64-linux-gnu-strip", "--strip-all", str(ELF64)], check=True)

hdr = subprocess.check_output(["aarch64-linux-gnu-readelf", "-hl", str(ELF64)], text=True)
assert "ELF64" in hdr and "AArch64" in hdr, "Not ELF64 AArch64!"
assert "INTERP" not in hdr and "DYNAMIC" not in hdr, "Must be 100% static (-nostdlib)!"
print(f"s2shift64.elf: {ELF64.stat().st_size} B (pure static ELF64 AArch64 VERIFIED)")

# 2. Pack s2shift64 + a53send into deterministic USTAR tar.gz
tar_buf = io.BytesIO()
with tarfile.open(fileobj=tar_buf, mode="w", format=tarfile.USTAR_FORMAT) as tf:
    for arcname, path in [("s2shift64", ELF64), ("a53send", SEND32)]:
        data = path.read_bytes()
        ti = tarfile.TarInfo(name=arcname)
        ti.size = len(data)
        ti.mode = 0o755
        ti.uid = ti.gid = 0
        ti.mtime = 0
        tf.addfile(ti, io.BytesIO(data))
tar_bytes = tar_buf.getvalue()
gz = gzip.compress(tar_bytes, compresslevel=9, mtime=0)

# 3. POSIX uuencode -> jkvw-safe transform (ZERO %, ', \, \n)
lines = ["begin 644 /tmp/s2.gz\n"]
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
DAT.write_text(safe_text, encoding="ascii")

# 4. Self-verify round-trip decode!
restored = subprocess.check_output(
    ["tr", "jkvw", r"\045\047\012\134"], input=safe_text.encode("ascii")
).decode("ascii")
assert restored == uu_text
dec = bytearray()
for ln in restored.splitlines()[1:-2]:
    dec.extend(binascii.a2b_uu(ln + "\n"))
assert gzip.decompress(bytes(dec)) == tar_bytes
assert len(safe_text) <= 65536, f"S2SHIFT.DAT too large: {len(safe_text)} B"
print(f"tar={len(tar_bytes)} B -> gzip={len(gz)} B -> {DAT.name}={len(safe_text)} B (tr jkvw VERIFIED)")
