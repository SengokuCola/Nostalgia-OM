"""Hardware Display Compositor (IMG1/IMG2/OSD1), YC422 Pixel Codec & Dual-Aspect Widget Layout.

Covers:
  - Per-channel Display Controller MMIO registers (`0x9bb88000` EVF, `0x9bb90000` Rear TFT LCD,
    `+0x2000` hardware-latched active scanout shadow registers, `0x9bb944c0` OSD1 CLUT RAM).
  - Resize Bank DMA memory allocator (`fb_mm_alloc` bank `0x3200`: `4 x 2.39 MiB`) & 128 MiB
    per-CPU bus window (`WINMAP`, boundary split helper).
  - Exact BT.601 full-range `YC422` (`[Y0, Cb, Y1, Cr]` LE u32) <-> RGB converters & 1-bit MSB bitmap packer.
  - Genifa dual-aspect (`800x600` 4:3 + `900x600` 3:2) widget bounding-box table mover (`WidgetBoxMover`).
"""
from __future__ import annotations
from dataclasses import dataclass
from enum import IntEnum
import struct


class DisplayChannel(IntEnum):
    EVF      = 1   # 1024x768 (MMIO 0x9bb88000, latched shadow 0x9bb8a000)
    REAR_TFT = 2   # 900x600  (MMIO 0x9bb90000, latched shadow 0x9bb92000)

    @property
    def mmio_base(self) -> int:
        return 0x9bb80000 + (int(self) << 15)

    @property
    def latched_base(self) -> int:
        return self.mmio_base + 0x2000


class DisplayMmioReg:
    """Offsets relative to `channel.mmio_base` (`0x9bb88000` EVF or `0x9bb90000` Rear TFT).

    Real-Silicon E147 Hardware Invariants (verified on real OM-3 CADLOG + disassembly):
      1. NEVER gate channel liveness on `CTRL3 (+0x008) bit 0`! Stock E147 writes `0x0C00` /
         strobes to `+0x008` so bit 0 reads `0` on real silicon even when the display is live.
         Use `PLANE_DMA_ENABLE (+0x060) & 0x20` (IMG1) + `movbu (EYE_WORD)` (`1=TFT, 2=EVF`).
      2. Shutdown passthrough: when `vsc_osd_adr` receives all-zero planes or `vsc_dma` receives
         `d1 == 0`, NEVER write MMIO on that shutting-down channel — detach ownership in RAM and
         pass through untouched (eliminates TFT<->EVF bus-hang reboots).
      3. RecView framing: `fs_th` submits `layer_format (+12) == 1` for Live View and `0` for
         post-shot 1s RecView (while `LG_GUI == 0x0801`).
    """
    CTRL3            = 0x008   # DO NOT gate on bit 0 on real E147 silicon (reads 0 during normal live display!)
    PLANE_DMA_ENABLE = 0x060   # bit 0..3: OSD0..3 (0x04=OSD1), bit 4 (0x10): IMG2, bit 5 (0x20): IMG1
    IMG1_DMA_SADR    = 0x390   # phys/bus addr >> 4
    IMG2_DMA_SADR    = 0x394   # phys/bus addr >> 4 (latched at +0x2394)
    OSD1_DMA_SADR    = 0x39C   # phys/bus addr >> 4 (latched at +0x239C)
    IMG1_STRIDE_16B  = 0x3A8
    IMG2_STRIDE_16B  = 0x3AC   # e.g. 40 = 640 B pitch
    OSD1_STRIDE_16B  = 0x3B4   # 104 = 1664 B stock E147 pitch
    IMG1_LINE_16B    = 0x3C0
    IMG2_LINE_16B    = 0x3C4
    OSD1_LINE_16B    = 0x3CC
    IMG_SPOS         = 0x3D8   # bits 0..7 IMG1, bits 8..14 IMG2
    OSD_SPOS         = 0x3DC
    IMG1_FORMAT      = 0x400
    IMG2_FORMAT      = 0x404   # 0 = YC422, 3 = R8G8B8a8
    OSD1_FORMAT      = 0x40C   # low nibble 1 = 8-bit CLUT
    VIDEO_AREA_X     = 0x420   # (porch_x << 16) | active_w
    VIDEO_AREA_Y     = 0x424   # (porch_y << 16) | active_h
    IMG1_AREA_X      = 0x42C
    IMG1_AREA_Y      = 0x430
    IMG2_AREA_X      = 0x438   # ((porch_x + x0) << 16) | dst_w
    IMG2_AREA_Y      = 0x43C   # ((porch_y + y0) << 16) | dst_h
    IMG2_AREA_FIELD2 = 0x440   # EVF interlaced 2nd-field vertical origin
    OSD1_AREA_X      = 0x450
    OSD1_AREA_Y      = 0x454
    OSD_PAL_BANK_SEL = 0x4E0   # bit 0: 0 -> 0x9bb944c0, 1 -> 0x9bb948c0
    IMG2_SCALE_CTRL  = 0x504   # 0 = 1:1, 0x11 = bilinear H+V scale
    IMG2_SCALE_HSTEP = 0x508   # Q12 step (4096 = 1.0x)
    IMG2_SCALE_HPH   = 0x50C
    IMG2_SCALE_VSTEP = 0x510   # Q12 step (4096 = 1.0x)
    IMG2_SCALE_VPH   = 0x514
    IMG2_ALPHA       = 0x624   # 0x100 = opaque YC422, 0x1100 = per-pixel alpha
    OSD1_ALPHA       = 0x62C
    SCAN_PROGRESSIVE = 0x720   # & 0x01000000 != 0 -> progressive
    SCAN_FIELD_LINES = 0x730   # & 0x7fff == 410 -> EVF interlaced field mode


