"""Declarative OM-3 Menu & Picker Table Builder (Top-Level Tab Pages, Sub-Pages, `0x42` Pickers).

Encapsulates the 7 linked Genifa binary structures required to add a custom setting row
and its option picker screen to any OM SYSTEM OM-3 (firmware 1.1 / E147) menu page:
  1. Row Order Array (`u16[]` setting IDs):
     - Sub-page style (`MF Assist`, mode `0x11a`): descriptor `{0x11a, ord_ptr, count}`
     - Top-level tab page style:                   descriptor `{count << 16, ord_ptr}`
  2. Label & Help Records (`12 B`: `<3I` = `{key, str_ref, obj_ptr}`):
     - `str_ref = (string_id << 16) | 4`, `obj_ptr = TAB_ROW_OBJ (0x615806c4)` on top-level pages
  3. Value-List Mapping (`8 B`: `<2HI` = `{setting_id, count, vals_ptr}`):
     - Page descriptor (`28 B`): `{n_lbl, labels_ptr, helps_ptr, n_val, vals_ptr, n_val, vals_ptr}`
     - Note: on stock pages that mix `[SUB]` and `[VAL]` rows, `n_val < n_lbl`; custom picker rows
       increment both `n_lbl` and `n_val` independently from their respective stock counts.
  4. OK-Key Action Table (`24 B`: `<6I` = `{1, setting_id, 0, 8, g8_id, 0}`):
     - Descriptor `{acts_ptr, n_act}`; `n_act` may differ from `n_lbl` and increments independently.
  5. G8 Route Link Table (`24 B`: `<6I` = `{g8_id, 0x3b, setting_id, 0x42, picker_key, 0}`):
     - Descriptor `0x615cc938` (`{g8_ptr, 416 + custom_count}`), stock base `0x615c540c`
  6. Target `0x42` Picker Screen Table (`36 B`: `<9I`):
     - `{picker_key, title_ptr, val_count, vals_ptr, helps_ptr, MF_PLAY, 0, 0, 0}`
     - Patched at `0x611f7f37` (u32 table ptr) and `0x611f7f48` (u8 total count `96 + custom_count`).
"""
from __future__ import annotations
from dataclasses import dataclass
import struct
from typing import Callable

# Stock OM-3 string references (`(sid << 16) | 4`)
STOCK_OFF_REF = 0x05b40004   # sid 0x05b4 = "关" / "Off"
STOCK_ON_REF  = 0x00c60004   # sid 0x00c6 = "开" / "On"

# Stock OM-3 Genifa handler objects
MF_OBJ      = 0x6158aeb4
MF_ONOFF    = 0x6158b0c8
TAB_ROW_OBJ = 0x615806c4
CP_OBJ      = TAB_ROW_OBJ    # backward-compatible alias
MF_POBJ     = 0x61574870
MF_PLAY     = 0x61576be4
MF_PONOFF   = 0x61574d9c

# Stock OM-3 v1.1 sub-page descriptor addresses (AF -> 7. MF -> MF Assist, mode 0x11a)
MF_ASSIST_REC_DESC   = 0x6158f15c
MF_ASSIST_STOCK_RECS = 0x6158ddf4
MF_ASSIST_ORD_DESC   = 0x61529d24
MF_ASSIST_STOCK_ORD  = 0x6152982a
MF_ASSIST_ACT_DESC   = 0x6150f6a4
MF_ASSIST_STOCK_ACTS = 0x6150c5bc

# Legacy aliases for Cam2 -> 1. Computational Modes
CP_ORD_DESC     = 0x61529544
CP_STOCK_ORD    = 0x615293dc
CP_PAGE_DESC    = 0x61587bd0
CP_STOCK_LABELS = 0x615873a0
CP_STOCK_HELPS  = 0x61586a10
CP_STOCK_VALS   = 0x615864c0
CP_ACT_DESC     = 0x6150fcb0
CP_STOCK_ACTS   = 0x6150d60c

PICKER_PTR_SITE   = 0x611f7f37
PICKER_CNT_SITE   = 0x611f7f48
PICKER_STOCK_BASE = 0x6037bedc
PICKER_STOCK_CNT  = 96

G8_DESC_HDR   = 0x615cc934
G8_DESC_PTR   = 0x615cc938
G8_STOCK_BASE = 0x615c540c
G8_STOCK_CNT  = 416


@dataclass(frozen=True)
class TabPageDesc:
    """Verified stock OM-3 v1.1 top-level tab page descriptor bundle."""
    name: str
    page_id: int
    sym_prefix: str
    ord_desc: int
    stock_ord: int
    stock_ord_n: int
    page_desc: int
    stock_labels: int
    stock_helps: int
    stock_vals: int
    stock_vals_n: int
    act_desc: int
    stock_acts: int
    stock_acts_n: int


