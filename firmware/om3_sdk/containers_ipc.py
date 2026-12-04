"""OM-3 `OM3MOD/*.BIN` Card Container Codec/Inspector, Cortex-A53 IPC, RTOS & ISP Reference.

Consolidates all external binary formats and low-level SoC interfaces reverse-engineered across Nostalgia-OM:
  1. `CardContainerInspector`: Parses and IEEE CRC-32 verifies all 11 SD-card / builtin container formats:
     `BUNDLES.BIN` (`OM3B`), `LOOKS.BIN` (`OM3P` + optional `OM3L` box-ends), Cyber Card `CARD1..5.BIN` (`OM3P`),
     `CURVES.BIN` (`OM3K`), `EDITS.BIN` (`OM3T`), `GUIDES.BIN` (`OM3G` + dynamic `xblock` relocations),
     `NAMES.BIN` (`OM3N`), `LABELS.BIN` (`OM3V` + `WBG1` WB glyphs), `TONES.BIN` (`OM3S`),
     `PHYS.BIN` (`OM3F`), `.Y33` Hald LUT (`OM4H`), and `.PHF` A53 darkroom profile (`APHF`).
  2. `A53RpcApi` / `A53IscPort` / `A53Pool3Layout` / `is_isc_attach_error`:
     Heterogeneous MN103E CPU 0 -> CPU 1 -> Quad-Core Cortex-A53 RPC & ISC transport + 44 MiB Pool-3 darkroom map.
  3. `OsSeekWhence` / `RtosApi`: RTOS memory, DMA window, mutex, DCF, and non-POSIX `OS_FSEEK` (`CUR=0, END=1, SET=2`).
  4. `IspColorOffsets`: Hardware ISP `color_builder` (`0x60518381`) gamma/HSL/luma offsets and 3x3 matrix Q8 rules.
"""
from __future__ import annotations
from dataclasses import dataclass, field
from enum import IntEnum
from pathlib import Path
import struct
from typing import Any
import zlib


@dataclass(frozen=True)
class ContainerInspection:
    magic: str
    container_type: str
    total_bytes: int
    crc_valid: bool | None
    expected_crc: int | None
    actual_crc: int | None
    details: dict[str, Any] = field(default_factory=dict)


