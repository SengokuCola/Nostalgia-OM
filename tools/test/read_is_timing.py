"""Read OM-3 position diagnostic logs and compare original RAW position counts."""
import argparse
from collections import defaultdict
from dataclasses import dataclass
from pathlib import Path
import re
import sys


NAMES = {
    1: '半按快门',
    2: '松开半按',
    3: '软件通知 START_EXPOSE',
    4: '软件通知 END_EXPOSE',
    5: '软件通知 START_SHOOTING_PICTURE',
    6: '软件通知 END_SHOOTING_PICTURE',
    7: '装入防抖元数据 v13',
    8: '遇到其他防抖元数据格式',
    9: '收齐含位置值的四批防抖数据',
    10: '照片记录器的写入成功路径',
    11: '原厂提交防抖命令',
    12: '防抖命令返回',
    13: '装入三脚架高分辨率 v11 槽',
    14: '原厂图像序列缓冲记录',
    15: '首帧原厂回读收齐 START / CURRENT',
    16: '首帧原厂回读驱动统计峰值与谷值',
    17: '位移回执后的误差查询提交',
    18: '三路跟踪误差查询完成',
    19: '分步横移等待状态',
}
HEX_WORD = re.compile('[0-9A-Fa-f]{8}')
CLOCK_PERIOD = 1 << 31  # Use the same low 31 bits as the firmware's lg_ums.
C1_HEADER = 'IS-C1 native drive trace, capacity 72'
A1_HEADER = 'IS-A1 tripod targets'
A5_HEADER = 'IS-A5 travel test, capacity 224.'
A6_HEADER = 'IS-A6 travel diagnostics, capacity 224.'
A7_HEADER = 'IS-A7 acknowledgement diagnostics, capacity 224.'
A8_HEADER = 'IS-A8 staged travel, capacity 224.'
A9_HEADER = 'IS-A9 staged return, capacity 224.'
A10_HEADER = 'IS-A10 travel sweep, capacity 320.'
S1_HEADER = 'IS-S1 normal single-shot shift, capacity 320.'
S2_HEADER = 'IS-S2 factory center-register shift'
A5_REASONS = {1: '预定位失败', 2: '上一组未结束', 3: '槽位顺序异常', 4: '缺少位移回执',
              5: 'Y 起始计数异常', 6: 'X1 起始计数异常', 7: 'X2 起始计数异常',
              8: '原厂位移参数异常', 9: '位移命令失败', 10: '回中失败',
              11: '准备期间模式改变', 12: '重复的准备通知'}
COMMANDS = {8: '驱动/检测模式', 9: '回中', 10: '停止', 11: 'X/Y/滚转',
            12: 'X/Y', 16: 'X/Y 原始字节', 41: 'SET0 中心寄存器'}


@dataclass
class Event:
    line: int
    kind: int
    clock: int
    context: int
    exif_count: int
    positions: tuple
    command: tuple = ()
    tripod: tuple = ()
    buffer_words: tuple = ()
    travel_words: tuple = ()
    drive_extrema: tuple = ()
    ack_read_words: tuple = ()
    dwell_words: tuple = ()


def short_interval(start, end):
    """Nearest signed difference of the descending clocks, in microseconds."""
    half = CLOCK_PERIOD // 2
    return (start - end + half) % CLOCK_PERIOD - half


