#!/usr/bin/env python3
"""Automated unit & integration tests for all 11 modules of `firmware/om3_sdk` and `devkit/ui-sdk/cli.py`."""
from __future__ import annotations
import io
import os
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'firmware'))
sys.path.insert(0, str(ROOT / 'devkit' / 'ui-sdk'))

import cli  # noqa: E402
from om3_sdk import (  # noqa: E402
    A53IscPort,
    A53Pool3Layout,
    ALL_STORE_M_SLOTS,
    AssemblySafetyAuditor,
    BUS_WINDOW_BYTES,
    CADUCEUS_VIRTUAL_SID_BLOCKS,
    CardContainerInspector,
    DisplayChannel,
    DisplayMmioReg,
    FACADE_VTABLE_METHODS,
    GUI_TOUCH_MSG_ID,
    GUI_TOUCH_OFFSCREEN_XY,
    GUI_TOUCH_REPLY_UNHANDLED,
    GuiState,
    GuiTouchKind,
    HudField,
    HudPreset,
    IdNamespaceAuditor,
    IspColorOffsets,
    KeyEvent,
    LEICA_HUD_PRESETS,
    LEICA_WETZLAR_THEME,
    MissingGlyphError,
    OM3I_SLOT,
    OM3M_SLOT,
    OM3S_SLOT,
    OM3U_SLOT,
    OsSeekWhence,
    PAL_BASE,
    PaletteEngine,
    PictureDesc,
    PmPaletteIndex,
    ResourceInspector,
    SCP_PROTECTED_COLOR_WHEEL_INDICES,
    SECTION_SPECS,
    STOCK_OFF_REF,
    STOCK_ON_REF,
    SectionBudgetAnalyzer,
    SettingId,
    StockSettingsInspector,
    TouchEvent,
    WidgetBoxMover,
    calc_q12_scale_step,
    choice_pic_entry,
    decode_type11,
    emit_hud_table_asm,
    emit_sec6_trampoline_asm,
    encode_type11,
    encode_utf16le_asm,
    icon_info_ref,
    is_isc_attach_error,
    pack_1bit_msb_rows,
    pack_nibble4,
    pic_ref,
    rgb_pair_to_yc422_u32,
    split_bus_window_span,
    str_ref,
    unpack_nibble4,
    yc422_u32_to_rgb_pair,
)


