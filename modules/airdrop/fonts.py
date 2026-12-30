import os
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

out_dir = Path(__file__).resolve().parent

# Auto-collect EVERY non-ASCII char from C sources + common iPhone name chars
src_text = (out_dir / 'airdrop_ui.c').read_text(encoding='utf-8') + \
           (out_dir / 'airdrop_net.h').read_text(encoding='utf-8')
extra_chars = (
    "的我的手机苹果华为小米荣耀红米魅族一加真我锤子索尼三星谷歌联想戴尔惠普华硕宏碁微星雷蛇奥林巴斯松下佳能尼康富士徕卡哈苏大疆"
    "平板电脑笔记本台式机服务器显示器电视耳机手表手环音箱路由器随身客厅卧室书房工作室公司办公家庭个人私用备用主力测试开发设计摄影后期剪辑游戏学习"
    "冷锋蓝远峰苍岭暗夜午夜深空星光玫瑰沙漠原色钛金属银黑白灰粉紫绿黄红橙青铜陶瓷磨砂亮光透明翡翠珊瑚薄荷天空白金黄金玫瑰金太空灰石墨蓝宝石"
    "尊享旗舰青春标准至尊大师探索折叠超薄迷你限定纪念定制特别国行港版美版日版全网通双卡"
    "新旧大小高低主副超长短快慢强弱真假好坏美酷帅甜萌猫狗兔熊龙虎鸟鱼花草树林山海风雪雨云星月日春秋冬夏东南西北中上下左右内外前后"
    "一二三四五六七八九十百千万零号台部个只张份套组代款型级版系代"
    "王李张刘陈杨黄赵吴周徐孙马朱胡郭何高林罗郑梁谢宋唐许韩冯邓曹彭曾肖田董袁潘于蒋蔡余杜叶程苏魏吕丁任沈姚卢姜崔钟谭陆汪范金石廖贾夏韦付方白邹孟熊秦邱江尹薛闫段雷侯龙史陶黎贺顾毛郝龚邵万钱严覃武戴莫孔向汤"
    "▲▼◀▶□·—，。：；！？（）【】《》「」『』“”‘’、…✓×＋－／"
)
cjk_set = sorted(set(c for c in (src_text + extra_chars) if ord(c) >= 128))
ASCII_CHARS = ''.join(chr(c) for c in range(32, 127))
ALL_CHARS_18 = ASCII_CHARS + ''.join(cjk_set)

# FONT24 (28px) is ONLY used for 10 short dialog/header titles — don't bake 100KB of unused 28px glyphs!
BIG_TITLE_CHARS = sorted(set(
    "AirDrop0123456789 "
    "无图像选择接收设备无线传送搜索正在连接等待接受发送完成已拒绝中断"
))
ALL_CHARS_24 = ''.join(BIG_TITLE_CHARS)

FONT_PATH = os.environ.get("OM3_CJK_FONT","/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc")

def bake_font(size: int, prefix: str, charset: str) -> str:
    font = ImageFont.truetype(FONT_PATH, size, index=2)
    ascent, descent = font.getmetrics()
    line_h = ascent + descent
    glyph_meta = []
    bitmap_bytes = bytearray()

    for ch in charset:
        cp = ord(ch)
        adv = max(4, int(round(font.getlength(ch))))
        bbox = font.getbbox(ch)
        if not bbox or ch == ' ':
            glyph_meta.append((cp, 0, 0, 0, 0, adv, 0))
            continue
        x0, y0, x1, y1 = bbox
        w, h = max(1, x1 - x0), max(1, y1 - y0)
        im = Image.new('L', (w, h), 0)
        ImageDraw.Draw(im).text((-x0, -y0), ch, font=font, fill=255)
        off = len(bitmap_bytes)
        raw = list(im.get_flattened_data()) if hasattr(im, 'get_flattened_data') else list(im.getdata())
        for i in range(0, len(raw), 2):
            p0 = int(min(255, round(((raw[i] / 255.0) ** 0.78) * 255))) if raw[i] else 0
            r1 = raw[i + 1] if (i + 1 < len(raw)) else 0
            p1 = int(min(255, round(((r1 / 255.0) ** 0.78) * 255))) if r1 else 0
            a0 = p0 >> 4
            a1 = p1 >> 4
            bitmap_bytes.append((a0 << 4) | a1)
        glyph_meta.append((cp, x0, y0, w, h, adv, off))

    glyph_meta.sort(key=lambda g: g[0])
    lines = [
        f'#define {prefix}_LINE_H {line_h}',
        f'#define {prefix}_COUNT {len(glyph_meta)}',
        f'static const struct ad_glyph {prefix}_GLYPHS[{len(glyph_meta)}] = {{',
    ]
    for cp, x0, y0, w, h, adv, off in glyph_meta:
        lines.append(f'  {{0x{cp:04x}, {x0}, {y0}, {w}, {h}, {adv}, {off}}},')
    lines.append('};')
    b_hex = ','.join(f'0x{b:02x}' for b in bitmap_bytes)
    lines.append(f'static const uint8_t {prefix}_BITS[{len(bitmap_bytes)}] = {{{b_hex}}};')
    print(f'Baked {prefix} ({size}px): {len(glyph_meta)} glyphs ({len(cjk_set)} CJK), {len(bitmap_bytes)} bytes')
    return '\n'.join(lines) + '\n'

hdr = [
    '#ifndef AIRDROP_FONT_H',
    '#define AIRDROP_FONT_H',
    '#include <stdint.h>',
    'struct ad_glyph { uint32_t cp; int8_t xoff, yoff; uint8_t w, h, adv; uint32_t off; };',
    bake_font(28, 'FONT24', ALL_CHARS_24),
    bake_font(22, 'FONT18', ALL_CHARS_18),
    '#endif',
]
(out_dir / 'airdrop_font.h').write_text('\n'.join(hdr), encoding='utf-8')
print('WROTE airdrop_font.h OK')
