"""OM-3 Stock Settings Store, Validator Table (`0x6061912c`) & Facade Vtable (`0x60e57474`).

Reverse-engineered data structures from OM-3 firmware 1.1 (`E147`):
  - `SettingId`: Named stock `sid` constants (exposure, buttons, dial, wheels, tone, MF, video).
  - `CADUCEUS_VIRTUAL_SID_BLOCKS`: Custom virtual `sid` namespaces (`0x7d00..0x7ef3`).
  - `FACADE_VTABLE_METHODS`: The 56-word GUI Settings Facade vtable at `0x60e57474` (`CALLS`/`rets`).
  - `StockSettingsInspector`: Parses all 1,712 validator records at `0x6061912c` (`20 B` each)
    to extract exact allowed option lists from `main.bin`, plus the `sid -> NVRAM key` table at `0x6062555c`.
"""
from __future__ import annotations
from dataclasses import dataclass
from enum import IntEnum
from pathlib import Path
import struct

MAIN_BASE_ADDR = 0x60021020
VALIDATOR_TABLE_ADDR = 0x6061912C
VALIDATOR_RECORD_COUNT = 1712
VALIDATOR_RECORD_SIZE = 20

SID_TO_PROP_KEY_TABLE = 0x6062555C
SID_TO_PROP_KEY_COUNT = 252
LOW_LEVEL_PROP_GETTER = 0x60063380

FACADE_VTABLE_ADDR = 0x60E57474
FACADE_VTABLE_WORDS = 56
FACADE_SINGLETON_PTR = 0x60369ACC
FACADE_GET_INSTANCE = 0x60B8696A


class SettingId(IntEnum):
    """Reverse-engineered OM-3 stock setting IDs (`sid`)."""
    METERING             = 1
    EXP_COMP             = 2
    ISO                  = 6
    SHARPNESS            = 7
    CONTRAST             = 8
    FLASH_MODE           = 16
    MOVIE_FLAG           = 44
    FN_BUTTON            = 47
    REC_BUTTON           = 48
    ISO_BUTTON           = 49
    ARROW_UP             = 50
    ARROW_DOWN           = 51
    ARROW_LEFT           = 52
    ARROW_RIGHT          = 53
    DIAL_COLOR           = 54
    DIAL_MONO            = 55
    LFN_BUTTON           = 56
    SHADING_COMP         = 61
    AF_TARGET            = 85
    CUSTOM_WB_KELVIN     = 107
    PASM_MODE            = 109
    PICTURE_MODE         = 111
    NOISE_FILTER         = 143
    IMAGE_STABILIZER     = 157
    ARROW_PAD_MODE       = 158
    SCP_ACTIVE_ITEM      = 261
    STILL_ASPECT         = 269
    MF_ASSIST_MAGNIFY    = 283
    AF_MODE              = 289
    MF_ASSIST_PEAKING    = 566
    DELETE_BUTTON_STILLS = 570
    DIAL_CRT             = 571
    STILL_QUALITY        = 861
    PIC_FAMILY           = 897   # Active Picture Mode family: 898=Standard, 899=ART, 900=CRT, 901=COLOR, 988=MONO
    PIC_FAMILY_NORMAL    = 898   # Standard Picture Modes (0=i-Enhance, 1=Vivid, 2=Natural, 3=Muted, 4=Portrait, 5=Mono, ...)
    PIC_FAMILY_ART       = 899   # Art Filters (31 modes)
    PIC_FAMILY_CRT       = 900   # Color Creator (pm 21)
    SELECTED_COLOR_SLOT  = 901   # COLOR 1..4 (54/55/56/64) & Virtual Films (FV0..FV0+19 = 100..119)
    PIC_FAMILY_MONO      = 988   # MONO 1..4
    SILENT_MODE          = 1222
    DELETE_BUTTON_MOVIE  = 1276
    LFN_BUTTON_MOVIE     = 1291
    AEL_AFL_BUTTON       = 1292
    WHITE_BALANCE        = 1578  # Real OM-3 codes: 0=AWB, 6=Daylight, 7=Shade, 8=Cloudy, 1=Tungsten, 3=Fluorescent
    SUBJECT_DETECTION    = 1712
    MF_ASSIST_INDICATOR  = 1892
    AF_ON_BUTTON         = 1964
    DIAL_ART             = 1966
    WHEEL_CURSOR_C1      = 2197
    WHEEL_CURSOR_C2      = 2198
    WHEEL_CURSOR_C3      = 2199
    WHEEL_CURSOR_C4      = 2200
    DRIVE_MODE           = 3265
    ROW_RESET_5052       = 5052
    PM_ROW_COLOR_WHEEL   = 5397
    PM_ROW_HI_SHADOW     = 5398
    PM_ROW_SHADING       = 5399
    PM_ROW_FILM_GRAIN    = 5400


