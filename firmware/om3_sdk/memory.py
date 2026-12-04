"""OM-3 Firmware Memory Map, Extension Section Budgets & MN103E Assembly Safety Auditor.

Encapsulates:
  - `SECTION_SPECS`: Exact bounds, capacities, and cold-boot `SEC_READY` constraints for
    `.fb_runtime`, `.ext1`..`.ext13`, and `xblock` (`GUIDES.BIN <= 16,448 B` malloc pool limit).
  - `SectionBudgetAnalyzer`: Computes byte utilization and headroom from a `build.py` output directory.
  - `AssemblySafetyAuditor`: Catches subtle MN103E GAS & real-silicon E147 pitfalls before flashing:
      1. Bare numeric `call 0x...` / `jmp 0x...` (encoded PC-relative by GAS instead of absolute!).
      2. Invalid `clr a0..a3` opcode (MN10300 only supports `clr d0..d3`; use `mov 0, aN`).
      3. Reading VSC `CTRL3 (+0x08)` (`0x9bb88008` / `0x9bb90008`) as an active-channel gate (bit 0 is 0 on real silicon!).
      4. `btst 0, <reg>` (MN103E `btst` immediate is a bitmask, NOT a bit index; `0` is always false!).
      5. 32-bit `mov (EYE_WORD)` / `mov (0xa32c1c30)` instead of `movbu` (upper bytes hold `0x0300` on real silicon!).
      6. Hook site byte/overlap drift against stock `main.bin`.
"""
from __future__ import annotations
from dataclasses import dataclass
from pathlib import Path
import re
from typing import Iterable, Mapping

GUIDES_MALLOC_CEILING = 16448  # Camera's malloc pool threshold (`gd_load` dynamic xblock container)
MAIN_CODE_RANGE = (0x60021020, 0x62020FE0)
COMP2_CODE_RANGE = (0x50000000, 0x50040000)


@dataclass(frozen=True)
class SectionSpec:
    """Linker extension section or container ceiling in OM-3 firmware."""
    name: str
    bin_filename: str
    start_addr: int
    end_addr: int
    cold_boot_safe: bool
    description: str

    @property
    def max_bytes(self) -> int:
        return self.end_addr - self.start_addr


SECTION_SPECS: tuple[SectionSpec, ...] = (
    SectionSpec('.fb_runtime', 'fb_runtime.bin', 0x6031F000, 0x60357000, True,  'Section-1 runtime extension (Film Box art & UI)'),
    SectionSpec('.ext1',       'ext1.bin',       0x6031E910, 0x6031F000, True,  'Section-1 tail (cold-boot safe trampolines)'),
    SectionSpec('.ext2',       'ext2.bin',       0x607187A8, 0x60718800, False, 'Section-2 tail'),
    SectionSpec('.ext3',       'ext3.bin',       0x6081FE10, 0x6081FFFC, False, 'Section-3 tail'),
    SectionSpec('.ext4',       'ext4.bin',       0x60A8F088, 0x60A8F800, False, 'Section-4 tail'),
    SectionSpec('.ext5',       'ext5.bin',       0x60ADB5B0, 0x60ADB7F0, False, 'Section-5 tail'),
    SectionSpec('.ext6',       'ext6.bin',       0x60F49590, 0x60F497F0, False, 'Section-6 original tail (requires SEC_READY & 0x20)'),
    SectionSpec('.ext7',       'ext7.bin',       0x6164AFD0, 0x6164B000, False, 'Section-7 tail'),
    SectionSpec('.ext8',       'ext8.bin',       0x617E45F0, 0x617E47F0, False, 'Section-8 tail'),
    SectionSpec('.ext9',       'ext9.bin',       0x619A9670, 0x619A97F0, False, 'Section-9 tail (readout tables)'),
    SectionSpec('.ext10',      'ext10.bin',      0x61AA4300, 0x61AA47F0, False, 'Section-10 tail'),
    SectionSpec('.ext11',      'ext11.bin',      0x60F49800, 0x60F59800, False, 'Section-6 GX2 +64 KiB extension'),
    SectionSpec('.ext12',      'ext12.bin',      0x60F59800, 0x60F99800, False, 'Section-6 GX3 +256 KiB extension (near capacity!)'),
    SectionSpec('.ext13',      'ext13.bin',      0x60FAC000, 0x6103F000, False, 'Section-6 GX4 primary reserve (+588 KiB after CV_WRK)'),
    SectionSpec('GUIDES.BIN',  'GUIDES.BIN',     0x00000000, GUIDES_MALLOC_CEILING, False, 'Dynamic xblock + wheel guides (16,448 B malloc limit)'),
)