class CardContainerInspector:
    """Parses and verifies IEEE CRC-32 & structural invariants for all OM-3 `OM3MOD` containers."""

    @classmethod
    def inspect_file(cls, path: str | Path) -> ContainerInspection:
        return cls.inspect_bytes(Path(path).read_bytes())

    @classmethod
    def inspect_bytes(cls, data: bytes | bytearray | memoryview) -> ContainerInspection:
        b = bytes(data)
        n = len(b)
        if n < 16:
            raise ValueError(f'Buffer too small ({n} B) to be an OM-3 container')

        magic4 = b[:4]
        if magic4 == b'OM3B':
            if n != 544:
                raise ValueError(f'OM3B (BUNDLES.BIN) must be 544 B, got {n} B')
            ver, hdr_len, fw_build, pay_len, exp_crc = struct.unpack_from('<HHIII', b, 4)
            act_crc = zlib.crc32(b[:16] + b[20:]) & 0xFFFFFFFF
            sha_prefix = b[20:24].hex()
            active_slots = [k for k in range(8) if b[32 + 64 * k + 31] & 2]
            return ContainerInspection(
                magic='OM3B',
                container_type='BUNDLES.BIN (8-slot Color Creator wheel bundles)',
                total_bytes=n,
                crc_valid=(exp_crc == act_crc),
                expected_crc=exp_crc,
                actual_crc=act_crc,
                details={
                    'version': ver,
                    'header_len': hdr_len,
                    'fw_build': fw_build,
                    'payload_len': pay_len,
                    'main_sha256_prefix': sha_prefix,
                    'active_slots': active_slots,
                },
            )

        if magic4 == b'OM3P':
            u4 = struct.unpack_from('<I', b, 4)[0]
            if u4 == 1632 and n in (1632, 1632 + 20496):
                exp_crc = struct.unpack_from('<I', b, 8)[0]
                act_crc = zlib.crc32(b[12:1632]) & 0xFFFFFFFF
                ver, cnt = struct.unpack_from('<HH', b, 12)
                sel = list(b[16:20])
                names = [
                    b[1312 + 16 * i : 1312 + 16 * (i + 1)].split(b'\x00', 1)[0].decode('ascii', errors='replace')
                    for i in range(min(cnt, 20))
                ]
                det: dict[str, Any] = {'version': ver, 'look_count': cnt, 'color1_4_sel': sel, 'names': names}
                crc_ok = exp_crc == act_crc
                if n == 1632 + 20496:
                    t_magic, t_len, t_crc, looks_ref_crc = struct.unpack_from('<4s3I', b, 1632)
                    t_act = zlib.crc32(b[1632 + 16 :]) & 0xFFFFFFFF
                    l_act = zlib.crc32(b[32:1632]) & 0xFFFFFFFF
                    om3l_ok = (t_magic == b'OM3L' and t_len == 20496 and t_crc == t_act and looks_ref_crc == l_act)
                    det['has_om3l_box_art'] = True
                    det['om3l_valid'] = om3l_ok
                    crc_ok = crc_ok and om3l_ok
                else:
                    det['has_om3l_box_art'] = False
                return ContainerInspection(
                    magic='OM3P',
                    container_type='LOOKS.BIN (20-slot Film Simulation recipes)',
                    total_bytes=n,
                    crc_valid=crc_ok,
                    expected_crc=exp_crc,
                    actual_crc=act_crc,
                    details=det,
                )
            # Cyber Card (`CARD1..5.BIN`) shares `'OM3P'` magic with `u16 ver=1, u16 w, u16 h`
            ver, w, h = struct.unpack_from('<HHH', b, 4)
            expected_size = 16 + w * h * 4
            return ContainerInspection(
                magic='OM3P',
                container_type='CARDn.BIN (Cyber Card YC422A overlay)',
                total_bytes=n,
                crc_valid=None,
                expected_crc=None,
                actual_crc=None,
                details={'version': ver, 'width': w, 'height': h, 'size_matches_dims': (n == expected_size)},
            )

        if magic4 == b'OM3K':
            ver, decl_len, exp_crc, cnt = struct.unpack_from('<HHIH', b, 4)
            act_crc = zlib.crc32(b[12:decl_len]) & 0xFFFFFFFF
            return ContainerInspection(
                magic='OM3K',
                container_type='CURVES.BIN (20-slot RGB Curves)',
                total_bytes=n,
                crc_valid=(exp_crc == act_crc and decl_len == n),
                expected_crc=exp_crc,
                actual_crc=act_crc,
                details={'version': ver, 'curve_count': cnt},
            )

        if magic4 == b'OM3T':
            decl_len, exp_crc, valid_bits = struct.unpack_from('<3I', b, 4)
            act_crc = zlib.crc32(b[12:decl_len]) & 0xFFFFFFFF
            return ContainerInspection(
                magic='OM3T',
                container_type='EDITS.BIN (24-slot persistent user recipe edits)',
                total_bytes=n,
                crc_valid=(exp_crc == act_crc and decl_len == n),
                expected_crc=exp_crc,
                actual_crc=act_crc,
                details={'valid_slot_mask': f'0x{valid_bits:06x}'},
            )

        if magic4 == b'OM3G':
            decl_len, exp_crc, w, h = struct.unpack_from('<IIHH', b, 4)
            s_lens = struct.unpack_from('<4I', b, 16)
            act_crc = zlib.crc32(b[12:decl_len]) & 0xFFFFFFFF
            det = {
                'guide_dims': (w, h),
                'stream_lengths': s_lens,
                'within_16448_malloc_pool': (n <= 16448),
            }
            if n >= 48:
                xtag, xspan, xcode, xrel = struct.unpack_from('<4I', b, n - 16)
                if (xtag >> 24) == 0x58:
                    det['xblock'] = {
                        'tag': f'0x{xtag:08x}',
                        'span_bytes': xspan,
                        'code_bytes': xcode,
                        'reloc_count': xrel,
                    }
            return ContainerInspection(
                magic='OM3G',
                container_type='GUIDES.BIN (Wheel guides + relocatable xblock)',
                total_bytes=n,
                crc_valid=(exp_crc == act_crc and decl_len == n),
                expected_crc=exp_crc,
                actual_crc=act_crc,
                details=det,
            )

        if magic4 == b'OM3V':
            decl_len, exp_crc, count = struct.unpack_from('<3I', b, 4)
            act_crc = zlib.crc32(b[12:decl_len]) & 0xFFFFFFFF
            wbg_off = 16 + 270 * count
            has_wbg1 = (wbg_off + 4 <= n and b[wbg_off : wbg_off + 4] == b'WBG1')
            return ContainerInspection(
                magic='OM3V',
                container_type='LABELS.BIN (1bpp 70x30 wheel labels + WB glyphs)',
                total_bytes=n,
                crc_valid=(exp_crc == act_crc and decl_len == n),
                expected_crc=exp_crc,
                actual_crc=act_crc,
                details={'label_count': count, 'has_wbg1_trailer': has_wbg1},
            )

        if magic4 == b'OM3S':
            decl_len, exp_crc, s1, s2 = struct.unpack_from('<4I', b, 4)
            act_crc = zlib.crc32(b[12:decl_len]) & 0xFFFFFFFF
            return ContainerInspection(
                magic='OM3S',
                container_type='TONES.BIN (Type-11 split-toning wheel graphics)',
                total_bytes=n,
                crc_valid=(exp_crc == act_crc and decl_len == n),
                expected_crc=exp_crc,
                actual_crc=act_crc,
                details={'stream1_bytes': s1, 'stream2_bytes': s2},
            )

        if magic4 == b'OM3N':
            decl_len, exp_crc, ver, cnt, w, h = struct.unpack_from('<II4H', b, 4)
            act_crc = zlib.crc32(b[12:decl_len]) & 0xFFFFFFFF
            return ContainerInspection(
                magic='OM3N',
                container_type='NAMES.BIN (Custom film name Type-11 streams)',
                total_bytes=n,
                crc_valid=(exp_crc == act_crc and decl_len == n),
                expected_crc=exp_crc,
                actual_crc=act_crc,
                details={'version': ver, 'count': cnt, 'dims': (w, h)},
            )

        if magic4 == b'OM3F':
            ver, decl_len, exp_crc, cnt = struct.unpack_from('<HHIH', b, 4)
            act_crc = zlib.crc32(b[12:decl_len]) & 0xFFFFFFFF
            return ContainerInspection(
                magic='OM3F',
                container_type='PHYS.BIN (20-slot physical film pipeline parameters)',
                total_bytes=n,
                crc_valid=(exp_crc == act_crc and decl_len == n),
                expected_crc=exp_crc,
                actual_crc=act_crc,
                details={'version': ver, 'slot_count': cnt},
            )

        if magic4 == b'APHF':
            ver = struct.unpack_from('<I', b, 4)[0]
            return ContainerInspection(
                magic='APHF',
                container_type='Pnn.PHF (Cortex-A53 darkroom film profile)',
                total_bytes=n,
                crc_valid=None,
                expected_crc=None,
                actual_crc=None,
                details={'version': ver},
            )

        if n >= 24 and b[20:24] == b'OM4H':
            return ContainerInspection(
                magic='OM4H',
                container_type='Pnn.Y33 (Sunlit / 3D YCC Hald LUT)',
                total_bytes=n,
                crc_valid=None,
                expected_crc=None,
                actual_crc=None,
                details={'expected_20416_bytes': (n == 20416)},
            )

        raise ValueError(f'Unrecognized OM-3 container magic: {magic4!r}')


