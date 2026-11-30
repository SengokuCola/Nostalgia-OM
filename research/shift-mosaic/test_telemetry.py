import struct
import unittest

from telemetry import Unavailable, read_positions


def directory(blob, offset, entries):
    struct.pack_into("<H", blob, offset, len(entries))
    for i, entry in enumerate(entries):
        struct.pack_into("<HHII", blob, offset + 2 + 12 * i, *entry)


def fixture(version=13):
    maker = bytearray(96 + 1024)
    maker[:16] = b"OM SYSTEM\0\0\0II\x04\0"
    directory(maker, 16, [(0x2050, 13, 1, 48)])
    directory(maker, 48, [(0x1600, 7, 1024, 96)])
    maker[96] = version
    struct.pack_into("<6h", maker, 96 + 0x45, 100, 101, 102, -1, 127, 205)
    body = bytearray(160)
    struct.pack_into("<4sI", body, 0, b"IIRO", 8)
    body[90:111] = b"OM Digital Solutions\0"
    body[112:117] = b"OM-3\0"
    body[120:132] = b"Version 1.1\0"
    directory(body, 8, [(0x10F, 2, 21, 90), (0x110, 2, 5, 112),
                        (0x131, 2, 12, 120), (0x8769, 4, 1, 68)])
    directory(body, 68, [(0x927C, 7, len(maker), len(body))])
    return bytes(body + maker)


class PositionTests(unittest.TestCase):
    def test_reads_controller_channels(self):
        decoded = read_positions(fixture())
        self.assertEqual(decoded["start_counts"], {"y": 100, "x1": 101, "x2": 102})
        self.assertEqual(decoded["current_counts"], {"y": -1, "x1": 127, "x2": 205})

    def test_tripod_slots_keep_signed_start_positions_and_zeroes(self):
        photo = bytearray(fixture(11))
        block = len(photo) - 1024
        for i in range(8):
            struct.pack_into("<8h", photo, block + 12 + 16 * i,
                             650, 81, -32768 + i, i, 32767 - i, -1, -2, -3)
        decoded = read_positions(photo)
        self.assertNotIn("current_counts", decoded)
        self.assertEqual(decoded["tripod_slots"], [
            {"slot": i, "start_counts": {"y": -32768 + i, "x1": i, "x2": 32767 - i}}
            for i in range(8)
        ])

    def test_older_layout_is_not_interpreted(self):
        with self.assertRaisesRegex(Unavailable, "version: 12"):
            read_positions(fixture(12))

    def test_truncated_block_is_not_interpreted(self):
        with self.assertRaisesRegex(Unavailable, "truncated"):
            read_positions(fixture()[:-1])


if __name__ == "__main__":
    unittest.main()