@dataclass(frozen=True)
class SectionUsage:
    spec: SectionSpec
    used_bytes: int

    @property
    def free_bytes(self) -> int:
        return self.spec.max_bytes - self.used_bytes

    @property
    def pct_used(self) -> float:
        return (100.0 * self.used_bytes / self.spec.max_bytes) if self.spec.max_bytes else 0.0

    @property
    def status(self) -> str:
        if self.used_bytes > self.spec.max_bytes:
            return 'OVERFLOW'
        if self.pct_used >= 95.0 or self.free_bytes < 256:
            return 'TIGHT'
        return 'OK'


class SectionBudgetAnalyzer:
    """Analyzes binary section utilization across all OM-3 firmware extension regions."""

    def __init__(self, usages: Iterable[SectionUsage]):
        self.usages = tuple(usages)

    @classmethod
    def from_build_dir(cls, build_dir: str | Path) -> 'SectionBudgetAnalyzer':
        bdir = Path(build_dir)
        usages: list[SectionUsage] = []
        for spec in SECTION_SPECS:
            f = bdir / spec.bin_filename
            if f.is_file():
                usages.append(SectionUsage(spec=spec, used_bytes=f.stat().st_size))
        return cls(usages)

    def format_table(self) -> str:
        lines = [
            f'{"Section":<12} {"Range":<23} {"Used":>9} {"Max":>9} {"Free":>9} {"Use%":>7}  {"Status"}',
            '-' * 82,
        ]
        for u in self.usages:
            rng = (
                f'0x{u.spec.start_addr:08x}..0x{u.spec.end_addr:08x}'
                if u.spec.start_addr
                else f'<= {u.spec.max_bytes:,} B pool'
            )
            lines.append(
                f'{u.spec.name:<12} {rng:<23} {u.used_bytes:>9,} {u.spec.max_bytes:>9,} '
                f'{u.free_bytes:>9,} {u.pct_used:>6.1f}%  {u.status}'
            )
        return '\n'.join(lines)


@dataclass(frozen=True)
class AsmAuditIssue:
    severity: str   # 'ERROR' or 'WARN'
    code: str
    file: str
    line: int
    snippet: str
    message: str


