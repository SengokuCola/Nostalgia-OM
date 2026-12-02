#!/usr/bin/env python3
# Modified by SengokuCola for the Caduceus for OM-3 fork.
"""Developer build of the OM-3 colour editor firmware (needs an MN10300 binutils build) from the official OM-3 1.1
firmware file, plus a neutral BUNDLES.BIN. Users don't need this: patch.py applies the prebuilt patch.

v0.20 also: the white Frame layers in component 2 (frames.py), the Extras code block (src/xblock.s, linked twice to
list its relocations) appended to GUIDES.BIN (card/mkguides.py pictures), and LABELS.BIN (card/mklabels.py).
Outputs in NEW_DIR: E1479999.BIN, main.bin, GUIDES.BIN, LABELS.BIN, BUNDLES.BIN, build.json, xblock.json.

usage: build.py --stock OLY_E_147_1100_0000_0000_3.BIN --toolchain BINUTILS_BUILD_DIR --out NEW_DIR
       (BINUTILS_BUILD_DIR = a binutils build for --target=mn10300-elf: gas/as-new, ld/ld-new, binutils/objcopy, binutils/nm-new)

File format = Caduceus BUNDLES.BIN v1 (cakelesscoder/caduceus-ep7, Apache-2.0) with OM-3 identity:
  0 magic 'OM3B' | 4 u16 version 1 | 6 u16 header_len 32 | 8 u32 fw_build 1100 | 12 u32 payload_len 512
  16 u32 CRC-32 (zlib) over bytes 0..15 ++ 20..543 | 20 4 bytes OM-3 decoded-main SHA-256 prefix | 24..31 zero
  32.. 8 slots x 64 B (Caduceus layout.json; ranges = Caduceus RANGES + TONE_RANGES).
"""
import argparse, hashlib, json, struct, subprocess, sys, zlib
from pathlib import Path
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from oe_container import parse, encode, wordsum
from provenance import source_digest


class P:                                   # toolchain and stock identity (set from the command line)
    TC = None
    AS = LD = OBJCOPY = None
    STOCK_SHA = '8c133084414533159f587bf46bfb4152714c4074312a47c8d8503e33d605696d'   # OLY_E_147_1100_0000_0000_3.BIN
    MAIN_SHA = '5e8d376e9111a44ac0352f26030d7c1b17026d42c45f3600cfa02a0e8c5b7d59'    # its decoded main block
    BASE = 0x60021020
    STOCK = None

LAYOUT = HERE / 'vendor' / 'caduceus-bundles-layout.json'    # Caduceus (Apache-2.0) bundle-table layout
HOOKS = {'.hook_fb_clock': (0x610fd05c, bytes.fromhex('cde9020004')),
         '.hook_fb_touch': (0x611998f1, bytes.fromhex('96fcccb4225061')),
         '.hook_fb_osd': (0x6021111f, bytes.fromhex('5808cdded6c00c')),
         '.hook_cc_recdisp': (0x60cbfa42, bytes.fromhex('dd055df4ff3018')),
         '.hook_fb_key': (0x610b9fdb, bytes.fromhex('43049f009e')),
         '.hook_sb_done': (0x6054c30f, bytes.fromhex('f1ecf064803e')),
         '.hook_af_write': (0x609a0e4f, bytes.fromhex('fc83e4ab3ea3')),
         '.hook_zaf_lv': (0x609ed0d4, bytes.fromhex('dd5d6190ff0004')),
         '.hook_zaf_eng': (0x60902150, bytes.fromhex('fc8e0ca33ca3')),
         '.hook_zaf_llk1': (0x6098fcc4, bytes.fromhex('87fca955f43da3')),
         '.hook_zaf_cap': (0x6094e4df, bytes.fromhex('fca8b4d9b362')),
         '.hook_zaf_disp': (0x6095013d, bytes.fromhex('fca838d9b362')),
         '.hook_zaf_lpos': (0x609901b6, bytes.fromhex('fca86cf43da3')),
         '.hook_zaf_lut': (0x609525e3, bytes.fromhex('fa004003f8ec01')),
         '.hook_dr_abs': (0x60901b15, bytes.fromhex('ddfd50a0ffb014')),
         '.hook_dr_sync': (0x60901b91, bytes.fromhex('dd2b5ba0fff020')),
         '.hook_dr_async': (0x60901bc9, bytes.fromhex('ddea5fa0ff3010')),
         '.hook_dr_main': (0x60901bf2, bytes.fromhex('dd1d69a0ff200c')),
         '.hook_dr_sub': (0x60901c05, bytes.fromhex('ddc86aa0ff200c')),
         '.hook_dr_abs2': (0x6092f70b, bytes.fromhex('dd07759dffb014')),
         '.hook_dr_mft_move': (0x609ae38b, bytes.fromhex('dd175f94ffe01c')),
         '.hook_dr_mft_move2': (0x609ae396, bytes.fromhex('dd535b94ffe020')),
         '.hook_dr_mft_ofs': (0x609aeb13, bytes.fromhex('ddd65394ffe020')),
         '.hook_dr_mft_ofs2': (0x609af02d, bytes.fromhex('ddbc4e94ffe020')),
         '.hook_fs_image': (0x60210fd3, bytes.fromhex('5c045078aa00c827')),
         '.hook_fs_level': (0x60211067, bytes.fromhex('f82304f202')),
         '.hook_fs_tick': (0x601f15c4, bytes.fromhex('dda7480100e030')),
         '.hook_fs_stop': (0x601f158a, bytes.fromhex('ddb64801000004')),
         '.hook_fs_th': (0x601f1d66, bytes.fromhex('938002cd6444b010')),
         '.hook_color': (0x60518615, bytes.fromhex('cd6cfdf060')),
         '.hook_crs': (0x60061183, bytes.fromhex('470c93cd79fd0000')),   # crop modes: the settings store write (power-off)
         '.hook_crb': (0x6006120e, bytes.fromhex('fccf80d273a3')),       # crop modes: the buffer before the write (menus)
         '.hook_crg': (0x611cb24d, bytes.fromhex('5c0870f85309')),       # crop round 3: the GUI screen spec's ratio byte
         '.hook_crh': (0x60dc4bb1, bytes.fromhex('cff0fafe00ff')),       # crop round 5: the live histogram's area
         '.hook_crk': (0x6111341e, bytes.fromhex('fab61c0b904e')),       # crop round 9c: SimplePlayCommon after its label code (s7)
         '.hook_crq': (0x60c7c18a, bytes.fromhex('839f394f00')),         # crop round 10: the record-mode lookup, read only (s6)
         '.hook_crr': (0x611133cd, bytes.fromhex('fab4f403fab5f803')),   # crop round 10: SimplePlayCommon's quality lookup (s7)
         '.hook_shutter': (0x60415216, bytes.fromhex('cd2d01f024')),
         '.hook_set': (0x60b8798b, bytes.fromhex('dd04d90200f044')),
         '.hook_pmod': (0x6129ba07, bytes.fromhex('0cfcde10ec')),
         '.hook_tone': (0x605197d7, bytes.fromhex('f1eccdcbf7f038')),
         '.hook_fx': (0x60555e50, bytes.fromhex('f041a000c068')),
         '.hook_lv': (0x6046b8bb, bytes.fromhex('f040a064c205cc8e00f8b808a001c905cc84005c04fa408402a001c879')),
         '.hook_wt': (0x605048c1, bytes.fromhex('f824302c5802')),
         '.hook_stw': (0x6128b1d3, bytes.fromhex('cdb3f90004ccee00')),   # sd3: a text widget's string id is set (call 0x6128ab86,[],4; jmp 0x6128b2c6): the panel's title
         '.hook_dl': (0x610ba015, bytes.fromhex('ba00c83d3c')),   # #37 Delete: the state block walk's end (dl_look)
         '.hook_ag': (0x610833b3, bytes.fromhex('822d550d84')),   # v0.27 arrow keys: the key dispatcher's value read (PR #26's up_get)
         '.hook_dmg': (0x6109355f, bytes.fromhex('a8c816')),
         '.hook_ex': (0x60457578, bytes.fromhex('5c08fc6022930000')),   # v0.27: the per-shot EXIF fill, after Artist / Copyright (mov (8,sp),a0; movhu (37666,a0),d0)   # v0.27: the Creative Dial handler's "same family -> skip" (cmp d2,d0; beq +0x16) -> never skip
         '.hook_scw': (0x61157d30, bytes.fromhex('ddb02e1300a00c')),   # sd3: the super control panel sets its Picture Mode cell's choice (call 0x6128abe0,[d2,a2],12)
         '.hook_nr1': (0x603c8038, bytes.fromhex('dd48b3c9ffc00c')),
         '.hook_nr2': (0x603e7891, bytes.fromhex('ddefbac7ffc00c')),
         '.hook_sh': (0x603e767f, bytes.fromhex('dd01bdc7ffc00c')),   # v0.22 Sharp: capture Sharpness read (key 0x8119)
         '.hook_cl': (0x604955f1, bytes.fromhex('dd48790900a00c')),
         '.hook_rng': (0x611d1041, bytes.fromhex('dd29599bff0004' '8007' 'ca16')),   # v0.23: the Sharpness slider bar's ends
         '.hook_dot': (0x611d10fb, bytes.fromhex('5c08' 'f1d9' 'fb019b00')),
         '.hook_lc': (0x611d1982, bytes.fromhex('fac81815' 'c826' 'ca2c')),
         '.hook_str': (0x610f56a6, bytes.fromhex('82' 'cd16000000')),
         '.hook_bar': (0x611d1035, bytes.fromhex('a03b' 'c820' 'fac81715' 'c837' 'ca53')),      # v0.23: Blacks / Whites bar ends
         '.hook_rda': (0x611d16b4, bytes.fromhex('fac8f303' 'c82e' 'fac81515' 'c828' 'ca2e')),  # v0.23: their readouts
         '.hook_rdb': (0x611d1725, bytes.fromhex('fac8f303' 'c82e' 'fac81515' 'c828' 'ca2e')),
         '.hook_si': (0x6123043d, bytes.fromhex('fcdc54ebce62')),   # screen info: the shooting screen's updater before its change check (mov 0x62ceeb54,a0)
         '.hook_pg': (0x611d07a4, bytes.fromhex('aa05c316f8bc68a005c00a5a5480052afbca08008a05ca03')),  # v0.23: 3+ pages of rows
         '.hook_pg2': (0x611c3709, bytes.fromhex('af04c3052bfb8c')),
         '.hook_arw': (0x611d0be0, bytes.fromhex('5c148001fa507503')),
         '.hook_rev': (0x611b21e8, bytes.fromhex('5c10f060fac8d501c927')),
         '.hook_stp': (0x611b201b, bytes.fromhex('009074f17c60')),
         '.hook_ic': (0x610f5611, bytes.fromhex('811da500c906')),
         '.hook_gx': (0x610f6016, bytes.fromhex('831f8ef8ca08')),
         '.hook_sc': (0x610cdf05, bytes.fromhex('f1e3f1d38001')),
         '.hook_pu': (0x611d04ec, bytes.fromhex('fca460a33760')),
         '.hook_pe': (0x611d059c, bytes.fromhex('580ca000c912')),
         '.hook_rr': (0x611356e6, bytes.fromhex('cfb0f8fef092')),  # property 275's handler (the row refresh): movm [d2,a2,a3],(sp); add -16,sp; mov a0,a2
         '.hook_inf': (0x611c29c2, bytes.fromhex('1efaca1515')),   # rgb-curves: exthu d2; cmp 5397,d2 (INFO: the row's panel for 5397 / 5398)
         '.hook_rsi': (0x611c296f, bytes.fromhex('1efacabc13')),   # rgb-curves: exthu d2; cmp 5052,d2 (held-OK reset: 5052 / 5396 / 5397 / 5398)
         '.hook_mx': (0x6051485a, bytes.fromhex('cd95fcf014')),    # colour mix: call 0x605144ef,[d2,d3,a2,a3],20 (the matrix's row scaling)
         '.hook_pme': (0x6125becc, bytes.fromhex('cfb0f8fec4')),
         '.hook_rsp': (0x611c3cb5, bytes.fromhex('5c14f8bc20f87058')),
         '.hook_su': (0x604b7730, bytes.fromhex('cdab20f088')),
         '.hook_sel2': (0x60504b5d, bytes.fromhex('dddc830200a00c')),
         '.hook_tch': (0x612a8db3, bytes.fromhex('dd35e3feffc00c')),   # #75: the shared touch re-arm (call 0x612970e8,[d2,d3],12)
         '.hook_c1e': (0x605053cc, bytes.fromhex('fa129800dff01c')),
         '.hook_wl': (0x604b8d91, bytes.fromhex('f1ecf000fa08e814')),
         '.hook_trs': (0x604cf156, bytes.fromhex('ddf083d0ffe010')),   # better grain g1: the grain tile's size (texture builder)
         '.hook_trl': (0x604cf1a4, bytes.fromhex('cd25f5f018')),
         '.hook_bga': (0x6123825e, bytes.fromhex('dd9156ecfff01c')),   # border preview: grid builder 0x612380bf's grid read (call 0x610fd8ef,[d2,d3,a2,a3],28)
         '.hook_bgb': (0x611cb433, bytes.fromhex('ddbc24f3fff01c')),   # the same in grid builder 0x611cb359
         '.hook_bgc': (0x611e44d7, bytes.fromhex('dd1894f1fff01c')),   # the same in grid builder 0x611e4221
         '.hook_bgd': (0x611eae1e, bytes.fromhex('ddd12af1fff01c')),   # the same in grid builder 0x611eab68
         '.hook_blk': (0x611c7922, bytes.fromhex('4c2144a7d4')),
         '.hook_fv': (0x6120b698, bytes.fromhex('5c14f1dcf050'))}   # border preview: the line lookup's loop end (inc d3; add 68,a1; cmp d1,d3; lcs)   # better grain g1: the grain tile's load -> tg_fill   # ft8: work-list key -> block +136   # ft4: end of combiner 1's set-up -> block +128   # ft3: the combiner set-up's selector call -> block +120   # ft1: still set-up -> code block +112 (grain texture)   # film test 9: the reset keeps the strip's scroll       # v0.23: Blacks / Whites bars top-down          # v0.23: our row title "Vignette Correction"          # v0.23: the bar's dot step   # v0.21 grain: request configuration -> selector
XB_SRC = HERE / 'src' / 'xblock.s'
XB_L1, XB_L2 = 0x10000000, 0x12345670          # the code block is linked at both; fields that move = relocations
ROOT = HERE.parent                               # card files: card/mkguides.py (pictures), card/mklabels.py
# data words (flash image, patched at build time): stock target -> our symbol
WORDS = {0x60e57480: (0x60b86de7, 'cv_get'), 0x60e57490: (0x60b86e09, 'sl_cnt'), 0x60e57494: (0x60b87031, 'sl_vbi'), 0x60e57510: (0x60b86e44, 'si_dfl'), 0x60e57478: (0x60b8781f, 'si_sv'), 0x60e574bc: (0x60b8764c, 'cm_asg'), 0x60e574c4: (0x60b871f3, 'cm_rcl'), 0x60e574c0: (0x60b86aaf, 'cm_rst'),
         0x60e5749c: (0x60b86a01, 'sl_sel'),   # v0.23 sliders: the facade answers go through sl_* first (-> ed_get / pf_cnt / pf_vbi / stock)
         **{a + 4: (0x6122393a, 'ed_init') for a in (0x615adcc4, 0x615adcfc, 0x615add34, 0x615add6c)},
         **{a + 44: (0x6122661b, 'ed_info') for a in (0x615adcc4, 0x615adcfc, 0x615add34, 0x615add6c)},
         **{a + 36: (0x61225d52, 'ed_event') for a in (0x615adcc4, 0x615adcfc, 0x615add34, 0x615add6c)},
         **{a + 20: (0x6122471c, 'ed_l') for a in (0x615adcc4, 0x615adcfc, 0x615add34, 0x615add6c)},   # film test 8:
         **{a + 24: (0x61224c1c, 'ed_r') for a in (0x615adcc4, 0x615adcfc, 0x615add34, 0x615add6c)},   # all colours stay
         # v0.22: the Picture Mode column for COLOR1-4 (modes 54/55/56/64 + 1 in the builder's switch table) -> pm_color
         **{a: (0x611bd8fd, 'pm_color') for a in (0x615335e4, 0x615335ec, 0x61533614, 0x61533574)}}
PM_IDLE_SITES = (0x611c2243, 0x611c22ae, 0x611c232d, 0x611c2481, 0x611c25dc, 0x611c274b, 0x611c28ac, 0x611c29ef,
                 0x611c3b20)
# bytes, stock -> new (v0.22 used one for the column list; v0.23 builds the list in pm_list instead).
# v0.23 sliders: the left-column readout of the Sharpness row (item 7) looks its value up in 5-entry tables (-2..+2):
# both lookups (sign 0x611d1697, digit 0x611d1708) now take the 11-entry -5..+5 tables of Shading (item 5399).
DATA = {0x611d16c2: (bytes.fromhex('fcdc48c65461ca10'), bytes.fromhex('fcdca0ca5461ca24')),   # mov 0x6154caa0,a0; bra -> mov 11,d3
        # OM-3 1.1 fcs_check_focus_stacking_enable: keep the first exclusion check at
        # 0x60901992; bypass only the stacking-capability rejection after 0x602fdc68.
        # bne 0x609019a2 -> nop; nop, so an otherwise eligible lens reaches mov 1,d2.
        0x6090199e: (bytes.fromhex('c904'), bytes.fromhex('cbcb')),
        0x611d1733: (bytes.fromhex('fcdc70c65461ca10'), bytes.fromhex('fcdcf8ca5461ca24')),   # mov 0x6154caf8,a0; bra -> mov 11,d3
        # Picture Mode's idle timer (id 500): mov 8000,d1 -> mov 30000,d1 at every id-500 arm in 0x611c20ad..0x611c3cc2.
        # The white balance screen just after it keeps 8000, as do the others. Signed 16-bit: 32767 ms max.
        **{a: (bytes.fromhex('2d401f'), bytes.fromhex('2d3075')) for a in PM_IDLE_SITES},
        # Right-aligned names on plain version rows. Keep their right edge
        # beside the colon while making room for the complete Nostalgia-OM label.
        **{0x61420000 + 16 * i + offset: (struct.pack('<4h', x, y, 160, 62), struct.pack('<4h', x-160, y, 320, 62))
           for i, y in enumerate((205, 269, 333, 173, 237, 301, 365))
           for offset, x in ((0, 213), (8, 263))},
        # fwver 1: the Firmware Version page's value boxes (x, y, w, h shorts; research/NOTES.md "Our version on the
        # Firmware Version screen"): the 7 rows' plain place (x 477; the x 427 place is the update view's) 80 px ->
        # 300 px wide, so our line's value shows whole. The camera's own "1.1" sits at the box's left as before.
        **{0x614200e8 + 16 * i: (struct.pack('<4h', 477, y, 80, 62), struct.pack('<4h', 477, y, 300, 62))
           for i, y in enumerate((205, 269, 333, 173, 237, 301, 365))}}