OSD_CLUT_BANK0    = 0x9bb944c0
OSD_CLUT_BANK1    = 0x9bb948c0
RESIZE_BANK_ID    = 0x3200
RESIZE_ELEM_BYTES = 0x263400     # 2,503,680 B per handle (0x3201..0x3204)
BUS_WINDOW_BYTES  = 0x08000000   # 128 MiB per-CPU window at 0xb8000000 (uncached) / 0x78000000 (cached)
CPU_WINDOW_REGS   = (0x98100058, 0x98100458, 0x98100858, 0x98101058)


def calc_q12_scale_step(src_dim: int, dst_dim: int) -> int:
    """Compute IMG1/IMG2 Q12 hardware bilinear scaler step (`4096` = 1:1)."""
    if dst_dim <= 1 or src_dim <= 1 or src_dim == dst_dim:
        return 4096
    return ((src_dim - 1) * 4096) // (dst_dim - 1)


def split_bus_window_span(bus_addr: int, byte_len: int) -> list[tuple[int, int]]:
    """Split `(bus_addr, byte_len)` into sub-spans that never cross a 128 MiB `WINMAP` boundary."""
    if byte_len <= 0:
        return []
    spans: list[tuple[int, int]] = []
    cur = bus_addr
    rem = byte_len
    while rem > 0:
        room = BUS_WINDOW_BYTES - (cur & (BUS_WINDOW_BYTES - 1))
        take = min(rem, room)
        spans.append((cur, take))
        cur += take
        rem -= take
    return spans


def rgb_to_ycbcr_bt601(r: int, g: int, b: int) -> tuple[int, int, int]:
    """Full-range BT.601 RGB -> `(Y, Cb, Cr)` matching OM-3 ISP/OSD conventions."""
    y  = max(0, min(255, (19595 * r + 38470 * g + 7471 * b + 32768) >> 16))
    cb = max(0, min(255, ((-11056 * r - 21712 * g + 32768 * b + 32768) >> 16) + 128))
    cr = max(0, min(255, ((32768 * r - 27440 * g - 5328 * b + 32768) >> 16) + 128))
    return y, cb, cr


def ycbcr_to_rgb_bt601(y: int, cb: int, cr: int) -> tuple[int, int, int]:
    """Full-range BT.601 `(Y, Cb, Cr)` -> `(R, G, B)` matching `research/showcase/ycc2rgb.py`."""
    cb_s, cr_s = cb - 128, cr - 128
    r = max(0, min(255, y + ((91881 * cr_s + 32768) >> 16)))
    g = max(0, min(255, y + ((-22554 * cb_s - 46802 * cr_s + 32768) >> 16)))
    b = max(0, min(255, y + ((116130 * cb_s + 32768) >> 16)))
    return r, g, b


