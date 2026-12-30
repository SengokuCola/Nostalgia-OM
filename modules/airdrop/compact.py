#!/usr/bin/env python3
"""Build a compact header from the original nibble-alpha font. Uses only Python stdlib.

Run from airdrop_suite:
  python3 compact_font/convert.py
In airdrop_gfx.h replace the airdrop_font.h include with
  #include "compact_font/font.h"
and replace the two nibble-reading/painting lines in gfx_text with
  uint8_t alpha = ad_glyph_alpha(gl, bp, px, py);
  if (alpha) gfx_px_alpha(gx0 + px, gy0 + py, r, g, b, alpha);
Remove the now unused idx variable and idx++.
"""
import argparse
import re
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
HEADER = """/* Generated from airdrop_font.h by compact_font/convert.py. */
#ifndef AIRDROP_COMPACT_FONT_H
#define AIRDROP_COMPACT_FONT_H
#include <stdint.h>
struct ad_glyph {
    uint16_t cp, off;
    int8_t xoff, yoff;
    uint8_t w, h, adv, stride, bpp;
};

static inline uint8_t ad_glyph_alpha(const struct ad_glyph *g, const uint8_t *bp,
                                     unsigned x, unsigned y) {
    const uint8_t *row = bp + y * g->stride;
    if (g->bpp == 2)
        return (uint8_t)(((row[x >> 2] >> (6 - 2 * (x & 3))) & 3u) * 85u);
    return (row[x >> 3] & (0x80u >> (x & 7))) ? 255 : 0;
}
"""


def load_font(src, name):
    count = int(re.search(name + r'_COUNT (\d+)', src)[1])
    height = int(re.search(name + r'_LINE_H (\d+)', src)[1])
    table = src.split(name + '_GLYPHS')[1].split('};')[0]
    glyphs = [[int(x, 0) for x in row.split(',')]
              for row in re.findall(r'\{([^{}]+)\},', table)]
    assert count == len(glyphs)
    assert [g[0] for g in glyphs] == sorted(set(g[0] for g in glyphs))
    raw = re.search(name + r'_BITS\[\d+\] = \{(.*?)\};', src)[1]
    data = bytes.fromhex(raw.replace('0x', '').replace(',', ''))
    return glyphs, data, height


def convert(mode, path):
    src = (ROOT / 'airdrop_font.h').read_text(encoding='utf-8')
    code = '\n'.join((ROOT / name).read_text(encoding='utf-8')
                     for name in ['airdrop_ui.c', 'airdrop_net.h'])
    ui_chars = set(''.join(re.findall(r'"([^"\n]*)"', code)))
    parts = [HEADER]
    for name in ['FONT24', 'FONT18']:
        glyphs, data, height = load_font(src, name)
        parts.append(f'#define {name}_LINE_H {height}\n#define {name}_COUNT {len(glyphs)}')
        parts.append(f'static const struct ad_glyph {name}_GLYPHS[{name}_COUNT] = {{')
        bits = bytearray()
        aa_count = 0
        for cp, xoff, yoff, w, h, adv, off in glyphs:
            assert cp <= 0xffff and 0 <= off <= len(data)
            use_aa = (mode == 'aa' or (mode == 'mixed' and
                      (name == 'FONT24' or cp < 128 or chr(cp) in ui_chars)))
            bpp = 2 if use_aa else 1
            aa_count += int(use_aa)
            start = len(bits)
            stride = (w * bpp + 7) // 8
            bits.extend(bytes(stride * h))
            old_ink = new_ink = 0
            for i in range(w*h):
                y, x = divmod(i, w)
                a = (data[off + i//2] >> (0 if i & 1 else 4)) & 15
                quant = (a + 2)//5 if bpp == 2 else int(a >= 8)
                packed = start + y*stride + x*bpp//8
                shift = 8 - bpp - (x*bpp % 8)
                bits[packed] |= quant << shift
                assert bits[packed] >> shift & ((1 << bpp)-1) == quant
                old_ink += a
                new_ink += quant
            assert new_ink or not old_ink, f'empty glyph after quantization: {chr(cp)!r}'
            assert len(bits) <= 65535
            parts.append(f'    {{0x{cp:04x}, {start}, {xoff}, {yoff}, {w}, {h}, {adv}, {stride}, {bpp}}},')
        parts += ['};', f'static const uint8_t {name}_BITS[{len(bits)}] = {{']
        for i in range(0, len(bits), 32):
            parts.append('    ' + ','.join(f'0x{v:02x}' for v in bits[i:i+32]) + ',')
        parts.append('};')
        print(f'{mode} {name}: {len(glyphs)} glyphs, {aa_count} AA, '
              f'bitmap {len(data)} -> {len(bits)}, '
              f'zlib-9 {len(zlib.compress(data, 9))} -> {len(zlib.compress(bits, 9))}')
    parts += ['#endif', '']
    result = '\n'.join(parts)
    if not path.exists() or path.read_text(encoding='utf-8') != result:
        path.write_bytes(result.encode('utf-8'))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--mode', choices=['mixed', 'aa', 'mono'], default='mixed')
    parser.add_argument('--output', type=Path, default=HERE / 'font.h')
    args = parser.parse_args()
    convert(args.mode, args.output)
