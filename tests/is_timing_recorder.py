"""Exercise the diagnostic card marker, signed positions, capacity and on-card report."""
import argparse
import os
import struct
from pathlib import Path

import emu_test as emu


def run(build, out, emulator):
    symbols = emu.elf_symbols(build / 'p.elf')
    capacity = symbols['IT_CAP']
    command_trace = 'ic_header' in symbols
    mosaic = 'OM3_IS_MOSAIC_TEST' in symbols
    travel = 'OM3_IS_TRAVEL_TEST' in symbols
    diagnostic = 'OM3_IS_TRAVEL_DIAGNOSTICS' in symbols
    ack_trace = 'OM3_IS_TRAVEL_ACK_TRACE' in symbols
    staged = 'OM3_IS_TRAVEL_STAGED' in symbols
    exclusive = mosaic or travel
    endpoints = 'OM3_IS_ENDPOINTS' in symbols or exclusive
    assert capacity == (224 if travel else 144 if 'ir_prepare' in symbols else 72 if command_trace else 48), capacity
    out.mkdir(parents=True, exist_ok=False)
    marked = out / 'marker-only.omsd'
    plain = out / 'unmarked.omsd'
    range_card = out / 'range.omsd'
    range_only = out / 'range-without-debug.omsd'
    dual = 'ir_range_mode' in symbols
    cards = (marked, plain, range_card, range_only) if dual else (marked, plain)
    legacy_debug = out / 'legacy-debug-only.omsd'
    if exclusive:
        cards += (legacy_debug,)
    right_only = out / 'right-unarmed.omsd'
    right_marked = out / 'right-marked.omsd'
    if travel:
        cards += (right_only, right_marked)
    for card in cards:
        emu.card_tool(emulator, 'new', card)
        emu.card_tool(emulator, 'mkdir', card, 'OM3MOD')
    marker = ('A8TEST.TXT' if staged else 'A7TEST.TXT' if ack_trace else 'A6TEST.TXT' if diagnostic else
              'A5TEST.TXT' if travel else 'A4TEST.TXT' if mosaic else 'DEBUG.TXT')
    emu.card_tool(emulator, 'put', marked, emu.DEBUG_TXT, 'OM3MOD/' + marker)
    if exclusive:
        emu.card_tool(emulator, 'put', legacy_debug, emu.DEBUG_TXT, 'OM3MOD/DEBUG.TXT')
    if travel:
        for card in (right_only, right_marked):
            right = ('OM3MOD/A8RIGHT.TXT' if staged else 'OM3MOD/A7RIGHT.TXT' if ack_trace else
                     'OM3MOD/A6RIGHT.TXT' if diagnostic else 'OM3MOD/A5RIGHT.TXT')
            emu.card_tool(emulator, 'put', card, emu.DEBUG_TXT, right)
        emu.card_tool(emulator, 'put', right_marked, emu.DEBUG_TXT, 'OM3MOD/' + marker)
    if dual:
        emu.card_tool(emulator, 'put', range_card, emu.DEBUG_TXT, 'OM3MOD/DEBUG.TXT')
        for card in (range_card, range_only):
            emu.card_tool(emulator, 'put', card, emu.DEBUG_TXT, 'OM3MOD/X-RANGE.TXT')
    # Include sign boundaries and a cross-byte value, then check both the
    # aligned register response and the unaligned copy in a v13 blob.
    positions = [-32768, -1, 0, 256, 8191, 32767]
    payload = struct.pack('<6h', *positions).hex()
    expected = {kind: [v & 0xffffffff for v in positions] for kind in (9, 7)}
    if endpoints:
        expected = {3: [], 4: []}
    addresses = {9: 'B+0x200', 7: 'B+0x300'}
    memory = [['B', 'dd'], ['B+1', f'={symbols["it_tap"]:#x}-B'], ['B+5', 'f018'],
              [addresses[9], payload], [addresses[7], '0d'], ['B+0x345', payload]]
    if 'ir_closed_slots' in symbols:
        src, dst = rb'C:\DCIM\299OMSYS\P2991234.ORI', rb'C:\OM3MOD\P2991234.ORF'
        record = struct.pack('<II32s24s', 3, 0x1234567, src, dst)
        memory.append([hex(symbols['ir_closed_slots'] + 0x40000000), record.hex()])
    if command_trace:
        # Source line, callback address, signed request axes, unsigned transport
        # status and the -1 result sentinel must survive as complete u32 words.
        expected[11] = [0x800b, 0x6016d40e, 0xffffff4f, 0x1234, 0xffff8000, 0x0001abcd]
        expected[12] = [0x800b, 0x6016d40e, 0x8001, 0xffffffff, 0, 0]
        addresses.update({11: 'B+0x380', 12: 'B+0x3a0'})
        if 'ia_feedback' in symbols:
            expected[13] = [0 if travel else 2, 0xfffffff1, 0xffff8000, 0x7fff, 0, 0]
            addresses[13] = 'B+0x3c0'
        if not endpoints and 'ia_bayer_set' in symbols and 'ia_feedback' in symbols:
            expected[14] = [1, 3, 0x8217, 0, 0, 0]
            addresses[14] = 'B+0x3e0'
        for kind in (k for k in expected if k >= 11):
            memory.append([addresses[kind], struct.pack('<6I', *expected[kind]).hex()])
    if diagnostic:
        for kind in (15, 16):
            expected[kind] = [v & 0xffffffff for v in positions]
            addresses[kind] = addresses[9]
    if ack_trace:
        for kind, payload in ((17, [6, 0xfffffa88, 14, 0, 0, 0]),
                              (18, [6, 0, 0xfffffa88, 0, 0xffffffbf, 36])):
            expected[kind] = payload
            addresses[kind] = f'B+{0x400+32*(kind-17):#x}'
            memory.append([addresses[kind], struct.pack('<6I', *payload).hex()])
    if staged:
        expected[19] = [2, 0, (-600) & 0xffffffff, 1, 120000, 0]
        addresses[19] = 'B+0x440'
        memory.append([addresses[19], struct.pack('<6I', *expected[19]).hex()])
    flag = hex(symbols['it_full'] + 0x40000000)
    count = hex(symbols['it_count'] + 0x40000000)
    watch = [[count, 4], [flag, 4]]
    if travel:
        watch.append([hex(symbols['a5_right_first'] + 0x40000000), 4])
    specs = []
    kinds = list(expected) + [13 if endpoints or 'ir_closed_slots' in symbols else 10] * (capacity + 1)
    for index, kind in enumerate(kinds):
        specs.append({'name': str(index), 'pc': 'B', 'stop': ['B+7'], 'max': 8000,
                      'regs': {'d0': str(kind), 'd1': str(index + 101), 'a0': addresses.get(kind, '0')},
                      'mem': memory if index == 0 else [], 'read': watch})

    def word(hex_bytes):
        return int.from_bytes(bytes.fromhex(hex_bytes), 'little')

    for card in cards:
        folder = out / card.stem
        folder.mkdir()
        results = emu.run_ncall(emulator, build, folder, card, 's1 ncall s1 wait wait s1 wait wait', specs)
        if isinstance(results, str):
            raise RuntimeError(results)
        for result in results.values():
            assert result['steps'] < 8000, result
        counts = [[word(v) for v in results[str(i)]['mem'][:2]] for i in range(len(kinds))]
        if travel:
            assert word(results['0']['mem'][2]) == int(card == right_marked)
        lines = emu.read_log(emulator, folder / 'card.omsd', folder / 'CADLOG.TXT')
        if card == legacy_debug:
            assert all(pair == [0, 0] for pair in counts)
            assert lines is not None and not any(line.startswith('IT ') for line in lines)
            continue
        if card in (plain, range_only, right_only):
            assert all(pair == [0, 0] for pair in counts) and lines is None
            continue
        # The initial real S1 may already have written rows. All calls in
        # this batch execute synchronously before the subsequent S1/flush.
        prior = counts[0][0] - 1
        assert 0 <= prior < capacity - len(expected), counts[0]
        for i, pair in enumerate(counts, start=1):
            assert pair == [min(prior + i, capacity), int(prior + i > capacity)], (i, pair)
        assert lines is not None
        assert 'IT_FULL 00000001' in lines
        header = ('IS-A8 staged travel' if staged else 'IS-A7 acknowledgement diagnostics' if ack_trace else
                  'IS-A6 travel diagnostics' if diagnostic else 'IS-A5 travel test' if travel else
                  'IS-A4 mosaic repeat' if mosaic else 'IS-A3 horizontal endpoints' if endpoints else
                  'IS-A2 positive X sweep' if card == range_card else
                  'IS-A2 fixed-pose series' if 'ir_prepare' in symbols else
                  'IS-R1 positive X sweep' if 'ir_pick' in symbols else
                  'IS-A1 tripod targets' if 'ia_feedback' in symbols else 'IS-C1 native drive trace')
        assert any(header in line for line in lines) == command_trace
        if dual:
            other = 'IS-A2 fixed-pose series' if card == range_card else 'IS-A2 positive X sweep'
            assert not any(other in line for line in lines)
        if endpoints or 'ir_closed_slots' in symbols:
            assert any('written in the background' in line for line in lines), 'Diagnostic log writer did not start'
        if 'ir_closed_slots' in symbols:
            assert (r'A2_RAW 00000001 00000003 01234567 C:\DCIM\299OMSYS\P2991234.ORI '
                    r'C:\OM3MOD\P2991234.ORF') in lines
        rows = [[int(w, 16) for w in line.split()[1:]] for line in lines if line.startswith('IT ')]
        assert len(rows) == (144 if travel else capacity)
        for i, row in enumerate(rows[prior:]):
            kind = kinds[i]
            assert row[0] == kind and row[2] == 101 + i, (i, row)
            assert len(row) == 4 + len(expected.get(kind, [])), row
            assert row[4:] == expected.get(kind, []), row
    print(f'PASS: marker-only and unmarked boots, payload types {list(expected)}, '
          f'{capacity} immutable rows and full card log')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('build', type=Path)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    run(args.build.resolve(), args.out.resolve(), os.environ['OM3_EMU'])
