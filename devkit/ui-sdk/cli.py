#!/usr/bin/env python3
"""Developer CLI for the OM-3 Full-Stack Reverse-Engineering & Firmware SDK (`om3_sdk`).

Examples:
  python3 devkit/ui-sdk/cli.py check-text --stock $OM3_STOCK "显示风格" "经典黑红"
  python3 devkit/ui-sdk/cli.py find-string --stock $OM3_STOCK --lang zh-CN "标准"
  python3 devkit/ui-sdk/cli.py inspect-setting --stock $OM3_STOCK PICTURE_MODE 269 61
  python3 devkit/ui-sdk/cli.py list-facade
  python3 devkit/ui-sdk/cli.py inspect-container card/standard/LOOKS.BIN card/standard/CURVES.BIN
  python3 devkit/ui-sdk/cli.py space-report /tmp/build-dir
  python3 devkit/ui-sdk/cli.py audit-asm --stock $OM3_STOCK
  python3 devkit/ui-sdk/cli.py yc422 226,0,26
"""
from __future__ import annotations
import argparse
import json
import os
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'firmware'))

from om3_sdk import (  # noqa: E402
    AssemblySafetyAuditor,
    CADUCEUS_VIRTUAL_SID_BLOCKS,
    CardContainerInspector,
    FACADE_VTABLE_METHODS,
    HUD_FIELD_SPECS,
    HudField,
    HudPreset,
    IdNamespaceAuditor,
    LEICA_HUD_PRESETS,
    ResourceInspector,
    SectionBudgetAnalyzer,
    SettingId,
    StockSettingsInspector,
    emit_hud_table_asm,
    encode_utf16le_asm,
    rgb_pair_to_yc422_u32,
    rgb_to_ycbcr_bt601,
    yc422_u32_to_rgb_pair,
)


def _cmd_check_text(args: argparse.Namespace) -> int:
    res = ResourceInspector.from_stock_firmware(args.stock)
    pack = res.language(args.lang)
    rc = 0
    for text in args.texts:
        miss = pack.missing_glyphs(text)
        if not miss:
            print(f'OK       [{args.lang}] {text!r}')
        else:
            detail = ', '.join(f'{c} (U+{ord(c):04X})' for c in miss)
            print(f'MISSING  [{args.lang}] {text!r} -> {detail}')
            rc = 1
    return rc


def _cmd_find_string(args: argparse.Namespace) -> int:
    res = ResourceInspector.from_stock_firmware(args.stock)
    hits = res.find_strings(args.query, lang=args.lang, exact=args.exact)
    for sid, sref, ltxt, etxt in hits[: args.limit]:
        print(f'sid=0x{sid:04x}  str_ref=0x{sref:08x}  [{args.lang}] {ltxt!r}  [en] {etxt!r}')
    print(f'({len(hits)} match(es) total)')
    return 0


def _cmd_hud_table(args: argparse.Namespace) -> int:
    if args.keep:
        names = [x.strip() for x in args.keep.split(',') if x.strip()]
        keep = frozenset(HudField(n) for n in names)
        presets = (HudPreset(mode=1, name='Custom HUD Preset', keep_fields=keep),)
    else:
        presets = LEICA_HUD_PRESETS
    sys.stdout.write(emit_hud_table_asm(presets))
    return 0


def _cmd_list_hud_fields(_args: argparse.Namespace) -> int:
    for f, spec in HUD_FIELD_SPECS.items():
        offs = ', '.join(str(x) for x in spec.byte_offsets)
        print(f'{f.value:<24} slot={spec.slot:<3} item={spec.data_item:<3} offsets=[{offs}]  # {spec.description}')
    return 0


def _cmd_encode_str(args: argparse.Namespace) -> int:
    if args.stock:
        ResourceInspector.from_stock_firmware(args.stock).assert_glyphs({args.label: args.text}, lang=args.lang)
    print(encode_utf16le_asm(args.label, args.text))
    return 0


def _cmd_scan_mfmenu(args: argparse.Namespace) -> int:
    strs = IdNamespaceAuditor.scan_mfmenu_strings(ROOT / 'firmware' / 'src' / 'mfmenu.s')
    pack = ResourceInspector.from_stock_firmware(args.stock).language(args.lang) if args.stock else None
    for k, v in strs.items():
        miss = pack.missing_glyphs(v) if pack else []
        status = 'OK' if not miss else f'MISSING {miss}'
        print(f'{k:<14} = {v!r:<12} [{status}]')
    print(f'Scanned {len(strs)} mfmenu.s strings.')
    return 0


def _parse_sid_token(tok: str) -> int:
    key = tok.strip().upper()
    if key in SettingId.__members__:
        return int(SettingId[key])
    return int(tok, 0)