class AssemblySafetyAuditor:
    """Static safety checks for MN103E GAS sources and hook patch tables."""

    _BLOCK_COMMENT_RE = re.compile(r'/\*.*?\*/', re.S)
    _BARE_BRANCH_RE = re.compile(r'\b(?:call|jmp)\s+0x[0-9a-fA-F]+\b')
    _BTST_ZERO_RE = re.compile(r'\bbtst\s+(?:0x0+|0)\s*,')
    _CLR_ADDR_RE = re.compile(r'\bclr\s+a[0-3]\b', re.I)
    _VSC_CTRL3_RE = re.compile(r'\b0x9bb[89][80]008\b', re.I)
    _EYE_WORD_32_RE = re.compile(r'\bmov\s+\(\s*(?:EYE_WORD|0xa32c1c30)\s*\)\s*,', re.I)

    @classmethod
    def scan_text(cls, text: str, filename: str = '<memory>') -> list[AsmAuditIssue]:
        issues: list[AsmAuditIssue] = []
        cleaned = cls._BLOCK_COMMENT_RE.sub(lambda m: '\n' * m.group(0).count('\n'), text)
        for ln_no, raw_ln in enumerate(cleaned.splitlines(), 1):
            code_part = raw_ln.split('#')[0]
            if cls._BARE_BRANCH_RE.search(code_part):
                issues.append(AsmAuditIssue(
                    severity='ERROR',
                    code='ERR_BARE_CALL_JMP',
                    file=filename,
                    line=ln_no,
                    snippet=raw_ln.strip(),
                    message='Bare numeric call/jmp is assembled PC-relative by mn10300 GAS; declare a linker symbol instead.',
                ))
            if cls._CLR_ADDR_RE.search(code_part):
                issues.append(AsmAuditIssue(
                    severity='ERROR',
                    code='ERR_CLR_ADDR_REG',
                    file=filename,
                    line=ln_no,
                    snippet=raw_ln.strip(),
                    message='MN10300 has no `clr aN` opcode (only `clr d0..d3`); use `mov 0, aN` instead.',
                ))
            if cls._VSC_CTRL3_RE.search(code_part):
                issues.append(AsmAuditIssue(
                    severity='ERROR',
                    code='ERR_VSC_CTRL3_GATE',
                    file=filename,
                    line=ln_no,
                    snippet=raw_ln.strip(),
                    message='Never read VSC CTRL3 (0x9bb88008/0x9bb90008) bit 0 on E147 silicon; use DMAEN (+0x60) + movbu (EYE_WORD).',
                ))
            if cls._BTST_ZERO_RE.search(code_part):
                issues.append(AsmAuditIssue(
                    severity='WARN',
                    code='WARN_BTST_ZERO_MASK',
                    file=filename,
                    line=ln_no,
                    snippet=raw_ln.strip(),
                    message='MN103E `btst IMM, reg` takes a bitmask (not bit index); `btst 0, reg` is always Z=1 (use `btst 1, reg` for bit 0).',
                ))
            if cls._EYE_WORD_32_RE.search(code_part):
                issues.append(AsmAuditIssue(
                    severity='WARN',
                    code='WARN_EYE_WORD_32BIT',
                    file=filename,
                    line=ln_no,
                    snippet=raw_ln.strip(),
                    message='EYE_WORD (0xa32c1c30) upper bytes hold 0x0300 on real OM-3 silicon; use `movbu (EYE_WORD), d0` for TFT/EVF checks.',
                ))
        # Structural real-silicon check for vsc_dma_entry: never mask stock OSD bits (`and -8, d1` / `and -16, d1`)
        # in vsc_dma_entry without an `IMG1 (0x20)` guard (`btst 0x20, d1`), which would truncate early `d1=0x04/0x07` to 0x00!
        m_dma = re.search(r'(?m)^vsc_dma_entry:\s*([\s\S]*?)^vsc_dma_stock_cont:', text)
        if m_dma:
            body = m_dma.group(1)
            body_clean = '\n'.join(
                re.sub(r'/\*.*?\*/', '', ln).split('//')[0].split('#')[0]
                for ln in body.splitlines()
            )
            if re.search(r'\band\s+-(8|16)\s*,\s*d1\b', body_clean) and not re.search(r'\bbtst\s+(0x20|32)\s*,\s*d1\b', body_clean):
                issues.append(AsmAuditIssue(
                    severity='ERROR',
                    code='ERR_VSC_DMA_ZERO_MASK',
                    file=filename,
                    line=text[:m_dma.start()].count('\n') + 1,
                    snippet='vsc_dma_entry: and -8/-16, d1 without btst 0x20, d1',
                    message='Masking OSD bits in vsc_dma_entry without `btst 0x20, d1` truncates early cold-boot `d1=0x04/0x07` to 0x00 and causes a real-silicon bootloop.',
                ))
        return issues

    @classmethod
    def scan_directory(cls, root_dir: str | Path, suffixes: tuple[str, ...] = ('.s', '.inc')) -> list[AsmAuditIssue]:
        root = Path(root_dir)
        issues: list[AsmAuditIssue] = []
        for path in sorted(root.rglob('*')):
            if path.is_file() and path.suffix in suffixes:
                rel = str(path.relative_to(root)).replace('\\', '/')
                txt = path.read_text(encoding='utf-8', errors='ignore')
                issues.extend(cls.scan_text(txt, filename=rel))
        return issues

    @staticmethod
    def verify_hooks_against_main(
        hooks: Mapping[str, tuple[int, bytes]],
        main_bytes: bytes | bytearray | memoryview,
        base_addr: int = MAIN_CODE_RANGE[0],
    ) -> list[str]:
        """Verifies every `.hook_*` site matches stock `main.bin` bytes and has no address overlap."""
        errors: list[str] = []
        spans: list[tuple[int, int, str]] = []
        mv = memoryview(main_bytes)
        for name, (addr, expected) in sorted(hooks.items(), key=lambda kv: kv[1][0]):
            off = addr - base_addr
            if off < 0 or off + len(expected) > len(mv):
                errors.append(f'{name}: address 0x{addr:08x} outside main.bin')
                continue
            actual = bytes(mv[off : off + len(expected)])
            if actual != expected:
                errors.append(f'{name} @ 0x{addr:08x}: stock bytes {actual.hex()} != expected {expected.hex()}')
            if spans and addr < spans[-1][1]:
                prev_lo, prev_hi, prev_name = spans[-1]
                errors.append(f'{name} (0x{addr:08x}) overlaps {prev_name} (0x{prev_lo:08x}..0x{prev_hi:08x})')
            spans.append((addr, addr + len(expected), name))
        return errors