# Verified stock OM-3 (E147 v1.1) top-level menu pages
PAGE_CAM1_PICMODE = TabPageDesc(
    name='Cam1 -> 2. Picture Mode/WB (影像风格/WB)',
    page_id=0xcc,
    sym_prefix='pm',
    ord_desc=0x6152950c,
    stock_ord=0x6152938c,
    stock_ord_n=7,
    page_desc=0x61587b0c,
    stock_labels=0x615871c0,
    stock_helps=0x61586830,
    stock_vals=0x615863c0,
    stock_vals_n=5,
    act_desc=0x6150fbb4,
    stock_acts=0x6150d3b4,
    stock_acts_n=5,
)

PAGE_CAM1_DRIVE = TabPageDesc(
    name='Cam1 -> 7. Drive Mode (驱动模式)',
    page_id=0xd1,
    sym_prefix='drv',
    ord_desc=0x61529534,
    stock_ord=0x615293c6,
    stock_ord_n=6,
    page_desc=0x61587b98,
    stock_labels=0x6158731c,
    stock_helps=0x6158698c,
    stock_vals=0x61586480,
    stock_vals_n=3,
    act_desc=0x6150fc68,
    stock_acts=0x6150d54c,
    stock_acts_n=6,
)

PAGE_CAM2_COMP = TabPageDesc(
    name='Cam2 -> 1. Computational Modes (计算拍摄模式)',
    page_id=0xd3,
    sym_prefix='cp',
    ord_desc=0x61529544,
    stock_ord=0x615293dc,
    stock_ord_n=6,
    page_desc=0x61587bd0,
    stock_labels=0x615873a0,
    stock_helps=0x61586a10,
    stock_vals=0x615864c0,
    stock_vals_n=6,
    act_desc=0x6150fcb0,
    stock_acts=0x6150d60c,
    stock_acts_n=6,
)

PAGE_CAM2_OTHER = TabPageDesc(
    name='Cam2 -> 2. Other Shooting Functions (其它拍摄功能)',
    page_id=0xd4,
    sym_prefix='ot',
    ord_desc=0x6152954c,
    stock_ord=0x615293e8,
    stock_ord_n=5,
    page_desc=0x61587bec,
    stock_labels=0x615873e8,
    stock_helps=0x61586a58,
    stock_vals=0x615864f0,
    stock_vals_n=4,
    act_desc=0x6150fcd4,
    stock_acts=0x6150d69c,
    stock_acts_n=3,
)

PAGE_GEAR_INFO = TabPageDesc(
    name='Gear -> 4. Information (信息 / EVF类型)',
    page_id=0xe9,
    sym_prefix='inf',
    ord_desc=0x615295f4,
    stock_ord=0x615294aa,
    stock_ord_n=6,
    page_desc=0x61587e38,
    stock_labels=0x615878a4,
    stock_helps=0x61586f14,
    stock_vals=0x61586708,
    stock_vals_n=3,
    act_desc=0x6150ffc8,
    stock_acts=0x6150dc84,
    stock_acts_n=5,
)


def str_ref(string_id: int) -> int:
    """Encode a `st_get` string ID into a Genifa `{u16 kind=4, u16 sid}` u32 reference."""
    return ((string_id & 0xFFFF) << 16) | 4


def pack_label_recs(pairs: list[tuple[int, int]], obj_ptr: int) -> bytes:
    """Pack `12 B` `{key_or_val, str_ref, obj_ptr}` records."""
    return b''.join(struct.pack('<3I', k, sref, obj_ptr) for k, sref in pairs)


@dataclass(frozen=True)
class CustomSettingSpec:
    """Declarative specification for one custom menu setting + `0x42` picker screen."""
    setting_id: int               # e.g. MFB + idx
    title_ref: int                # str_ref(ST_MF_...)
    picker_key: int               # e.g. 0x63 + idx
    g8_id: int                    # e.g. 0x380 + idx
    picker_val_count: int         # number of options in picker (2 for On/Off)
    picker_vals_ptr: int          # MF_PONOFF or symbol address of picker value records
    cp_vals_sym: str | None = None      # symbol name for top-level tab row value list (None if sub-page row)
    cp_val_count: int | None = None     # displayed row value count on tab page (defaults to picker_val_count)