def _cmd_inspect_setting(args: argparse.Namespace) -> int:
    insp = StockSettingsInspector.from_stock_firmware(args.stock)
    for tok in args.sids:
        sid = _parse_sid_token(tok)
        info = insp.inspect(sid)
        label = f'{info.sid} (0x{info.sid:04x})' + (f' [{info.name}]' if info.name else '')
        nv = f'0x{info.nvram_prop_key:04x}' if info.nvram_prop_key is not None else 'None'
        print(f'=== Setting {label} ===')
        print(f'  NVRAM Property Key : {nv}')
        if info.validator is None:
            print('  Validator Record   : None (not in stock 1,712-entry table)')
        else:
            v = info.validator
            print(
                f'  Validator Record   : @ 0x{v.record_addr:08x}  attr={v.attr}  '
                f'list_ptr=0x{v.list_ptr:08x}  byte_len={v.byte_len}  elem_sz={v.elem_size}  '
                f'sub={v.sub_kind}  kind={v.val_kind}'
            )
            if info.allowed_values is not None:
                vals = ', '.join(str(x) for x in info.allowed_values)
                print(f'  Allowed Values ({len(info.allowed_values)}) : [{vals}]')
    return 0


def _cmd_list_facade(_args: argparse.Namespace) -> int:
    print('=== Settings Facade Vtable (0x60e57474, CALLS/rets ABI) ===')
    for m in FACADE_VTABLE_METHODS:
        hk = m.hook_symbol or '-'
        print(f'  [{m.index:>2}] 0x{m.vtable_addr:08x}  {m.name:<18} stock=0x{m.stock_target:08x}  hook={hk:<7}  {m.signature}')
    print('\n=== Custom Virtual SID Namespaces ===')
    for b in CADUCEUS_VIRTUAL_SID_BLOCKS:
        print(f'  {b.symbol:<4} 0x{b.start_sid:04x}..0x{b.end_sid:04x} ({b.count:>2})  {b.description}')
    return 0


def _cmd_inspect_container(args: argparse.Namespace) -> int:
    rc = 0
    for p in args.files:
        rep = CardContainerInspector.inspect_file(p)
        crc_str = (
            'N/A'
            if rep.crc_valid is None
            else (
                f'OK (0x{rep.actual_crc:08x})'
                if rep.crc_valid
                else f'MISMATCH (header=0x{rep.expected_crc:08x}, actual=0x{rep.actual_crc:08x})'
            )
        )
        if rep.crc_valid is False:
            rc = 1
        print(f'=== {p} ===')
        print(f'  Magic / Type : {rep.magic} - {rep.container_type}')
        print(f'  Total Bytes  : {rep.total_bytes:,}')
        print(f'  IEEE CRC-32  : {crc_str}')
        print(f'  Details      : {json.dumps(rep.details, ensure_ascii=False)}')
    return rc


def _cmd_space_report(args: argparse.Namespace) -> int:
    analyzer = SectionBudgetAnalyzer.from_build_dir(args.build_dir)
    if not analyzer.usages:
        print(f'No section binaries found in {args.build_dir}', file=sys.stderr)
        return 1
    print(analyzer.format_table())
    return 0 if all(u.status != 'OVERFLOW' for u in analyzer.usages) else 1


def _cmd_audit_asm(args: argparse.Namespace) -> int:
    issues = []
    for sub_dir in ('src', 'experimental'):
        d = ROOT / 'firmware' / sub_dir
        if d.is_dir():
            issues.extend(AssemblySafetyAuditor.scan_directory(d))
    rc = 0
    for iss in issues:
        print(f'[{iss.severity}] {iss.code} {iss.file}:{iss.line}: {iss.snippet} -> {iss.message}')
        if iss.severity == 'ERROR':
            rc = 1
    print(f'Assembly static scan complete: {len(issues)} issue(s) across firmware/{{src,experimental}}.')

    if args.stock:
        import build as fw_build
        from oe_container import parse
        comps = parse(Path(args.stock).read_bytes())
        hook_errs = AssemblySafetyAuditor.verify_hooks_against_main(
            fw_build.HOOKS, comps[0]['dec'], base_addr=fw_build.P.BASE
        )
        for err in hook_errs:
            print(f'[ERROR] HOOK_MISMATCH {err}')
            rc = 1
        print(f'Verified {len(fw_build.HOOKS)} hook sites against stock main.bin ({len(hook_errs)} error(s)).')
    return rc


def _parse_rgb(s: str) -> tuple[int, int, int]:
    parts = [int(x.strip(), 0) for x in s.split(',')]
    if len(parts) != 3 or any(not (0 <= c <= 255) for c in parts):
        raise ValueError(f'Expected R,G,B in 0..255, got {s!r}')
    return parts[0], parts[1], parts[2]