class A53IscPort(IntEnum):
    """Inter-SoC Communication (ISC) endpoints between MN103E CPU 1 and Cortex-A53 Linux."""
    SHELL_CC    = 14   # `:cc <cmd>` root command dispatcher (`0x604f09f8`)
    PING        = 32   # Heartbeat / readiness probe
    RETURN_A53R = 47   # Return payload channel (`"A53R"` 16-byte result packet)


class A53RpcApi:
    """MN103E <-> Cortex-A53 heterogeneous IPC & Pool-3 DMA entry points."""
    CPU_RPC       = 0x60057501  # CPU 0 -> CPU 1 synchronous call (`d0=1, a0=fn, a1=arg`, `[d2,d3,a2,a3],56`)
    PWR_SYNC      = 0x6004F3BD  # A53 power domain control (`d1=1` compute-only ON, `d1=0` OFF)
    ISC_ALLOC     = 0x6004CF83  # Allocate 24-byte ISC handle (must execute on MN CPU 1!)
    ISC_ATTACH    = 0x6004CF97  # Attach ISC port (`d0=port, d1=handle`)
    ISC_SEND      = 0x6004CF61  # Send message (`d0=handle, d1=buf, (12,sp)=len`)
    ISC_RECV      = 0x6004CF6F  # Receive message
    ISC_POLL      = 0x60AD8031  # Non-blocking unread packet poll (`d0=handle`, `[d2],24`)
    S2_POOL_ALLOC = 0x60559346  # Allocate shared 44 MiB Pool-3 buffer (`a1=3`)
    S2_DMA_COPY   = 0x604B0D0B  # Hardware 2D/linear DMA engine


