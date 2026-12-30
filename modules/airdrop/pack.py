import binascii, gzip, sys
from pathlib import Path
raw = gzip.compress(Path(sys.argv[1]).read_bytes(), compresslevel=9, mtime=0)
out = ["begin 644 /tmp/ad.gz"]
for i in range(0, len(raw), 45):
    out.append(binascii.b2a_uu(raw[i:i+45]).decode("ascii").rstrip("\n"))
out.append(chr(96))
out.append("end")
uu = "\n".join(out) + "\n"
trans = str.maketrans({"%": "j", chr(39): "k", "\n": "v", "\\": "w"})
enc = uu.translate(trans)
assert len(enc) <= 258048, f"AIRDROP.DAT exceeds 258048 cap: {len(enc)}"
Path(sys.argv[2]).write_bytes(enc.encode("ascii"))
