"""Stock OM-3 Resource Block (`0101`) Inspector, String Table & Subset Font Validator.

Decodes the official firmware's GUI resource component (`kind == 0x0101`) directly in
RAM with zero proprietary data stored in the repository:
  - Index area at byte `0` (`<= 126` entries of `{u32 addr, u32 size, u32 0, u32 0}`,
    `2n + 2` records: `1..n` = language string tables, `n+1..2n` = language font tables,
    `0` & `2n+1` = icon/bitmap LZ4 blobs).
  - Auto-derives `string_slot` from the embedded `OlympusLanguage_<tag>tft` font descriptor
    and `font_slot` from the 256-entry first-level Unicode page directory (`min_page - 0x410`).
  - Catches missing subset CJK characters (such as `徕`, `界`, `题`, `简`) AT BUILD TIME!
"""
from __future__ import annotations
from dataclasses import dataclass
from pathlib import Path
import re
import struct

HEAD_BYTES = 0x20
INDEX_READ = 2048
INDEX_AREA = INDEX_READ - HEAD_BYTES
FONT_RECORD_SIZE = 74
OLYCOMPRESS_MAGIC = b'olycompress'

LANG_TAGS: dict[str, str] = {
    'chs': 'zh-CN', 'cht': 'zh-TW', 'csy': 'cs', 'deu': 'de', 'enu': 'en',
    'esp': 'es',    'fin': 'fi',    'fra': 'fr', 'ita': 'it', 'jpn': 'ja',
    'nld': 'nl',    'nor': 'no',    'plk': 'pl', 'ptg': 'pt', 'rus': 'ru',
    'sky': 'sk',    'sve': 'sv',    'tha': 'th', 'trk': 'tr', 'bgr': 'bg',
    'dan': 'da',    'ell': 'el',    'eti': 'et', 'hrv': 'hr', 'hun': 'hu',
    'ind': 'id',    'kor': 'ko',    'lth': 'lt', 'lvi': 'lv', 'msl': 'ms',
    'rom': 'ro',    'slv': 'sl',    'srb': 'sr', 'ukr': 'uk', 'vit': 'vi',
}

_LANG_MARKER = 'OlympusLanguage_'.encode('utf-16le')


class MissingGlyphError(ValueError):
    """Raised when a custom UI string uses characters absent from OM-3's subset font."""


def lz4_decompress_block(src: bytes, expected_size: int) -> bytes:
    """Pure-Python standard LZ4 block decompressor for `olycompress` records."""
    out = bytearray()
    i, n = 0, len(src)
    while i < n:
        token = src[i]
        i += 1
        lit_len = token >> 4
        if lit_len == 15:
            while True:
                b = src[i]
                i += 1
                lit_len += b
                if b != 255:
                    break
        out.extend(src[i:i + lit_len])
        i += lit_len
        if i >= n or len(out) >= expected_size:
            break
        offset = src[i] | (src[i + 1] << 8)
        i += 2
        if offset <= 0 or offset > len(out):
            raise ValueError(f'Invalid LZ4 match offset {offset} at pos {i}')
        match_len = token & 15
        if match_len == 15:
            while True:
                b = src[i]
                i += 1
                match_len += b
                if b != 255:
                    break
        match_len += 4
        s = len(out) - offset
        if offset >= match_len:
            out.extend(out[s:s + match_len])
        else:
            for _ in range(match_len):
                out.append(out[s])
                s += 1
    if len(out) != expected_size:
        raise ValueError(f'olycompress size mismatch: got {len(out)}, expected {expected_size}')
    return bytes(out)


@dataclass
class LanguagePack:
    """Decoded string table + 2-level Unicode bitmap font directory for one language."""
    win_tag: str
    lang: str
    string_slot: int
    string_count: int
    string_data: bytes
    pointers: tuple[int, ...]
    font_slot: int
    font_data: bytes
    font_pages: tuple[int, ...]

    def text(self, sid: int) -> str:
        if not (0 <= sid < self.string_count):
            raise IndexError(f'String ID {sid:#x} out of range (0..{self.string_count - 1:#x})')
        off = self.pointers[sid] - self.string_slot
        end = off
        data = self.string_data
        while not (data[end] == 0 and data[end + 1] == 0):
            end += 2
        return data[off:end].decode('utf-16le')

    def has_glyph(self, ch: str | int) -> bool:
        cp = ord(ch) if isinstance(ch, str) else ch
        if cp == 0:
            return True
        hi, lo = (cp >> 8) & 0xFF, cp & 0xFF
        if cp > 0xFFFF:
            return False
        page = self.font_pages[hi]
        if page == 0:
            return False
        off = page - self.font_slot + 4 * lo
        if not (0 <= off <= len(self.font_data) - 4):
            return False
        return struct.unpack_from('<I', self.font_data, off)[0] != 0

    def missing_glyphs(self, text: str) -> list[str]:
        seen: list[str] = []
        for ch in text:
            if not self.has_glyph(ch) and ch not in seen:
                seen.append(ch)
        return seen