def is_isc_attach_error(a0_u32: int) -> bool:
    """Checks whether `ISC_ATTACH` (`0x6004cf97`) failed.

    CRITICAL HARDWARE QUIRK: Valid ISC handles live in `0x8xxxxxxx` (which are `< 0` when
    tested as signed 32-bit!). Only `-7 <= s32(a0) < 0` (`0xfffffff9..0xffffffff`) is an error.
    """
    u = a0_u32 & 0xFFFFFFFF
    return 0xFFFFFFF9 <= u <= 0xFFFFFFFF


class A53Pool3Layout:
    """Shared 44 MiB Pool-3 physical layout between MN103E and Cortex-A53 (`a53_film` darkroom)."""
    TOTAL_BYTES      = 44 * 1024 * 1024
    BAYER12_OFF      = 0x00000000  # 12-bit packed Bayer input (`3912 * 8576` stride)
    RAW1_CTRL_OFF    = 0x01FFF000  # 4 KiB `"RAW1"` control page (`+24` state: 1=ready, 2=done, <0=err)
    JPEG_OUT_OFF     = 0x02000000  # Hardware/A53 rendered JPEG output buffer
    PHF_PROFILE_OFF  = 0x02B40000  # Loaded `.PHF` physics profile (`<= 256 KiB`)
    PREV2_YC422_OFF  = 0x02B80000  # `320x240` YC422 darkroom preview frame 2 (`153,600 B`)
    PREV1_YC422_OFF  = 0x02BA8000  # `320x240` YC422 darkroom preview frame 1 (`153,600 B`)
    CC_CMD_OFF       = 0x02BD0000  # `:cc` Linux command staging buffer


class OsSeekWhence(IntEnum):
    """OM-3 RTOS `OS_FSEEK` (`0x608d4fb1`) `whence` codes.

    WARNING: Non-POSIX ordering (`2` is `SEEK_SET`, NOT `SEEK_END`!), and `OS_FOPEN(..., "w")`
    does NOT truncate existing longer FAT files!
    """
    SEEK_CUR = 0
    SEEK_END = 1
    SEEK_SET = 2


class RtosApi:
    """Verified OM-3 RTOS memory, cache, synchronization, file I/O, and DCF endpoints."""
    MALLOC            = 0x60024068
    FREE              = 0x6002409A
    DCACHE_FLUSH      = 0x60070E69  # Flush CPU D-Cache (`d0=addr, d1=size`) before uncached/DMA read
    WINMAP            = 0x60071018  # Map physical bus address into 128 MiB CPU window (`0x90000000`/`0xb0000000`)
    LOCK              = 0x60075F73
    UNLOCK            = 0x60075FBC
    FOPEN             = 0x608D4B7D  # `(d0=path, d1=mode)` e.g. `"C:\\OM3MOD\\LOOKS.BIN"`
    FCLOSE            = 0x608D4C77
    FREAD             = 0x608D4CE5
    FWRITE            = 0x608D4DA9
    FSEEK             = 0x608D4FB1  # Uses `OsSeekWhence` (`CUR=0, END=1, SET=2`)!
    DCF_GET_NEXT_PATH = 0x60C00A19
    DCF_COMMIT_NEW    = 0x60C00E5A
    DCF_MARK_DIRTY    = 0x609AE738
    DCF_CARD_STATE    = 0x630D0590


class IspColorOffsets:
    """ISP `color_builder` (`0x60518381`, `O = *(u32*)(a2 + 12)`) hardware parameter block layout."""
    COLOR_BUILDER_FUNC = 0x60518381
    MATRIX_HOOK_SITE   = 0x6051485A  # 3x3 `s16[9]` RGB color matrix (`256 = 1.0`, rows normalized to `128`)
    HSL_SECTORS_OFF    = 836         # 12 sectors x 24 B (`288 B`) Color Creator / Film HSL table
    GAMMA_R_OFF        = 1252        # 320 x u16 (`640 B`) 12-bit `0..4095` Red gamma LUT
    GAMMA_G_OFF        = 1892        # 320 x u16 (`640 B`) 12-bit `0..4095` Green gamma LUT
    GAMMA_B_OFF        = 2532        # 320 x u16 (`640 B`) 12-bit `0..4095` Blue gamma LUT
    LUMA_TONE_OFF      = 3832        # Master Highlight / Midtone / Shadow luma curve
    MATRIX_UNIT_Q8     = 256
    MATRIX_ROW_NORM    = 128