def rgb_pair_to_yc422_u32(rgb0: tuple[int, int, int], rgb1: tuple[int, int, int]) -> int:
    """Pack two adjacent RGB pixels into a little-endian OM-3 `YC422` `u32` (`Y0 | Cb<<8 | Y1<<16 | Cr<<24`)."""
    y0, cb0, cr0 = rgb_to_ycbcr_bt601(*rgb0)
    y1, cb1, cr1 = rgb_to_ycbcr_bt601(*rgb1)
    cb = (cb0 + cb1) // 2
    cr = (cr0 + cr1) // 2
    return (y0 & 0xFF) | ((cb & 0xFF) << 8) | ((y1 & 0xFF) << 16) | ((cr & 0xFF) << 24)


def yc422_u32_to_rgb_pair(word: int) -> tuple[tuple[int, int, int], tuple[int, int, int]]:
    """Unpack a little-endian OM-3 `YC422` `u32` into `((r0, g0, b0), (r1, g1, b1))`."""
    y0 = word & 0xFF
    cb = (word >> 8) & 0xFF
    y1 = (word >> 16) & 0xFF
    cr = (word >> 24) & 0xFF
    return ycbcr_to_rgb_bt601(y0, cb, cr), ycbcr_to_rgb_bt601(y1, cb, cr)


def pack_1bit_msb_rows(bits_flat: bytes | list[int], width: int, height: int) -> bytes:
    """Pack a `width x height` binary mask (`!=0` -> ink) into MSB-first row-padded bytes
    (ready for `wl_blit_1bit` when `width % 8 == 0` or `LABELS.BIN` `70x30` 9-byte rows)."""
    if len(bits_flat) != width * height:
        raise ValueError(f'Expected {width * height} pixels, got {len(bits_flat)}')
    row_bytes = (width + 7) // 8
    out = bytearray(row_bytes * height)
    for y in range(height):
        row_off = y * width
        dst_off = y * row_bytes
        for x in range(width):
            if bits_flat[row_off + x]:
                out[dst_off + (x >> 3)] |= 0x80 >> (x & 7)
    return bytes(out)


@dataclass(frozen=True)
class DualAspectRect:
    """16-byte Genifa dual-layout widget bounding box (`800x600` 4:3 + `900x600` 3:2)."""
    addr: int
    rect_800: tuple[int, int, int, int]   # (x, y, w, h) in 800x600 canvas
    rect_900: tuple[int, int, int, int]   # (x, y, w, h) in 900x600 canvas


class WidgetBoxMover:
    """Reads and safely shifts Genifa dual-aspect `(800w, 900w)` widget bounding boxes in `main.bin`."""

    def __init__(self, main: bytearray, base_addr: int = 0x60021020):
        self.main = main
        self.base = base_addr

    def read(self, addr: int) -> DualAspectRect:
        pos = addr - self.base
        r800 = struct.unpack_from('<4h', self.main, pos)
        r900 = struct.unpack_from('<4h', self.main, pos + 8)
        return DualAspectRect(addr=addr, rect_800=r800, rect_900=r900)

    def move_range(self, first_addr: int, last_addr: int, dx800: int, dx900: int, dy: int = 0) -> None:
        for addr in range(first_addr, last_addr + 1, 16):
            for off, dx, max_w in ((0, dx800, 800), (8, dx900, 900)):
                pos = addr - self.base + off
                x, y, w, h = struct.unpack_from('<4h', self.main, pos)
                assert 0 < w <= max_w and 0 < h <= 600, f'Invalid widget box at {addr:#x}: {(x, y, w, h)}'
                nx, ny = x + dx, y + dy
                assert 0 <= nx <= max_w - w and 0 <= ny <= 600 - h, f'Out-of-bounds move at {addr:#x}: {(nx, ny, w, h)}'
                struct.pack_into('<2h', self.main, pos, nx, ny)