# Direct NVRAM property keys accessed via `0x60063380` outside the 0..251 `sid` table
DIRECT_NVRAM_KEYS: dict[str, int] = {
    'WB_AWB_AB_GM_BASE': 7401,     # 7401 / 7417 / 7433 / 7449
    'SHARPNESS':         0x8119,
    'WB_PRESET_AB':      0x84F9,
    'SHADING_COMP':      0x8C21,
    'WB_PRESET_GM':      0x9679,
    'NOISE_FILTER':      0x9719,
    'COLOR_CREATOR_1_4': 0xF6B1,
    'PM_SHADING_LEVEL':  0xF7C9,
}


@dataclass(frozen=True)
class VirtualSidBlock:
    """Custom virtual `sid` block intercepted by Nostalgia-OM / Caduceus."""
    symbol: str
    start_sid: int
    count: int
    description: str

    @property
    def end_sid(self) -> int:
        return self.start_sid + self.count - 1


CADUCEUS_VIRTUAL_SID_BLOCKS: tuple[VirtualSidBlock, ...] = (
    VirtualSidBlock('SIB', 0x7D00, 96, 'Screen Info custom visibility ticks (3 pages x 32 slots)'),
    VirtualSidBlock('MFB', 0x7D80, 11, 'MF Assist, Cyber Card, Film Filter/Switch, Shift, Wind, Theme & HUD'),
    VirtualSidBlock('GRB', 0x7E00, 4,  'COLOR 1..4 Grain Strength'),
    VirtualSidBlock('NRB', 0x7E10, 4,  'COLOR 1..4 Noise Reduction'),
    VirtualSidBlock('VFB', 0x7E20, 4,  'COLOR 1..4 Vignette / Shading Fix'),
    VirtualSidBlock('BKB', 0x7E30, 4,  'COLOR 1..4 Blacks'),
    VirtualSidBlock('WHB', 0x7E40, 4,  'COLOR 1..4 Whites'),
    VirtualSidBlock('ABB', 0x7E50, 4,  'COLOR 1..4 WB Amber-Blue shift'),
    VirtualSidBlock('GMB', 0x7E60, 4,  'COLOR 1..4 WB Green-Magenta shift'),
    VirtualSidBlock('FLB', 0x7E70, 4,  'COLOR 1..4 Film Simulation slot'),
    VirtualSidBlock('GSB', 0x7E80, 4,  'COLOR 1..4 Film Grain slider'),
    VirtualSidBlock('SZB', 0x7E90, 4,  'COLOR 1..4 Grain Size'),
    VirtualSidBlock('GLB', 0x7EA0, 4,  'COLOR 1..4 Glow / Clarity'),
    VirtualSidBlock('FRB', 0x7EB0, 4,  'COLOR 1..4 Frame / Border'),
    VirtualSidBlock('WGB', 0x7EC0, 4,  'COLOR 1..4 WB 2D Grid'),
    VirtualSidBlock('HLB', 0x7ED0, 4,  'COLOR 1..4 Halation'),
    VirtualSidBlock('TBB', 0x7EE0, 4,  'COLOR 1..4 Tone Balance'),
    VirtualSidBlock('BWB', 0x7EF0, 4,  'COLOR 1..4 Blacks / Whites 2D Grid'),
)


@dataclass(frozen=True)
class FacadeMethodSpec:
    """Entry in the 56-word GUI Settings Facade vtable (`0x60e57474`, `CALLS`/`rets` ABI)."""
    index: int
    name: str
    stock_target: int
    hook_symbol: str | None
    signature: str

    @property
    def vtable_addr(self) -> int:
        return FACADE_VTABLE_ADDR + 4 * self.index


FACADE_VTABLE_METHODS: tuple[FacadeMethodSpec, ...] = (
    FacadeMethodSpec(1,  'SetValue',         0x60B8781F, 'si_sv',  '(this=d0, sid=d1, val=(12,sp)) -> d0 (rets)'),
    FacadeMethodSpec(3,  'GetValue',         0x60B86DE7, 'cv_get', '(this=d0, sid=d1, out_ptr=(12,sp)) -> d0 (rets)'),
    FacadeMethodSpec(7,  'GetCount',         0x60B86E09, 'sl_cnt', '(this=d0, sid=d1, out_cnt=(12,sp)) -> d0 (rets)'),
    FacadeMethodSpec(8,  'GetValueByIndex',  0x60B87031, 'sl_vbi', '(this=d0, sid=d1, idx=(12,sp), out=(16,sp)) -> d0 (rets)'),
    FacadeMethodSpec(10, 'IsSelectable',     0x60B86A01, 'sl_sel', '(this=d0, sid=d1, ...) -> d0 (rets)'),
    FacadeMethodSpec(18, 'CustomModeAssign', 0x60B8764C, 'cm_asg', '(this=d0, slot=d1) -> d0 (rets)'),
    FacadeMethodSpec(19, 'CustomModeReset',  0x60B86AAF, 'cm_rst', '(this=d0, slot=d1) -> d0 (rets)'),
    FacadeMethodSpec(20, 'CustomModeRecall', 0x60B871F3, 'cm_rcl', '(this=d0, slot=d1) -> d0 (rets)'),
    FacadeMethodSpec(39, 'GetDefault',       0x60B86E44, 'si_dfl', '(this=d0, sid=d1, out_ptr=(12,sp)) -> d0 (rets)'),
)


