"""Stage and verify an OM-3 stabilization diagnostic kit, then deploy to the configured card if present."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import tempfile
import zipfile


ROOT = Path(__file__).resolve().parents[2]
STOCK_SHA256 = '8c133084414533159f587bf46bfb4152714c4074312a47c8d8503e33d605696d'
PACKAGE_SIZE = 240_517_120
FIRMWARE = 'SD-card/DCOLYMP/E1479999.BIN'
MARKER = 'SD-card/OM3MOD/DEBUG.TXT'
A4_MARKER = 'SD-card/OM3MOD/A4TEST.TXT'
A5_MARKER = 'SD-card/OM3MOD/A5TEST.TXT'
A6_MARKER = 'SD-card/OM3MOD/A6TEST.TXT'
A7_MARKER = 'SD-card/OM3MOD/A7TEST.TXT'
A8_MARKER = 'SD-card/OM3MOD/A8TEST.TXT'
S1_MARKER = 'SD-card/OM3MOD/S1TEST.TXT'
S2_MARKER = 'SD-card/OM3MOD/S2TEST.TXT'
GUIDE = '上机说明.md'
RESTORE = 'restore/E1479999.BIN'
ARCHIVE = 'OM3-IS-T1.zip'
HOST_FILES = ('tools/test/read_is_timing.py', 'research/shift-mosaic/telemetry.py')
A2_FILES = ('research/is-step/export_optical.py', 'research/is-step/register_raw.py',
            'research/is-step/read_range.py', 'research/shift-mosaic/stitch.py',
            'tools/raw_film/requirements.txt')
A3_FILES = ('research/is-step/A3_CONTROLLER.md',
            'research/is-step/measure_endpoints.py', 'research/is-step/register_raw.py',
            'research/is-step/export_optical.py', 'research/shift-mosaic/stitch.py',
            'tools/raw_film/requirements.txt')
A4_FILES = ('research/is-step/analyze_mosaic_test.py', 'research/is-step/a4_composite.py',
            'research/is-step/read_a4_journal.py', 'research/is-step/export_optical.py',
            'tools/raw_film/requirements.txt')
A5_FILES = ('research/is-step/analyze_travel_test.py', 'research/is-step/a4_composite.py',
            'research/is-step/read_a4_journal.py', 'research/is-step/export_optical.py',
            'research/is-step/register_raw.py', 'research/shift-mosaic/stitch.py',
            'tools/raw_film/requirements.txt')
A6_FILES = ('research/is-step/read_travel_diagnostics.py', 'research/is-step/read_a4_journal.py')
RANGE_MARKER = 'optional-range/X-RANGE.TXT'
RIGHT_MARKER = 'optional-right/A5RIGHT.TXT'
A6_RIGHT_MARKER = 'optional-right/A6RIGHT.TXT'
A7_RIGHT_MARKER = 'optional-right/A7RIGHT.TXT'
A8_RIGHT_MARKER = 'optional-right/A8RIGHT.TXT'
S1_RIGHT_MARKER = 'optional-right/S1RIGHT.TXT'
S2_RIGHT_MARKER = 'optional-right/S2RIGHT.TXT'
GUIDES = {'IS-T1': 'debug-log/IS_TIMING.md', 'IS-C1': 'research/is-step/IS_C1_TEST.md',
          'IS-A1': 'research/is-step/IS_A1_TEST.md', 'IS-A2': 'research/is-step/IS_A2_TEST.md',
          'IS-A3': 'research/is-step/IS_A3_TEST.md', 'IS-A4': 'research/is-step/IS_A4_TEST.md',
          'IS-A5': 'research/is-step/IS_A5_TEST.md', 'IS-A6': 'research/is-step/IS_A6_TEST.md',
          'IS-A7': 'research/is-step/IS_A7_TEST.md', 'IS-A8': 'research/is-step/IS_A8_TEST.md',
          'IS-S1': 'research/is-step/IS_S1_TEST.md', 'IS-S2': 'research/is-step/IS_S2_TEST.md'}


def stream_digest(stream):
    digest = hashlib.sha256()
    for chunk in iter(lambda: stream.read(1024 * 1024), b''):
        digest.update(chunk)
    return digest.hexdigest()


def file_digest(path):
    with path.open('rb') as stream:
        return stream_digest(stream)


def checksum_lines(files):
    return ''.join(f'{digest}  {name}\n' for name, digest in files.items())


def stage(build, stock, destination, label='IS-T1'):
    if label not in GUIDES:
        raise ValueError(f'Unknown diagnostic version: {label}')
    report = json.loads((build / 'build.json').read_text(encoding='utf8'))
    if report.get('is_timing') != 1:
        raise ValueError('This build did not enable the IS timing diagnostic')
    if report.get('is_command_trace', 0) != int(label != 'IS-T1'):
        raise ValueError('Stock command trace flag differs from the requested diagnostic')
    if report.get('is_active_step', 0) != int(label.startswith(('IS-A', 'IS-S'))):
        raise ValueError('Active tripod test flag differs from the requested diagnostic')
    if (report.get('is_retain_stage', 0) != int(label in ('IS-A2', 'IS-A3', 'IS-A4', 'IS-A5', 'IS-A6', 'IS-A7', 'IS-A8', 'IS-S1', 'IS-S2')) or
        report.get('is_endpoints', 0) != int(label == 'IS-A3') or
        report.get('is_mosaic_test', 0) != int(label == 'IS-A4') or
        report.get('is_travel_test', 0) != int(label in ('IS-A5', 'IS-A6', 'IS-A7', 'IS-A8', 'IS-S1', 'IS-S2')) or
        report.get('is_travel_diagnostics', 0) != int(label in ('IS-A6', 'IS-A7', 'IS-A8', 'IS-S1', 'IS-S2')) or
        report.get('is_travel_ack_trace', 0) != int(label in ('IS-A7', 'IS-A8', 'IS-S1', 'IS-S2')) or
        report.get('is_staged_travel_test', 0) != int(label in ('IS-A8', 'IS-S1', 'IS-S2')) or
        report.get('is_single_shot_test', 0) != int(label in ('IS-S1', 'IS-S2')) or
        report.get('is_center_shift_test', 0) != int(label == 'IS-S2') or
        any(report.get(key, 0) != int(label == 'IS-A2') for key in ('is_range_option', 'is_single_orf_copy')) or
        report.get('is_active_range', 0)):
        raise ValueError('The image and the requested optical/range test kit differ')
    # Check the same UTF-16 words that the build places on the Firmware Version screen.
    version = (build / 'fvver.inc').read_text(encoding='ascii').split('.short', 1)[1]
    displayed = bytes(int(n.strip()) for n in version.split(',')).split(b'\0', 1)[0]
    if displayed != label.encode('ascii'):
        raise ValueError(f'Unexpected camera version label: {displayed!r}')
    update = build / 'E1479999.BIN'
    if update.stat().st_size != PACKAGE_SIZE or file_digest(update) != report['package_sha256']:
        raise ValueError('Firmware size or SHA-256 differs from the developer build')
    if stock.stat().st_size != PACKAGE_SIZE or file_digest(stock) != STOCK_SHA256:
        raise ValueError('Restore image does not match original OM-3 1.1')
    if destination.exists():
        raise FileExistsError(f'Kit already exists: {destination}')
    archive_name = f'OM3-{label}.zip'
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='.is-timing-', dir=destination.parent) as temp:
        kit = Path(temp) / 'kit'
        for folder in ('SD-card/DCOLYMP', 'SD-card/OM3MOD', 'restore'):
            (kit / folder).mkdir(parents=True)
        shutil.copyfile(update, kit / FIRMWARE)
        arm_file = {'IS-A4': A4_MARKER, 'IS-A5': A5_MARKER, 'IS-A6': A6_MARKER,
                    'IS-A7': A7_MARKER, 'IS-A8': A8_MARKER, 'IS-S1': S1_MARKER,
                    'IS-S2': S2_MARKER}.get(label, MARKER)
        if label == 'IS-S2':
            (kit / arm_file).write_text('IS-S2: factory SET0 center-register shift in normal single-shot (S-IS Off).\n', encoding='ascii')
        elif label == 'IS-S1':
            (kit / arm_file).write_text('IS-S1: standalone normal single-shot (S-IS Off) X/Y range sweep.\n', encoding='ascii')
        elif label == 'IS-A8':
            (kit / arm_file).write_text('IS-A8: compare staged and direct horizontal moves.\n', encoding='ascii')
        elif label == 'IS-A7':
            (kit / arm_file).write_text('IS-A7: enable native post-ack drive error sampling.\n', encoding='ascii')
        elif label == 'IS-A6':
            (kit / arm_file).write_text('IS-A6: enable the bounded drive diagnostic and first-slot START/CURRENT logger.\n',
                                       encoding='ascii')
        elif label == 'IS-A5':
            (kit / arm_file).write_text('IS-A5: enable the bounded horizontal travel test.\n', encoding='ascii')
        elif label == 'IS-A4':
            (kit / arm_file).write_text('IS-A4: enable six native high-resolution captures with small horizontal offsets.\n',
                                       encoding='ascii')
        else:
            shutil.copyfile(ROOT / 'debug-log' / 'DEBUG.TXT', kit / arm_file)
        shutil.copyfile(ROOT / GUIDES[label], kit / GUIDE)
        host_files = tuple(n for n in (HOST_FILES + {'IS-A2': A2_FILES, 'IS-A3': A3_FILES, 'IS-A4': A4_FILES,
                                   'IS-A5': A5_FILES, 'IS-A6': A6_FILES, 'IS-A7': A6_FILES,
                                   'IS-A8': A6_FILES, 'IS-S1': A6_FILES, 'IS-S2': A6_FILES}.get(label, ())) if (ROOT / n).exists())
        for name in host_files:
            if not (ROOT / name).exists():
                continue
            target = kit / name
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(ROOT / name, target)
        s2_dat = ROOT / 'tools' / 'a53_shift' / 'S2SHIFT.DAT'
        if label == 'IS-S2' and s2_dat.exists():
            (kit / 'OM3MOD').mkdir(parents=True, exist_ok=True)
            shutil.copyfile(s2_dat, kit / 'OM3MOD' / 'S2SHIFT.DAT')
        if label == 'IS-A2':
            marker = kit / RANGE_MARKER
            marker.parent.mkdir()
            marker.write_text('IS-A2 positive X sweep. Copy to OM3MOD only for the range test.\n', encoding='ascii')
        right = {'IS-A5': RIGHT_MARKER, 'IS-A6': A6_RIGHT_MARKER, 'IS-A7': A7_RIGHT_MARKER,
                 'IS-A8': A8_RIGHT_MARKER, 'IS-S1': S1_RIGHT_MARKER, 'IS-S2': S2_RIGHT_MARKER}.get(label)
        if right:
            marker = kit / right
            marker.parent.mkdir()
            marker.write_text(f'{label} right-side priority. Copy to OM3MOD for the second boot.\n', encoding='ascii')
        try:
            os.link(stock, kit / RESTORE)
        except OSError:
            # The developer's verified stock may be on another volume.
            shutil.copyfile(stock, kit / RESTORE)
        names = (FIRMWARE, arm_file, GUIDE, *host_files)
        if label == 'IS-A2':
            names += (RANGE_MARKER,)
        if right:
            names += (right,)
        files = {name: file_digest(kit / name) for name in names}
        if files[FIRMWARE] != report['package_sha256'] or file_digest(kit / RESTORE) != STOCK_SHA256:
            raise ValueError('Staged image verification failed')
        (kit / 'CARD-SHA256.txt').write_text(checksum_lines(files), encoding='utf8')
        members = {**files, 'CARD-SHA256.txt': file_digest(kit / 'CARD-SHA256.txt')}
        with zipfile.ZipFile(kit / archive_name, 'w', zipfile.ZIP_DEFLATED, compresslevel=3) as archive:
            for name in members:
                archive.write(kit / name, name)
        with zipfile.ZipFile(kit / archive_name) as archive:
            if archive.namelist() != list(members):
                raise ValueError('Unexpected archive layout')
            for name, digest in members.items():
                with archive.open(name) as stream:
                    if stream_digest(stream) != digest:
                        raise ValueError(f'Archive member checksum mismatch: {name}')
        archive_digest = file_digest(kit / archive_name)
        (kit / 'SHA256SUMS.txt').write_text(checksum_lines({
            archive_name: archive_digest, **members, RESTORE: STOCK_SHA256,
        }), encoding='utf8')
        kit.rename(destination)
    return archive_digest


def write_configured_card(destination):
    config = ROOT / 'out-local/is-step/card-target.json'
    if not config.is_file():
        return
    paths = [ROOT / 'tools/test/write_is_card.ps1', destination.resolve(), config]
    if os.name == 'nt':
        powershell = Path(os.environ['SystemRoot']) / 'System32/WindowsPowerShell/v1.0/powershell.exe'
    elif platform.system() == 'Linux' and 'microsoft' in platform.release().lower():
        powershell = shutil.which('powershell.exe')
        wslpath = shutil.which('wslpath')
        if not powershell or not wslpath:
            print('Verified local kit. Card deployment skipped because Windows PowerShell or wslpath is unavailable in WSL.')
            return
        paths = [subprocess.check_output([wslpath, '-w', path], encoding='utf-8').rstrip('\r\n')
                 for path in paths]
    else:
        print('Verified local kit. The configured card writer runs on Windows or WSL.')
        return
    script, kit, config = paths
    subprocess.run([powershell, '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', script,
                    '-Kit', kit, '-Config', config], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('build', type=Path)
    parser.add_argument('stock', type=Path, help='Existing original OM-3 1.1 image')
    parser.add_argument('out', type=Path, help='New local kit directory')
    parser.add_argument('--label', choices=GUIDES, default='IS-T1')
    parser.add_argument('--package-only', action='store_true',
                        help='Verify and stage the kit only. Use for internal candidates.')
    args = parser.parse_args()
    print(stage(args.build, args.stock, args.out, args.label), (args.out / f'OM3-{args.label}.zip').resolve(), flush=True)
    if not args.package_only:
        write_configured_card(args.out)


if __name__ == '__main__':
    main()