class TestOm3SdkPure(unittest.TestCase):
    def test_store_slots_do_not_overlap(self):
        self.assertEqual(OM3U_SLOT.cached_addr, 0x6295a700)
        self.assertEqual(OM3I_SLOT.cached_addr, 0x6295c700)
        self.assertEqual(OM3M_SLOT.cached_addr, 0x6295c800)
        self.assertEqual(OM3M_SLOT.version, 13)
        self.assertEqual(OM3M_SLOT.length, 92)
        self.assertEqual(OM3S_SLOT.cached_addr, 0x6295d700)
        # Verify ALL 7 Store M tail blocks are strictly non-overlapping and within 256 KiB Store M
        ordered = sorted(ALL_STORE_M_SLOTS, key=lambda s: s.offset_in_m)
        for a, b in zip(ordered, ordered[1:]):
            self.assertLessEqual(a.offset_in_m + a.length, b.offset_in_m, f'{a.name} overlaps {b.name}')
        self.assertLessEqual(ordered[-1].offset_in_m + ordered[-1].length, 0x40000)

    def test_utf16_encoder_and_mfmenu_scanner(self):
        asm = encode_utf16le_asm('mf_s_hud1', '曝光+张数')
        self.assertIn("0x66dd, 0x5149, '+', 0x5f20, 0x6570, 0", asm)
        strs = IdNamespaceAuditor.scan_mfmenu_strings(ROOT / 'firmware' / 'src' / 'mfmenu.s')
        self.assertEqual(strs['mf_s_theme'], '显示风格')
        self.assertEqual(strs['mf_s_th0'], '标准配色')
        self.assertEqual(strs['mf_s_th1'], '经典黑红')
        self.assertNotIn('mf_s_th2', strs)
        self.assertEqual(strs['mf_s_hud'], '取景显示')
        self.assertEqual(strs['mf_s_hud0'], '标准')
        self.assertEqual(strs['mf_s_hud1'], '曝光+张数')
        self.assertEqual(strs['mf_s_hud2'], '仅曝光')
        self.assertEqual(strs['mf_s_hud3'], '光学亮线')
        self.assertEqual(strs['mf_s_filmen'], '胶片滤镜')

    def test_id_collision_auditor_catches_overlap(self):
        clean_sy = {
            'ST_MF_SPLIT': 0x7f70,
            'ST_MF_END':   0x7faa,
            'FB_TITLE':    0x7fb0,
            'CR_ST0':      0x7f68,
            'SIB':         0x7d00,
            'SI_N':        96,
            'MFB':         0x7d80,
            'MF_N':        10,
        }
        IdNamespaceAuditor.assert_no_collisions(clean_sy)
        bad_sy = {**clean_sy, 'FB_TITLE': 0x7fa0}
        with self.assertRaises(AssertionError):
            IdNamespaceAuditor.assert_no_collisions(bad_sy)

    def test_hud_table_generator_and_monotonic_guard(self):
        asm = emit_hud_table_asm(LEICA_HUD_PRESETS)
        self.assertIn('SIMF 1, 4, 0', asm)
        self.assertIn('SIMF 2, 8, 8', asm)
        self.assertIn('SIMF 2, 80, 5', asm)
        self.assertNotIn(', 88, 0', asm)
        self.assertNotIn(', 88, 24', asm)
        self.assertNotIn(', 4, 2\n', asm)
        bad = (
            HudPreset(1, 'm1', frozenset({HudField.ISO})),
            HudPreset(2, 'm2', frozenset({HudField.ISO, HudField.APERTURE})),
        )
        with self.assertRaises(ValueError):
            emit_hud_table_asm(bad)

    def test_palette_inc_format_and_color_wheel_protection(self):
        self.assertIn(34, SCP_PROTECTED_COLOR_WHEEL_INDICES)
        self.assertIn(38, SCP_PROTECTED_COLOR_WHEEL_INDICES)
        self.assertNotIn(37, SCP_PROTECTED_COLOR_WHEEL_INDICES)
        inc = PaletteEngine.emit_pal_inc([(0x100, 0xFF112233, 0xFFE2001A)])
        self.assertIn(f'.set UI_PAL_BASE_C, 0x{PAL_BASE:08x}', inc)
        self.assertIn('.long 0x100, 0xff112233, 0xffe2001a', inc)
        self.assertEqual(str_ref(0x05b4), STOCK_OFF_REF)
        self.assertEqual(str_ref(0x00c6), STOCK_ON_REF)

    def test_icons_type11_nibble4_and_picture_desc(self):
        # 20x6 synthetic icon with runs across rows and >16 runs
        w, h = 20, 6
        pixels = bytes(
            [PmPaletteIndex.CLEAR] * 20
            + [PmPaletteIndex.OUTLINE_BLACK, PmPaletteIndex.WHITE] * 10
            + [PmPaletteIndex.RED] * 40
            + list(range(40))
        )
        stream = encode_type11(pixels, w, h, clamp_rows=True)
        dw, dh, dec = decode_type11(stream)
        self.assertEqual((dw, dh), (w, h))
        self.assertEqual(dec, pixels)

        stream_unclamped = encode_type11(pixels, w, h, clamp_rows=False)
        self.assertEqual(decode_type11(stream_unclamped), (w, h, pixels))

        # 4-bit nibble codec round-trip (even and odd length)
        nib_src = bytes([i % 16 for i in range(32)])
        self.assertEqual(unpack_nibble4(pack_nibble4(nib_src, 8)), nib_src)
        self.assertEqual(unpack_nibble4(pack_nibble4(b'\x03\x07\x0a')), b'\x03\x07\x0a\x00')

        # PictureDesc cached->uncached DMA promotion & alignment guard
        desc = PictureDesc(width=70, height=30, size=len(stream), payload_ptr=0x60f80000)
        raw_desc = desc.to_bytes()
        self.assertEqual(len(raw_desc), 24)
        parsed = PictureDesc.from_bytes(raw_desc)
        self.assertEqual(parsed.payload_ptr, 0xa0f80000)
        self.assertEqual(pic_ref(0x7fe0), (0x7fe0 << 16) | 3)
        self.assertEqual(icon_info_ref(0x7fe0), (0x7fe0 << 16) | 0x0c)
        self.assertEqual(len(choice_pic_entry(0x7fe0)), 16)

    def test_display_mmio_yc422_bus_window_and_widget_mover(self):
        self.assertEqual(DisplayChannel.EVF.mmio_base, 0x9bb88000)
        self.assertEqual(DisplayChannel.EVF.latched_base, 0x9bb8a000)
        self.assertEqual(DisplayChannel.REAR_TFT.mmio_base, 0x9bb90000)
        self.assertEqual(DisplayChannel.REAR_TFT.latched_base, 0x9bb92000)
        self.assertEqual(DisplayMmioReg.IMG2_DMA_SADR, 0x394)
        self.assertEqual(calc_q12_scale_step(320, 320), 4096)

        # 128 MiB bus window boundary split
        cross_addr = BUS_WINDOW_BYTES - 64
        spans = split_bus_window_span(cross_addr, 200)
        self.assertEqual(spans, [(cross_addr, 64), (BUS_WINDOW_BYTES, 136)])

        # BT.601 YC422 round-trip within +/-2 quantization
        leica_red = (226, 0, 26)
        word = rgb_pair_to_yc422_u32(leica_red, leica_red)
        rt0, rt1 = yc422_u32_to_rgb_pair(word)
        self.assertEqual(rt0, rt1)
        for a, b in zip(leica_red, rt0):
            self.assertLessEqual(abs(a - b), 2)

        # 1-bit MSB row packer (70x2 -> 9 bytes/row = 18 bytes)
        mask = [1 if x == 0 else 0 for x in range(70)] * 2
        packed = pack_1bit_msb_rows(mask, 70, 2)
        self.assertEqual(len(packed), 18)
        self.assertEqual(packed[0], 0x80)
        self.assertEqual(packed[9], 0x80)

        # WidgetBoxMover bounds validation & dual-aspect shift
        fake_main = bytearray(32)
        base = 0x61470000
        struct.pack_into('<4h4h', fake_main, 0, 100, 50, 80, 24, 120, 50, 80, 24)
        mover = WidgetBoxMover(fake_main, base_addr=base)
        mover.move_range(base, base, -20, 30, dy=10)
        rect = mover.read(base)
        self.assertEqual(rect.rect_800, (80, 60, 80, 24))
        self.assertEqual(rect.rect_900, (150, 60, 80, 24))
        with self.assertRaises(AssertionError):
            mover.move_range(base, base, -200, 0)

    def test_input_gui_and_sec6_trampoline(self):
        self.assertEqual(KeyEvent.S1_PRESS, 0x1000000)
        self.assertEqual(KeyEvent.S2_LONG, 0x1000007)
        self.assertEqual(KeyEvent.OK_HOLD - KeyEvent.OK_PRESS, 2)
        self.assertEqual(KeyEvent.OK_LONG - KeyEvent.OK_PRESS, 3)
        self.assertEqual(TouchEvent.TOUCH, 0x03000072)
        self.assertEqual(TouchEvent.FLICK, 0x03000078)
        self.assertEqual(GuiTouchKind.TAP, 4)
        self.assertEqual(GUI_TOUCH_MSG_ID, 109)
        self.assertEqual(GUI_TOUCH_REPLY_UNHANDLED, 0x0400001F)
        self.assertEqual(GUI_TOUCH_OFFSCREEN_XY, 999)
        self.assertEqual(GuiState.LIVE_VIEW, 0x0801)
        self.assertEqual(GuiState.SCP, 0x0304)
        self.assertEqual(GuiState.MENU, 0x020B)
        # Verify fixed E147 Picture Mode family SettingIds
        self.assertEqual(SettingId.PIC_FAMILY, 897)
        self.assertEqual(SettingId.PIC_FAMILY_NORMAL, 898)
        self.assertEqual(SettingId.PIC_FAMILY_ART, 899)
        self.assertEqual(SettingId.PIC_FAMILY_CRT, 900)
        self.assertEqual(SettingId.SELECTED_COLOR_SLOT, 901)
        self.assertEqual(SettingId.PIC_FAMILY_MONO, 988)
        self.assertEqual(SettingId.WHITE_BALANCE, 1578)
        mfb = next(b for b in CADUCEUS_VIRTUAL_SID_BLOCKS if b.symbol == 'MFB')
        self.assertEqual(mfb.count, 11)
        tramp = emit_sec6_trampoline_asm('my_tramp', 'my_ext13_fn', 'my_stock_fn')
        self.assertIn('mov (0xa32de58c),d0', tramp)
        self.assertIn('btst 0x20,d0', tramp)
        # Ensure emitted trampoline passes our own AssemblySafetyAuditor with zero issues!
        self.assertEqual(AssemblySafetyAuditor.scan_text(tramp), [])

    def test_memory_auditor_and_section_budget(self):
        bad_asm = (
            ' /* call 0x60024068 inside block comment is ignored */\n'
            ' call 0x60024068        # bare numeric call!\n'
            ' clr a0                 # invalid MN10300 opcode!\n'
            ' mov (0x9bb90008), d0   # forbidden CTRL3 bit-0 gate!\n'
            ' btst 0, d0             # zero bitmask warning!\n'
            ' mov (EYE_WORD), d0     # 32-bit EYE_WORD read warning!\n'
            'vsc_dma_entry:\n'
            ' and -8, d1             # truncates early d1=0x07 to 0x00 without btst 0x20, d1!\n'
            'vsc_dma_stock_cont:\n'
        )
        issues = AssemblySafetyAuditor.scan_text(bad_asm, 'test.s')
        codes = [i.code for i in issues]
        self.assertEqual(codes, [
            'ERR_BARE_CALL_JMP',
            'ERR_CLR_ADDR_REG',
            'ERR_VSC_CTRL3_GATE',
            'WARN_BTST_ZERO_MASK',
            'WARN_EYE_WORD_32BIT',
            'ERR_VSC_DMA_ZERO_MASK',
        ])

        # Real firmware/src must have zero ERROR-level issues (no bare branches, no clr aN, no CTRL3 gates!)
        real_errs = [
            i for i in AssemblySafetyAuditor.scan_directory(ROOT / 'firmware' / 'src')
            if i.severity == 'ERROR'
        ]
        self.assertEqual(real_errs, [])

        with tempfile.TemporaryDirectory() as td:
            tpath = Path(td)
            (tpath / 'ext12.bin').write_bytes(b'\x00' * (262144 - 112))
            (tpath / 'ext13.bin').write_bytes(b'\x00' * 500000)
            (tpath / 'GUIDES.BIN').write_bytes(b'\x00' * 14244)
            rep = SectionBudgetAnalyzer.from_build_dir(tpath)
            self.assertEqual(len(rep.usages), 3)
            by_name = {u.spec.name: u for u in rep.usages}
            self.assertEqual(by_name['.ext12'].status, 'TIGHT')
            self.assertEqual(by_name['.ext13'].status, 'OK')
            self.assertIn('GUIDES.BIN', rep.format_table())

    def test_containers_ipc_and_rtos_quirks(self):
        # Test against repo-committed card/standard/{LOOKS.BIN,CURVES.BIN}
        looks_rep = CardContainerInspector.inspect_file(ROOT / 'card' / 'standard' / 'LOOKS.BIN')
        self.assertEqual(looks_rep.magic, 'OM3P')
        self.assertTrue(looks_rep.crc_valid)
        self.assertEqual(looks_rep.details['look_count'], 20)

        curves_rep = CardContainerInspector.inspect_file(ROOT / 'card' / 'standard' / 'CURVES.BIN')
        self.assertEqual(curves_rep.magic, 'OM3K')
        self.assertTrue(curves_rep.crc_valid)

        # Corrupting 1 byte must flip crc_valid to False
        bad_curves = bytearray((ROOT / 'card' / 'standard' / 'CURVES.BIN').read_bytes())
        bad_curves[-1] ^= 0xFF
        self.assertFalse(CardContainerInspector.inspect_bytes(bad_curves).crc_valid)

        # Critical A53 ISC_ATTACH signed-handle quirk & non-POSIX OS_FSEEK whence
        self.assertFalse(is_isc_attach_error(0x80123450))  # Valid handle in 0x8xxxxxxx!
        self.assertTrue(is_isc_attach_error(0xFFFFFFFB))   # -5 error code
        self.assertFalse(is_isc_attach_error(0xFFFFFFF8))  # -8 outside -7..-1
        self.assertEqual(OsSeekWhence.SEEK_CUR, 0)
        self.assertEqual(OsSeekWhence.SEEK_END, 1)
        self.assertEqual(OsSeekWhence.SEEK_SET, 2)
        self.assertEqual(A53IscPort.SHELL_CC, 14)
        self.assertEqual(A53Pool3Layout.RAW1_CTRL_OFF, 0x01FFF000)
        self.assertEqual(IspColorOffsets.GAMMA_R_OFF, 1252)
        self.assertEqual(len(SECTION_SPECS), 15)
        self.assertEqual(len(FACADE_VTABLE_METHODS), 9)
        self.assertEqual(len(CADUCEUS_VIRTUAL_SID_BLOCKS), 18)

    def test_cli_pure_subcommands(self):
        buf = io.StringIO()
        with patch('sys.stdout', buf):
            self.assertEqual(cli.main(['list-facade']), 0)
            self.assertEqual(cli.main(['yc422', '226,0,26']), 0)
            self.assertEqual(
                cli.main([
                    'inspect-container',
                    str(ROOT / 'card' / 'standard' / 'LOOKS.BIN'),
                    str(ROOT / 'card' / 'standard' / 'CURVES.BIN'),
                ]),
                0,
            )
            self.assertEqual(cli.main(['audit-asm']), 0)
        out = buf.getvalue()
        self.assertIn('0x60e57474', out)
        self.assertIn('YC422 u32 (LE)', out)
        self.assertIn('LOOKS.BIN', out)

    def test_filmbox_img2_decoupled_from_histogram(self):
        ui_sdk = (ROOT / 'firmware' / 'src' / 'ui_sdk.inc').read_text(encoding='utf-8')
        ui_hud = (ROOT / 'firmware' / 'src' / 'ui_hud.inc').read_text(encoding='utf-8')
        filmbox = (ROOT / 'firmware' / 'src' / 'filmbox.s').read_text(encoding='utf-8')
        self.assertIn('sdk_filmbox_tick:', ui_sdk)
        self.assertIn('call fs_tick,[d2,d3,a2,a3],48', ui_sdk)
        self.assertIn('call fb_close,[d2,d3,a2,a3],24', ui_sdk)
        self.assertIn('call sdk_filmbox_tick,[d2,d3,a2,a3],28', ui_hud)
        self.assertIn('call fb_retire_pages,[d2,d3,a2,a3],20', filmbox)