@dataclass(frozen=True)
class ValidatorRecord:
    """20-byte entry from the stock settings validator table at `0x6061912c`."""
    record_addr: int
    sid: int
    attr: int
    list_ptr: int
    alt_ptr: int
    byte_len: int
    elem_size: int
    sub_kind: int
    val_kind: int
    pad: int


@dataclass(frozen=True)
class SettingInspection:
    """Combined reverse-engineered view of a stock `sid`."""
    sid: int
    name: str | None
    nvram_prop_key: int | None
    validator: ValidatorRecord | None
    allowed_values: tuple[int, ...] | None


class StockSettingsInspector:
    """Inspects OM-3's 1,712 stock validator records and `sid -> NVRAM key` mappings."""

    def __init__(self, main_bytes: bytes | bytearray | memoryview, base_addr: int = MAIN_BASE_ADDR):
        self.main = memoryview(main_bytes)
        self.base = base_addr
        self.end = base_addr + len(self.main)
        self.all_records: tuple[ValidatorRecord, ...] = ()
        self._records: dict[int, ValidatorRecord] = {}
        self._records_by_sid: dict[int, list[ValidatorRecord]] = {}
        self._parse_validators()

    @classmethod
    def from_stock_firmware(cls, stock_bin_path: str | Path) -> 'StockSettingsInspector':
        from oe_container import parse
        comps = parse(Path(stock_bin_path).read_bytes())
        return cls(comps[0]['dec'], base_addr=MAIN_BASE_ADDR)

    def _off(self, addr: int) -> int:
        return addr - self.base

    def _parse_validators(self) -> None:
        base_off = self._off(VALIDATOR_TABLE_ADDR)
        raw_list: list[ValidatorRecord] = []
        for i in range(VALIDATOR_RECORD_COUNT):
            rec_addr = VALIDATOR_TABLE_ADDR + i * VALIDATOR_RECORD_SIZE
            sid, attr, lptr, aptr, blen, esz, sub, typ, pad = struct.unpack_from(
                '<HHIIHHBBH', self.main, base_off + i * VALIDATOR_RECORD_SIZE
            )
            rec = ValidatorRecord(
                record_addr=rec_addr,
                sid=sid,
                attr=attr,
                list_ptr=lptr,
                alt_ptr=aptr,
                byte_len=blen,
                elem_size=esz,
                sub_kind=sub,
                val_kind=typ,
                pad=pad,
            )
            raw_list.append(rec)
            self._records.setdefault(sid, rec)
            self._records_by_sid.setdefault(sid, []).append(rec)
        self.all_records = tuple(raw_list)

    @property
    def validator_count(self) -> int:
        return len(self.all_records)

    @property
    def unique_sid_count(self) -> int:
        return len(self._records)

    def validator(self, sid: int) -> ValidatorRecord | None:
        return self._records.get(sid)

    def validators(self, sid: int) -> tuple[ValidatorRecord, ...]:
        return tuple(self._records_by_sid.get(sid, ()))

    def nvram_prop_key(self, sid: int) -> int | None:
        if 0 <= sid < SID_TO_PROP_KEY_COUNT:
            addr = SID_TO_PROP_KEY_TABLE + 4 * sid
            if self.base <= addr <= self.end - 4:
                key = struct.unpack_from('<I', self.main, self._off(addr))[0]
                return key if key != 0 else None
        return None

    def allowed_values(self, sid: int) -> tuple[int, ...] | None:
        rec = self._records.get(sid)
        if rec is None or rec.elem_size == 0 or rec.byte_len == 0 or rec.byte_len % rec.elem_size != 0:
            return None
        if not (self.base <= rec.list_ptr and rec.list_ptr + rec.byte_len <= self.end):
            return None
        cnt = rec.byte_len // rec.elem_size
        off = self._off(rec.list_ptr)
        if rec.elem_size in (1, 2, 4):
            fmt_ch = {1: 'B', 2: 'H', 4: 'I'}[rec.elem_size]
            return struct.unpack_from(f'<{cnt}{fmt_ch}', self.main, off)
        if rec.val_kind == 6 and rec.elem_size >= 4:
            if self.base <= rec.alt_ptr and rec.alt_ptr + 4 * cnt <= self.end:
                return struct.unpack_from(f'<{cnt}I', self.main, self._off(rec.alt_ptr))
            return tuple(struct.unpack_from('<I', self.main, off + k * rec.elem_size)[0] for k in range(cnt))
        return None

    def inspect(self, sid: int) -> SettingInspection:
        try:
            name: str | None = SettingId(sid).name
        except ValueError:
            name = None
        return SettingInspection(
            sid=sid,
            name=name,
            nvram_prop_key=self.nvram_prop_key(sid),
            validator=self.validator(sid),
            allowed_values=self.allowed_values(sid),
        )