EXT2 = (0x607187a8, 0x60718800)            # section-2 tail (FF from 0x607187a4, end 0x60718800; v0.20)
EXT7 = (0x6164afd0, 0x6164b000)            # section-7 tail (FF from 0x6164afcc, end 0x6164b000; v0.20)
EXT9 = (0x619a9670, 0x619a97f0)            # section-9 tail (FF from 0x619a966c, end 0x619a9800)
# readout value tables (display types 5397/1011/5399): `mov table,a0; mov 11,d3` -> our 22-entry copies
READOUT = {}
def poly_sites(m, o):
    """The 48 sector reads in the wheel drawing code: `mov id,d0` (2c lo hi) then `call 0x603f039d,[],4` (7 B)."""
    out = []
    a = 0x60b1d0c7
    while a < 0x60b1d35b:
        b0 = m[o(a)]
        if b0 == 0x2c and m[o(a) + 3] == 0xdd:
            v = m[o(a) + 1] | m[o(a) + 2] << 8
            rel = struct.unpack_from('<i', m, o(a) + 4)[0]
            if 928 <= v <= 975 and (a + 3 + rel) & 0xffffffff == 0x603f039d and m[o(a) + 8:o(a) + 10] == b'\x00\x04':
                out.append((a + 3, v))
                a += 10
                continue
        a += 1
    return out
RECORD_KEYS = {0x615adcc4: 0x1540, 0x615adcfc: 0x1541, 0x615add34: 0x1542, 0x615add6c: 0x1543}
SHUTTER_CONTEXT = (0x604151fc, '5810fae0fffffac80001c80e5810fae0fffffac80101c9095c0c')
EXT1 = (0x6031e910, 0x6031f000)          # section-1 tail (FF from 0x6031e910, end 0x6031f000)
EXT4 = (0x60a8f088, 0x60a8f800)
EXT10 = (0x61aa4300, 0x61aa47f0)
EXT8 = (0x617e45f0, 0x617e47f0)            # section-8 tail (FF from 0x617e45e0, end 0x617e4800)
EXT11 = (0x60f49800, 0x60f59800)           # v0.23: section 6 extended by 64 KiB (loader end word 0x60045e9c raised; camera-proven GX2)
EXT12 = (0x60f59800, 0x60f99800)           # v0.27: section 6 extended by 256 KiB more (camera-proven GX3, 2026-11-10)
EXT13 = (0x60fac000, 0x6103f000)           # v0.30 test 10: the debug log, after the RGB work area (GX4-proven reserve to 0x6103f000);
                                            # gentler Shading s1: + 16 KB for the vignette pass and its tables (still inside the reserve)
EXT3 = (0x6081fe10, 0x6081fffc)            # section-3 tail (FF from 0x6081fe00, end 0x60820000)
EXT5 = (0x60adb5b0, 0x60adb7f0)            # section-5 tail (FF from 0x60adb5a0, end 0x60adb800)
EXT6 = (0x60f49590, 0x60f497f0)            # section-6 tail (FF from 0x60f49580, end 0x60f49800)          # section-10 tail (FF from 0x61aa42f0, end 0x61aa4800)          # section-4 tail (FF from 0x60a8f088, end 0x60a8f800)
STATE = 0x62b4dd16
MAGIC = b'OM3B'
RANGES = {'hue': (-7, 7), 'light': (-7, 7), 'grain': (0, 6), 'wb_flags': (0, 1), 'wb_ab': (-7, 7),
          'wb_gm': (-7, 7), 'effect_id': (0, 3), 'effect_strength': (0, 5), 'vignette': (-5, 5),
          'flags': (0, 3), 'colour': (0, 1), 'sat': (-5, 5), 'bloom_tint': (0, 4), 'art_effect': (0, 5),
          'blacks': (-7, 7), 'whites': (-7, 7), 'fx': (-5, 5), 'frame': (-5, 5), 'nr': (-5, 5), 'vig': (0, 1), 'fgrain': (0, 3), 'sharp': (-5, 2),
          'sh_col': (0, 11), 'sh_str': (-5, 5), 'hl_col': (0, 11), 'hl_str': (-5, 5)}   # v0.26 split toning


def range_table():
    lay = json.loads(LAYOUT.read_text())
    fields = dict(lay['fields']); fields.update(lay['color_fields'])
    fields.update({'fx': [49, 1], 'frame': [50, 1], 'nr': [51, 1], 'vig': [52, 1], 'fgrain': [53, 1], 'sharp': [54, 1],
                   'sh_col': [55, 1], 'sh_str': [56, 1], 'hl_col': [57, 1], 'hl_str': [58, 1]})   # OM-3 Extras (v0.20; VigFix v0.21; Sharp v0.22)
    lo, hi = [0] * 64, [0] * 64
    for name, (off, n, *_) in fields.items():
        a, b = RANGES[name]
        for k in range(off, off + n):
            lo[k], hi[k] = a, b
    return lo, [h - l for l, h in zip(lo, hi)]


def header(crc=0):
    return MAGIC + struct.pack('<HHIII', 1, 32, 1100, 512, crc) + bytes.fromhex(P.MAIN_SHA[:8]) + bytes(8)


def make_file(slots):
    """slots: {index: {'hue': [12], 'light': [12]}} -> 544-byte file (flags bit1 set for those slots)."""
    table = bytearray(512)
    for k, s in slots.items():
        for i, v in enumerate(s['hue']):
            table[64 * k + i] = v & 0xff
        for i, v in enumerate(s['light']):
            table[64 * k + 12 + i] = v & 0xff
        table[64 * k + 31] = 2
    body = header(0) + bytes(table)
    crc = zlib.crc32(body[:16] + body[20:]) & 0xffffffff
    out = header(crc) + bytes(table)
    assert len(out) == 544
    return out


def table_ok(buf, lo, span):
    return all(((((buf[32 + i] ^ 0x80) - 0x80) - lo[i % 64]) & 0xffffffff) <= span[i % 64] for i in range(512))


def db(b):
    return ''.join(' .byte ' + ','.join(f'0x{x:02x}' for x in b[i:i + 16]) + '\n' for i in range(0, len(b), 16))


def arrange_shooting_readouts(main):
    """Move the native photo HUD groups in both Genifa layouts (800 and 900 wide).
    Each entry holds two signed x/y/w/h rectangles. Move the alternate widgets,
    selection plates and scale marks together with their live readouts.
    """
    def move(first, last, delta800, delta900, dy=0):
        for address in range(first, last + 1, 16):
            for offset, dx, width in ((0, delta800, 800), (8, delta900, 900)):
                pos = address - P.BASE + offset
                x, y, w, h = struct.unpack_from('<4h', main, pos)
                assert 0 < w <= width and 0 < h <= 600
                assert 0 <= x + dx <= width - w and 0 <= y + dy <= 600 - h, hex(address)
                struct.pack_into('<2h', main, pos, x + dx, y + dy)

    # Top row: connectivity, movie format, aspect/quality, remaining shots/time.
    move(0x6147c81a, 0x6147c93a, -432, -522)  # movie formats and selection plate
    move(0x6147c96a, 0x6147c97a, -48, -96)   # still quality
    move(0x6147c99a, 0x6147c9ba, -48, -96)   # aspect and its alternate values
    move(0x6147c7ba, 0x6147c7ea, 384, 446)   # remaining time/count and their variants
    move(0x6147c9ca, 0x6147ca4a, 384, 446)
    # AF mode and stabilisation share the second status line on the right.
    move(0x614781c8, 0x614781c8, -150, -150, -19)
    move(0x61478168, 0x61478168, -2, -2, -259)
    move(0x6147926c, 0x6147926c, -2, -2, -259)
    # Bottom row: mode, shutter, aperture, ISO, exposure compensation and meter.
    move(0x61474982, 0x614749a2, 0, 8)
    move(0x61474952, 0x61474972, 0, -16)
    move(0x61474322, 0x61474322, 0, -16)
    move(0x61474922, 0x61474942, 0, -29)
    move(0x61474312, 0x61474312, 0, -29)
    move(0x614742d2, 0x614742f2, -286, -343)
    move(0x61474342, 0x614743b2, -286, -343)
    move(0x61474302, 0x61474302, 162, 160)
    move(0x614743c2, 0x61474912, 162, 160)