def parse(text):
    events, problems, flags = [], [], []
    travel_test = any(line.startswith((A5_HEADER, A6_HEADER, A7_HEADER, A8_HEADER, A9_HEADER, A10_HEADER, S1_HEADER, S2_HEADER)) for line in text.splitlines())
    for line, row in enumerate(text.splitlines(), 1):
        cols = row.split()
        if not cols or cols[0] not in ('IT', 'IT_FULL'):
            continue
        words = cols[1:]
        if not words or not all(HEX_WORD.fullmatch(word) for word in words):
            problems.append(f'第 {line} 行的十六进制记录不完整')
            continue
        values = [int(word, 16) for word in words]
        if cols[0] == 'IT_FULL':
            if values not in ([0], [1]):
                problems.append(f'第 {line} 行的记录容量标志异常')
            else:
                flags.append(values[0])
            continue
        kind = values[0]
        if len(values) != (10 if kind in (7, 9, 11, 12, 13, 14, 15, 16, 17, 18, 19) else 4):
            problems.append(f'第 {line} 行的字段数不符')
            continue
        positions = ()
        command = ()
        tripod = ()
        buffer_words = ()
        travel_words = ()
        drive_extrema = ()
        ack_read_words = ()
        dwell_words = ()
        if kind in (7, 9, 15):
            positions = tuple(v if v < 1 << 31 else v - (1 << 32) for v in values[4:])
        elif kind == 16:
            drive_extrema = tuple(v if v < 1 << 31 else v - (1 << 32) for v in values[4:])
        elif kind in (17, 18):
            ack_read_words = tuple(v if v < 1 << 31 else v - (1 << 32) for v in values[4:])
        elif kind == 19:
            dwell_words = tuple(v if v < 1 << 31 else v - (1 << 32) for v in values[4:])
        elif kind in (11, 12):
            command = tuple(values[4:])
        elif kind == 13:
            slot, *axes, reserved1, reserved2 = values[4:]
            signed = tuple(v if v < 1 << 31 else v - (1 << 32) for v in axes)
            if slot >= 8 or reserved1 or reserved2 or any(not -32768 <= v <= 32767 for v in signed):
                problems.append(f'第 {line} 行的 v11 槽、计数或保留字段异常')
                continue
            tripod = (slot, *signed)
        elif kind == 14 and travel_test:
            travel_words = tuple(values[4:])
        elif kind == 14:
            buffer_words = tuple(values[4:])
            subkind, slot, bid, *reserved = buffer_words
            if subkind == 1 and (not 1 <= slot <= 12 or bid > 0xffff or any(reserved)):
                problems.append(f'第 {line} 行的 ISEQ 槽、缓冲区编号或保留字段异常')
                continue
            if subkind == 2 and any(buffer_words[1:]):
                problems.append(f'第 {line} 行的 ORI 记录器保留字段异常')
                continue
        events.append(Event(line, *values[:4], positions, command, tripod, buffer_words, travel_words,
                            drive_extrema, ack_read_words, dwell_words))
    if not events:
        problems.append('没有可读取的 IT 事件')
    if len(flags) != 1:
        problems.append('应有一个 IT_FULL 结束标志，请提供同一次开机的完整 CADLOG')
    elif flags[0]:
        large_ring = C1_HEADER in text or A1_HEADER in text or any(e.command or e.tripod or e.buffer_words for e in events)
        if travel_test:
            capacity = 224
        else:
            capacity = 144 if 'capacity 144' in text else (72 if large_ring else 48)
        problems.append(f'{capacity} 个记录位置已经占满，后续事件可能丢失')
    if travel_test and 'CADLOG shows up to 144 rows.' in text and len(events) >= 144:
        journal = ('S2RUN' if S2_HEADER in text else 'S1RUN' if S1_HEADER in text else 'A10RUN' if A10_HEADER in text else 'A9RUN' if A9_HEADER in text else 'A8RUN' if A8_HEADER in text else 'A7RUN' if A7_HEADER in text else
                   'A6RUN' if A6_HEADER in text else 'A5RUN')
        problems.append(f'这份 CADLOG 已到 144 行的文本上限。请从同次 {journal} 日志确认后续事件')
    return events, problems


def command_details(event):
    command_type, callback, a, b, c, site = event.command
    op = command_type & 0xff
    label = COMMANDS.get(op, '未知')
    parts = [f'#{op} {label}', f'类型=0x{command_type:08X}', f'回调=0x{callback:08X}']
    if event.kind == 12:
        status = a & 0xffff
        parts.append(f'传输状态=0x{status:04X}')
        if status == 0 and op in (9, 11, 12) and b <= 0xff:
            parts.append(f'控制器结果字节=0x{b:02X}')
        else:
            parts.append('无可用控制器结果字节')
        return '，'.join(parts)
    if op == 8:
        parts.append(f'驱动模式={a & 0xff}，检测模式={b & 0xff}')
    elif op in (11, 12):
        x, y, roll = (((v & 0xffff) ^ 0x8000) - 0x8000 for v in (a, b, c))
        parts.append(f'命令 X={x}，Y={y}')
        if op == 11:
            parts.append(f'滚转={roll}')
    elif op == 16:
        parts.append(f'原始字节 X=0x{a & 0xff:02X}，Y=0x{b & 0xff:02X}')
    elif op in (9, 10):
        parts.append('无位置参数')
    else:
        parts.append(f'原始参数 0x{a:08X} / 0x{b:08X} / 0x{c:08X}')
    parts.append(f'调用点标记=0x{site:08X}')
    return '，'.join(parts)


def buffer_details(words):
    if words[0] == 1:
        _, slot, bid, *_ = words
        label = f'Bayer 缓冲区 ID 0x{bid:04X}' if bid else 'Bayer 缓冲区为空'
        return f'图像序列（ISEQ）槽 {slot}（从 1 起算），{label}'
    if words[0] == 2:
        return 'ORI 记录器分配路径，记录拍摄句柄'
    return '原始字段 ' + ' '.join(f'{word:08X}' for word in words)