class MenuPatcher:
    """Patches OM-3 sub-pages (`MF Assist`), any top-level tab page, `0x42` Pickers, and `g8` route tables."""

    def __init__(
        self,
        m: bytearray,
        o: Callable[[int], int],
        sy: dict[str, int],
        put_fn: Callable[[str, str, bytes], None],
    ):
        self.m = m
        self.o = o
        self.sy = sy
        self.put = put_fn

    def _u32(self, addr: int, n: int = 1) -> tuple[int, ...]:
        return struct.unpack_from(f'<{n}I', self.m, self.o(addr))

    def patch_mf_assist(self, split_spec: CustomSettingSpec, ofs_spec: CustomSettingSpec, ofs_vals_sym: str) -> None:
        assert self._u32(MF_ASSIST_REC_DESC, 3) == (0x20, MF_ASSIST_STOCK_RECS, 3), hex(MF_ASSIST_REC_DESC)
        assert (
            self._u32(MF_ASSIST_ORD_DESC, 3) == (0x11a, MF_ASSIST_STOCK_ORD, 3)
            and struct.unpack_from('<3H', self.m, self.o(MF_ASSIST_STOCK_ORD)) == (283, 566, 1892)
        )
        mf_stock = bytes(self.m[self.o(MF_ASSIST_STOCK_RECS) : self.o(MF_ASSIST_STOCK_RECS) + 36 * 3])
        mf_new = (
            struct.pack('<9I', split_spec.setting_id, split_spec.title_ref, MF_OBJ, MF_ONOFF, 2, 0, MF_OBJ, 0, 0) +
            struct.pack('<9I', ofs_spec.setting_id, ofs_spec.title_ref, MF_OBJ, self.sy[ofs_vals_sym],
                        ofs_spec.picker_val_count, 0, MF_OBJ, 0, 0)
        )
        self.put('mf_recs', 'mf_recs_end', mf_stock + mf_new)
        struct.pack_into('<2I', self.m, self.o(MF_ASSIST_REC_DESC) + 4, self.sy['mf_recs'], 5)

        self.put('mf_ord', 'mf_ord_end', struct.pack('<5H', 283, 566, 1892, split_spec.setting_id, ofs_spec.setting_id))
        struct.pack_into('<2I', self.m, self.o(MF_ASSIST_ORD_DESC) + 4, self.sy['mf_ord'], 5)

        assert self._u32(MF_ASSIST_ACT_DESC, 2) == (MF_ASSIST_STOCK_ACTS, 3)
        act_stock = bytes(self.m[self.o(MF_ASSIST_STOCK_ACTS) : self.o(MF_ASSIST_STOCK_ACTS) + 24 * 3])
        act_new = (
            struct.pack('<6I', 1, split_spec.setting_id, 0, 8, split_spec.g8_id, 0) +
            struct.pack('<6I', 1, ofs_spec.setting_id,   0, 8, ofs_spec.g8_id,   0)
        )
        self.put('mf_acts', 'mf_acts_end', act_stock + act_new)
        struct.pack_into('<2I', self.m, self.o(MF_ASSIST_ACT_DESC), self.sy['mf_acts'], 5)

    def patch_tab_page(self, page: TabPageDesc, specs: list[CustomSettingSpec]) -> None:
        """Append custom setting rows to any stock OM-3 top-level tab page cleanly."""
        if not specs:
            return
        k = len(specs)
        p = page.sym_prefix
        total_ord = page.stock_ord_n + k
        total_val = page.stock_vals_n + k
        total_act = page.stock_acts_n + k

        assert self._u32(page.ord_desc, 2) == (page.stock_ord_n << 16, page.stock_ord), (page.name, hex(page.ord_desc))
        assert self._u32(page.page_desc, 7) == (
            page.stock_ord_n, page.stock_labels, page.stock_helps,
            page.stock_vals_n, page.stock_vals,
            page.stock_vals_n, page.stock_vals,
        ), (page.name, hex(page.page_desc))
        assert self._u32(page.act_desc, 2) == (page.stock_acts, page.stock_acts_n), (page.name, hex(page.act_desc))

        ord_stock = bytes(self.m[self.o(page.stock_ord) : self.o(page.stock_ord) + 2 * page.stock_ord_n])
        ord_new = struct.pack(f'<{k}H', *(s.setting_id for s in specs))
        self.put(f'{p}_ord', f'{p}_ord_end', ord_stock + ord_new)
        struct.pack_into('<2I', self.m, self.o(page.ord_desc), total_ord << 16, self.sy[f'{p}_ord'])

        lbl_stock = bytes(self.m[self.o(page.stock_labels) : self.o(page.stock_labels) + 12 * page.stock_ord_n])
        lbl_new = pack_label_recs([(s.setting_id, s.title_ref) for s in specs], TAB_ROW_OBJ)
        self.put(f'{p}_labels', f'{p}_labels_end', lbl_stock + lbl_new)

        hlp_stock = bytes(self.m[self.o(page.stock_helps) : self.o(page.stock_helps) + 12 * page.stock_ord_n])
        self.put(f'{p}_helps', f'{p}_helps_end', hlp_stock + lbl_new)

        val_stock = bytes(self.m[self.o(page.stock_vals) : self.o(page.stock_vals) + 8 * page.stock_vals_n])
        val_new = b''.join(
            struct.pack(
                '<2HI',
                s.setting_id,
                s.cp_val_count if s.cp_val_count is not None else s.picker_val_count,
                self.sy[s.cp_vals_sym],
            )
            for s in specs
        )
        self.put(f'{p}_vals', f'{p}_vals_end', val_stock + val_new)
        struct.pack_into(
            '<7I', self.m, self.o(page.page_desc),
            total_ord, self.sy[f'{p}_labels'], self.sy[f'{p}_helps'],
            total_val, self.sy[f'{p}_vals'], total_val, self.sy[f'{p}_vals'],
        )

        act_stock = bytes(self.m[self.o(page.stock_acts) : self.o(page.stock_acts) + 24 * page.stock_acts_n])
        act_new = b''.join(struct.pack('<6I', 1, s.setting_id, 0, 8, s.g8_id, 0) for s in specs)
        self.put(f'{p}_acts', f'{p}_acts_end', act_stock + act_new)
        struct.pack_into('<2I', self.m, self.o(page.act_desc), self.sy[f'{p}_acts'], total_act)

    def patch_computational_modes(self, cp_specs: list[CustomSettingSpec]) -> None:
        """Backward-compatible helper for patching `Cam2 -> 1. Computational Modes`."""
        self.patch_tab_page(PAGE_CAM2_COMP, cp_specs)

    def patch_pickers_and_g8(self, all_specs: list[CustomSettingSpec]) -> None:
        n_custom = len(all_specs)
        ptitles = b''.join(struct.pack('<2I', s.title_ref, MF_POBJ) for s in all_specs)
        self.put('mf_ptitles', 'mf_ptitles_end', ptitles)

        phelps_chunks: list[bytes] = []
        help_offsets: list[int] = []
        cur_help_off = 0
        for s in all_specs:
            help_offsets.append(cur_help_off)
            chunk = pack_label_recs([(k, s.title_ref) for k in range(s.picker_val_count)], MF_POBJ)
            phelps_chunks.append(chunk)
            cur_help_off += len(chunk)
        self.put('mf_phelps', 'mf_phelps_end', b''.join(phelps_chunks))

        assert (
            struct.unpack_from('<I', self.m, self.o(PICKER_PTR_SITE))[0] == PICKER_STOCK_BASE
            and self.m[self.o(PICKER_CNT_SITE) - 1 : self.o(PICKER_CNT_SITE) + 2] == b'\xaa\x60\xd4'
        )
        pk_stock = bytes(self.m[self.o(PICKER_STOCK_BASE) : self.o(PICKER_STOCK_BASE) + 36 * PICKER_STOCK_CNT])
        pk_new = b''.join(
            struct.pack(
                '<9I',
                s.picker_key,
                self.sy['mf_ptitles'] + 8 * idx,
                s.picker_val_count,
                s.picker_vals_ptr,
                self.sy['mf_phelps'] + help_offsets[idx],
                MF_PLAY,
                0, 0, 0,
            )
            for idx, s in enumerate(all_specs)
        )
        self.put('mf_pickers', 'mf_pickers_end', pk_stock + pk_new)
        struct.pack_into('<I', self.m, self.o(PICKER_PTR_SITE), self.sy['mf_pickers'])
        assert PICKER_STOCK_CNT + n_custom <= 255
        self.m[self.o(PICKER_CNT_SITE)] = PICKER_STOCK_CNT + n_custom

        assert self._u32(G8_DESC_HDR, 3) == (8, G8_STOCK_BASE, G8_STOCK_CNT)
        g8_stock = bytes(self.m[self.o(G8_STOCK_BASE) : self.o(G8_STOCK_BASE) + 24 * G8_STOCK_CNT])
        g8_new = b''.join(
            struct.pack('<6I', s.g8_id, 0x3b, s.setting_id, 0x42, s.picker_key, 0)
            for s in all_specs
        )
        self.put('mf_g8', 'mf_g8_end', g8_stock + g8_new)
        struct.pack_into('<2I', self.m, self.o(G8_DESC_PTR), self.sy['mf_g8'], G8_STOCK_CNT + n_custom)