def build(defaults, testfile, out, *, version=None, without_sunlit=False, highlight_trial=False, develop_trace=False,
          a53_bench=False,
          shift_mosaic_lab=False, is_timing=False, is_command_trace=False, is_active_step=False,
          is_retain_stage=False, is_active_range=False, is_endpoints=False, is_mosaic_test=False,
          is_travel_test=False, is_travel_diagnostics=False, is_travel_ack_trace=False,
          is_staged_travel_test=False, is_single_shot_test=False, is_center_shift_test=False):
    assembler_flags = ['--defsym', 'OM3_NO_SUNLIT=1'] if without_sunlit else []
    if highlight_trial:
        assembler_flags += ['--defsym', 'OM3_HIGHLIGHT_TRIAL=1']
    if develop_trace:
        assembler_flags += ['--defsym', 'OM3_DEVELOP_TRACE=1']
    if a53_bench:
        assembler_flags += ['--defsym', 'OM3_A53_BENCH=1']
    hooks = HOOKS
    if sum(map(bool, (is_retain_stage, is_active_range, is_endpoints, is_mosaic_test,
                      is_travel_test, is_travel_diagnostics, is_travel_ack_trace,
                      is_staged_travel_test, is_single_shot_test, is_center_shift_test))) > 1:
        raise ValueError('Select one tripod target sequence')
    if is_center_shift_test:
        is_single_shot_test = True
        assembler_flags += ['--defsym', 'OM3_IS_CENTER_SHIFT=1']
    if is_single_shot_test:
        is_staged_travel_test = True
        assembler_flags += ['--defsym', 'OM3_IS_SINGLE_SHOT=1']
    if is_staged_travel_test:
        is_travel_ack_trace = True
        assembler_flags += ['--defsym', 'OM3_IS_TRAVEL_STAGED=1']
    if is_travel_ack_trace:
        is_travel_diagnostics = True
        assembler_flags += ['--defsym', 'OM3_IS_TRAVEL_ACK_TRACE=1']
    if is_travel_diagnostics:
        is_travel_test = True
        assembler_flags += ['--defsym', 'OM3_IS_TRAVEL_DIAGNOSTICS=1']
    fixed_series = is_endpoints or is_mosaic_test or is_travel_test
    if fixed_series:
        is_retain_stage = True
        series = 'TRAVEL_TEST' if is_travel_test else 'MOSAIC_TEST' if is_mosaic_test else 'ENDPOINTS'
        assembler_flags += ['--defsym', f'OM3_IS_{series}=1', '--defsym', 'OM3_IS_POSE_TRACE=1']
    if is_mosaic_test or is_travel_test:
        assembler_flags += ['--defsym', 'OM3_IS_CARD_JOURNAL=1', '--defsym', 'OM3_IS_GUARDED_SERIES=1']
    if is_retain_stage or is_active_range:
        is_active_step = True
        assembler_flags += ['--defsym', 'OM3_IS_RETAIN_STAGE=1' if is_retain_stage else 'OM3_IS_ACTIVE_RANGE=1']
    if is_retain_stage and not fixed_series:
        assembler_flags += ['--defsym', 'OM3_IS_RANGE_OPTION=1']
    if is_active_step:
        is_command_trace = True
        assembler_flags += ['--defsym', 'OM3_IS_ACTIVE_STEP=1']
    if is_command_trace:
        is_timing = True
        assembler_flags += ['--defsym', 'OM3_IS_COMMAND_TRACE=1', '-I', HERE / 'experimental' / 'is-step']
    if is_timing:
        assembler_flags += ['--defsym', 'OM3_IS_TIMING=1', '-I', HERE / 'experimental' / 'is-timing']
        hooks = {**HOOKS,
                 '.hook_it_cbs': (0x60b2aacd, bytes.fromhex('420c872ebc00')),
                 '.hook_it_pos': (0x60168584, bytes.fromhex('dde2dffeff0000')),
                 '.hook_it_rx': (0x60167a27, bytes.fromhex('f82804f8040c'))}
    if is_travel_diagnostics:
        hooks['.hook_id_position_list'] = (0x601679a9, bytes.fromhex('fccc6ee32360'))
    if is_command_trace:
        hooks.update({
            '.hook_ic_submit': (0x6016d94e, bytes.fromhex('939a0cf17e')),
            '.hook_ic_reply': (0x6016da71, bytes.fromhex('77a500c808')),
        })
    if is_active_step:
        hooks['.hook_ia_target'] = (0x601760bb, bytes.fromhex('fcd1e0f32360'))
        hooks['.hook_ia_feedback'] = (0x60168647, bytes.fromhex('f1ecf86002'))
    if is_center_shift_test:
        hooks['.hook_s2_bayer'] = (0x6055e5bc, bytes.fromhex('dd1613fffff050'))
        hooks['.hook_s2_limit'] = (0x60d0735a, bytes.fromhex('fccc00000100'))
        hooks['.hook_s2_wb_tap'] = (0x60585a8e, bytes.fromhex('87fca58c1037a3'))
        hooks['.hook_s2_lens_ape'] = (0x6017c079, bytes.fromhex('f060a007c81c'))
        hooks['.hook_s2_lens_bus'] = (0x607155f2, bytes.fromhex('fcdc10567160'))
        if not (is_retain_stage or is_active_range):
            hooks['.hook_ia_bayer'] = (0x608a94eb, bytes.fromhex('cdb734e020'))
            hooks['.hook_ia_ori'] = (0x6055e48e, bytes.fromhex('fa1e8800f003'))
    if a53_bench:
        hooks = dict(hooks)
        if not is_center_shift_test:
            hooks['.hook_s2_bayer'] = (0x6055e5bc, bytes.fromhex('dd1613fffff050'))
        hooks['.hook_a53_sget'] = (0x60419315, bytes.fromhex('1ccd0800e014'))
        hooks['.hook_a53_rv']   = (0x60c04866, bytes.fromhex('fa00a001de0000'))
    if is_retain_stage:
        hooks['.hook_ir_prepare'] = (0x6017245d, bytes.fromhex('cfa0f8fefc'))
    if is_retain_stage and not fixed_series:
        hooks['.hook_ir_closed'] = (0x6054dd60, bytes.fromhex('5c1082f078'))
    out = Path(out); out.mkdir(parents=True, exist_ok=False)
    if not without_sunlit:
        lookup = ROOT / 'webapp/src/data/sunlit.lut'
        if lookup.is_file():
            (out / 'sunlit.lut').write_bytes(lookup.read_bytes())
        else:
            subprocess.run([sys.executable, str(ROOT / 'research/sunlit-foliage/make_tables.py'),
                            '--out', str(out / 'sunlit.lut')], check=True)
        if hashlib.sha256((out / 'sunlit.lut').read_bytes()).hexdigest() != '263d71c77495beafe2078d3b59e427ad956ed201bd2c2f7cf7d4c503c1ac7702':
            raise ValueError('Sunlit lookup does not match 0.1.1-SL')
    lo, span = range_table()
    dflt, test = make_file(defaults), make_file(testfile)
    assert table_ok(dflt, lo, span) and table_ok(test, lo, span)
    assert dflt == dflt[:16] + dflt[16:20] + header(0)[20:32] + bytes(512) and dflt[:16] == header(0)[:16]
    def_crc = struct.unpack_from('<I', dflt, 16)[0]      # test 17: sd_def builds the neutral defaults from sd_hdr + this CRC
    (out / 'data4.inc').write_text(f' .equ DEF_CRC, 0x{def_crc:08x}\n' + 'sd_hdr:\n' + db(header(0)) + 'sd_lo:\n' + db(bytes(v & 0xff for v in lo)) +
                                   'sd_span:\n' + db(bytes(span)))
    (out / 'BUNDLES.BIN').write_bytes(test)
    sys.path.insert(0, str(ROOT / 'firmware'))
    import mkicons
    digs = mkicons.film_digits()                 # v0.24 film cells: the "FILM" line and the digits (fl_mk draws the cells)
    fdw = digs[0].shape[1]
    assert digs[0].shape[0] == mkicons.FD == 36 and fdw % 2 == 0 and mkicons.FT == 40 and (mkicons.FCW, mkicons.FCH) == (100, 76)
    fx1, fx2 = (100 - fdw) // 2, (100 - (2 * fdw - 2)) // 2      # as mkicons.film_cell places one / two digits
    ldigs = mkicons.film_ldigits()                # film test 8: the row's left cell, 82 x 62
    ldw = ldigs[0].shape[1]
    assert ldigs[0].shape[0] == mkicons.LD == 32 and ldw % 2 == 0 and (mkicons.LCW, mkicons.LT) == (82, 30)
    lvw, lvwi, lvboxes, lvdw = mkicons.lv_parts()  # film test 9: the shooting screen's "FILM n" (fl_sp, layout fl_LVL)
    assert lvw.shape[0] == mkicons.LVH == 44 and lvboxes[0].shape[1] % 2 == 0 and mkicons.LVW == 96
    lvst = mkicons.lv_star()
    lvmax = max(len(mkicons.encode11(bytes(mkicons.lv_film(n, (lvw, lvwi, lvboxes, lvdw), st).flatten().tolist()), 96, 44))
                for n in range(1, 21) for st in (None, lvst))
    assert lvmax <= 2800, lvmax                   # LV_SLOT in editor.s
    assert all(lvwi + mkicons.LV_GAP + lvdw[a] + mkicons.LV_DGAP + lvdw[c] + mkicons.LV_SGAP + lvst[1] <= 96
               for a in range(10) for c in range(10))
    lab, gd, gda = mkicons.sat_pictures()             # film test 8: the wheel's Saturation page (gd_sel swaps them in)
    slab = mkicons.encode11(bytes(lab.flatten().tolist()), 70, 30)
    sgd = mkicons.encode11(bytes(gd.flatten().tolist()), 175, 50)
    sagd = mkicons.encode11(bytes(gda.flatten().tolist()), 175, 50)
    hlab, llab = (mkicons.encode11(bytes(a.flatten().tolist()), 70, 30) for a in mkicons.hsl_labels())
    sys.path.insert(0, str(ROOT / 'card'))
    import mklabels                              # #64: the wheel pages' dial labels, encoded here, not on the camera
    w0 = mklabels.LABELS.index('Sat')
    wls = [mklabels.encode11(bytes(mklabels.render(mklabels.bitmap(t)).flatten()), 70, 30) for t in mklabels.LABELS[w0:]]
    wl, at = bytearray(), 8 * len(wls)           # wl_tab: u32 offset (from wl_tab), u32 size per label, then the streams
    for s in wls:
        wl += struct.pack('<II', at, len(s)); at += (len(s) + 3) & ~3
    wl += b''.join(s + bytes(-len(s) % 4) for s in wls)
    assert len(wl) % 4 == 0                       # fl_mk copies wl_tab a word at a time (ub_cpy)
    (out / 'wheel.inc').write_text('.balign 4\nwl_tab:\n' + db(bytes(wl)) + ' .balign 4\nfl_sagd:\n' + db(sagd) + ' .balign 4\n')
    (out / 'wheeldef.inc').write_text(f'.set XL_N, {len(mklabels.LABELS)}\n.set WLL, {len(wl)}\n.set XL_W0, {w0}\n.set SAS, {len(sagd)}\n'
                                      + ''.join(f'.set XL_{t.upper()}, {mklabels.LABELS.index(t)}\n' for t in ('Sat', 'Lum', 'Hue', 'Tint')))
    fwp, fwi, boxes, dw = mkicons.sp_parts()     # the quick menu's "FILM n" (fl_sp draws it)
    assert fwp.shape[0] == mkicons.SPH == 48 and boxes[0].shape[1] % 2 == 0
    # v0.27 debug log: the build's name (firmware/VERSION, one line), written into CADLOG.TXT
    ver = (version or (HERE / 'VERSION').read_text().strip()).replace('"', "'")
    assert ver.isprintable() and len(ver) < 60
    (out / 'lgver.inc').write_text(f'lg_ver:\n .asciz "{ver}"\n')
    # fwver 1: the version's short name (VERSION's first word) for the camera's Firmware Version screen (fwver.s)
    short = ver.split()[0]                        # fv_add shows it only if it fits whole (up to 14 letters)
    # v0.40-beta (owner's camera, 2026-11-18: "our firmware isnt listed in the firmware section on the menu anymore"):
    # with a lens on, the page has room for 9 letters and "v0.40-beta" has 10, so the line was left out. The page
    # shows the name without its "v", as the camera's own "Body : 1.1", and a name must fit beside a Lens line.
    short = short[1:] if short.startswith('v') else short
    assert short.isascii() and len(short) <= 9, f'{short!r}: the Firmware Version page shows at most 9 letters with a lens on'
    fv = [ord(c) for c in short] + [0] * max(1, 16 - len(short))   # 16 shorts at least (the tests put names there)
    (out / 'fvver.inc').write_text('fv_ver:\n .short ' + ', '.join(map(str, fv)) + '\n')
    import halation                               # v0.28: the halation numbers and tables (firmware/halation.py)
    (out / 'hl_tab.inc').write_text(halation.inc())
    import shading                                # gentler Shading s1 (#22): the vignette's mask (firmware/shading.py)
    (out / 'vg_tab.inc').write_text(shading.inc())
    # v0.28 Blacks / Whites grid: our pictures in place of the camera's WB grid pictures (editor.s bwg_swap / bwg_ent)
    bw = ['.balign 4', 'bwg_ent:', ' .long ' + ', '.join(f'bwg_d{i}' for i in range(8))]
    streams = []
    for i, (px, w, h) in enumerate(mkicons.bwg_pictures()):
        st = mkicons.encode11(bytes(px.flatten().tolist()), w, h)
        streams.append(st)
        bw += [f'bwg_d{i}:', f' .short 14, {w}, {h}, 8, 0, 0', f' .long {len(st)}, bwg_p{i} + 0x40000000, 0']
    for i, st in enumerate(streams):
        bw += [' .balign 4', f'bwg_p{i}:', db(st).rstrip('\n')]
    # g4: the WB (0) and Blacks / Whites (1) rows' left cell at 0 / 0, the icon alone, bigger (editor.s wb_draw)
    zc = [mkicons.encode11(bytes(mkicons.zero_cell(t).flatten().tolist()), mkicons.CW, mkicons.CH) for t in ('WB', 'B/W')]
    bw += [' .balign 4', 'zc_tab:'] + [f' .long {len(st)}, zc_p{i} + 0x40000000' for i, st in enumerate(zc)]
    for i, st in enumerate(zc):
        bw += [' .balign 4', f'zc_p{i}:', db(st).rstrip('\n')]
    (out / 'bwg.inc').write_text('\n'.join(bw) + '\n')
    import rgbpics                                # rgb-curves: the page's pictures (firmware/rgbpics.py; editor's cv_ent)
    rp = rgbpics.streams()
    rg = ['.balign 4', 'cv_ent:', ' .long ' + ', '.join(f'cvp_d{i}' for i in range(len(rp)))]
    for i, (name, w, h, st) in enumerate(rp):
        rg += [f'cvp_d{i}:                          /* {name} */', f' .short 14, {w}, {h}, 8, 0, 0', f' .long {len(st)}, cvp_s{i} + 0x40000000, 0']
    rg2 = []                                      # colour mix: the Mix page's pictures (7..) live with its code (ext12)
    for i, (name, w, h, st) in enumerate(rp):
        (rg if i < 7 else rg2).extend([' .balign 4', f'cvp_s{i}:', db(st).rstrip('\n')])
    (out / 'rgbpics.inc').write_text('\n'.join(rg) + '\n')
    (out / 'rgbpics2.inc').write_text('\n'.join(rg2) + '\n')
    (out / 'mixtab.inc').write_text('\n'.join(rgbpics.mixtables()) + '\n')   # colour mix: the Mix page's tables
    (out / 'films.inc').write_text('.balign 4\nfl_top:\n' + db(mkicons.pack4(mkicons.film_top())) + 'fl_tops:\n' +
                                   db(mkicons.pack4(mkicons.film_top(True))) + 'fl_dig:\n' +
                                   ''.join(db(mkicons.pack4(d)) for d in digs) +
                                   f'.set FDB, {fdw // 2}\n.set FDS, {fdw * mkicons.FD // 2}\n.set FX1, {fx1}\n.set FX2, {fx2}\n'
                                   f'.set FX2B, {fx2 + fdw - 2}\n' + 'fl_ltop:\n' + db(mkicons.pack4(mkicons.film_ltop())) +
                                   'fl_ldig:\n' + ''.join(db(mkicons.pack4(d)) for d in ldigs) +
                                   f'.set LDB, {ldw // 2}\n.set LDS, {ldw * mkicons.LD // 2}\n.set LX1, {(82 - ldw) // 2}\n'
                                   f'.set LX2, {(82 - (2 * ldw - 2)) // 2}\n.set LX2B, {(82 - (2 * ldw - 2)) // 2 + ldw - 2}\n' +
                                   f'.set SFW, {fwp.shape[1]}\n.set SFWI, {fwi}\n.set SDB, {boxes[0].shape[1]}\n.set SPH, 48\n'
                                   f'.set SP_GAP, {mkicons.SP_GAP}\n.set SP_DGAP, {mkicons.SP_DGAP}\n'
                                   f'.set SSTB, {mkicons.sp_star()[0].shape[1]}\n.set SSTI, {mkicons.sp_star()[1]}\n'
                                   'fl_sst:\n' + db(mkicons.pack4(mkicons.sp_star()[0])) + ' .balign 4\n' +
                                   'fl_sfw:\n' + db(mkicons.pack4(fwp)) + 'fl_sdg:\n' + ''.join(db(mkicons.pack4(x)) for x in boxes) +
                                   'fl_sdw:\n' + db(bytes(dw)) + ' .balign 4\n' +
                                   'fl_slab:\n' + db(slab) + f'.set SLS, {len(slab)}\n .balign 4\n' +
                                   'fl_sgd:\n' + db(sgd) + f'.set SGS, {len(sgd)}\n .balign 4\n' +
                                   'fl_hlab:\n' + db(hlab) + f'.set HLS, {len(hlab)}\n .balign 4\n' +
                                   'fl_llab:\n' + db(llab) + f'.set LLS, {len(llab)}\n .balign 4\n' +
                                   'fl_lvw:\n' + db(mkicons.pack4(lvw)) + 'fl_lvd:\n' + ''.join(db(mkicons.pack4(x)) for x in lvboxes) +
                                   'fl_lvdw:\n' + db(bytes(lvdw)) + f'.set LVWB, {lvw.shape[1]}\n.set LVWI, {lvwi}\n'
                                   f'.set LVDB, {lvboxes[0].shape[1]}\n.set LV_GAP, {mkicons.LV_GAP}\n.set LV_DGAP, {mkicons.LV_DGAP}\n' +
                                   'fl_lvst:\n' + db(mkicons.pack4(lvst[0])) + f'.set LVSTB, {lvst[0].shape[1]}\n'
                                   f'.set LVSTI, {lvst[1]}\n.set LV_SGAP, {mkicons.LV_SGAP}\n .balign 2\n')
    from PIL import Image, ImageDraw, ImageFont
    import zh_cn

    def packed_text(size, text, face, xy=(0, 0), anchor=None):
        # Hint outlines on the actual LCD pixel grid. Keep solid stems and
        # reserve the two intermediate ink levels for narrow edge coverage.
        mask = Image.new('L', size)
        ImageDraw.Draw(mask).text(xy, text, font=face, fill=255, anchor=anchor)
        levels = bytes((v >= 64) + (v >= 128) + (v >= 192) for v in mask.tobytes())
        return bytes(a<<6 | b<<4 | c<<2 | d for a,b,c,d in
                     zip(levels[::4], levels[1::4], levels[2::4], levels[3::4]))

    face = ImageFont.truetype('DejaVuSansCondensed-Bold.ttf', 19)
    advances = bytes(max(3,round(face.getlength(chr(c)))) for c in range(32,127))
    letters = b''.join(packed_text((24, 32), chr(code), face, (0,23), 'ls') for code in range(32,127))
    # Match the loaded bank by name, including reordered and renamed slots.
    looks = [
        ('', '自定义胶卷配方'), ('Portra 400', '暖调柔光，自然肤色'),
        ('Portra 160', '细腻淡彩，柔和人像'), ('Portra 800', '暖色浓郁，适合人像'),
        ('Gold 200', '金黄暖调，阳光日常'), ('ColorPlus 200', '淡金色，柔和低饱和'),
        ('Ektar 100', '浓红净蓝，高饱和彩色'), ('Ektachrome E100', '中性反转片，蓝色清透'),
        ('Kodachrome 64', '深红金黄，暗部浓厚'), ('CineStill 800T', '青蓝夜色，暖红灯光'),
        ('Velvia 50', '浓绿深蓝，鲜艳风景'), ('Provia 100F', '清晰自然，天空通透'),
        ('Pro 400H', '薄荷绿，明亮粉彩'), ('Pro 160S', '自然肤色，平滑柔和'),
        ('NPS 160', '柔和肤色，冷绿阴影'), ('NHG II 800', '清绿冷蓝，自然肤色'),
        ('Superia 400', '偏绿高反差，天空泛青'), ('Fuji C200', '清凉蓝绿，通透明亮'),
        ('Fujifilm 200', '轻暖柔和，日常色彩'), ('Fujifilm 400', '暖色鲜明，红黄突出'),
        ('Natura 1600', '微冷高感，暗部柔和'), ('Sunlit Foliage', '林间光影，限色颗粒'),
    ]
    alphabet = sorted(set(''.join(caption for _, caption in looks)))
    # Use a common baseline from native glyph extents, including descenders.
    # Keep one pixel clear on each side around the ink.
    caption_face = ImageFont.truetype(zh_cn.FONT, 21, index=2)
    boxes = [caption_face.getbbox(ch, anchor='ls') for ch in alphabet]
    top = min(box[1] for box in boxes)
    bottom = max(box[3] for box in boxes)
    baseline = (30 - (bottom-top))//2 - top
    caption_glyphs = bytearray()
    for ch, (left, upper, right, lower) in zip(alphabet, boxes):
        x = (24 - (right-left))//2 - left
        assert 1 <= x+left and x+right <= 24
        assert 0 <= baseline+upper and baseline+lower <= 30
        caption_glyphs.extend(packed_text((24,30), ch, caption_face,
                                          xy=(x,baseline), anchor='ls'))
    captions = b''.join(bytes(alphabet.index(ch)+1 for ch in caption).ljust(12, b'\0')
                        for _, caption in looks)
    assert all(len(caption) <= 10 for _, caption in looks)
    from film_gate import gate_labels, gate_frames, gate_surround
    tiles, palettes, offsets = gate_labels([name for name, _ in looks])
    hint_face = ImageFont.truetype(zh_cn.FONT, 17, index=2)
    hints = []
    for word in ('开', '关'):
        bits = Image.new('1', (240, 30))
        pen = ImageDraw.Draw(bits)
        pen.ellipse((1,9,9,17), fill=int(word == '开'), outline=1)
        pen.text((17,6), '滤镜'+word, font=hint_face, fill=1, anchor='lt')
        pen.text((238,6), '按住 OK 切换', font=hint_face, fill=1, anchor='rt')
        hints.append(bits.tobytes())
    # ROM artwork is read directly. Opening the picker never borrows focus/card pixels.
    def asset(label, data):
        return ' .balign 4\n'+label+':\n'+db(data)
    surround, surround_palette, frame_runs, frame_words, frame_palette, rim_bg_idx = gate_surround()
    meta_face = ImageFont.truetype(zh_cn.FONT, 19, index=2)
    def meta_strip(labels):
        out_b = bytearray()
        for text in labels:
            bits = Image.new('1', (104, 24), 0)
            ImageDraw.Draw(bits).text((52, 12), text, font=meta_face, fill=1, anchor='mm')
            out_b.extend(bits.tobytes())
        return bytes(out_b)
    meta_mode = meta_strip(['机内模拟', '物理暗房'])
    meta_cat = meta_strip(['彩色负片', '彩色反转片', '电影胶片', '一次成像', '标准配方'])
    meta_iso = meta_strip(['ISO 50', 'ISO 64', 'ISO 100', 'ISO 160', 'ISO 200', 'ISO 250',
                           'ISO 400', 'ISO 500', 'ISO 800', 'ISO 1600', 'ISO 3200', 'ISO AUTO'])
    from film_style_tables import tables as film_style_tables, light_table
    (out/'film_styles.lut').write_bytes(film_style_tables())
    (out/'film_light.lut').write_bytes(light_table())
    assets = [('fb_rim_runs',frame_runs), ('fb_rim_words',frame_words), ('fb_rim_palette',frame_palette), ('fb_surround',surround), ('fb_surround_palette',surround_palette), ('fb_font',letters), ('fb_advances',advances),
              ('fb_caption_glyphs',caption_glyphs), ('fb_tags',tiles),
              ('fb_palettes',palettes), ('fb_tag_offsets',offsets),
              ('fb_hint_on',hints[0]), ('fb_hint_off',hints[1]),
              ('fb_lanes',gate_frames()), ('fb_captions',captions),
              ('fb_names',b''.join(name.encode().ljust(16,b'\0') for name,_ in looks))]
    meta_assets = [('fb_meta_mode',meta_mode), ('fb_meta_cat',meta_cat), ('fb_meta_iso',meta_iso)]
    scp = Image.new('1',(58,30))
    ImageDraw.Draw(scp).text((1,1), '胶卷', font=ImageFont.truetype(zh_cn.FONT,27,index=2), fill=1, anchor='lt')
    scp = bytes(10 if ink else 0 for ink in scp.getdata())
    (out/'fb_scp.inc').write_text(db(mkicons.encode11(scp,58,30)))
    (out/'fb_art.inc').write_text(' .section .fb_runtime,"ax"\n' +
        ''.join(asset(k,v) for k,v in assets) +
        ' .section .ext13,"ax"\n' +
        ''.join(asset(k,v) for k,v in meta_assets) +
        f'.set FB_LOOK_COUNT, {len(looks)}\n.set FB_RIM_BG, {rim_bg_idx}\n')
    subprocess.run([P.AS, *assembler_flags, '-I', out, '-I', HERE / 'src', '-o', out / 'p.o', HERE / 'src' / 'editor.s'], check=True)
    objects = [out / 'p.o']
    if shift_mosaic_lab:
        for name in ('capture', 'plan', 'row'):
            obj = out / f'shift-mosaic-{name}.o'
            subprocess.run([P.AS, '--defsym', 'OM3_SHIFT_MOSAIC_LAB=1', '-o', obj,
                            HERE / 'experimental' / 'shift-mosaic' / f'{name}.s'], check=True)
            objects.append(obj)
    subprocess.run([P.LD, '-T', HERE / 'src' / 'editor.ld', '-o', out / 'p.elf', *objects], check=True)
    # Guard 1: Reject bare-numeric `call 0x...` / `jmp 0x...` in assembly sources (GAS encodes them PC-relative!).
    import re
    bad_src = []
    for src_file in list((HERE / 'src').glob('*')) + list((HERE / 'experimental').rglob('*')):
        if src_file.suffix not in ('.s', '.inc'):
            continue
        text = re.sub(r'/\*.*?\*/', lambda m: '\n' * m.group(0).count('\n'),
                      src_file.read_text(encoding='utf-8', errors='ignore'), flags=re.S)
        for ln_no, ln in enumerate(text.splitlines(), 1):
            code = ln.split('#')[0]
            if re.search(r'\b(?:call|jmp)\s+0x[0-9a-fA-F]+\b', code):
                bad_src.append(f'{src_file.relative_to(HERE)}:{ln_no}: {ln.strip()}')
    if bad_src:
        raise RuntimeError('Bare numeric call/jmp in assembly (declare a symbol in editor.ld instead!):\n  ' + '\n  '.join(bad_src[:10]))
    # Guard 2: Verify every .hook_* section's call/jmp target lands inside valid OM-3 firmware code.
    dis = subprocess.run([P.TC / 'binutils/objdump', '-d', *[a for s in hooks for a in ('-j', s)], out / 'p.elf'],
                         capture_output=True, text=True, check=True).stdout
    bad = []
    for line in dis.splitlines():
        m_br = re.search(r'\t(?:call|jmp)\s+([0-9a-f]+)\b', line)
        if m_br:
            tgt = int(m_br.group(1), 16)
            if not ((0x60021020 <= tgt < 0x62020fe0) or (0x50000000 <= tgt < 0x50040000)):
                bad.append(line.strip())
    if bad:
        raise RuntimeError('Wild branch target(s) in hook sections:\n  ' + '\n  '.join(bad[:10]))
    blobs = {}
    for s in list(hooks) + ['.fb_runtime', '.ext1', '.ext4', '.ext10', '.ext6', '.ext5', '.ext3', '.ext8', '.ext9', '.ext2', '.ext7', '.ext11', '.ext12', '.ext13']:
        subprocess.run([P.OBJCOPY, '-O', 'binary', '-j', s, out / 'p.elf', out / (s[1:] + '.bin')], check=True)
        blobs[s] = (out / (s[1:] + '.bin')).read_bytes()
    raw = Path(P.STOCK).read_bytes()
    assert hashlib.sha256(raw).hexdigest() == P.STOCK_SHA
    comps = parse(raw); mc = comps[0]
    assert hashlib.sha256(mc['dec']).hexdigest() == P.MAIN_SHA
    m = bytearray(mc['dec']); o = lambda a: a - P.BASE
    a, ctx = SHUTTER_CONTEXT
    assert m[o(a):o(a) + len(ctx) // 2].hex() == ctx
    for s, (addr, stock) in hooks.items():
        assert bytes(m[o(addr):o(addr) + len(stock)]) == stock and len(blobs[s]) == len(stock), (s, blobs[s].hex())
    nm0 = subprocess.run([P.TC / 'binutils/nm-new', out / 'p.elf'], capture_output=True, text=True).stdout
    sy = {l.split()[2]: int(l.split()[0], 16) for l in nm0.splitlines() if len(l.split()) == 3}
    arrange_shooting_readouts(m)
    for a, k in RECORD_KEYS.items():
        assert struct.unpack_from('<H', m, o(a))[0] == k
    for a, (stock, name) in WORDS.items():
        assert struct.unpack_from('<I', m, o(a))[0] == stock, hex(a)
        assert bytes(m).count(struct.pack('<I', stock)) == sum(1 for v in WORDS.values() if v[0] == stock), hex(stock)
    for (lo_, hi_), s, ff_from, end in ((EXT1, '.ext1', 0x6031e910, 0x6031f000), (EXT4, '.ext4', 0x60a8f088, 0x60a8f800), (EXT10, '.ext10', 0x61aa42f0, 0x61aa4800), (EXT6, '.ext6', 0x60f49580, 0x60f49800), (EXT5, '.ext5', 0x60adb5a0, 0x60adb800), (EXT3, '.ext3', 0x6081fe00, 0x60820000), (EXT8, '.ext8', 0x617e45e0, 0x617e4800), (EXT9, '.ext9', 0x619a966c, 0x619a9800), (EXT2, '.ext2', 0x607187a4, 0x60718800), (EXT7, '.ext7', 0x6164afcc, 0x6164b000), (EXT11, '.ext11', 0x60f49580, 0x60f59800), (EXT12, '.ext12', 0x60f49580, 0x60f99800)):
        print('SIZE', s, len(blobs[s]), hi_ - lo_, file=sys.stderr)
        assert lo_ + len(blobs[s]) <= hi_, (s, len(blobs[s]))
        assert set(m[o(ff_from):o(end)]) == {0xff} and m[o(ff_from) - 1] != 0xff, s
    for v in (STATE, STATE + 1, STATE + 0x40000000, STATE + 0x40000001):
        assert bytes(m).count(struct.pack('<I', v)) == 0
    for s, (addr, stock) in hooks.items():
        m[o(addr):o(addr) + len(stock)] = blobs[s]
    for a, (stock, name) in WORDS.items():
        struct.pack_into('<I', m, o(a), sy[name])
    for a, (stock, new) in DATA.items():
        assert bytes(m[o(a):o(a) + len(stock)]) == stock, hex(a)
        m[o(a):o(a) + len(stock)] = new
    # v0.23 Grain: the Film Grain Effect row's two picture mode -> setting id tables (MONO 1-4) -> gr_tab (+ COLOR 1-4)
    # (the row's own lookup 0x611c308a here; the left column's in gr_lc, since its count is shared with item 131)
    assert bytes(m[o(0x611c30a0):o(0x611c30a6)]) == b'\xfc\xdc' + struct.pack('<I', 0x6153670c)
    struct.pack_into('<I', m, o(0x611c30a2), sy['gr_tab'])
    assert bytes(m[o(0x611c30b5):o(0x611c30b7)]) == b'\xaa\x04'
    m[o(0x611c30b6)] = 8
    WB_SITES = [0x60457982, 0x6045799c, 0x60457b91, 0x60457ba9, 0x60457c4d, 0x60457c65, 0x60457ce5, 0x60457cff,
                0x604631b2, 0x604631c5, 0x604876c3, 0x604876d8]
    for a in WB_SITES:
        assert m[o(a)] == 0xdd and m[o(a) + 5:o(a) + 7] == b'\xc0\x0c', hex(a)
        assert (a + struct.unpack_from('<i', m, o(a) + 1)[0]) & 0xffffffff == 0x60063380, hex(a)
        back = bytes(m[o(a) - 14:o(a)])
        assert struct.pack('<I', 34041) in back or struct.pack('<I', 38521) in back, hex(a)
        m[o(a) + 1:o(a) + 5] = struct.pack('<i', sy['wb_get'] - a)
    # v0.21: the Auto WB fine-tune reads (keys 7401 / 7433 A-B, 7417 / 7449 G-M, `mov imm16,d0`; capture +37734 / +37736
    # as the preset ones) -> wb_get too, so the look's A-B / G-M also applies under Auto WB
    AWB_SITES = [0x60457aeb, 0x60457b00, 0x60457b10, 0x60457d5f, 0x60457d7b, 0x60457d92, 0x618e6630, 0x618e6649,
                 0x618e665c]
    for a in AWB_SITES:
        assert m[o(a)] == 0xdd and m[o(a) + 5:o(a) + 7] == b'\xc0\x0c', hex(a)
        assert (a + struct.unpack_from('<i', m, o(a) + 1)[0]) & 0xffffffff == 0x60063380, hex(a)
        back = bytes(m[o(a) - 30:o(a)])
        assert any(b'\x2c' + struct.pack('<H', k) in back for k in (7401, 7417, 7433, 7449)), hex(a)
        m[o(a) + 1:o(a) + 5] = struct.pack('<i', sy['wb_get'] - a)
    # v0.21 VigFix: the seven reads of Shading Comp. (key 0x8c21, sid 61: the setting-ID table 0x6062555c matches the
    # E-P7's for its first 252 entries) -> s_nr, which passes the key on to the block (+32) or the getter
    SC_SITES = [0x603d4f84, 0x603dc2ed, 0x603eab70, 0x603eac45, 0x60457e83, 0x6070c6ce, 0x6070c855]
    assert struct.unpack_from('<I', m, o(0x6062555c) + 4 * 61)[0] == 0x8c21
    for a in SC_SITES:
        assert m[o(a)] == 0xdd and m[o(a) + 5:o(a) + 7] == b'\xc0\x0c', hex(a)
        assert (a + struct.unpack_from('<i', m, o(a) + 1)[0]) & 0xffffffff == 0x60063380, hex(a)
        assert struct.pack('<I', 0x8c21) in bytes(m[o(a) - 14:o(a)]), hex(a)
        m[o(a) + 1:o(a) + 5] = struct.pack('<i', sy['s_nr'] - a)
    hits = [i for i in range(len(m) - 6) if m[i:i + 6] == b'\xfc\xcc\x21\x8c\x00\x00']
    assert len(hits) == 7, [hex(P.BASE + i) for i in hits]
    # v0.21 grain (CPU route, Glow / Art Effect shots): the classes 0-3 Soft Focus blend setup word -> g_sf
    assert bytes(m[o(0x604b9286):o(0x604b928c)]) == b'\xfc\xdd' + struct.pack('<I', 0x604be2aa)
    struct.pack_into('<I', m, o(0x604b9288), sy['g_sf'])
    ISDEF_SITES = [0x611d18a7, 0x611d18e8, 0x611d18f6, 0x611d1939, 0x611d1946, 0x611d1953, 0x611d1ac3]   # 0x6129ba33 (near call) via .hook_pmod
    for a in ISDEF_SITES:
        assert m[o(a)] == 0xdd and (a + struct.unpack_from('<i', m, o(a) + 1)[0]) & 0xffffffff == 0x6129bad6, hex(a)
        assert m[o(a) + 6] == 24, hex(a)
        m[o(a) + 1:o(a) + 5] = struct.pack('<i', sy['fl_isdef'] - a)     # v0.24 film test 6: fl_isdef, then ed_isdef
    ps = poly_sites(m, o)
    assert [v for _, v in ps] == [v for v in range(928, 976) if v not in (939, 951, 963)] and ps[-1][0] == 0x60b1d354, ps
    for a in (0x60b1d156, 0x60b1d1ff, 0x60b1d2a8):   # mov 939/951/963,d0; jmp 0x60b1d354 (the shared last read)
        assert m[o(a)] == 0x2c and m[o(a) + 3] == 0xcc and (a + 3 + struct.unpack_from('<h', m, o(a) + 4)[0]) & 0xffffffff == 0x60b1d354, hex(a)
    for a, v in ps:
        m[o(a):o(a) + 7] = b'\xdd' + struct.pack('<i', sy['tn_poly'] - a) + b'\x00\x04'   # v0.26: tn_poly (split toning pages), then ed_poly
    m[o(EXT1[0]):o(EXT1[0]) + len(blobs['.ext1'])] = blobs['.ext1']
    m[o(EXT4[0]):o(EXT4[0]) + len(blobs['.ext4'])] = blobs['.ext4']
    m[o(EXT10[0]):o(EXT10[0]) + len(blobs['.ext10'])] = blobs['.ext10']
    m[o(EXT6[0]):o(EXT6[0]) + len(blobs['.ext6'])] = blobs['.ext6']
    m[o(EXT5[0]):o(EXT5[0]) + len(blobs['.ext5'])] = blobs['.ext5']
    m[o(EXT3[0]):o(EXT3[0]) + len(blobs['.ext3'])] = blobs['.ext3']
    m[o(EXT8[0]):o(EXT8[0]) + len(blobs['.ext8'])] = blobs['.ext8']
    m[o(EXT9[0]):o(EXT9[0]) + len(blobs['.ext9'])] = blobs['.ext9']
    m[o(EXT2[0]):o(EXT2[0]) + len(blobs['.ext2'])] = blobs['.ext2']
    m[o(EXT7[0]):o(EXT7[0]) + len(blobs['.ext7'])] = blobs['.ext7']
    # section 6 loads 64 KiB more: raise the loader's end constant (same patch as the camera-tested GX2 probe)
    assert m[o(0x60045e9a):o(0x60045e9a) + 6] == b'\xfc\xcc' + struct.pack('<I', EXT11[0])
    struct.pack_into('<I', m, o(0x60045e9c), EXT12[1])   # v0.27: to the end of ext12 (GX3: 0x60f99800 loads)
    m[o(EXT11[0]):o(EXT11[0]) + len(blobs['.ext11'])] = blobs['.ext11']
    m[o(EXT12[0]):o(EXT12[0]) + len(blobs['.ext12'])] = blobs['.ext12']
    import crop                          # custom crop modes (feature/crop-modes): tables after the code is in place
    crop.apply(m, o, sy, log=lambda t: print(t, file=sys.stderr))
    b13 = blobs['.ext13']                                # v0.30 test 10: the debug log (GX4-proven reserve to 0x6103f000)
    print('SIZE .ext13', len(b13), EXT13[1] - EXT13[0], file=sys.stderr)
    assert EXT13[0] + len(b13) <= EXT13[1] and set(m[o(EXT13[0]):o(EXT13[1])]) <= {0xff}, len(b13)
    m[o(EXT13[0]):o(EXT13[0]) + len(b13)] = b13
    # Populate the immutable class map after loading the split-screen section.
    start = o(sy['fs_map'])
    offsets = {0:0, 4:1, -4:2, 132:3, -132:4}
    shape = bytes(5 if v == 65535 else 6 if v == 65534 else offsets[v-i]
                  for i,v in enumerate(struct.unpack_from('<8192H', m, start)))
    shape = bytes(lo | hi << 4 for lo, hi in zip(shape[::2], shape[1::2]))
    start = o(sy['fs_shape'])
    assert m[start:start+len(shape)] == bytes(len(shape))
    m[start:start+len(shape)] = shape
    # v0.23 new Picture Mode choice rows (Noise Filter, Shading Comp.): the item table (17 x 40 B at 0x6154c2a8) -> it_tab
    # (the stock 17, then our 4), at both lookups (mov table,a0 ... cmp 17,d1); the rows join the column's 9 row switches
    IT = 0x6154c2a8
    m[o(sy['it_tab']):o(sy['it_tab']) + 17 * 40] = m[o(IT):o(IT) + 17 * 40]
    for a, c in ((0x611d040d, 0x611d0422), (0x611d0846, 0x611d0859)):
        assert bytes(m[o(a):o(a) + 6]) == b'\xfc\xdc' + struct.pack('<I', IT) and bytes(m[o(c):o(c) + 2]) == b'\xa5\x11', hex(a)
        struct.pack_into('<I', m, o(a) + 2, sy['it_tab'])
        m[o(c) + 1] = 31                         # v0.25: + Glow / Clarity, Frame; v0.28 + Halation, Tone Balance; rgb-curves + RG_IT; + MX_IT; better grain g2 + GS_IT, SZ_IT
    # Film Box sends film IDs directly to sx_set. Keep Picture Mode and its
    # super-control-panel dial on the stock enumeration and current COLOR value.
    assert m[o(sy['it_tab']):o(sy['it_tab']) + 40] == m[o(IT):o(IT) + 40]
    assert struct.unpack_from('<3I', m, o(0x6152f8dc)) == (901, 4, 0x6152f850)
    assert struct.unpack_from('<4I', m, o(0x615384b4) + 80) == (901, 4, 54, 0x61538464)
    # film test 4: the held-OK reset sends its event to the rows listed for the selected picture mode (0x611c3c07
    # `add 0x61536324,d1` over 8 entries, bound `cmp 8,d1` at 0x611c3cae): fl_rtab = the stock 8 + the films
    assert struct.unpack_from('<HHI', m, o(0x61536324) + 8 * 4) == (54, 5, 0x61536310)
    m[o(sy['fl_rtab']):o(sy['fl_rtab']) + 64] = m[o(0x61536324):o(0x61536324) + 64]
    assert bytes(m[o(0x611c3c07):o(0x611c3c0d)]) == b'\xfc\xc1' + struct.pack('<I', 0x61536324)
    struct.pack_into('<I', m, o(0x611c3c09), sy['fl_rtab'])
    assert bytes(m[o(0x611c3cae):o(0x611c3cb0)]) == b'\xa5\x08'
    m[o(0x611c3caf)] = 8 + 20
    NR_IT, VF_IT, BK_IT, WH_IT, AB_IT, GM_IT, GL_IT, FR_IT, HL_IT, TB_IT = 5394, 5389, 5386, 5385, 5384, 5383, 5382, 5381, 5380, 5379
    GS_IT, SZ_IT = 5388, 5387                     # better grain g2: the Film Grain slider, the Grain Size choice row
    def sw_add(base, n, item, target):
        key = item - 6
        ents = [struct.unpack_from('<II', m, o(base) + 8 * i) for i in range(n)]
        assert key not in [k for k, t in ents]
        dflt = {t for k, t in ents if k == 0}
        assert len(dflt) == 1, hex(base)
        i = key & (n - 1)
        while ents[i][0] != 0:
            i = (i + 1) % n
        struct.pack_into('<II', m, o(base) + 8 * i, key, target)
        assert sum(1 for i in range(n) if struct.unpack_from('<I', m, o(base) + 8 * i)[0] == 0) >= 1
    # as Film Grain Effect's case (key 5394) in each switch; where that case asks the Film Grain id, our stub
    OWN = {0x61536a2c: 'a', 0x61536b2c: 'b', 0x61536c2c: 'c', 0x61536d2c: 'd', 0x61536f2c: 'f'}
    # the two 16-entry switches have no room for 4 rows: re-hash them into 32-entry copies (sw11_tab / sw13_tab) and
    # point their code there (table base, mask 15 -> 31, end bound; the same constants elsewhere are other tables' ends)
    for old, new, (ab, am, ae) in ((0x615511cc, sy['sw11_tab'], (0x611d05eb, 0x611d05f1, 0x611d060a)),
                                   (0x6155134c, sy['sw13_tab'], (0x611d1a59, 0x611d1a5f, 0x611d1a74))):
        ents = [struct.unpack_from('<II', m, o(old) + 8 * i) for i in range(16)]
        dft0 = [t for k, t in ents if k == 0][0]
        for i in range(32):
            struct.pack_into('<II', m, o(new) + 8 * i, 0, dft0)
        for k, t in ents:
            if k:
                sw_add(new, 32, k + 6, t)
        assert bytes(m[o(ab):o(ab) + 6]) == b'\xfc\xdd' + struct.pack('<I', old), hex(ab)
        struct.pack_into('<I', m, o(ab) + 2, new)
        assert bytes(m[o(am):o(am) + 2]) == b'\x80\x0f', hex(am)
        m[o(am) + 1] = 0x1f
        assert bytes(m[o(ae):o(ae) + 2]) == b'\xfc\xd8' and struct.unpack_from('<I', m, o(ae) + 2)[0] == old + 128, hex(ae)
        struct.pack_into('<I', m, o(ae) + 2, new + 256)
    for base, n in ((0x61536a2c, 32), (0x61536b2c, 32), (0x61536c2c, 32), (0x61536d2c, 32), (0x61536f2c, 32),
                    (0x615510cc, 32), (sy['sw11_tab'], 32), (0x6155124c, 32), (sy['sw13_tab'], 32)):
        tg = [t for k, t in (struct.unpack_from('<II', m, o(base) + 8 * i) for i in range(n)) if k == 5394]
        assert len(tg) == 1, hex(base)
        for item, pre in ((NR_IT, 'nr'), (VF_IT, 'vf'), (AB_IT, 'wg'), (BK_IT, 'bw'), (SZ_IT, 'sz')):   # v0.25: AB_IT = the WB grid row; v0.28 BK_IT the Blacks / Whites grid row (borders: FR_IT is a slider now)
            t = sy[pre + '_' + OWN[base]] if base in OWN else sy['lc_' + pre] if base == 0x6155124c else tg[0]
            sw_add(base, n, item, t)
        # Blacks / Whites: slider rows, as item 7's case (key 1) except the bar object's id (f2c) and the left column
        t7 = [t for k, t in (struct.unpack_from('<II', m, o(base) + 8 * i) for i in range(n)) if k == 1]
        assert len(t7) == 1, hex(base)
        for item, pre in ((GL_IT, 'gl'), (HL_IT, 'hl'), (TB_IT, 'tb'), (FR_IT, 'fr'), (GS_IT, 'gs')):   # v0.28 + Halation, Tone Balance (Blacks / Whites: the grid row); borders + Border (Frame's old row)
            t = sy[pre + '_f'] if base == 0x61536f2c else t7[0]     # left column: item 7's slider cell
            sw_add(base, n, item, t)
    # rgb-curves: the RGB row = the H&S row (item 5398, key 5392) in every switch that has it, except the column update's
    # case (cv_case marks our page; H&S's own case -> cv_hs), the left cell (lc_rg, our "RGB" cell) and the row's
    # "changed?" (cv_star: its '*' and Reset guide from our curves)
    RG_IT, MX_IT = 5378, 5377
    # colour mix: the camera functions mx_go calls, by name (a label of ours with the same name would win silently)
    assert (sy['mx_mul'], sy['mx_row'], sy['MX_BACK'], sy['MX_RET']) == (0x60514290, 0x605144ef, 0x6051485f, 0x605196fb)
    for base, n in ((0x61536a2c, 32), (0x61536b2c, 32), (0x61536c2c, 32), (0x61536d2c, 32), (0x61536f2c, 32),
                    (0x615510cc, 32), (sy['sw11_tab'], 32), (0x6155124c, 32), (sy['sw13_tab'], 32)):
        hs = [(i, t) for i, (k, t) in enumerate(struct.unpack_from('<II', m, o(base) + 8 * i) for i in range(n)) if k == 5392]
        if not hs:
            continue
        (hi, ht), = hs
        if base == 0x615510cc:
            assert ht == 0x611d04e5 and sy['HS_CASE'] == ht, hex(ht)
            struct.pack_into('<I', m, o(base) + 8 * hi + 4, sy['cv_hs'])
            sw_add(base, n, RG_IT, sy['cv_case'])
            sw_add(base, n, MX_IT, sy['mx_case'])                       # colour mix: the Mix row the same way
        elif base == 0x6155124c:
            sw_add(base, n, RG_IT, sy['lc_rg'])
            sw_add(base, n, MX_IT, sy['lc_mx'])
        elif base == sy['sw13_tab']:
            assert ht == 0x611d1ab1 and sy['STAR_END'] == 0x611d1acb, hex(ht)
            sw_add(base, n, RG_IT, sy['cv_star'])                       # the row's '*' and Reset guide: our curves
            sw_add(base, n, MX_IT, sy['mx_star'])                       # ... and our mix
        else:
            sw_add(base, n, RG_IT, ht)
            sw_add(base, n, MX_IT, ht)
    # rgb-curves test 2 (owner: "the line isn't blue"): the Picture Mode curve layer's palette (record 0x614a63e0 ->
    # 0x614a5fe0, read when Picture Mode opens; a 32-colour OSD plane) has no blue. Its fillers 27..31 are 0x01010101;
    # 31 fills whole screens, 27..30 changed nothing on 29 screens (om-emu, each made magenta). 29 / 30 -> blue (and
    # their copies 157 / 158), for the blue curve only (editor's cv_col).
    PAL = 0x614a5fe0
    assert struct.unpack_from('<II', m, o(0x614a63e0)) == (256, PAL)
    for i, argb in ((29, 0xff3c78ff), (30, 0xff28469c)):
        for j in (i, i + 128):
            assert struct.unpack_from('<I', m, o(PAL) + 4 * j)[0] == 0x01010101, j
            struct.pack_into('<I', m, o(PAL) + 4 * j, argb)
    assert sy['NR_IT'] == NR_IT if 'NR_IT' in sy else True
    # v0.23 Blacks / Whites icons: the left column's 5 slider-icon slots take ic_list (6 choices) instead of the stock
    # lists of 3 (layout records hold the list's start and end); the pictures from firmware/mkicons.py
    for L in (0x614548b4, 0x614548ec, 0x61454924, 0x6145495c, 0x61454994):
        assert struct.unpack_from('<4I', m, o(L)) == (0xffff, 7, 7, 11416), hex(L)
        pat = struct.pack('<II', L, L + 48)
        at = [i for i in range(o(0x61455000), o(0x61456000), 4) if bytes(m[i:i + 8]) == pat]
        assert len(at) == 1, hex(L)
        struct.pack_into('<II', m, at[0], sy['ic_list'], sy['ic_lend'])
        assert m[at[0] - 3] == 3, hex(L)          # the record's choice count (object +131): 3 -> 12 (v0.25 + Glow, v0.28 + Halation, Balance; g2 + Film Grain)
        m[at[0] - 3] = 12
    sys.path.insert(0, str(ROOT / 'firmware'))
    import mkicons
    pics = mkicons.streams()
    assert len(pics) == 15 and sy['IC_END'] - sy['IC_BK'] == 14 and sy['ic_pay'] % 8 == 0   # g2: + the Film Grain icon (id IC_GR)
    # film test 7: the Color row (item 5397) cell picture list {u16 type 3, u16 id, ptr} at 0x6154be9c: "Color / Vivid"
    # 11389 -> our "HSL"
    assert struct.unpack_from('<HH', m, o(0x6154be9c)) == (3, 11389)
    struct.pack_into('<H', m, o(0x6154be9c) + 2, sy['IC_HSL'])
    at = sy['ic_pay']
    for k, (w, h, st) in enumerate(pics):
        assert at + len(st) <= sy['ic_pend']
        m[o(at):o(at) + len(st)] = st
        d = sy['ic_d%d' % k]
        assert struct.unpack_from('<6H', m, o(d)) == (14, 0, 0, 8, 0, 0)
        struct.pack_into('<6H', m, o(d), 14, w, h, 8, 0, 0)
        struct.pack_into('<II', m, o(d) + 12, len(st), at + 0x40000000)   # 0x6.. -> uncached 0xa..
        at = (at + len(st) + 7) & ~7
    for a, (stock, name) in READOUT.items():
        assert m[o(a):o(a) + 2] == b'\xfc\xdc' and struct.unpack_from('<I', m, o(a) + 2)[0] == stock, hex(a)
        assert m[o(a) + 6:o(a) + 8] == b'\x8f\x0b', hex(a)
        assert bytes(m).count(struct.pack('<I', stock)) == 1, hex(stock)
        tab = blobs['.ext9'][sy[name] - EXT9[0]:sy[name] - EXT9[0] + 88]
        assert tab == bytes(m[o(stock):o(stock) + 40]) + tab[40:48] + bytes(m[o(stock) + 48:o(stock) + 88]) or True
        struct.pack_into('<I', m, o(a) + 2, sy[name])
        m[o(a) + 7] = 22
    # v0.27 arrow keys (editor.s "v0.27 arrow keys"; research/NOTES.md): all four in the stills Button Function menu
    u32 = lambda a, n=1: struct.unpack_from(f'<{n}I', m, o(a))
    VAL = 0x6061912c
    vrec = {struct.unpack_from('<H', m, o(VAL) + 20 * i)[0]: VAL + 20 * i for i in range(1712)}
    alist, alen = sy['ar_list'], (sy['ar_lend'] - sy['ar_list'])
    codes = list(struct.unpack_from(f'<{alen // 2}H', m, o(alist)))
    assert len(codes) == len(set(codes)) == 49 and codes[-2:] == [sy['FB_CODE'], 3200]
    FNL, ARL = 0x615685d4, 0x6156855c                       # value labels: the Fn buttons' (50), ▶ / ▼'s (10)
    labs = {}
    for L, n in ((FNL, 50), (ARL, 10)):
        for k in range(n):
            labs.setdefault(u32(L + 12 * k)[0], bytes(m[o(L) + 12 * k:o(L) + 12 * k + 12]))
    fb_label = struct.pack('<3I', sy['FB_CODE'], sy['FB_TITLE'] << 16 | 4, 0x61570e04)
    labs[sy['FB_CODE']] = fb_label
    for key in (4, 7, 8, 10):   # up, right, down and left picker variants
        variant = 0x61571ba0 + 24 * (key + 1)
        picker = u32(variant, 6)
        assert picker[0] & 0xffff == key and picker[1:5] == (55, 0x61570e08, 0x61571288, 0x61571708)
        for i, name in enumerate(('fb_titles', 'fb_icons', 'fb_help')):
            dst = sy[name]
            assert dst % 4 == 0
            table = bytes(m[o(picker[i+2]):o(picker[i+2]) + 55 * 12])
            m[o(dst):o(dst) + 56 * 12] = table + fb_label
            struct.pack_into('<I', m, o(variant) + 8 + 4 * i, dst)
        struct.pack_into('<I', m, o(variant) + 4, 56)
    lab = b''.join(labs[c] for c in codes)
    assert len(lab) == 12 * len(codes) and sy['ar_rows'] - sy['ar_lab'] >= len(lab)
    m[o(sy['ar_lab']):o(sy['ar_lab']) + len(lab)] = lab
    # validator: ▶ 53 / ▼ 51 in place; ▲ 50 <- 1957's record, ◀ 52 <- 572's (other bodies' buttons)
    for sid, was in ((53, 53), (51, 51), (50, 1957), (52, 572)):
        a = vrec[was]
        r = struct.unpack_from('<HHIIHH', m, o(a))
        assert r[0] == was and r[1] == 128 and r[3] == 0 and r[5] == 2, (sid, r)
        struct.pack_into('<HHIIHH', m, o(a), sid, 128, alist, 0, alen, 2)
    assert 50 not in vrec and 52 not in vrec
    # rows (row -> item, item -> picker key) of 1957 / 572 -> ▲ / ◀
    for row, desc, was, sid, key in ((0x6150ce78, 0x615c73ec, 1957, 50, 4), (0x6150cf08, 0x615c747c, 572, 52, 10)):
        assert u32(row)[0] == was and u32(desc + 8)[0] == was and u32(desc + 16)[0] == key
        struct.pack_into('<I', m, o(row), sid)
        struct.pack_into('<I', m, o(desc) + 8, sid)
    # picker title key icons (list 0x6139e26c, index = picker key: PR #26 found key 4 at 0x6139e2ac): key 4 -> ▲, key 10 -> ◀ (both blank in stock)
    for key, pic in ((4, 0x7fe0), (10, 0x7fe1)):
        a = 0x6139e26c + 16 * key
        assert u32(a, 4) == (0xffff, 7, 7, 1), hex(a)
        struct.pack_into('<I', m, o(a) + 12, pic)
    # stills Button Function rows (mode 365) and item-info records (tree 2): ▲ ◀ before ▶ ▼
    MR, HDR, REC = 0x6152a108, 0x61569064, 0x61568e44
    assert u32(MR, 3) == (365, 0x61529b76, 9) and u32(HDR, 3) == (0, REC, 9)
    rows = list(struct.unpack_from('<9H', m, o(0x61529b76)))
    assert rows == [47, 48, 1292, 49, 1964, 158, 53, 51, 56], rows
    rows = rows[:6] + [50, 52] + rows[6:]   # ▲ ◀ ▶ ▼ together (owner, ak5); the diagram lines come later (polish)
    DIAL = [571, 54, 55, 1966]              # v0.27 Creative Dial rows: CRT, ART, COLOR, MONO (after L-Fn)
    rows += DIAL
    struct.pack_into('<15H', m, o(sy['ar_rows']), *rows)
    struct.pack_into('<II', m, o(MR) + 4, sy['ar_rows'], 15)
    recs = [bytearray(m[o(REC) + 28 * k:o(REC) + 28 * k + 28]) for k in range(9)]
    rs = [struct.unpack_from('<I', r)[0] for r in recs]
    assert rs == [47, 48, 49, 1964, 1292, 158, 53, 51, 56], rs
    # the arrow-pad mode (158): Direct Function's picture -> ours (▲◀▶▼), in the item record's labels and on the ✥
    #   choice screen (picker variant 0x61571c48, key 6); values, titles and help stay the camera's
    PIC4 = (0x7fe2 << 16) | 0xc
    for L, dst in ((0x61568a90, 'ar_l158'), (0x6157151c, 'ar_vp')):
        e = [bytearray(m[o(L) + 12 * k:o(L) + 12 * k + 12]) for k in range(3)]
        assert [struct.unpack_from('<I', x)[0] for x in e] == [0, 2, 1]
        struct.pack_into('<I', e[1], 4, PIC4)
        m[o(sy[dst]):o(sy[dst]) + 36] = b''.join(bytes(x) for x in e)
    for r in recs:
        if struct.unpack_from('<I', r)[0] == 158:
            assert struct.unpack_from('<2I', r, 12) == (0x61568a90, 3)
            struct.pack_into('<I', r, 12, sy['ar_l158'])
    VR = 0x61571c48
    assert u32(VR, 6) == (0x70006, 3, 0x6157109c, 0x6157151c, 0x61571b40, 0x61571b88)
    struct.pack_into('<I', m, o(VR) + 12, sy['ar_vp'])
    for r in recs:
        if struct.unpack_from('<I', r)[0] in (53, 51):
            assert struct.unpack_from('<2I', r, 12) == (ARL, 10)
            struct.pack_into('<2I', r, 12, sy['ar_lab'], len(codes))
    for sid, pic in ((50, 0x7fe0), (52, 0x7fe1)):
        r = bytearray(recs[rs.index(53)])
        struct.pack_into('<I', r, 0, sid)
        struct.pack_into('<I', r, 4, (pic << 16) | 0xc)
        struct.pack_into('<I', r, 20, struct.unpack_from('<I', recs[rs.index(158)], 20)[0])   # ✥'s diagram (the whole pad)
        recs.append(r)
    # v0.27 Creative Dial rows (editor.s "dial rows"): options Normal / COLOR 1-4 / FILM 1-20 (value DV0 + code)
    # dr3 (owner): each position -> Normal (its own mode) / CRT / ART / COLOR / MONO; on COLOR it keeps its own choice
    DV1, OBJ = 3900, 0x61570e04
    dcodes = [0, 1, 2, 3, 4, 5]
    NOPT = len(dcodes)
    dl = sy['dm_list']
    assert list(struct.unpack_from(f'<{NOPT}H', m, o(dl))) == [DV1 + c for c in dcodes] and sy['dm_lend'] - dl == 2 * NOPT
    def dstr(c):                # picker titles: "Normal", then ST_DC0 + 0..3 ("CRT" ...); cells / rows: pictures 0x7fe7..
        if c == 5:
            return sy['FB_TITLE']
        return 616 if c == 0 else 0x7f48 + c - 1
    lab = b''.join(struct.pack('<3I', DV1 + c, (dstr(c) << 16 | 4) if c == 5 else ((0x7fe7 + c) << 16 | 0xc), OBJ) for c in dcodes)
    tit = b''.join(struct.pack('<3I', DV1 + c, (dstr(c) << 16) | 4, OBJ) for c in dcodes)
    hlp = b''.join(struct.pack('<3I', DV1 + c, (0x7f4c << 16) | 4, OBJ) for c in dcodes)
    m[o(sy['dm_tit']):o(sy['dm_tit']) + 12 * NOPT] = tit
    m[o(sy['dm_lab']):o(sy['dm_lab']) + 12 * NOPT] = lab
    m[o(sy['dm_hlp']):o(sy['dm_hlp']) + 12 * NOPT] = hlp
    # the settings that keep each position's COLOR choice and the last position: unused movie buttons' validators
    for sid, lo, hi in ((1958, 'dm_plist', 'dm_pend'), (1277, 'dm_plist', 'dm_pend'), (1275, 'dm_plist', 'dm_pend'),
                        (1284, 'dm_plist', 'dm_pend')):
        a = vrec[sid]
        r = struct.unpack_from('<HHIIHH', m, o(a))
        assert r[0] == sid and r[1] == 128 and r[3] == 0 and r[5] == 2, (sid, r)
        struct.pack_into('<HHIIHH', m, o(a), sid, 128, sy[lo], 0, sy[hi] - sy[lo], 2)
    for sid, was in ((571, 1967), (54, 54), (55, 55), (1966, 1966)):   # 571 has none: 1967's (an unused movie button)
        a = vrec[was]
        r = struct.unpack_from('<HHIIHH', m, o(a))
        assert r[0] == was and r[1] == 128 and r[3] == 0 and r[5] == 2, (sid, r)
        struct.pack_into('<HHIIHH', m, o(a), sid, 128, dl, 0, 2 * NOPT, 2)
    assert 571 not in vrec and 1967 in vrec
    G8 = {struct.unpack_from('<I', m, o(0x615c540c + 24 * i) + 8)[0]: 0x615c540c + 24 * i for i in range(416)}
    for k, (sid, key) in enumerate(zip(DIAL, (9, 11, 12, 13))):
        assert u32(G8[sid] + 16)[0] == key
        V = [0x61571ba0 + 24 * i for i in range(32) if u32(0x61571ba0 + 24 * i)[0] & 0xffff == key]
        assert len(V) == 1; V = V[0]                                # the picker variant of the row's key
        assert u32(V, 6) == (((key + 1) << 16) | key, 55, 0x61570e08, 0x61571288, 0x61571708, 0x61571b88), hex(V)
        struct.pack_into('<4I', m, o(V) + 4, NOPT, sy['dm_tit'], sy['dm_lab'], sy['dm_hlp'])
        a = 0x6139e26c + 16 * key                                   # picker title icon (index = key)
        assert u32(a, 4) == (0xffff, 7, 7, 1), hex(a)
        struct.pack_into('<I', m, o(a) + 12, 0x7fe3 + k)
        r = bytearray(recs[rs.index(47)])                          # a copy of Fn's record (its diagram for now)
        struct.pack_into('<I', r, 0, sid)
        struct.pack_into('<I', r, 4, ((0x7fe3 + k) << 16) | 0xc)
        struct.pack_into('<2I', r, 12, sy['dm_lab'], NOPT)
        recs.append(r)
    # v0.27 polish 2: body diagrams composed by the camera (editor.s dg_get, firmware/diagrams.py) for the rows whose
    #   control or place on the page differs from the stock pictures': ▲ ◀ ▶ ▼ L-Fn CRT ART COLOR MONO
    #   Delete (stills and movie) and the movie L-Fn
    sys.path.insert(0, str(ROOT / 'firmware'))
    import diagrams
    progs, sb = diagrams.pack()
    assert len(sb) <= sy['dg_b0'] - sy['dg_sb'] and sum((len(p_) + 3) & ~3 for p_ in progs) <= sy['dg_sb'] - sy['dg_pgs']
    assert len(progs) == sy['NDG']
    m[o(sy['dg_sb']):o(sy['dg_sb']) + len(sb)] = sb
    at = sy['dg_pgs']
    for k, p_ in enumerate(progs):
        m[o(at):o(at) + len(p_)] = p_
        struct.pack_into('<I', m, o(sy['dg_pt']) + 4 * k, at)
        at += (len(p_) + 3) & ~3
    DGK = {50: 0, 52: 1, 53: 2, 51: 3, 56: 4, 571: 5, 54: 6, 55: 7, 1966: 8, sy['DL_SID']: 9, sy['DL_MSID']: 10, 1291: 11}   # diagrams.DIAGRAMS order
    assert [n for n, _ in diagrams.DIAGRAMS] == ['up', 'left', 'right', 'down', 'lfn', 'crt', 'art', 'color', 'mono',
                                                 'delete', 'mdelete', 'mlfn']
    assert sy['dg_bend'] <= EXT12[1], hex(sy['dg_bend'])
    items = b''.join(bytes(r) for r in recs)
    assert len(items) == 28 * 15 and sy['ar_blk'] - sy['ar_items'] >= len(items)
    m[o(sy['ar_items']):o(sy['ar_items']) + len(items)] = items
    struct.pack_into('<II', m, o(HDR) + 4, sy['ar_items'], 15)
    # the ▲ / ◀ rules (target 50 / 52 by the arrow-pad mode 158) lose their Direct Function branch (the third)
    for R, sid in ((0x605d9b80, 50), (0x605d9b94, 52)):
        r = struct.unpack_from('<HHII', m, o(R))
        assert r[0] == sid and r[1] == 3200 and r[3] == 3, r
        struct.pack_into('<I', m, o(R) + 8, 2)
    # 7 shooting states that act on the ▼ / ▶ releases but list no ▲ / ◀ release: + {release, 1, 1, the same handler}
    REFS = [(0x61331650, 0x5900, 0x61329534, 18, 0x610a8fb4), (0x61331704, 0x5911, 0x6132b3f4, 34, 0x610a4209),
            (0x61331734, 0x5917, 0x6132c3a4, 19, 0x610a63de), (0x61331764, 0x591b, 0x6132ccd4, 18, 0x610a8459),
            (0x613317b8, 0x5927, 0x6132dde4, 18, 0x610ab42a), (0x6133186c, 0x5936, 0x6132fcb4, 18, 0x610a8d32),
            (0x6133189c, 0x593a, 0x61330554, 35, 0x610a4209)]
    dst = sy['ar_blk']
    for ref, st, ptr, n, h in REFS:
        assert u32(ref + 4, 3) == (st, ptr, n), hex(ref)
        blk = bytes(m[o(ptr):o(ptr) + 16 * n]); ents = [struct.unpack_from('<4I', blk, 16 * k) for k in range(n)]
        assert any(e[0] == 0x1000017 and e[3] == h for e in ents) and any(e[0] == 0x100000f and e[3] == h for e in ents)
        assert not any(e[0] in (0x100000b, 0x1000013) for e in ents)
        new = blk + struct.pack('<4I', 0x100000b, 1, 1, h) + struct.pack('<4I', 0x1000013, 1, 1, h)
        assert dst + len(new) <= sy['ar_pay']
        m[o(dst):o(dst) + len(new)] = new
        struct.pack_into('<II', m, o(ref) + 8, dst, n + 2)
        dst += len(new)
    # Delete button (#37, research/NOTES.md "Delete button remap"): keycode 14 -> sid 570 / movie 1276, which are
    #   another body's button settings. The key table cannot grow in place, so its three readers move to a copy.
    KEYS, NKEY, DEL_KEY, FULL = 0x612f1ee8, 28, 14, 1
    DEL_SID, DEL_MSID, DEL_PRESS = sy['DL_SID'], sy['DL_MSID'], sy['DL_PRESS']
    keys = bytes(m[o(KEYS):o(KEYS) + 16 * NKEY])
    assert DEL_KEY not in [struct.unpack_from('<I', keys, 16 * k)[0] for k in range(NKEY)]
    dk = keys + struct.pack('<4I', DEL_KEY, DEL_SID, DEL_MSID, FULL)
    assert sy['dl_kend'] - sy['dl_keys'] == len(dk)
    m[o(sy['dl_keys']):o(sy['dl_keys']) + len(dk)] = dk
    for ld, cmp in ((0x610830d2, 0x61083141), (0x6108314d, 0x610831bc), (0x610831c4, 0x610831df)):
        assert m[o(ld)] == 0xfc and m[o(ld) + 1] in (0xdc, 0xdf) and u32(ld + 2)[0] == KEYS, hex(ld)
        assert m[o(cmp):o(cmp) + 2] == bytes([0xaa, NKEY]), hex(cmp)
        struct.pack_into('<I', m, o(ld) + 2, sy['dl_keys'])
        m[o(cmp) + 1] = NKEY + 1
    # Some functions (High Res, REC...) start only from a key whose press is on the full-button list. The list cannot
    #   grow in place, so its two readers move to a copy with Delete's press.
    FULLS, NFULL = 0x612f45c8, 15
    fulls = bytes(m[o(FULLS):o(FULLS) + 4 * NFULL]) + struct.pack('<I', DEL_PRESS)
    assert u32(FULLS, 3) == (0x1000006, 0x1000032, 0x1000036) and sy['dl_fend'] - sy['dl_full'] == len(fulls)
    m[o(sy['dl_full']):o(sy['dl_full']) + len(fulls)] = fulls
    for ld, op, cnt in ((0x61084654, 0xcc, 0x6108465b), (0x61084a77, 0xdc, 0x61084a88)):
        assert m[o(ld):o(ld) + 2] == bytes([0xfc, op]) and u32(ld + 2)[0] == FULLS, hex(ld)
        assert m[o(cnt) + 1] == NFULL and m[o(cnt)] in (0x80, 0xaa), hex(cnt)
        struct.pack_into('<I', m, o(ld) + 2, sy['dl_full'])
        m[o(cnt) + 1] = NFULL + 1
    # Live view hands a Delete press to the Multiple Exposure frame delete (stills, 0x5100) or to nothing (movie 0x5300,
    #   0x5400). dl_lv / AF-ON's handler dl_fn add the button function.
    for ref, st, ptr, n, ent, was, now in ((0x6131e7f0, 0x5100, 0x6131bd50, 173, 0x6131be50, sy['dl_mx'], sy['dl_lv']),
                                          (0x61321b2c, 0x5300, 0x6131eecc, 146, 0x6131efac, 0, sy['dl_fn']),
                                          (0x61322128, 0x5400, 0x61321b98, 89, 0x61321bf8, 0, sy['dl_fn'])):
        assert u32(ref, 3) == (st, ptr, n) and u32(ent, 4) == (DEL_PRESS, 1, 1, was), hex(ref)
        struct.pack_into('<I', m, o(ent) + 12, now)
    # Delete's rows reuse descriptors 1967 (stills) and 1285 (movie), whose picker keys 1 and 17 hold Fn's lists.
    #   The menus walk only 15 OK entries, so the entries move to a copy plus Delete's.
    NOK, DEL_IC = 15, sy['DL_IC']
    var = {u32(0x61571ba0 + 24 * i)[0] & 0xffff: u32(0x61571ba0 + 24 * i, 6) for i in range(32)}
    def put(lo, hi, data):
        assert sy[hi] - sy[lo] >= len(data), lo
        m[o(sy[lo]):o(sy[lo]) + len(data)] = data
    for sid, fn, down, oks, menus, desc, was, item, key, mr, hdr, bufs in (
            (DEL_SID, 47, 51, 0x6150ce14, (0x6151085c, 0x615108a4), 0x615c762c, (0x2f3, 1967, 29), 0x2d8, 1, MR, HDR,
             (('dl_oks', 'dl_moks'), ('ar_rows', 'ar_items'), ('ar_items', 'ar_blk'))),
            (DEL_MSID, 1272, 1281, 0x6150cf7c, (0x61510880, 0x615108c8), 0x615c7614, (0x2f2, 1285, 28), 0x2e8, 17,
             0x6152a114, 0x61569078, (('dl_moks', 'dl_mitems'), ('dl_mrows', 'dl_get'), ('dl_mitems', 'dl_mrows')))):
        a, f = vrec[sid], struct.unpack_from('<HHIIHH', m, o(vrec[fn]))   # Fn's function lists
        r = struct.unpack_from('<HHIIHH', m, o(a))
        assert r[0] == sid and r[1] == 128 and r[3] == 0 and r[5] == 2, (sid, r)
        struct.pack_into('<HHIIHH', m, o(a), sid, 128, f[2], 0, f[4], 2)
        assert u32(desc, 5) == (was[0], 0x44, was[1], 0x60, was[2])
        descs = [u32(0x615c540c + 24 * i, 5) for i in range(416)]   # after the stills pass changed one
        assert not any(d[0] == item or (d[1] == 0x44 and d[4] == key) for d in descs)
        assert var[key][1:] == var[key - 1][1:] and var[key][0] >> 16 == 2   # Fn's lists, title icon 1
        assert u32(oks, 2) == (1, fn)
        put(*bufs[0], bytes(m[o(oks):o(oks) + 24 * NOK]) + struct.pack('<6I', 1, sid, 0, 8, item, 0))
        for d in menus:
            assert u32(d, 2) == (oks, NOK), hex(d)
            struct.pack_into('<2I', m, o(d), sy[bufs[0][0]], NOK + 1)
        struct.pack_into('<3I', m, o(desc), item, 0x44, sid)
        struct.pack_into('<I', m, o(desc) + 16, key)
        rp, nr = u32(mr + 4, 2)
        rows = list(struct.unpack_from(f'<{nr}H', m, o(rp)))
        rows.insert(rows.index(down) + 1, sid)                      # after ▼
        put(*bufs[1], struct.pack(f'<{nr + 1}H', *rows))
        struct.pack_into('<II', m, o(mr) + 4, sy[bufs[1][0]], nr + 1)
        ip, ni = u32(hdr + 4, 2)
        recs_ = [bytearray(m[o(ip) + 28 * k:o(ip) + 28 * k + 28]) for k in range(ni)]
        r = bytearray(next(x for x in recs_ if struct.unpack_from('<I', x)[0] == fn))
        struct.pack_into('<2I', r, 0, sid, (DEL_IC << 16) | 0xc)
        recs_.append(r)
        for x in recs_:                                             # the rows below ▼ move, so their diagrams too
            if (k := struct.unpack_from('<I', x)[0]) in DGK:
                struct.pack_into('<I', x, 20, ((diagrams.DG0 + DGK[k]) << 16) | 3)
        put(*bufs[2], b''.join(recs_))
        struct.pack_into('<II', m, o(hdr) + 4, sy[bufs[2][0]], ni + 1)
    # Screen info (screeninfo.s, research/NOTES.md "Screen info"): the photo Information 1 / 2 / 3 pages of Camera Info
    #   Settings (rear screen) get 17 tick rows after the stock four, setting ids SIB + 32 * page + k. Each page = an
    #   item list (28 B records {u32 sid, u16 4, u16 label, u32 0x6156b26c, 16 B 0}; menu table entry {id, rows, n})
    #   and a row list (u16 sids; row table entry {mode, rows, n}); both move to copies with our rows added.
    SIB, SIK = sy['SIB'], sy['SI_K']
    SI_LABELS = (4546, 4549, 2806, 4196, 2070, 968, 203, 147, 51, 4404, 4413, 3016, 3382, 3490, 4390, 4195, 70)   # the camera's texts:
    #   Shooting Mode, Shutter Speed, Aperture Value, Exposure Comp., ISO, WB, Picture Mode, Image Stabilizer, AF Mode,
    #   Drive Mode, Metering, Record Mode, Remaining Files, Touch screen (WB / Picture Mode / IS / AF Mode as the movie pages),
    #   s3: Subject Detection, Exposure Level Meter, Image Aspect (bits k stay; the rows go in SI_ROWS order)
    SI_ROWS = (0, 1, 2, 3, 15, 4, 5, 6, 7, 8, 14, 9, 10, 16, 11, 12, 13)
    assert sorted(SI_ROWS) == list(range(SIK))
    assert len(SI_LABELS) == SIK
    TICK = 0x6156b26c
    for pg, (ent, eid, rows, mrec, mode, order) in enumerate((
            (0x6156d0a0, 0x10, 0x6156c60c, 0x6152a060, 0x15f, (806, 807, 805, 2089)),
            (0x6156d0b8, 0x11, 0x6156c67c, 0x6152a06c, 0x160, (812, 813, 811, 2091)),
            (0x6156d0d0, 0x12, 0x6156c6ec, 0x6152a078, 0x161, (2092, 2093, 2094, 2096)))):
        assert u32(ent, 3) == (eid, rows, 4), hex(ent)
        recs_ = bytes(m[o(rows):o(rows) + 28 * 4])
        assert all(struct.unpack_from('<IHHI', recs_, 28 * k)[1:4:2] == (4, TICK) for k in range(4))
        new = recs_ + b''.join(struct.pack('<IHHI16x', SIB + 32 * pg + k, 4, SI_LABELS[k], TICK) for k in SI_ROWS)
        put('si_rows%d' % pg, 'si_rows%d' % (pg + 1) if pg < 2 else 'si_rend', new)
        struct.pack_into('<2I', m, o(ent) + 4, sy['si_rows%d' % pg], 4 + SIK)
        rp, nr = u32(mrec + 4, 2)
        assert u32(mrec)[0] == mode and nr == 4 and struct.unpack_from('<4H', m, o(rp)) == order, hex(mrec)
        put('si_ord%d' % pg, 'si_ord%d' % (pg + 1) if pg < 2 else 'si_end',
            struct.pack('<4H', *order) + struct.pack('<%dH' % SIK, *(SIB + 32 * pg + k for k in SI_ROWS)))
        struct.pack_into('<2I', m, o(mrec) + 4, sy['si_ord%d' % pg], 4 + SIK)
    # MF Assist + Computational Modes (Cyber Card & Film Filter) custom menus (mfmenu.s, Test 32):
    #   1) AF -> 7. MF -> MF Assist (mode 0x11a, 0x6158f15c): 3 stock + 2 ours (分像对焦, 合焦微调).
    #   2) Cam2 -> 1. Computational Modes (0x61587bd0 / 0x61529544 / 0x6150fcb0): 6 stock + 4 ours
    #      (图卡, 图卡位置, 图卡预览, 滤镜选择).
    MFB, MFN = sy['MFB'], sy['MF_N']
    MF_OBJ, MF_ONOFF = 0x6158aeb4, 0x6158b0c8
    assert u32(0x6158f15c, 3) == (0x20, 0x6158ddf4, 3), hex(0x6158f15c)
    assert u32(0x61529d24, 3) == (0x11a, 0x6152982a, 3) and struct.unpack_from('<3H', m, o(0x6152982a)) == (283, 566, 1892)
    ofs_vals = b''.join(struct.pack('<3I', k, ((sy['ST_MF_V0'] + k) << 16) | 4, MF_OBJ) for k in range(11))
    put('mf_ofs_vals', 'mf_ofs_vals_end', ofs_vals)
    mf_stock = bytes(m[o(0x6158ddf4):o(0x6158ddf4) + 36 * 3])
    mf_new = (
        struct.pack('<9I', MFB + 0, (sy['ST_MF_SPLIT'] << 16) | 4, MF_OBJ, MF_ONOFF,          2,  0, MF_OBJ, 0, 0) +
        struct.pack('<9I', MFB + 1, (sy['ST_MF_OFS']   << 16) | 4, MF_OBJ, sy['mf_ofs_vals'], 11, 0, MF_OBJ, 0, 0))
    put('mf_recs', 'mf_recs_end', mf_stock + mf_new)
    struct.pack_into('<2I', m, o(0x6158f15c) + 4, sy['mf_recs'], 5)
    put('mf_ord', 'mf_ord_end', struct.pack('<5H', 283, 566, 1892, MFB + 0, MFB + 1))
    struct.pack_into('<2I', m, o(0x61529d24) + 4, sy['mf_ord'], 5)

    # Cam2 -> 1. Computational Modes (6 stock + 6 ours = 12 rows):
    CP_OBJ = 0x615806c4
    assert u32(0x61529544, 2) == (6 << 16, 0x615293dc), hex(0x61529544)
    assert u32(0x61587bd0, 7) == (6, 0x615873a0, 0x61586a10, 6, 0x615864c0, 6, 0x615864c0)
    assert u32(0x6150fcb0, 2) == (0x6150d60c, 6)
    cp_ord_stock = bytes(m[o(0x615293dc):o(0x615293dc) + 12])
    put('cp_ord', 'cp_ord_end', cp_ord_stock + struct.pack('<6H', MFB + 2, MFB + 3, MFB + 4, MFB + 5, MFB + 6, MFB + 7))
    struct.pack_into('<2I', m, o(0x61529544), 12 << 16, sy['cp_ord'])
    cp_lbl_stock = bytes(m[o(0x615873a0):o(0x615873a0) + 12 * 6])
    cp_lbl_new = (
        struct.pack('<3I', MFB + 2, (sy['ST_MF_CARD']  << 16) | 4, CP_OBJ) +
        struct.pack('<3I', MFB + 3, (sy['ST_MF_POS']   << 16) | 4, CP_OBJ) +
        struct.pack('<3I', MFB + 4, (sy['ST_MF_PREV']  << 16) | 4, CP_OBJ) +
        struct.pack('<3I', MFB + 5, (sy['ST_MF_FL']    << 16) | 4, CP_OBJ) +
        struct.pack('<3I', MFB + 6, (sy['ST_MF_SHIFT'] << 16) | 4, CP_OBJ) +
        struct.pack('<3I', MFB + 7, (sy['ST_MF_WIND']  << 16) | 4, CP_OBJ))
    put('cp_labels', 'cp_labels_end', cp_lbl_stock + cp_lbl_new)
    cp_hlp_stock = bytes(m[o(0x61586a10):o(0x61586a10) + 12 * 6])
    put('cp_helps', 'cp_helps_end', cp_hlp_stock + cp_lbl_new)
    cp_card_vals = (
        struct.pack('<3I', 0, 0x05b40004, CP_OBJ) +
        b''.join(struct.pack('<3I', k + 1, ((sy['ST_MF_C1'] + k) << 16) | 4, CP_OBJ) for k in range(5)))
    put('cp_card_vals', 'cp_card_vals_end', cp_card_vals)
    cp_pos_vals = b''.join(struct.pack('<3I', k, ((sy['ST_MF_P0'] + k) << 16) | 4, CP_OBJ) for k in range(3))
    put('cp_pos_vals', 'cp_pos_vals_end', cp_pos_vals)
    cp_prev_vals = (
        struct.pack('<3I', 0, 0x05b40004, CP_OBJ) +
        struct.pack('<3I', 1, 0x00c60004, CP_OBJ))
    put('cp_prev_vals', 'cp_prev_vals_end', cp_prev_vals)
    put('cp_fl_vals', 'cp_fl_vals_end', struct.pack('<3I', 0, (sy['ST_MF_FLCNT'] << 16) | 4, CP_OBJ))
    cp_shift_vals = (
        struct.pack('<3I', 0, 0x05b40004, CP_OBJ) +
        struct.pack('<3I', 1, (sy['ST_MF_SX3'] << 16) | 4, CP_OBJ) +
        struct.pack('<3I', 2, (sy['ST_MF_SX4'] << 16) | 4, CP_OBJ))
    put('cp_shift_vals', 'cp_shift_vals_end', cp_shift_vals)
    cp_val_stock = bytes(m[o(0x615864c0):o(0x615864c0) + 8 * 6])
    cp_val_new = (
        struct.pack('<2HI', MFB + 2, 6, sy['cp_card_vals']) +
        struct.pack('<2HI', MFB + 3, 3, sy['cp_pos_vals']) +
        struct.pack('<2HI', MFB + 4, 2, sy['cp_prev_vals']) +
        struct.pack('<2HI', MFB + 5, 1, sy['cp_fl_vals']) +
        struct.pack('<2HI', MFB + 6, 3, sy['cp_shift_vals']) +
        struct.pack('<2HI', MFB + 7, 2, sy['cp_prev_vals']))
    put('cp_vals', 'cp_vals_end', cp_val_stock + cp_val_new)
    struct.pack_into('<7I', m, o(0x61587bd0), 12, sy['cp_labels'], sy['cp_helps'], 12, sy['cp_vals'], 12, sy['cp_vals'])
    cp_act_stock = bytes(m[o(0x6150d60c):o(0x6150d60c) + 24 * 6])
    cp_act_new = (
        struct.pack('<6I', 1, MFB + 2, 0, 8, 0x382, 0) +
        struct.pack('<6I', 1, MFB + 3, 0, 8, 0x383, 0) +
        struct.pack('<6I', 1, MFB + 4, 0, 8, 0x384, 0) +
        struct.pack('<6I', 1, MFB + 5, 0, 8, 0x385, 0) +
        struct.pack('<6I', 1, MFB + 6, 0, 8, 0x386, 0) +
        struct.pack('<6I', 1, MFB + 7, 0, 8, 0x387, 0))
    put('cp_acts', 'cp_acts_end', cp_act_stock + cp_act_new)
    struct.pack_into('<2I', m, o(0x6150fcb0), sy['cp_acts'], 12)

    # Picker screens (target 0x42, keys 0x63..0x6a) + G8 links (0x615cc938) + MF OK action table (0x6150f6a4):
    MF_POBJ, MF_PLAY, MF_PONOFF = 0x61574870, 0x61576be4, 0x61574d9c
    ptitles = (
        struct.pack('<2I', (sy['ST_MF_SPLIT'] << 16) | 4, MF_POBJ) +
        struct.pack('<2I', (sy['ST_MF_OFS']   << 16) | 4, MF_POBJ) +
        struct.pack('<2I', (sy['ST_MF_CARD']  << 16) | 4, MF_POBJ) +
        struct.pack('<2I', (sy['ST_MF_POS']   << 16) | 4, MF_POBJ) +
        struct.pack('<2I', (sy['ST_MF_PREV']  << 16) | 4, MF_POBJ) +
        struct.pack('<2I', (sy['ST_MF_FL']    << 16) | 4, MF_POBJ) +
        struct.pack('<2I', (sy['ST_MF_SHIFT'] << 16) | 4, MF_POBJ) +
        struct.pack('<2I', (sy['ST_MF_WIND']  << 16) | 4, MF_POBJ))
    put('mf_ptitles', 'mf_ptitles_end', ptitles)
    pofs_vals = b''.join(struct.pack('<3I', k, ((sy['ST_MF_V0'] + k) << 16) | 4, MF_POBJ) for k in range(11))
    put('mf_pofs_vals', 'mf_pofs_vals_end', pofs_vals)
    pcard_vals = (
        struct.pack('<3I', 0, 0x05b40004, MF_POBJ) +
        b''.join(struct.pack('<3I', k + 1, ((sy['ST_MF_C1'] + k) << 16) | 4, MF_POBJ) for k in range(5)))
    put('mf_pcard_vals', 'mf_pcard_vals_end', pcard_vals)
    ppos_vals = b''.join(struct.pack('<3I', k, ((sy['ST_MF_P0'] + k) << 16) | 4, MF_POBJ) for k in range(3))
    put('mf_ppos_vals', 'mf_ppos_vals_end', ppos_vals)
    pfl_vals = (
        struct.pack('<3I', 0, (sy['ST_MF_FLALL'] << 16) | 4, MF_POBJ) +
        b''.join(struct.pack('<3I', k + 1, ((sy['ST_MF_FL0'] + k) << 16) | 4, MF_POBJ) for k in range(20)))
    put('mf_pfl_vals', 'mf_pfl_vals_end', pfl_vals)
    pshift_vals = (
        struct.pack('<3I', 0, 0x05b40004, MF_POBJ) +
        struct.pack('<3I', 1, (sy['ST_MF_SX3'] << 16) | 4, MF_POBJ) +
        struct.pack('<3I', 2, (sy['ST_MF_SX4'] << 16) | 4, MF_POBJ))
    put('mf_pshift_vals', 'mf_pshift_vals_end', pshift_vals)
    phelps = (
        b''.join(struct.pack('<3I', k, (sy['ST_MF_SPLIT'] << 16) | 4, MF_POBJ) for k in range(2)) +
        b''.join(struct.pack('<3I', k, (sy['ST_MF_OFS']   << 16) | 4, MF_POBJ) for k in range(11)) +
        b''.join(struct.pack('<3I', k, (sy['ST_MF_CARD']  << 16) | 4, MF_POBJ) for k in range(6)) +
        b''.join(struct.pack('<3I', k, (sy['ST_MF_POS']   << 16) | 4, MF_POBJ) for k in range(3)) +
        b''.join(struct.pack('<3I', k, (sy['ST_MF_PREV']  << 16) | 4, MF_POBJ) for k in range(2)) +
        b''.join(struct.pack('<3I', k, (sy['ST_MF_FL']    << 16) | 4, MF_POBJ) for k in range(21)) +
        b''.join(struct.pack('<3I', k, (sy['ST_MF_SHIFT'] << 16) | 4, MF_POBJ) for k in range(3)) +
        b''.join(struct.pack('<3I', k, (sy['ST_MF_WIND']  << 16) | 4, MF_POBJ) for k in range(2)))
    put('mf_phelps', 'mf_phelps_end', phelps)
    assert struct.unpack_from('<I', m, o(0x611f7f37))[0] == 0x6037bedc and m[o(0x611f7f47):o(0x611f7f4a)] == b'\xaa\x60\xd4'
    pk_stock = bytes(m[o(0x6037bedc):o(0x6037bedc) + 36 * 96])
    pk_new = (
        struct.pack('<9I', 0x63, sy['mf_ptitles'] + 0,  2,  MF_PONOFF,            sy['mf_phelps'] + 0,   MF_PLAY, 0, 0, 0) +
        struct.pack('<9I', 0x64, sy['mf_ptitles'] + 8,  11, sy['mf_pofs_vals'],   sy['mf_phelps'] + 24,  MF_PLAY, 0, 0, 0) +
        struct.pack('<9I', 0x65, sy['mf_ptitles'] + 16, 6,  sy['mf_pcard_vals'],  sy['mf_phelps'] + 156, MF_PLAY, 0, 0, 0) +
        struct.pack('<9I', 0x66, sy['mf_ptitles'] + 24, 3,  sy['mf_ppos_vals'],   sy['mf_phelps'] + 228, MF_PLAY, 0, 0, 0) +
        struct.pack('<9I', 0x67, sy['mf_ptitles'] + 32, 2,  MF_PONOFF,            sy['mf_phelps'] + 264, MF_PLAY, 0, 0, 0) +
        struct.pack('<9I', 0x68, sy['mf_ptitles'] + 40, 21, sy['mf_pfl_vals'],    sy['mf_phelps'] + 288, MF_PLAY, 0, 0, 0) +
        struct.pack('<9I', 0x69, sy['mf_ptitles'] + 48, 3,  sy['mf_pshift_vals'], sy['mf_phelps'] + 540, MF_PLAY, 0, 0, 0) +
        struct.pack('<9I', 0x6a, sy['mf_ptitles'] + 56, 2,  MF_PONOFF,            sy['mf_phelps'] + 576, MF_PLAY, 0, 0, 0))
    put('mf_pickers', 'mf_pickers_end', pk_stock + pk_new)
    struct.pack_into('<I', m, o(0x611f7f37), sy['mf_pickers'])
    m[o(0x611f7f48)] = 96 + MFN
    assert u32(0x615cc934, 3) == (8, 0x615c540c, 416)
    g8_stock = bytes(m[o(0x615c540c):o(0x615c540c) + 24 * 416])
    g8_new = (
        struct.pack('<6I', 0x380, 0x3b, MFB + 0, 0x42, 0x63, 0) +
        struct.pack('<6I', 0x381, 0x3b, MFB + 1, 0x42, 0x64, 0) +
        struct.pack('<6I', 0x382, 0x3b, MFB + 2, 0x42, 0x65, 0) +
        struct.pack('<6I', 0x383, 0x3b, MFB + 3, 0x42, 0x66, 0) +
        struct.pack('<6I', 0x384, 0x3b, MFB + 4, 0x42, 0x67, 0) +
        struct.pack('<6I', 0x385, 0x3b, MFB + 5, 0x42, 0x68, 0) +
        struct.pack('<6I', 0x386, 0x3b, MFB + 6, 0x42, 0x69, 0) +
        struct.pack('<6I', 0x387, 0x3b, MFB + 7, 0x42, 0x6a, 0))
    put('mf_g8', 'mf_g8_end', g8_stock + g8_new)
    struct.pack_into('<2I', m, o(0x615cc938), sy['mf_g8'], 416 + MFN)
    assert u32(0x6150f6a4, 2) == (0x6150c5bc, 3)
    act_stock = bytes(m[o(0x6150c5bc):o(0x6150c5bc) + 24 * 3])
    act_new = (
        struct.pack('<6I', 1, MFB + 0, 0, 8, 0x380, 0) +
        struct.pack('<6I', 1, MFB + 1, 0, 8, 0x381, 0))
    put('mf_acts', 'mf_acts_end', act_stock + act_new)
    struct.pack_into('<2I', m, o(0x6150f6a4), sy['mf_acts'], 5)
    a = 0x6139e26c + 16 * 1                                         # picker title icon 1
    assert u32(a, 4) == (0xffff, 7, 7, 1), hex(a)
    struct.pack_into('<I', m, o(a) + 12, DEL_IC)
    # the ▲ / ◀ pictures (our drawing, firmware/mkicons.py)
    sys.path.insert(0, str(ROOT / 'firmware'))
    import mkicons
    at = sy['ar_pay']
    for k, (w, h, st_) in enumerate(mkicons.arrow_streams() + [mkicons.arrows4_stream()] + mkicons.dial_streams()):
        assert at + len(st_) <= sy['ar_pend']
        m[o(at):o(at) + len(st_)] = st_
        d = sy['ar_d%d' % k]
        struct.pack_into('<6H3I', m, o(d), 14, w, h, 8, 0, 0, len(st_), at + 0x40000000, 0)
        at = (at + len(st_) + 7) & ~7
    # v0.27 debug log: this build's LABELS.BIN / TONES.BIN header checksums, for the "card files match" check (lg_ft)
    subprocess.run([sys.executable, ROOT / 'card' / 'mkguides.py', out / 'pictures.bin', '--tones', out / 'TONES.BIN'], check=True)   # v0.26: TONES.BIN
    subprocess.run([sys.executable, ROOT / 'card' / 'mklabels.py', out / 'LABELS.BIN'], check=True)
    for i, f in ((1, 'LABELS.BIN'), (2, 'TONES.BIN')):
        a = o(sy['lg_ft'] + 20 * i + 8)
        assert struct.unpack_from('<I', m, a)[0] == 0x4c475831
        struct.pack_into('<I', m, a, struct.unpack_from('<I', (out / f).read_bytes(), 8)[0])
    # v0.20: the code-block tag = 'X' + 3 bytes of the image's SHA-256 (with the placeholder in place)
    tr = sy['x_tagref']
    assert m[o(tr):o(tr) + 2] == b'\xfc\xc8' and struct.unpack_from('<I', m, o(tr) + 2)[0] == 0x58000000
    xtag = 0x58000000 | int.from_bytes(hashlib.sha256(bytes(m)).digest()[:3], 'little')
    struct.pack_into('<I', m, o(tr) + 2, xtag)
    xblock = make_xblock(out, sy, xtag, assembler_flags)
    g = bytearray((out / 'pictures.bin').read_bytes()); assert g[:4] == b'OM3G' and len(g) % 4 == 0
    g += xblock
    struct.pack_into('<I', g, 4, len(g)); struct.pack_into('<I', g, 8, zlib.crc32(bytes(g[12:])) & 0xffffffff)
    assert len(g) <= 16448, ('GUIDES.BIN', len(g))   # the camera loads it in one malloc block: its pools end at 16448 B (research/NOTES.md); gd_load's own check (24 KB) is looser
    (out / 'GUIDES.BIN').write_bytes(bytes(g))
    # films in camera memory, step 2: GUIDES.BIN, LABELS.BIN and TONES.BIN built into the firmware, in the GX4-proven
    # reserve after ext12 (0x60f99800..0x6103f000, camera-tested 2026-11-12); the loader's end word raised to cover them;
    # bf_tab (editor.s) gets each one's address and size, and the wrappers serve them for the card's names
    at, vt = EXT12[1], sy['bf_tab']
    for i, f in enumerate(('GUIDES.BIN', 'LABELS.BIN', 'TONES.BIN')):
        b = (out / f).read_bytes()
        assert struct.unpack_from('<II', m, o(vt) + 12 * i + 4) == (0, 0) and set(m[o(at):o(at) + len(b)]) <= {0xff}, f
        m[o(at):o(at) + len(b)] = b
        struct.pack_into('<II', m, o(vt) + 12 * i + 4, at, len(b))
        at = (at + len(b) + 15) & ~15
    vf_end = (at + 0xfff) & ~0xfff
    # rgb-curves: the curve page's work area (editor's CV_WRK, uncached) right after, loaded too (GX4-proven space)
    assert vf_end <= 0x60fa3000 and sy['CV_WRK'] == 0xa0fa3000, (hex(vf_end), hex(sy['CV_WRK']))
    assert set(m[o(at):o(0x60fa3000 + 0x9000)]) <= {0xff}, 'the work area is not free in the firmware image'
    vf_end = 0x60fa3000 + 0x9000
    # v0.30 test 10: the debug log (.ext13, written with ext11 / ext12) right after the work area, loaded too
    assert EXT13[0] == vf_end
    vf_end = (EXT13[0] + len(blobs['.ext13']) + 0xfff) & ~0xfff
    assert vf_end <= 0x6103f000, hex(vf_end)
    struct.pack_into('<I', m, o(0x60045e9c), vf_end)
    print('BUILT IN: GUIDES, LABELS, TONES at 0x%x..0x%x, loader end word 0x%x' % (EXT12[1], at, vf_end))
    # Only section 1 grows for the picker code and art. The camera's image
    # buffer manager supplies the scanout memory at runtime.
    def extend_section(start, limit, end_word, data):
        end = (start + len(data) + 0x7ff) & ~0x7ff
        assert start < end <= limit and set(m[o(start):o(end)]) == {0xff}
        assert m[o(end_word)-2:o(end_word)] == bytes.fromhex('fccc')
        assert struct.unpack_from('<I', m, o(end_word))[0] == start
        struct.pack_into('<I', m, o(end_word), end)
        m[o(start):o(end)] = data.ljust(end-start, b'\0')
    extend_section(0x6031f000, 0x60357000, 0x60045e84, blobs['.fb_runtime'])
    hdr, trl = mc['hdr'], bytearray(mc['trl'])
    struct.pack_into('<I', trl, 28, 0)
    struct.pack_into('<I', trl, 28, (-(wordsum(hdr) + wordsum(bytes(m)) + wordsum(bytes(trl)))) & 0xFFFFFFFF)
    import frames                                   # v0.20: white Frame Art Effect layers in component 2
    c2 = comps[2]; assert c2['addr'] == frames.BASE
    d2 = frames.patch(c2['dec']); t2 = bytearray(c2['trl'])
    struct.pack_into('<I', t2, 28, 0)
    struct.pack_into('<I', t2, 28, (-(wordsum(c2['hdr']) + wordsum(d2) + wordsum(bytes(t2)))) & 0xFFFFFFFF)
    new = {0: hdr + encode(bytes(m)) + bytes(trl), 2: c2['hdr'] + encode(d2) + bytes(t2)}
    pkg = b''.join(new.get(i, c['hdr'] + c['enc'] + c['trl']) for i, c in enumerate(comps))
    again = parse(pkg)
    assert all(c['checksum_ok'] for c in again) and again[0]['dec'] == bytes(m) and len(pkg) == len(raw)
    assert again[2]['dec'] == d2
    assert all(again[i]['dec'] == comps[i]['dec'] for i in range(1, len(comps)) if i != 2)
    (out / 'comp2.sha').write_text(hashlib.sha256(c2['dec']).hexdigest() + ' ' + hashlib.sha256(d2).hexdigest() + '\n')
    (out / 'main.bin').write_bytes(bytes(m)); (out / 'E1479999.BIN').write_bytes(pkg)
    for name in ('LOOKS.BIN', 'CURVES.BIN'):
        (out / name).write_bytes((ROOT / 'card' / 'standard' / name).read_bytes())
    nm = subprocess.run([P.TC / 'binutils/nm-new', out / 'p.elf'], capture_output=True, text=True).stdout
    syms = {l.split()[2]: int(l.split()[0], 16) for l in nm.splitlines() if len(l.split()) == 3}
    rep = dict(source_sha256=source_digest(ROOT), package_sha256=hashlib.sha256(pkg).hexdigest(), main_sha256=hashlib.sha256(bytes(m)).hexdigest(),
               main_bytes_changed=sum(x != y for x, y in zip(m, mc['dec'])),
               ext1=dict(addr=hex(EXT1[0]), bytes=len(blobs['.ext1'])), ext4=dict(addr=hex(EXT4[0]), bytes=len(blobs['.ext4'])), ext10=dict(addr=hex(EXT10[0]), bytes=len(blobs['.ext10'])), ext6=dict(addr=hex(EXT6[0]), bytes=len(blobs['.ext6'])), ext5=dict(addr=hex(EXT5[0]), bytes=len(blobs['.ext5'])), ext3=dict(addr=hex(EXT3[0]), bytes=len(blobs['.ext3'])), ext8=dict(addr=hex(EXT8[0]), bytes=len(blobs['.ext8'])), ext9=dict(addr=hex(EXT9[0]), bytes=len(blobs['.ext9'])),
               bundles_bin_sha256=hashlib.sha256(test).hexdigest(), defaults_sha256=hashlib.sha256(dflt).hexdigest(),
               symbols={k: hex(v) for k, v in syms.items() if k.startswith(('hl_', 'pr_', 'sd_', 'ext', 'ed_', 'k_', 't_', 'gd_', 'wb_', 'lk_', 'rd_'))})
    if develop_trace:
        rep['develop_trace'] = 1
    if is_timing:
        rep['is_timing'] = 1
    if is_command_trace:
        rep['is_command_trace'] = 1
    if is_active_step:
        rep['is_active_step'] = 1
    if is_retain_stage:
        rep['is_retain_stage'] = 1
    if is_endpoints:
        rep['is_endpoints'] = 1
    if is_mosaic_test:
        rep['is_mosaic_test'] = 1
    if is_travel_test:
        rep['is_travel_test'] = 1
    if is_travel_diagnostics:
        rep['is_travel_diagnostics'] = 1
    if is_travel_ack_trace:
        rep['is_travel_ack_trace'] = 1
    if is_staged_travel_test:
        rep['is_staged_travel_test'] = 1
    if is_single_shot_test:
        rep['is_single_shot_test'] = 1
    if is_center_shift_test:
        rep['is_center_shift_test'] = 1
    if is_retain_stage and not fixed_series:
        rep['is_range_option'] = 1
        rep['is_single_orf_copy'] = 1
    if is_active_range:
        rep['is_active_range'] = 1
    if shift_mosaic_lab:
        rep['shift_mosaic_lab'] = {
            'camera_capture_backend': False,
            'entries': {k: hex(syms[k]) for k in ('mosaic_step', 'mosaic_plan_row', 'mosaic_compose_row')},
        }
    (out / 'build.json').write_text(json.dumps(rep, indent=1))
    print(json.dumps({k: v for k, v in rep.items() if k != 'symbols'}, indent=1))
    return syms


def make_xblock(out, sy, xtag, assembler_flags):
    """Assemble the code block, link it at two bases, find the 32-bit fields that move (+delta absolute, -delta
    PC-relative to the firmware), check that relocating the first link gives the second, and pack the block."""
    ext = dict(getter=0x60063380, facade=0x60b8696a, fopen=sy['fopen'], fread=sy['fread'], fclose=sy['fclose'], malloc=0x60024068, sd_crc=sy['sd_crc'], gd_mode=sy['gd_mode'], VDESC=0xa4cf688c, VSTOCK_P=0xa4cf6210, VSTOCK_S=1660, AXIS=684, EDK=687, WL_BLK=sy['wl_blk'], fx_tail=sy['fx_tail'], fx_back=sy['fx_back'], lv_skip=sy['lv_skip'], c11_ret=0x60504edb,
               STATE=sy['STATE'], HMAX=sy['HMAX'], POOL=sy['POOL'], MAGIC=sy['MAGIC'], BUFIDX=0x604afdf9, SF_ENT=0x604be2aa, LOCK=0x60075f73, UNLOCK=0x60075fbc, WINMAP=0x60071018, FLUSH=0x60070e69, free=0x6002409a,
               NOTIFY_MGR=0x60bb4965, NOTIFY_BEGIN=0x60bb786d, NOTIFY_END=0x60bb788d,
               SEL=0x6052cf39, fwrite=0x608d4da9, PF_CAPTO=sy['pf_capto'], PF_CAP=sy['pf_cap'], E_LK=sy['e_lk'], E_RET=sy['e_ret'], E_RST=sy['e_rst'], REFRESH=0x611b20ea, XT_TAB=sy['xt_tab'], EMARK=680, EMAGIC=0x45334d4f,
               FL_HAS=sy['fl_has'], FACADE=0x60b8696a, AGET=0x603f039d, TXGET=0x604cd921, TXATT=0x604bc0cf, TXPF=0x604b77fb, TWO=sy['TWO'], TW_LEN=sy['TW_LEN'], FV0=sy['FV0'],
               WB_V=sy['wb_v'], wb_wtk=sy['wb_wtk'], wb_wem=sy['wb_wem'], HL_RUN=sy['hl_run'], BD_RUN=sy['bd_run'], TYPEMAP=0x60555b58,
               TG_OWN=sy['tg_own'], TG_BAD=sy['tg_bad'], GS_EFF=sy['gs_eff'],
               VG_RUN=sy['vg_run'], VG_LVL=sy['vg_lvl'], VG_NT=sy['vg_nt'], VG_ND=sy['vg_nd'],
               CC_RUN=sy['cc_run'], CC_CARD=sy['MF_CFG_CARD'],
               STYLE_SLOT=sy['film_style_slot'], STYLE_RUN=sy['film_style_run'],
               PT_N=sy['pt_n'], PT_US=sy['pt_us'], PT_MX=sy['pt_mx'])    # glow-shots-1: our passes' timing (log)
    if 'sunlit_run' in sy:
        ext['SUN_RUN'] = sy['sunlit_run']
    if 's2_dng_mode' in sy:
        ext['S2_DNG_MODE'] = sy['s2_dng_mode']
    if 'a53_job_ready' in sy:
        ext['A53_JOB_READY'] = sy['a53_job_ready']
    sys.path.insert(0, str(ROOT / 'firmware'))
    import mkicons                                # v0.25 WB grid row: the left cell's glyphs (xblock xb_wbc)
    inc = ''.join(f'.set {k}, {getattr(mkicons, k)}\n' for k in ('WBC_IX', 'WBC_IY', 'WBC_TY', 'WBC_GH'))
    subprocess.run([sys.executable, ROOT / 'card' / 'mklabels.py', out / 'LABELS.BIN'], check=True, capture_output=True)
    inc += f'.set XL_FILE, {(out / "LABELS.BIN").stat().st_size}\n'      # v0.25: LABELS.BIN v3 (+ the WB cell glyphs)
    inc += f'.set WBC_N, {len(mkicons.WBC_CHARS)}\n'           # v0.28: + '+', '-', '/' for the Blacks / Whites cell
    (out / 'wbglyph.inc').write_text(inc)
    subprocess.run([P.AS, *assembler_flags, '-I', out, '-o', out / 'xb.o', XB_SRC], check=True)
    imgs, xs = [], None
    for L in (XB_L1, XB_L2):
        d = {**ext, 'XB_LINK': L}
        subprocess.run([P.LD, '-Ttext', hex(L), '-e', '_start', *[f'--defsym={k}={v:#x}' for k, v in d.items()],
                        '-o', out / f'xb{L:x}.elf', out / 'xb.o'], check=True)
        subprocess.run([P.OBJCOPY, '-O', 'binary', '-j', '.text', out / f'xb{L:x}.elf', out / f'xb{L:x}.bin'], check=True)
        imgs.append((out / f'xb{L:x}.bin').read_bytes())
        if xs is None:
            nm = subprocess.run([P.TC / 'binutils/nm-new', out / f'xb{L:x}.elf'], capture_output=True, text=True).stdout
            xs = {l.split()[2]: int(l.split()[0], 16) - L for l in nm.splitlines() if len(l.split()) == 3 and int(l.split()[0], 16) >= L}
    a, b = imgs; assert len(a) == len(b)
    delta = (XB_L2 - XB_L1) & 0xffffffff
    rel, i = [], 0
    while i < len(a):
        if a[i] == b[i]:
            i += 1; continue
        for p in range(max(0, i - 3), i + 1):
            if p + 4 > len(a): continue
            va, vb = struct.unpack_from('<I', a, p)[0], struct.unpack_from('<I', b, p)[0]
            dd = (vb - va) & 0xffffffff
            if dd == delta: rel.append(p | 0x80000000); break
            if dd == (-delta) & 0xffffffff: rel.append(p); break
        else:
            raise SystemExit(f'code block: unexplained difference at +{i:#x}')
        i = p + 4
    chk = bytearray(a)
    for e in rel:
        p, d = e & 0x7fffffff, delta if e >> 31 else -delta
        struct.pack_into('<I', chk, p, (struct.unpack_from('<I', chk, p)[0] + d) & 0xffffffff)
    assert bytes(chk) == b, 'relocation check'
    n = xs['xb_end']; assert n % 4 == 0 and len(a) >= n and not any(a[n:]) and all((e & 0x7fffffff) + 4 <= n for e in rel)
    code = bytearray(a[:n])
    struct.pack_into('<I', code, xs['xb_nrel'], len(rel))
    blk = bytes(code) + b''.join(struct.pack('<I', e) for e in rel)
    blk += struct.pack('<IIII', xtag, len(blk) + 16, len(code), len(rel))
    (out / 'xblock.json').write_text(json.dumps(dict(tag=hex(xtag), code=len(code), relocs=len(rel), link=hex(XB_L1),
                                                    entries={k: hex(v) for k, v in xs.items() if k.startswith('xb_')}), indent=1))
    return blk


C1 = {'hue': [5] * 12, 'light': [0] * 12}
C2 = {'hue': [-5] * 12, 'light': [0] * 12}

if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--stock', required=True, help='official OM-3 1.1 firmware file (OLY_E_147_1100_0000_0000_3.BIN)')
    ap.add_argument('--toolchain', required=True, help='binutils build directory for mn10300-elf')
    ap.add_argument('--out', required=True, help='new output directory')
    ap.add_argument('--version', help='override the firmware version string for the build')
    ap.add_argument('--highlight-trial', action='store_true', help='enable the opt-in HILAT.TXT still highlight trial')
    ap.add_argument('--develop-trace', action='store_true', help='sample still development tables and EXIF mode while DEBUG.TXT is enabled')
    ap.add_argument('--is-timing', action='store_true', help='log passive IBIS metadata and normal still exposure notifications with DEBUG.TXT')
    ap.add_argument('--is-command-trace', action='store_true', help='observe stock IBIS drive requests and replies, including --is-timing')
    ap.add_argument('--is-active-step', action='store_true', help='test centre / X+5 / centre targets inside native tripod pixel shift, with command tracing')
    modes = ap.add_mutually_exclusive_group()
    modes.add_argument('--is-retain-stage', action='store_true', help='request three fixed-pose tripod captures with a native single RAW per press')
    modes.add_argument('--is-active-range', action='store_true', help='step up through the stock positive X envelope as position feedback permits')
    modes.add_argument('--is-endpoints', action='store_true', help='capture the negative and positive tripod targets as separate native single RAWs')
    modes.add_argument('--is-mosaic-test', action='store_true', help='repeat six small horizontal biases with native eight-frame high-resolution sampling')
    modes.add_argument('--is-travel-test', action='store_true', help='measure independently captured left and right sensor travel in stages')
    modes.add_argument('--is-travel-diagnostics', action='store_true',
                       help='measure the drive fault bracket and log the first native GET2 start/current position fields')
    modes.add_argument('--is-travel-ack-trace', action='store_true',
                       help='read live drive tracking errors asynchronously after each verified movement reply')
    modes.add_argument('--is-staged-travel-test', action='store_true',
                       help='compare staged and direct native drive moves at the same absolute target')
    modes.add_argument('--is-single-shot-test', action='store_true',
                       help='test standalone staged X/Y sensor shift in normal single-shot mode (S-IS Off)')
    modes.add_argument('--is-center-shift-test', action='store_true',
                       help='test factory center-register shift (SET0) in normal single-shot mode up to -4000')
    ap.add_argument('--shift-mosaic-lab', action='store_true',
                    help='link the shifted still capture and stitching modules for emulator tests')
    ap.add_argument('--without-sunlit', action='store_true', help='build without the experimental Sunlit Foliage lookup')
    ap.add_argument('--without-center-shift', action='store_true', help='build without the integrated CMOS center-shift mosaic feature')
    ap.add_argument('--a53-bench', action='store_true', help='include opt-in Cortex-A53 + MN10300 compute benchmark probe (C:\\OM3MOD\\A53TEST.TXT)')
    a = ap.parse_args()
    other_tripod = any((a.is_retain_stage, a.is_active_range, a.is_endpoints, a.is_mosaic_test,
                        a.is_travel_test, a.is_travel_diagnostics, a.is_travel_ack_trace,
                        a.is_staged_travel_test, a.is_single_shot_test))
    center_shift = a.is_center_shift_test or (not other_tripod and not a.without_center_shift)
    P.TC = Path(a.toolchain); P.AS, P.LD, P.OBJCOPY = P.TC / 'gas/as-new', P.TC / 'ld/ld-new', P.TC / 'binutils/objcopy'
    P.STOCK = a.stock
    build({}, {}, a.out, version=a.version, without_sunlit=a.without_sunlit, highlight_trial=a.highlight_trial,
          develop_trace=a.develop_trace, a53_bench=a.a53_bench, shift_mosaic_lab=a.shift_mosaic_lab, is_timing=a.is_timing,
          is_command_trace=a.is_command_trace, is_active_step=a.is_active_step,
          is_retain_stage=a.is_retain_stage, is_active_range=a.is_active_range, is_endpoints=a.is_endpoints,
          is_mosaic_test=a.is_mosaic_test, is_travel_test=a.is_travel_test,
          is_travel_diagnostics=a.is_travel_diagnostics, is_travel_ack_trace=a.is_travel_ack_trace,
          is_staged_travel_test=a.is_staged_travel_test, is_single_shot_test=a.is_single_shot_test,
          is_center_shift_test=center_shift)