@unittest.skipUnless(os.environ.get('OM3_STOCK'), 'OM3_STOCK not set')
class TestOm3SdkWithStockFirmware(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        from oe_container import parse
        cls.stock_path = os.environ['OM3_STOCK']
        raw = Path(cls.stock_path).read_bytes()
        cls.comps = parse(raw)
        cls.main_dec = cls.comps[0]['dec']
        cls.res = ResourceInspector.from_oe_components(cls.comps)
        cls.settings = StockSettingsInspector(cls.main_dec)

    def test_resource_languages_and_stock_strings(self):
        self.assertIn('zh-CN', self.res.languages)
        self.assertIn('en', self.res.languages)
        self.assertEqual(self.res.language('zh-CN').text(0x05b4), '关')
        self.assertEqual(self.res.language('zh-CN').text(0x00c6), '开')

    def test_subset_font_accepts_mfmenu_and_rejects_missing_cjk(self):
        strs = IdNamespaceAuditor.scan_mfmenu_strings(ROOT / 'firmware' / 'src' / 'mfmenu.s')
        self.res.assert_glyphs(strs, lang='zh-CN', ignore_chars=frozenset({'居'}))
        self.assertEqual(self.res.language('zh-CN').missing_glyphs('居中'), ['居'])
        self.assertEqual(self.res.language('zh-CN').missing_glyphs('正中'), [])
        with self.assertRaises(MissingGlyphError):
            self.res.assert_glyphs({'bad': '徕卡界面主题'}, lang='zh-CN')

    def test_palette_engine_on_real_main_bin(self):
        m = bytearray(self.main_dec)
        engine = PaletteEngine(LEICA_WETZLAR_THEME)
        diffs = engine.apply(m, lambda a: a - 0x60021020)
        self.assertGreater(len(diffs), 400)

    def test_stock_settings_inspector_on_real_main_bin(self):
        self.assertEqual(self.settings.validator_count, 1712)
        self.assertEqual(self.settings.unique_sid_count, 1658)
        # Shading Comp (sid 61) -> NVRAM key 0x8c21
        shd = self.settings.inspect(SettingId.SHADING_COMP)
        self.assertEqual(shd.nvram_prop_key, 0x8C21)
        # Noise Filter (sid 143) -> NVRAM key 0x9719
        nf = self.settings.inspect(SettingId.NOISE_FILTER)
        self.assertEqual(nf.nvram_prop_key, 0x9719)
        # Sharpness (sid 7) -> NVRAM key 0x8119
        shp = self.settings.inspect(SettingId.SHARPNESS)
        self.assertEqual(shp.nvram_prop_key, 0x8119)
        # PASM Mode (sid 109) is a physical dial with NVRAM key 0x8f31
        pasm = self.settings.inspect(SettingId.PASM_MODE)
        self.assertEqual(pasm.nvram_prop_key, 0x8F31)
        # Picture Mode (sid 111) uses kind=6 compound validator records (alt_ptr = 48 public GUI mode IDs)
        pm = self.settings.inspect(SettingId.PICTURE_MODE)
        self.assertEqual(pm.nvram_prop_key, 0x9481)
        self.assertEqual(len(pm.allowed_values), 48)
        for v in (1, 2, 3, 54, 55, 56, 64, 57, 58, 59, 65):
            self.assertIn(v, pm.allowed_values)
        # Selected COLOR slot (sid 901) alt_ptr holds (1, 54, 55, 56, 64)
        col_slot = self.settings.inspect(SettingId.SELECTED_COLOR_SLOT)
        self.assertEqual(col_slot.allowed_values, (1, 54, 55, 56, 64))
        # Fn Button (sid 47) has 50 stock button assignments
        fn_btn = self.settings.inspect(SettingId.FN_BUTTON)
        self.assertEqual(len(fn_btn.allowed_values), 50)
        # Still Aspect (sid 269) allowed values: (1=4:3, 3=16:9, 2=3:2, 4=1:1, 9=3:4)
        asp = self.settings.inspect(SettingId.STILL_ASPECT)
        self.assertEqual(asp.allowed_values, (1, 3, 2, 4, 9))

    def test_hook_verification_against_real_main_bin(self):
        import build as fw_build
        errs = AssemblySafetyAuditor.verify_hooks_against_main(
            fw_build.HOOKS, self.main_dec, base_addr=fw_build.P.BASE
        )
        self.assertEqual(errs, [])


if __name__ == '__main__':
    unittest.main()
