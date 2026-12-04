"""Genifa OSD Picture Codecs (`Type-11` RLE, 4-bit Nibble), `PictureDesc` & Palette Map.

Covers the reverse-engineered bitmap & icon subsystems in OM-3 firmware 1.1:
  - OSD Type-11 / Type-3 64-bit RLE stream encoder & decoder (`5 x 12-bit` tokens per `u64`).
  - 24-byte Genifa `PictureDesc` (`<6H3I`, `fmt=14`, uncached DMA payload pointer `>= 0xa0000000`).
  - `.hook_ic` (`ic_get = 0x610f5611`) picture-ID slot indirection & widget reference helpers.
  - Semantic palette index constants for the Picture Mode / SCP / Body Diagram planes.
"""
from __future__ import annotations
from dataclasses import dataclass
import struct
from typing import Sequence

IC_GET_HOOK_ADDR  = 0x610f5611
IC_STOCK_TAB_PTR  = 0x60379740   # *(u32*)0x60379740 -> ~20,000 u32 PictureDesc* slots
IMG0_RES_LOAD     = 0xa403d000   # Unpacked 0101 icon resource blob in RAM
IMG1_RES_LOAD     = 0xa46dd000   # Unpacked 0101 bitmap resource blob in RAM

# In-place patchable stock PictureDesc addresses in unpacked resource RAM
STOCK_GDESC = 0xa49ecdf8   # "Color All [INFO]"    (175x50, payload 0xa49ebe40, 4022 B)
STOCK_SDESC = 0xa49edf88   # "Color Select [INFO]" (180x50, payload 0xa49ece10, 4471 B)
STOCK_LDESC = 0xa4cf61f8   # "Color" dial label    (70x30,  payload 0xa4cf5c70, 1415 B)
STOCK_VDESC = 0xa4cf688c   # "Vivid" dial label    (70x30,  payload 0xa4cf6210, 1660 B)


class PmPaletteIndex:
    """Verified CLUT indices on the Picture Mode / SCP plane (`0x614a67f0`)."""
    CLEAR         = 0
    OUTLINE_BLACK = 7     # 2px dark letter outline (~#0A0A0A)
    RIM_DARK      = 8     # 1px outer AA rim (~#5A5A5A)
    RIM_FAINT     = 9     # Diagonal outer AA rim (~#3C3C3C)
    WHITE         = 10    # Primary white letter fill (254)
    GREY_LIGHT    = 11    # Soft AA step 1 (170)
    GREY_MID      = 12    # Soft AA step 2 (85)
    SCP_WHITE     = 13    # SCP / Button-Fn bright text fill
    SCP_AA1       = 14    # SCP soft edge 1
    SCP_AA2       = 15    # SCP soft edge 2
    RED           = 122   # Pure Red (254, 0, 0)
    ORANGE        = 34    # Vivid Orange (253, 104, 0)
    YELLOW        = 123   # Pure Yellow (254, 255, 0)
    YELLOW_GREEN  = 38    # Yellow-Green (140, 170, 0)
    GREEN_BRIGHT  = 40    # Bright Green (0, 254, 0)
    GREEN_MID     = 41    # Mid Green (0, 170, 0)
    BLUE          = 53    # True Blue (40, 44, 205)
    GRID_FILL     = 52    # WB / BWG grid background
    GRID_LINE     = 81    # WB / BWG grid lines & ticks


class DiagramPaletteIndex:
    """Verified CLUT indices on stock `422x446` Button Function body diagrams (`0x3f7b..0x3f83`)."""
    BODY_BG     = 33
    LEADER_LINE = 63
    HIGHLIGHT   = 80


def pic_ref(picture_id: int) -> int:
    """Encode a `picture_id` for a 12-byte `<3I` option/label record (`type = 3`)."""
    return ((picture_id & 0xFFFF) << 16) | 3


def icon_info_ref(picture_id: int) -> int:
    """Encode a `picture_id` for Button Function item-info records (`type = 0x0c`)."""
    return ((picture_id & 0xFFFF) << 16) | 0x0C


def choice_pic_entry(picture_id: int) -> bytes:
    """Pack a 16-byte `<4I` multi-choice icon entry (`{0xffff, 7, 7, pic_id}`)."""
    return struct.pack('<4I', 0xFFFF, 7, 7, picture_id & 0xFFFF)


def type11_header(width: int, height: int, stream_type: int = 11) -> int:
    """Build the 32-bit OSD Type-11 / Type-3 stream header word."""
    if not (1 <= width <= 4096 and 1 <= height <= 1024):
        raise ValueError(f'Invalid OSD picture dimensions: {width}x{height}')
    return (height - 1) | ((width - 1) << 12) | ((stream_type & 0xFF) << 24)


def parse_type11_header(hdr: int) -> tuple[int, int, int]:
    """Unpack `(width, height, stream_type)` from a 32-bit OSD stream header word."""
    height = (hdr & 0x3FF) + 1
    width = ((hdr >> 12) & 0xFFF) + 1
    stype = (hdr >> 24) & 0xFF
    return width, height, stype