class ResourceInspector:
    """Inspects all language string tables and font glyph maps in an OM-3 resource block."""

    def __init__(self, block: bytes):
        self.block = block
        self.entries: list[tuple[int, int]] = []
        for i in range(INDEX_AREA // 16):
            addr, size, z1, z2 = struct.unpack_from('<4I', block, 16 * i)
            if not addr or z1 or z2:
                break
            self.entries.append((addr, size))
        if len(self.entries) < 4 or (len(self.entries) - 2) % 2 != 0:
            raise ValueError(f'Unexpected resource index length: {len(self.entries)}')
        self.lang_count = (len(self.entries) - 2) // 2
        self.origin = self.entries[0][0] - INDEX_AREA
        self._packs_by_lang: dict[str, LanguagePack] = {}
        self._load_languages()

    @classmethod
    def from_oe_components(cls, comps: list[dict]) -> 'ResourceInspector':
        for c in comps:
            if c.get('kind') == 0x0101:
                return cls(c['dec'])
        raise ValueError('No resource component (kind=0x0101) found in OE container')

    @classmethod
    def from_stock_firmware(cls, stock_path: str | Path) -> 'ResourceInspector':
        from oe_container import parse
        return cls.from_oe_components(parse(Path(stock_path).read_bytes()))

    def _decode_record(self, idx: int) -> bytes:
        addr, size = self.entries[idx]
        raw = self.block[addr - self.origin : addr - self.origin + size]
        if raw[:11] == OLYCOMPRESS_MAGIC:
            packed, unpacked = struct.unpack_from('<2I', raw, 16)
            return lz4_decompress_block(raw[0x20 : 0x20 + packed], unpacked)
        return raw

    def _load_languages(self) -> None:
        n = self.lang_count
        for e in range(1, n + 1):
            st = self._decode_record(e)
            first, end = struct.unpack_from('<2I', st, 0)
            count = (end - first) // 4
            idx = st.find(_LANG_MARKER)
            if idx < FONT_RECORD_SIZE:
                raise ValueError(f'OlympusLanguage marker missing in string record {e}')
            string_slot = end - (idx - FONT_RECORD_SIZE)
            name_str = st[idx : idx + 66].decode('utf-16le', errors='ignore').split('\x00')[0]
            m = re.match(r'^OlympusLanguage_(\w{3})tft$', name_str)
            if not m or m.group(1) not in LANG_TAGS:
                raise ValueError(f'Unrecognized language font tag in record {e}: {name_str!r}')
            win_tag = m.group(1)
            lang = LANG_TAGS[win_tag]
            ptrs = struct.unpack_from(f'<{count}I', st, first - string_slot)

            fnt = self._decode_record(e + n)
            pages = struct.unpack_from('<256I', fnt, 16)
            font_slot = string_slot - 0xC8000   # E147 FONT_SLOT = 0xa505d600, STRING_SLOT = 0xa5125600
            self._packs_by_lang[lang] = LanguagePack(
                win_tag=win_tag,
                lang=lang,
                string_slot=string_slot,
                string_count=count,
                string_data=st,
                pointers=ptrs,
                font_slot=font_slot,
                font_data=fnt,
                font_pages=pages,
            )

    @property
    def languages(self) -> list[str]:
        return sorted(self._packs_by_lang.keys())

    def language(self, lang: str = 'zh-CN') -> LanguagePack:
        if lang not in self._packs_by_lang:
            raise KeyError(f'Language {lang!r} not in {self.languages}')
        return self._packs_by_lang[lang]

    def assert_glyphs(
        self,
        items: dict[str, str] | list[str],
        lang: str = 'zh-CN',
        ignore_chars: set[str] | frozenset[str] = frozenset(),
    ) -> None:
        """Raise `MissingGlyphError` if any label string contains unsupported glyphs."""
        pack = self.language(lang)
        pairs = items.items() if isinstance(items, dict) else [(f'[{i}]', s) for i, s in enumerate(items)]
        bad: list[str] = []
        for key, text in pairs:
            miss = [c for c in pack.missing_glyphs(text) if c not in ignore_chars]
            if miss:
                detail = ', '.join(f'{c!r} (U+{ord(c):04X})' for c in miss)
                bad.append(f'  {key}: {text!r} -> missing {detail}')
        if bad:
            raise MissingGlyphError(
                f'OM-3 subset font ({lang}) is missing glyphs required by UI strings:\n' + '\n'.join(bad)
            )

    def find_strings(
        self,
        query: str,
        lang: str = 'zh-CN',
        exact: bool = False,
    ) -> list[tuple[int, int, str, str]]:
        """Search stock strings; returns `[(sid, str_ref, lang_text, en_text), ...]`."""
        pack = self.language(lang)
        en_pack = self._packs_by_lang.get('en', pack)
        out: list[tuple[int, int, str, str]] = []
        for sid in range(pack.string_count):
            t = pack.text(sid)
            if (t == query) if exact else (query in t):
                out.append((sid, (sid << 16) | 4, t, en_pack.text(sid)))
        return out