def travel_details(words):
    stage, reason, slot, target, a, b = words
    target = target if target < 1 << 31 else target - (1 << 32)
    label = A5_REASONS.get(reason, f'原因码 {reason}')
    return (f'阶段 {stage}，{label}，等待槽 {slot}，该组 X 指令 {target:+d} 计数，'
            f'附加字段 0x{a:08X} / 0x{b:08X}')


def ori_candidates(events):
    by_handle = defaultdict(list)
    for e in events:
        if e.buffer_words and e.buffer_words[0] == 1 and e.context and e.buffer_words[2]:
            by_handle[e.context].append(f'L{e.line} 槽 {e.buffer_words[1]}')
    for e in events:
        if e.buffer_words and e.buffer_words[0] == 2:
            candidates = by_handle.get(e.context, ())
            if candidates:
                yield (f'L{e.line}  ORI 分配路径与下列 ISEQ 事件的非零拍摄句柄相同：'
                       + '、'.join(candidates) + '。句柄可能复用，仅作子帧来源候选。')
            else:
                yield f'L{e.line}  没有可按非零拍摄句柄关联的 ISEQ 槽。'


def exposure_intervals(events, photo_total=None):
    bounded = any(e.kind in (5, 6) for e in events)
    pairs = []
    if bounded:
        # A real-body READY/standby cycle can also emit picture boundaries.
        # Discard an empty cycle only when the camera's independent photo
        # total accounts for all exposure pairs in this power-on.
        window = None
        has_position = False
        for event in events:
            if event.kind == 5:
                if window is not None:
                    return []
                window = [event]
                has_position = False
            elif event.kind in (7, 8, 9, 13, 14) and window is not None:
                has_position = True
            elif event.kind in (3, 4):
                if window is None:
                    return []
                window.append(event)
            elif event.kind == 6:
                if window is None:
                    return []
                if [e.kind for e in window] == [5, 3, 4]:
                    if any(short_interval(a.clock, b.clock) < 0
                           for a, b in zip(window, window[1:] + [event])):
                        return []
                    pairs.append(window[1:])
                elif len(window) != 1 or has_position or photo_total is None:
                    return []
                window = None
        if window is not None and (len(window) != 1 or has_position or photo_total is None):
            return []
    else:
        edges = [e for e in events if e.kind in (3, 4)]
        if len(edges) % 2 or any(e.kind != (3, 4)[i % 2] for i, e in enumerate(edges)):
            return []
        pairs = zip(edges[::2], edges[1::2])
    intervals = [(a, b, short_interval(a.clock, b.clock)) for a, b in pairs]
    if photo_total is not None and len(intervals) != photo_total:
        return []
    return intervals if all(duration >= 0 for _, _, duration in intervals) else []


