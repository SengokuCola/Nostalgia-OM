"""OM-3 Persistent Settings Store (`M`) Map, UTF-16LE Asm Encoder & ID Namespace Auditor."""
from __future__ import annotations
from dataclasses import dataclass
from pathlib import Path
import re

# Camera settings store `M` in RAM (saved natively to S-NVRAM on return to shooting & power-off)
M_BASE_C = 0x62920700
M_BASE_U = 0xa2920700
SS_BASE_C = 0x6295d700   # Start of next store region (+0x3D000); tail +0x3C000..+0x3CFFF is ours


@dataclass(frozen=True)
class StoreSlot:
    name: str
    magic: bytes
    offset_in_m: int
    version: int
    length: int

    @property
    def cached_addr(self) -> int:
        return M_BASE_C + self.offset_in_m

    @property
    def uncached_addr(self) -> int:
        return M_BASE_U + self.offset_in_m

    @property
    def magic_u32(self) -> int:
        assert len(self.magic) == 4
        return int.from_bytes(self.magic, 'little')


# Full persisted tail map in Store M (+0x3A000 .. +0x3FFFF; stock OM-3 ends at +0x39465):
OM3U_SLOT = StoreSlot('User Films, Edits & Bundles', b'OM3U', 0x3A000, version=1,  length=3912)
OM3C_SLOT = StoreSlot('Per-Mode Film Choices',       b'OM3C', 0x3B000, version=2,  length=64)
OM3R_SLOT = StoreSlot('RGB Curves Live & Per-Mode',  b'OM3R', 0x3B100, version=2,  length=3348)
OM3K_SLOT = StoreSlot('Cached CURVES.BIN Copy',      b'OM3K', 0x3BE20, version=1,  length=432)
OM3I_SLOT = StoreSlot('Screen Info Masks',           b'OM3I', 0x3C000, version=1,  length=40)
OM3M_SLOT = StoreSlot('Custom Menu & UI Config',     b'OM3M', 0x3C100, version=12, length=88)
OM3S_SLOT = StoreSlot('Per-Mode Full COLOR Sets',    b'OM3S', 0x3D000, version=1,  length=12288)

ALL_STORE_M_SLOTS: tuple[StoreSlot, ...] = (
    OM3U_SLOT, OM3C_SLOT, OM3R_SLOT, OM3K_SLOT, OM3I_SLOT, OM3M_SLOT, OM3S_SLOT,
)


def encode_utf16le_asm(label: str, text: str, comment: str | None = None) -> str:
    """Format a NUL-terminated UTF-16LE `.hword` line for `st_get` tables in MN103E GAS."""
    units: list[str] = []
    for ch in text:
        cp = ord(ch)
        if 0x20 <= cp <= 0x7E and ch not in ("'", '\\'):
            units.append(f"'{ch}'")
        else:
            units.append(f'0x{cp:04x}')
    units.append('0')
    tail = f'  /* {comment or text} */'
    return f'{label}: .hword ' + ', '.join(units) + tail


@dataclass(frozen=True)
class IdRange:
    namespace: str    # 'string' (st_get), 'picture' (ic_get), or 'setting' (sl_get/si_sv)
    name: str
    start: int
    end: int          # exclusive
    source: str


class IdNamespaceAuditor:
    """Audits custom String IDs (`st_get`), Picture IDs (`ic_get`), and Virtual Setting IDs
    across `firmware/src/` to prevent silent ID collisions (e.g. `FB_TITLE` vs `ST_MF_FL0`)."""

    @staticmethod
    def known_ranges(sy: dict[str, int]) -> list[IdRange]:
        ranges: list[IdRange] = []
        # 1. st_get custom UTF-16 string namespace (0x7f00..0x7fff)
        if 'ST_MF_SPLIT' in sy and 'ST_MF_END' in sy:
            ranges.append(IdRange('string', 'ST_MF_*', sy['ST_MF_SPLIT'], sy['ST_MF_END'], 'mfmenu.inc'))
        if 'FB_TITLE' in sy:
            ranges.append(IdRange('string', 'FB_TITLE', sy['FB_TITLE'], sy['FB_TITLE'] + 1, 'filmbox.s'))
        if 'CR_ST0' in sy:
            ranges.append(IdRange('string', 'CR_ST0..2', sy['CR_ST0'], sy['CR_ST0'] + 3, 'crop.s'))
        for single in ('ST_OFF_ZH', 'ST_ON_ZH', 'ST_FWV'):
            if single in sy:
                ranges.append(IdRange('string', single, sy[single], sy[single] + 1, 'editor.s'))
        if 'ST_VIG' in sy and 'ST_CRS' in sy:
            ranges.append(IdRange('string', 'ST_VIG..ST_CRS', sy['ST_VIG'], sy['ST_CRS'] + 1, 'editor.s'))
        if 'ST_F0' in sy:
            ranges.append(IdRange('string', 'ST_F0..19', sy['ST_F0'], sy['ST_F0'] + 20, 'editor.s'))
        if 'ST_N0' in sy:
            ranges.append(IdRange('string', 'ST_N0..19', sy['ST_N0'], sy['ST_N0'] + 20, 'editor.s'))
        if 'ST_DC0' in sy:
            ranges.append(IdRange('string', 'ST_DC0..ST_DF19', sy['ST_DC0'], sy['ST_DC0'] + 28, 'editor.s'))

        # 2. Virtual setting IDs (0x7d00..0x7dff)
        if 'SIB' in sy and 'SI_N' in sy:
            ranges.append(IdRange('setting', 'SIB', sy['SIB'], sy['SIB'] + sy['SI_N'], 'screeninfo.inc'))
        if 'MFB' in sy and 'MF_N' in sy:
            ranges.append(IdRange('setting', 'MFB', sy['MFB'], sy['MFB'] + sy['MF_N'], 'mfmenu.inc'))

        return ranges

    @classmethod
    def assert_no_collisions(cls, sy: dict[str, int]) -> list[IdRange]:
        ranges = cls.known_ranges(sy)
        by_ns: dict[str, list[IdRange]] = {}
        for r in ranges:
            by_ns.setdefault(r.namespace, []).append(r)
        conflicts: list[str] = []
        for ns, items in by_ns.items():
            ordered = sorted(items, key=lambda x: (x.start, x.end))
            for a, b in zip(ordered, ordered[1:]):
                if a.end > b.start:
                    conflicts.append(
                        f'[{ns}] {a.name} ({a.start:#x}..{a.end - 1:#x}, {a.source}) '
                        f'overlaps {b.name} ({b.start:#x}..{b.end - 1:#x}, {b.source})'
                    )
        if conflicts:
            raise AssertionError('Custom ID namespace collision(s) detected:\n  ' + '\n  '.join(conflicts))
        return ranges

    @staticmethod
    def scan_mfmenu_strings(mfmenu_s_path: str | Path) -> dict[str, str]:
        """Extract all static `mf_s_*` UTF-16LE string literals from `mfmenu.s` for build-time glyph checks."""
        text = Path(mfmenu_s_path).read_text(encoding='utf-8')
        out: dict[str, str] = {}
        for m in re.finditer(r'^(mf_s_\w+):\s*\.hword\s+([^\n/*]+)', text, flags=re.M):
            label = m.group(1)
            tokens = [t.strip() for t in m.group(2).split(',') if t.strip()]
            chars: list[str] = []
            for tok in tokens:
                if tok == '0':
                    break
                if tok.startswith("'") and tok.endswith("'") and len(tok) == 3:
                    chars.append(tok[1])
                else:
                    chars.append(chr(int(tok, 0)))
            out[label] = ''.join(chars)
        return out