def _cmd_yc422(args: argparse.Namespace) -> int:
    rgb0 = _parse_rgb(args.rgb0)
    rgb1 = _parse_rgb(args.rgb1) if args.rgb1 else rgb0
    y0, cb0, cr0 = rgb_to_ycbcr_bt601(*rgb0)
    word = rgb_pair_to_yc422_u32(rgb0, rgb1)
    rt0, rt1 = yc422_u32_to_rgb_pair(word)
    print(f'RGB0 {rgb0} -> BT.601 YCbCr=({y0}, {cb0}, {cr0})')
    print(f'YC422 u32 (LE) = 0x{word:08x}  (round-trip RGB0={rt0}, RGB1={rt1})')
    return 0


def main(argv: list[str] | None = None) -> int:
    default_stock = os.environ.get('OM3_STOCK')
    ap = argparse.ArgumentParser(description='OM-3 Full-Stack Reverse-Engineering & Firmware SDK CLI')
    sub = ap.add_subparsers(dest='cmd', required=True)

    p_chk = sub.add_parser('check-text', help='Verify strings against OM-3 subset font')
    p_chk.add_argument('--stock', default=default_stock, required=default_stock is None, help='Path to OLY_E_147_1100_0000.BIN')
    p_chk.add_argument('--lang', default='zh-CN')
    p_chk.add_argument('texts', nargs='+')
    p_chk.set_defaults(fn=_cmd_check_text)

    p_fnd = sub.add_parser('find-string', help='Search stock multi-language string table')
    p_fnd.add_argument('--stock', default=default_stock, required=default_stock is None)
    p_fnd.add_argument('--lang', default='zh-CN')
    p_fnd.add_argument('--exact', action='store_true')
    p_fnd.add_argument('--limit', type=int, default=30)
    p_fnd.add_argument('query')
    p_fnd.set_defaults(fn=_cmd_find_string)

    p_hud = sub.add_parser('hud-table', help='Emit MN103E SIMF table for minimalist HUD')
    p_hud.add_argument('--keep', help='Comma-separated HudField names to keep (default: Leica 2-tier preset)')
    p_hud.set_defaults(fn=_cmd_hud_table)

    p_ls = sub.add_parser('list-hud-fields', help='List all reverse-engineered shooting-screen HUD fields')
    p_ls.set_defaults(fn=_cmd_list_hud_fields)

    p_enc = sub.add_parser('encode-str', help='Encode a UTF-16LE .hword assembly string')
    p_enc.add_argument('--stock', default=default_stock)
    p_enc.add_argument('--lang', default='zh-CN')
    p_enc.add_argument('label')
    p_enc.add_argument('text')
    p_enc.set_defaults(fn=_cmd_encode_str)

    p_scn = sub.add_parser('scan-mfmenu', help='List and glyph-validate all static strings in mfmenu.s')
    p_scn.add_argument('--stock', default=default_stock)
    p_scn.add_argument('--lang', default='zh-CN')
    p_scn.set_defaults(fn=_cmd_scan_mfmenu)

    p_set = sub.add_parser('inspect-setting', help='Inspect stock validator record, allowed values & NVRAM key for sid(s)')
    p_set.add_argument('--stock', default=default_stock, required=default_stock is None)
    p_set.add_argument('sids', nargs='+', help='Numeric sid (dec/hex) or SettingId enum name (e.g. PICTURE_MODE)')
    p_set.set_defaults(fn=_cmd_inspect_setting)

    p_fac = sub.add_parser('list-facade', help='Print Settings Facade vtable hooks and custom virtual sid blocks')
    p_fac.set_defaults(fn=_cmd_list_facade)

    p_cnt = sub.add_parser('inspect-container', help='Parse and verify CRC-32 of OM3MOD/*.BIN container file(s)')
    p_cnt.add_argument('files', nargs='+')
    p_cnt.set_defaults(fn=_cmd_inspect_container)

    p_spc = sub.add_parser('space-report', help='Print firmware extension section budget & headroom from a build dir')
    p_spc.add_argument('build_dir')
    p_spc.set_defaults(fn=_cmd_space_report)

    p_aud = sub.add_parser('audit-asm', help='Audit MN103E assembly pitfalls and (with --stock) verify all HOOKS')
    p_aud.add_argument('--stock', default=default_stock)
    p_aud.set_defaults(fn=_cmd_audit_asm)

    p_yc = sub.add_parser('yc422', help='Convert R,G,B to OM-3 BT.601 YCbCr and packed YC422 u32 word')
    p_yc.add_argument('rgb0', help='First pixel as R,G,B (e.g. 226,0,26)')
    p_yc.add_argument('rgb1', nargs='?', help='Optional second pixel as R,G,B')
    p_yc.set_defaults(fn=_cmd_yc422)

    args = ap.parse_args(argv)
    return args.fn(args)


if __name__ == '__main__':
    raise SystemExit(main())
