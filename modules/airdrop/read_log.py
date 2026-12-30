"""Read beta checkpoints from OM3MOD/ADDIAG.TXT. Reject incomplete records."""
import base64
import json
from pathlib import Path
import re
import struct
import sys
import zlib


def records(data):
    for m in re.finditer(rb'(ADLOG \[(DONE|END)\]\nD90=)([!-~]{315})', data.replace(b'\r\n', b'\n')):
        raw = base64.b85decode(m[3])
        if zlib.crc32(m[1]+raw[:248]) != int.from_bytes(raw[248:], 'little'):
            raise ValueError('AirDrop checkpoint CRC mismatch')
        values = struct.unpack_from('<BBHHHHhIIIBBBBBBHHHHH', raw)
        keys = ('exit_status hint_mask peer_mss kbps peak_kbps http rc kib elapsed_ms ack_kib '
                'files min_slots max_slots phase infra_channel exit_64ms retransmits tx_errors '
                'pending_bytes ack_age_ms dropped').split()
        row = dict(zip(keys, values))
        row['result'] = m[2].decode()
        row['slots'] = {name:dict(zip(('ms','ack_kib'), struct.unpack_from('<II',raw,40+8*i)))
                        for i,name in enumerate(('unknown','one','two_to_four','five_plus'))}
        row['time_ms'] = dict(zip(('command','pacing','file','poll','window','gate'),
                                  struct.unpack_from('<6I',raw,72)))
        yield row


if __name__ == '__main__':
    result = list(records(Path(sys.argv[1]).read_bytes()))
    if not result:
        raise SystemExit('No complete v0.9 checkpoint')
    print(json.dumps(result, indent=2))