def matches(events, file_counts):
    packed, files = defaultdict(list), defaultdict(list)
    for event in events:
        if event.kind == 7:
            packed[event.positions].append(event.line)
    for path, counts in file_counts:
        files[counts].append(path)
    for path, counts in file_counts:
        candidates = packed[counts]
        if not candidates:
            result = '没有相同的 v13 日志记录'
        elif len(candidates) == len(files[counts]) == 1:
            result = f'唯一计数匹配候选为日志第 {candidates[0]} 行'
        else:
            result = f'相同计数见于 {len(files[counts])} 个文件、{len(candidates)} 条日志，归属不明'
        yield f'{path}  {result}'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path, help='OM3MOD/CADLOG.TXT')
    parser.add_argument('orf', nargs='*', type=Path, help='Optional original photos from this run')
    args = parser.parse_args()
    log = args.log.read_text(encoding='ascii', errors='replace')
    events, problems = parse(log)
    totals = re.findall(r'^Photos taken this power-on: (\d+);', log, re.MULTILINE)
    photo_total = int(totals[0]) if len(totals) == 1 else None
    if events:
        print('相对第一条的软件时刻（ms）  日志行  事件  [EXIF计数, 上下文]')
        for event in events:
            ms = short_interval(events[0].clock, event.clock) / 1000
            extra = ''
            if event.positions:
                start, current = event.positions[:3], event.positions[3:]
                extra = f'  起始 {start} 当前 {current}，顺序为 Y/X1/X2，单位为计数'
            elif event.drive_extrema:
                extra = f'  各通道峰值、谷值 {event.drive_extrema}，顺序为 Y/X1/X2'
            elif event.ack_read_words:
                stage, a, b, *axes = event.ack_read_words
                if event.kind == 17:
                    extra = f'  测试档 {stage}，目标 X={a}，位移回执 0x{b:02X}'
                else:
                    suffix = f'，读到的 Y/X1/X2 误差为 {tuple(axes)}' if a == 0 else ''
                    extra = f'  测试档 {stage}，目标 X={b}，读取状态 0x{a:04X}{suffix}'
            elif event.dwell_words:
                stage, leg, x, outcome, elapsed, _ = event.dwell_words
                detail = {0: '开始等待', 1: '进入下一段', 2: '定时或调度中止', 3: '回读或拍摄状态中止'}
                extra = f'  第 {stage+1} 张第 {leg+1} 段，目标 X={x}，{detail.get(outcome, outcome)}，已等 {elapsed/1000:.3f} ms'
            elif event.command:
                extra = '  ' + command_details(event)
            elif event.tripod:
                slot, y, x1, x2 = event.tripod
                extra = f'  槽 {slot}  曝光起始计数 Y={y}，X1={x1}，X2={x2}（软件装入时刻）'
            elif event.buffer_words:
                extra = '  ' + buffer_details(event.buffer_words)
            label = NAMES.get(event.kind, f'未知事件 {event.kind}')
            if event.travel_words:
                label = 'A5 行程诊断'
                extra = '  ' + travel_details(event.travel_words)
            print(f'{ms:+12.3f}  L{event.line:<4}  {label}  [{event.exif_count}, 0x{event.context:08X}]{extra}')
        print('保留机身日志行序。相邻行可能跨核倒序。时间比较适用于整组短于 17 分钟的测试。')
        if any(e.command for e in events):
            print('命令参数和返回状态分别来自原厂请求与传输回调。实际位置要看独立回读。')
        elif C1_HEADER in log or A1_HEADER in log:
            print('这段日志未记录到所监测的六类原厂防抖命令。')
        if any(e.buffer_words and e.buffer_words[0] == 1 for e in events):
            print('ISEQ 缓冲区 ID 用于跟踪机内合成过程中持有的图像缓冲。单帧文件是否保存需另查卡上原片。')
        for candidate in ori_candidates(events):
            print(candidate)
    for problem in problems:
        print(f'注意：{problem}。')
    intervals = exposure_intervals(events, photo_total) if not problems else []
    if intervals:
        for start, end, duration in intervals:
            print(f'L{start.line} → L{end.line}  曝光开始到结束的软件通知间隔 {duration / 1000:.3f} ms')
            for receipt in events:
                if receipt.kind == 9 and start.line < receipt.line < end.line:
                    after_start = short_interval(start.clock, receipt.clock)
                    before_end = short_interval(receipt.clock, end.clock)
                    if after_start >= 0 and before_end >= 0:
                        print(f'  L{receipt.line} 整组防抖数据收齐，开始通知后 {after_start / 1000:.3f} ms，'
                              f'结束通知前 {before_end / 1000:.3f} ms')
    elif events:
        print('无法唯一配对曝光起止软件通知，请查看逐行记录。')
    if args.orf:
        sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'research' / 'shift-mosaic'))
        from telemetry import Unavailable, inspect_file

        counts = []
        for path in dict.fromkeys(path.resolve() for path in args.orf):
            try:
                data = inspect_file(path)
                if data['is_telemetry_version'] == 11:
                    print(f'{path}  三脚架高分辨率 v11，各槽的曝光起始位置计数（Y/X1/X2）')
                    for row in data['tripod_slots']:
                        axes = row['start_counts']
                        slot_values = (row['slot'], axes['y'], axes['x1'], axes['x2'])
                        line_ids = [f'L{e.line}' for e in events if e.tripod == slot_values]
                        note = '  槽号与计数相同的日志行 ' + '、'.join(line_ids) if line_ids else ''
                        print(f"  槽 {row['slot']}  {axes['y']} / {axes['x1']} / {axes['x2']}{note}")
                    print('槽号取自原厂连拍索引。此布局保留八个槽，槽内读数没有独立的'
                          '有效标记或采样时间戳。完整拍摄请结合机身合成结果确认。')
                    continue
                positions = tuple(data[group][axis] for group in ('start_counts', 'current_counts')
                                  for axis in ('y', 'x1', 'x2'))
                counts.append((path, positions))
            except (OSError, Unavailable) as exc:
                print(f'{path}  无法读取位置：{exc}')
                problems.append(str(exc))
        for line in matches(events, counts):
            print(line)
    return int(bool(problems))


if __name__ == '__main__':
    try:
        raise SystemExit(main())
    except OSError as exc:
        sys.exit(str(exc))