def encode_type11(
    pixels: bytes | Sequence[int],
    width: int,
    height: int,
    stream_type: int = 11,
    *,
    clamp_rows: bool = True,
) -> bytes:
    """Encode an 8-bit indexed image (`width * height` pixels) into an OM-3 OSD Type-11 stream.

    Format:
      - `+0..+3`: `<I` header `(h - 1) | ((w - 1) << 12) | (11 << 24)`
      - `+4..`:   `<Q` words, each packing five 12-bit tokens `((pal_idx << 4) | (run_len - 1))`
                  in bits `0..59` (`run_len` in `1..16`; clamped at row boundaries when `clamp_rows=True`).
    """
    raw = bytes(pixels)
    total = width * height
    if len(raw) != total:
        raise ValueError(f'Expected {total} pixels for {width}x{height}, got {len(raw)}')

    tokens: list[int] = []
    i = 0
    while i < total:
        val = raw[i]
        if clamp_rows:
            row_rem = width - (i % width)
            max_run = min(16, row_rem, total - i)
        else:
            max_run = min(16, total - i)
        run = 1
        while run < max_run and raw[i + run] == val:
            run += 1
        tokens.append(((val & 0xFF) << 4) | (run - 1))
        i += run

    out = bytearray(struct.pack('<I', type11_header(width, height, stream_type)))
    for k in range(0, len(tokens), 5):
        chunk = tokens[k : k + 5]
        word = 0
        for j, tok in enumerate(chunk):
            word |= (tok & 0xFFF) << (12 * j)
        out.extend(struct.pack('<Q', word))
    return bytes(out)


def decode_type11(stream: bytes) -> tuple[int, int, bytes]:
    """Decode an OM-3 OSD Type-11 (or Type-3) RLE stream back into `(width, height, pixels)`."""
    if len(stream) < 4 or (len(stream) - 4) % 8 != 0:
        raise ValueError(f'Invalid Type-11 stream length: {len(stream)} bytes')
    hdr, = struct.unpack_from('<I', stream, 0)
    width, height, stype = parse_type11_header(hdr)
    if stype not in (3, 11):
        raise ValueError(f'Unsupported OSD stream type {stype:#x} (expected 3 or 11)')

    target = width * height
    out = bytearray()
    for pos in range(4, len(stream), 8):
        word, = struct.unpack_from('<Q', stream, pos)
        for j in range(5):
            if len(out) >= target:
                break
            tok = (word >> (12 * j)) & 0xFFF
            pal_idx = (tok >> 4) & 0xFF
            run_len = (tok & 0xF) + 1
            rem = target - len(out)
            out.extend([pal_idx] * min(run_len, rem))
    if len(out) != target:
        raise ValueError(f'Decoded {len(out)} pixels, expected {target} ({width}x{height})')
    return width, height, bytes(out)


def pack_nibble4(pixels: bytes | Sequence[int], width: int | None = None) -> bytes:
    """Pack 4-bit palette indices (`0..15`), low nibble first (`fl_mk` / `fl_sp` format)."""
    if width is not None and width % 2 != 0:
        raise ValueError(f'pack_nibble4 requires even width, got {width}')
    raw = bytearray(pixels)
    if len(raw) % 2 != 0:
        raw.append(0)
    return bytes((raw[i] & 0x0F) | ((raw[i + 1] & 0x0F) << 4) for i in range(0, len(raw), 2))


def unpack_nibble4(packed: bytes) -> bytes:
    """Unpack low-nibble-first 4-bit glyph data back into 1-byte-per-pixel indices."""
    out = bytearray(2 * len(packed))
    for i, b in enumerate(packed):
        out[2 * i] = b & 0x0F
        out[2 * i + 1] = (b >> 4) & 0x0F
    return bytes(out)


@dataclass(frozen=True)
class PictureDesc:
    """24-byte Genifa OSD Picture Descriptor (`<6H3I`)."""
    width: int
    height: int
    size: int
    payload_ptr: int
    fmt: int = 14
    depth: int = 8
    flags: int = 0

    def to_bytes(self) -> bytes:
        ptr = self.payload_ptr
        if 0x60000000 <= ptr < 0x80000000:
            ptr += 0x40000000   # Hardware OSD DMA bypasses CPU D-cache; enforce uncached alias
        if ptr < 0xa0000000 or ptr % 4 != 0:
            raise ValueError(f'PictureDesc payload_ptr must be 4B-aligned uncached (>=0xa0000000): {ptr:#x}')
        return struct.pack(
            '<6H3I',
            self.fmt, self.width, self.height, self.depth, 0, 0,
            self.size, ptr, self.flags,
        )

    @classmethod
    def from_bytes(cls, data: bytes, offset: int = 0) -> 'PictureDesc':
        fmt, w, h, depth, _, _, size, ptr, flags = struct.unpack_from('<6H3I', data, offset)
        return cls(width=w, height=h, size=size, payload_ptr=ptr, fmt=fmt, depth=depth, flags=flags)
