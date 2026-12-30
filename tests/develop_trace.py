"""Exercise --develop-trace with and without DEBUG.TXT on two independent virtual cards."""
import argparse
import os
from pathlib import Path
import shutil
import struct

import emu_test as emu


def run(build, out, emulator):
    sym = emu.elf_symbols(build / 'p.elf')
    out.mkdir(parents=True, exist_ok=False)
    card = out / 'marked.omsd'
    emu.make_card(emulator, build, build / 'LOOKS.BIN', card)
    plain = out / 'plain.omsd'
    shutil.copyfile(card, plain)
    emu.card_tool(emulator, 'rm', plain, 'OM3MOD/DEBUG.TXT')
    _, _, _, tone_calls = emu.engine_job(sym)
    tables = ['B+0x1000+1252', 3 * emu.TABLE_BYTES]
    counts = [[hex(sym[name] + 0x40000000), 4] for name in ('dt_matrices', 'dt_tones', 'dt_exifs')]
    matrix = [240, 12, 4, -5, 259, 2, 4, 20, 232]
    spec = [
        {'name': 'matrix', 'pc': hex(sym['mx_go']), 'stop': [hex(sym['MX_BACK'])],
         'max': 50000, 'regs': {'d3': '4', 'a2': 'B+0x80'},
         'mem': [['SP+84', f'={sym["MX_RET"]:#x}'], ['SP+96', '=B+0x400'],
                 ['B+0x40a', '0400'], ['B+0x40e', '0010'], ['B+0x80', struct.pack('<9h', *matrix).hex()]],
         'read': [['SP+48', 18]]},
        {'name': 'exif', 'pc': 'B', 'stop': ['B+7'], 'max': 100000, 'regs': {'a0': 'B+0x400'},
         'mem': [['B', 'dd'], ['B+1', f'={sym["ex_fill"]:#x}-B'], ['B+5', 'f014'],
                 ['B+0x400', '00' * 5000]], 'read': [['B+0x400', 5000]]},
    ]
    neutral = (bytes([12, 0, 12, 0]), 0, [[0] * 6] * 3)
    # No film selected. Both native keys reach the observation point. Only
    # the first eight still jobs can publish, regardless of later requests.
    spec.extend(tone_calls('live', neutral, [['B+0x40e', '3001']]))
    for i in range(10):
        writes = []
        if i == 1:
            writes = [['B+0x40a', '0400']]
        elif i == 2:
            writes = [['B+0x1000+3828', '=B+0x1000+3832'],
                      ['B+0x1000+3832', struct.pack('<256H', *range(256)).hex()]]
        elif i == 3:
            writes = [['B+0x1000+3828', '=B+0x1000+1024']]
        pair = tone_calls(f'still{i}', neutral, writes)
        pair[1]['read'] = [tables]
        spec.extend(pair)
    spec.append({'name': 'counts', 'pc': 'B', 'stop': ['B'], 'max': 1, 'read': counts})
    results = {}
    for name, medium in [('marked', card), ('plain', plain)]:
        folder = out / name
        folder.mkdir()
        result = emu.run_ncall(emulator, build, folder, medium, 's1 ncall s1 wait wait s1 wait wait', spec)
        if isinstance(result, str):
            raise RuntimeError(result)
        results[name] = result
    on, off = results['marked'], results['plain']
    assert [int.from_bytes(bytes.fromhex(v), 'little') for v in on['counts']['mem']] == [1, 8, 1]
    assert off['counts']['mem'] == ['00000000'] * 3
    for case in spec[:-1]:
        name = case['name']
        assert on[name]['mem'] == off[name]['mem'], f'{name} output changed when logging'
    rows = emu.read_log(emulator, out / 'marked/card.omsd', out / 'sample-CADLOG.TXT')
    assert rows, 'no CADLOG written'
    def records(stage):
        return [[int(v, 16) for v in line.split()[2:]] for line in rows if line.startswith(f'DEV {stage} ')]

    matrices, tones, exifs = (records(stage) for stage in 'MTE')
    assert len(matrices) == len(exifs) == 1 and len(tones) == 8
    assert matrices[0][2:] == [4] + [value & 0xffff for value in matrix]
    assert exifs[0][0] == 1 and len(exifs[0]) == 3
    for index, row in enumerate(tones):
        assert len(row) == 28 and row[0] == 1
        assert row[2] == (4 if index == 1 else 11)
        values = emu.u16s(on[f'still{index}']['mem'][0])
        if row[3] & 1:
            assert row[4:22] == [values[ch * 320 + k] for ch in range(3) for k in (0, 16, 64, 128, 241, 255)]
        assert row[3] & 1 or index == 1
    assert tones[2][3] & 6 == 6 and tones[2][22:] == [0, 16, 64, 128, 241, 255]
    assert tones[3][3] & 6 == 2 and tones[3][22:] == [0] * 6
    assert not emu.read_log(emulator, out / 'plain/card.omsd', out / 'plain-CADLOG.TXT')
    print('PASS: identical image tables, matrix output and EXIF blocks with marker on/off; '
          'live exclusion, first-eight limit, RGB and Y values, external Y skip and CADLOG fields')


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('build', type=Path)
    ap.add_argument('--out', required=True, type=Path)
    args = ap.parse_args()
    run(args.build.resolve(), args.out.resolve(), os.environ['OM3_EMU'])
