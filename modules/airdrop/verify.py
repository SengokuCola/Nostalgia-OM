"""Check the pinned A53 package without needing an extracted stock filesystem."""
import argparse
import binascii
import hashlib
import io
import json
from pathlib import Path
import re
import tarfile

ROOT = Path(__file__).resolve().parent


def check(ok, reason):
    if not ok:
        raise SystemExit(reason)


def source_hash():
    paths = [*ROOT.joinpath('src').rglob('*'), ROOT.parent/'film-engine/a53send.c']
    paths.extend(ROOT/n for n in ('build.sh', 'fonts.py', 'compact.py', 'pack.py', 'run_adui.sh'))
    digest = hashlib.sha256()
    for path in sorted(p for p in paths if p.is_file()):
        digest.update(path.relative_to(ROOT.parent).as_posix().encode() + b'\0')
        digest.update(hashlib.sha256(path.read_bytes().replace(b'\r\n', b'\n')).digest())
    return digest.hexdigest()


def inspect(data):
    check(0 < len(data) <= 258048 and not set(data).intersection(b"%'\n\\\r\0"), 'Bad card encoding or size')
    lines = data.translate(bytes.maketrans(b'jkvw', b"%'\n\\")).splitlines()
    check(lines[0] == b'begin 644 /tmp/ad.gz' and lines[-2:] == [bytes([96]), b'end'], 'Bad uuencode envelope')
    payload = b''.join(binascii.a2b_uu(line) for line in lines[1:-2])
    with tarfile.open(fileobj=io.BytesIO(payload), mode='r:gz') as archive:
        check(archive.getnames() == ['airdrop_ui','a53send','run_adui.sh'], 'Unexpected package contents')
        for member in archive:
            check(member.isfile() and member.mode == 0o755, member.name)
            body = archive.extractfile(member).read()
            if member.name.endswith('.sh'):
                check(body == (ROOT/member.name).read_bytes(), 'Launcher mismatch')
                continue
            check(body[:6] == b'\x7fELF\x01\x01' and body[18:20] == b'\x28\0', 'Expected 32-bit little-endian ARM')
            check(b'PRIVATE KEY' not in body and b'SSL_CTX_use_PrivateKey_ASN1' not in body, 'Unexpected embedded identity')
            check(all(int(v) <= 25 for v in re.findall(rb'GLIBC_2\.(\d+)', body)), 'Incompatible glibc')
    return {'sha256': hashlib.sha256(data).hexdigest(), 'bytes': len(data), 'source_sha256': source_hash()}


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--pin', action='store_true', help='record a locally rebuilt module')
    result = inspect((ROOT/'AIRDROP.DAT').read_bytes())
    manifest = ROOT/'manifest.json'
    if parser.parse_args().pin:
        manifest.write_text(json.dumps(result, indent=2)+'\n', encoding='utf-8')
    check(result == json.loads(manifest.read_text()), 'Rebuild AIRDROP.DAT from the current sources and update manifest.json')
    print('AirDrop OK', result)
