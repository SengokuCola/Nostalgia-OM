#!/usr/bin/env python3
"""Build OM-3 Cortex-A53 ARMv7 NEON benchmark ELF + uuencoded gzip payload (A53BENCH.UU)."""
import binascii, gzip, os, subprocess, sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
RFS = Path("/tmp/om3_rfs")
OBJ = Path("/tmp/a53bench.o")
ELF = HERE / "a53bench.elf"
UU  = HERE / "A53BENCH.UU"

subprocess.run([
    "arm-linux-gnueabihf-gcc", "-O3", "-mcpu=cortex-a53", "-mfpu=neon-fp-armv8",
    "-mfloat-abi=hard", "-fno-stack-protector", "-D_FORTIFY_SOURCE=0",
    "-Wall", "-Wextra", "-c", str(HERE / "a53bench.c"), "-o", str(OBJ)
], check=True)

subprocess.run([
    "arm-linux-gnueabihf-gcc", "-nodefaultlibs",
    "-Wl,--dynamic-linker=/lib/ld-linux-armhf.so.3", "-Wl,--no-as-needed",
    str(OBJ),
    str(RFS / "usr/lib/libisyscomm.so"),
    str(RFS / "lib/libpthread.so.0"),
    str(RFS / "lib/libc.so.6"),
    str(RFS / "lib/ld-linux-armhf.so.3"),
    "-lgcc", "-o", str(ELF)
], check=True)

subprocess.run(["arm-linux-gnueabihf-strip", "--strip-all", str(ELF)], check=True)

# Verify ZERO GLIBC > 2.25 symbols!
ver = subprocess.check_output(["arm-linux-gnueabihf-readelf", "-V", str(ELF)], text=True)
for line in ver.splitlines():
    if "Name: GLIBC_" in line:
        v = line.split("GLIBC_")[1].split()[0]
        parts = tuple(int(x) for x in v.split("."))
        assert parts <= (2, 25), f"Incompatible GLIBC version: {v}"
print("GLIBC version check PASSED (all <= 2.25)")

raw = ELF.read_bytes()
gz = gzip.compress(raw, compresslevel=9, mtime=0)

# Standard POSIX uuencode format (compatible with BusyBox uudecode):
#   begin 644 /tmp/b.gz
#   <45-byte lines encoded via binascii.b2a_uu>
#   `
#   end
lines = ["begin 644 /tmp/b.gz\n"]
for i in range(0, len(gz), 45):
    lines.append(binascii.b2a_uu(gz[i:i+45]).decode("ascii"))
lines.append("`\nend\n")
uu_text = "".join(lines)
UU.write_text(uu_text, encoding="ascii")

# Also emit A53BENCH.DAT: printf/sh-safe transform of uu_text!
# Stock sccore_rcv_shell calls printf(cmd) before system(cmd), so ANY '%' crashes sccore!
# Lowercase j/k/v/w never appear in uuencode (ASCII 32..96) or 'begin 644 /tmp/b.gz' / 'end'.
for ch in "jkvw":
    assert ch not in uu_text, f"Unexpected {ch!r} in uuencode!"
print(f"Found {uu_text.count('%')} '%' chars in raw uuencode -> safely mapped to 'j'")
safe_text = (uu_text
             .replace("%", "j")
             .replace("'", "k")
             .replace("\n", "v")
             .replace("\\", "w"))
assert not any(c in safe_text for c in "%'\n\r\\")
DAT = HERE / "A53BENCH.DAT"
DAT.write_text(safe_text, encoding="ascii")

# Round-trip self-verify using real POSIX `tr jkvw '\045\047\012\134'`!
restored = subprocess.check_output(
    ["tr", "jkvw", r"\045\047\012\134"],
    input=safe_text.encode("ascii")
).decode("ascii")
assert restored == uu_text, "tr jkvw round-trip mismatch!"
dec = bytearray()
for ln in restored.splitlines()[1:-2]:
    dec.extend(binascii.a2b_uu(ln + "\n"))
assert gzip.decompress(bytes(dec)) == raw, "UU round-trip mismatch!"
print(f"Built {ELF.name}: {len(raw)} B -> gzip {len(gz)} B -> {DAT.name}: {len(safe_text)} B (tr jkvw VERIFIED)")
