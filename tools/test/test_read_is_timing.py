import unittest

from read_is_timing import (A1_HEADER, A5_HEADER, buffer_details, command_details, exposure_intervals,
                            matches, ori_candidates, parse, short_interval, travel_details)


def row(*words):
    return 'IT ' + ' '.join(f'{n & 0xffffffff:08X}' for n in words)


class ReadTimingTest(unittest.TestCase):
    def test_rollover_and_reorder(self):
        self.assertEqual(short_interval(50, 0x7ffffffe), 52)
        self.assertEqual(short_interval(50, 55), -5)
        self.assertEqual(short_interval(0x80000004, 0x7ffffffb), 9)

    def test_pairs(self):
        start = row(3, 50, 0, 3)
        end = row(4, 0x7ffffffe, 0, 4)
        footer = 'IT_FULL 00000000'
        events, warnings = parse('\n'.join([start, end, footer]))
        self.assertFalse(warnings)
        self.assertEqual(exposure_intervals(events)[0][2], 52)
        for sequence in ([start, start, end], [end, start], [start, end, end]):
            events, _ = parse('\n'.join([*sequence, footer]))
            self.assertFalse(exposure_intervals(events))
        _, warnings = parse('\n'.join([start, end, 'IT_FULL 00000001']))
        self.assertTrue(warnings)

    def test_v13_matching_and_signed_fields(self):
        counts = (-4, 2, 3, 4, 5, -6)
        packed, upstream = [row(kind, 300, 7, 0, *counts) for kind in (7, 9)]
        events, _ = parse('\n'.join([packed, upstream, 'IT_FULL 00000000']))
        files = [('1.ORF', counts)]
        self.assertEqual(events[0].positions, counts)
        self.assertIn('唯一', next(matches(events, files)))
        self.assertIn('归属不明', next(matches(events, files + [('2.ORF', counts)])))
        self.assertIn('归属不明', next(matches(events + events[:1], files)))
        self.assertIn('没有相同', next(matches(events[1:], files)))

    def test_never_join_across_pictures(self):
        def read(kinds):
            rows = [row(kind, 500 - i, 0, 0) for i, kind in enumerate(kinds)]
            events, _ = parse('\n'.join(rows + ['IT_FULL 00000000']))
            return exposure_intervals(events)

        self.assertFalse(read([5, 3, 6, 5, 4, 6]))
        self.assertFalse(read([5, 3, 4, 6, 5, 6]))
        self.assertFalse(read([5, 3, 4]))
        self.assertEqual([i[2] for i in read([5, 3, 4, 6, 5, 3, 4, 6])], [1, 1])

    def test_partial_log(self):
        for bad in [row(3, 12, 0), row(9, 12, 0, 0), 'IT 0000000G',
                    'IT_FULL 00000002', '']:
            _, warnings = parse(bad)
            self.assertTrue(warnings)

    def test_native_command_fields_are_distinct_from_position_feedback(self):
        def details(op, args):
            item = row(11, 200, 0x629a0000, 0, 0xf4000000 + op, 0xabcdef12,
                       *args, 0xabcdef01)
            events, warnings = parse(item + '\nIT_FULL 00000000')
            self.assertFalse(warnings)
            self.assertEqual(events[0].positions, ())
            message = command_details(events[0])
            self.assertIn('调用点标记=0xABCDEF01', message)
            return message

        self.assertIn('驱动模式=255，检测模式=2', details(8, (0xff, 2, 0)))
        self.assertIn('无位置参数', details(9, (0, 0, 0)))
        self.assertIn('无位置参数', details(10, (0, 0, 0)))
        self.assertIn('X=-32768，Y=32767，滚转=-1', details(11, (0x8000, 0x7fff, -1)))
        self.assertIn('X=-12，Y=4', details(12, (-12, 4, 0)))
        self.assertIn('X=0xFF，Y=0x81', details(16, (255, 129, 0)))

    def test_controller_status_sentinel_and_capacity(self):
        def response(op, status, result):
            events, _ = parse(row(12, 190, 1, 0, op, 0, status, result, 0, 0))
            return command_details(events[0])

        self.assertIn('控制器结果字节=0x00', response(11, 0, 0))
        self.assertIn('控制器结果字节=0xFF', response(12, 0, 0xff))
        self.assertIn('无可用控制器结果', response(9, 0, 0xffffffff))
        self.assertIn('无可用控制器结果', response(9, 1, 0))
        self.assertIn('无可用控制器结果', response(16, 0, 0))
        _, problems = parse('IS-C1 native drive trace, capacity 72\n' +
                            row(1, 1, 0, 0) + '\nIT_FULL 00000001')
        self.assertTrue(any('72' in message for message in problems))
        _, problems = parse(row(11, 35, 0, 0) + '\nIT_FULL 00000000')
        self.assertTrue(any('字段数' in message for message in problems))

    def test_a1_tripod_slots_are_distinct_from_commands_and_v13(self):
        def entry(slot, y=-32768, x1=-1, x2=32767, flags=0):
            return row(13, 720, 0x211234, 2, slot, y, x1, x2, flags, 0)

        for slot in range(8):
            events, problems = parse(entry(slot) + '\nIT_FULL 00000000')
            self.assertFalse(problems)
            self.assertEqual(events[0].tripod, (slot, -32768, -1, 32767))
            self.assertEqual(events[0].positions, ())
            self.assertEqual(events[0].command, ())
        for malformed in (entry(8), entry(0, x1=65535), entry(1, flags=1)):
            events, problems = parse(malformed + '\nIT_FULL 00000000')
            self.assertFalse(events)
            self.assertTrue(problems)
        _, problems = parse(A1_HEADER + '\n' + row(1, 0, 0, 0) + '\nIT_FULL 00000001')
        self.assertTrue(any('72' in message for message in problems))

    def test_frame_buffer_ids_and_unrecognized_subtypes(self):
        known = (1, 12, 0xff01, 0, 0, 0)
        future = (3, 0x12345678, 0, 0xffffffff, 5, 6)
        for words in (known, future):
            events, problems = parse(row(14, 10, 99, 1, *words) + '\nIT_FULL 00000000')
            self.assertFalse(problems)
            self.assertEqual(events[0].buffer_words, words)
            self.assertFalse(events[0].tripod or events[0].command or events[0].positions)
        self.assertIn('槽 12', buffer_details(known))
        self.assertIn('0xFF01', buffer_details(known))
        self.assertIn('00000003 12345678 00000000 FFFFFFFF 00000005 00000006', buffer_details(future))
        for words in [(1, 0, 1, 0, 0, 0), (1, 1, 65536, 0, 0, 0),
                      (1, 3, 2, 1, 0, 0), (2, 0, 0, 0, 1, 0)]:
            _, problems = parse(row(14, 10, 0, 1, *words) + '\nIT_FULL 00000000')
            self.assertTrue(problems)

    def test_travel_faults_do_not_become_legacy_image_buffer_events(self):
        for stage in (1, 2):
            words = (stage, 4, 1, 0xfffffff6, 0xaa, 0xbb)
            event = row(14, 100, 0, 0, *words)
            events, warnings = parse('\n'.join([A5_HEADER, event, 'IT_FULL 00000000']))
            self.assertFalse(warnings)
            self.assertEqual(events[0].travel_words, words)
            self.assertFalse(events[0].buffer_words)
            self.assertFalse(list(ori_candidates(events)))
            self.assertIn('缺少位移回执', travel_details(words))
            self.assertIn('-10 计数', travel_details(words))
        _, warnings = parse('\n'.join([A5_HEADER, event, 'IT_FULL 00000001']))
        self.assertTrue(any('224' in text for text in warnings))
        rows = [row(3, 300-i, 0, 0) for i in range(144)]
        summary = 'CADLOG shows up to 144 rows. A5RUN*.BIN has the complete per-boot journal.'
        _, truncated = parse('\n'.join([A5_HEADER, summary, *rows, 'IT_FULL 00000000']))
        _, binary = parse('\n'.join([A5_HEADER, *rows, 'IT_FULL 00000000']))
        self.assertTrue(any('A5RUN' in text for text in truncated))
        self.assertFalse(binary)

    def test_ori_candidates_compare_only_full_nonzero_handles(self):
        def event(handle, subtype, slot=0, bid=0):
            return row(14, 10, handle, 0, subtype, slot, bid, 0, 0, 0)
        rows = [event(0x12340005, 1, 1, 0xff01), event(0x56780005, 1, 2, 0xff02),
                event(0x12340005, 1, 3, 0xff03), event(0x12340005, 1, 4, 0),
                event(0, 1, 5, 0xff05), event(0x12340005, 2), event(0, 2)]
        events, problems = parse('\n'.join([*rows, 'IT_FULL 00000000']))
        self.assertFalse(problems)
        self.assertIn('ORI 记录器分配路径', buffer_details(events[-1].buffer_words))
        found, absent = ori_candidates(events)
        self.assertIn('L1 槽 1、L3 槽 3', found)
        self.assertIn('候选', found)
        self.assertNotIn('槽 2', found)
        self.assertNotIn('槽 4', found)
        self.assertIn('没有', absent)

    def test_camera_half_presses_with_a_verified_photo_total(self):
        def measure(kinds, photo_total):
            events, _ = parse('\n'.join([*(row(k, 500 - i, 0, 0) for i, k in enumerate(kinds)),
                                        'IT_FULL 00000000']))
            return [n for _, _, n in exposure_intervals(events, photo_total)]

        shoot = [5, 3, 4, 6]
        sequence = [5, 6, 5, 2, 6] + shoot + shoot + [5, 2]
        self.assertEqual(measure(sequence, 2), [1, 1])
        self.assertFalse(measure(sequence, 3))
        self.assertFalse(measure(sequence, None))
        self.assertFalse(measure(shoot + [5, 3], 1))
        self.assertFalse(measure(shoot + [5, 8, 6], 1))
        self.assertFalse(measure([5, 3, 6, 5, 4, 6], 1))


if __name__ == '__main__':
    unittest.main()
