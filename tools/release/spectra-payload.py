"""Prepare the data-only OM-3 archive consumed by both portable builds."""
import hashlib
import json
from pathlib import Path
import re
import sys
import zipfile

app = Path(__file__).resolve().parents[2] / "spectra"
version = "v" + json.loads((app / "package.json").read_bytes())["version"]
ep = json.loads((app / "src/data/ep1-patch.json").read_bytes())
if ep["model"] != "E068" or ep["version"] != version:
    raise SystemExit("E-P1 patch version mismatch")
target = app / "src-tauri/target/om3.zip"
target.parent.mkdir(parents=True, exist_ok=True)
prefix = f"releases/{version}/"
system = {"GUIDES.BIN", "LABELS.BIN", "TONES.BIN", "A53BENCH.DAT", "S2SHIFT.DAT", "AIRDROP.DAT"}
with zipfile.ZipFile(sys.argv[1]) as source:
    root = f"Nostalgia-OM3-{version}/"
    def read(name):
        return source.read(root + prefix + name)
    patch = json.loads(read("patch.json"))
    if patch["version"] != version or set(patch["system_sha256"]) != system:
        raise SystemExit("OM-3 patch version or system file mismatch")
    for name, digest in patch["system_sha256"].items():
        if hashlib.sha256(read(name)).hexdigest() != digest:
            raise SystemExit(f"Invalid {name}")
    slots = {Path(n).name for n in source.namelist()
             if n.startswith(root + prefix) and re.fullmatch(r"P[0-9]{2}\.PHF", Path(n).name)}
    if len(slots) != 18:
        raise SystemExit("Expected 18 physical film pairs")
    files = system | slots | {n[:3] + ".Y33" for n in slots}
    files.update(["patch.json", "CURVES.BIN", "LOOKS.BIN", "PHYS.BIN"])
    with zipfile.ZipFile(target.with_suffix(".tmp"), "w", zipfile.ZIP_DEFLATED) as out:
        for name in sorted(files):
            out.writestr(prefix + name, read(name))
        out.writestr("FONT-LICENSE.txt", source.read(root + "FONT-LICENSE.txt"))
    target.with_suffix(".tmp").replace(target)
print(version, target)
