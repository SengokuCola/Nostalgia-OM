"""Native-pixel artwork for the film gate (standard and classic black/red).
Square box ends and chassis geometry are drawn from primitives."""
from PIL import Image, ImageDraw, ImageFont


# Four inks per box end. The type band and frame reproduce each stock family's
# visual vocabulary on the native LCD grid. LookLab v1 stamps retain their own 48-pixel grid.
STOCK_INKS = {
    'Portra': ('#dab958', '#754675', '#f3e9cd'), 'Ektar': ('#b83735', '#e99b20', '#fff5d2'),
    'Ektachrome': ('#164978', '#d1ae54', '#f1f2e1'), 'Kodachrome': ('#c8422f', '#f6b83b', '#fff4cc'),
    'CineStill': ('#172e39', '#b94c3f', '#eee6cb'), 'Velvia': ('#407542', '#9a3278', '#f0edde'),
    'Provia': ('#146243', '#4166a6', '#e7eedf'), 'Pro': ('#347e64', '#873c65', '#f1efdf'),
    'NPS': ('#36755c', '#587ca8', '#efe9cb'), 'NHG': ('#35683c', '#bc835e', '#efebd8'),
    'Superia': ('#247348', '#aa3638', '#fff1d8'), 'Fuji': ('#317849', '#bc512e', '#faf2d7'),
    'Fujifilm': ('#23875e', '#614635', '#f5ead5'), 'Natura': ('#55775c', '#b28ba3', '#f6ebda'),
    'Sunlit': ('#4a6441', '#c28746', '#e9e1bd'),
}


def gate_labels(names):
    tiles = bytearray()
    inks = bytearray()
    offsets = bytearray()
    # A neutral index label for unknown recipes, followed by the three redrawn ends.
    for name in names:
        stock = {'Portra 800': 'portra', 'Gold 200': 'gold', 'ColorPlus 200': 'colorplus'}.get(name, name)
        im = Image.new('RGB', (144, 144), '#c4bd9e')
        draw = ImageDraw.Draw(im)

        def word(x, y, text, size, color, face='DejaVuSans-Bold.ttf'):
            draw.text((x, y), text, font=ImageFont.truetype(face, size), fill=color, anchor='lt')

        if stock == 'portra':
            for y in range(144):
                draw.line((0, y, 143, y), fill=(147, 137-y//5, 190-y//5))
            word(82, 16, '135-36', 16, '#fff7e4', 'DejaVuSerif.ttf')
            word(49, 48, '800', 48, '#fff9e8', 'DejaVuSerif.ttf')
            draw.rectangle((0, 104, 143, 143), fill='#edb738')
            word(7, 112, 'PORTRA', 29, '#695376', 'DejaVuSerif.ttf')
        elif stock == 'gold':
            draw.rectangle((0, 0, 143, 143), fill='#f3ab17')
            draw.polygon([(8,13),(30,13),(20,24),(30,34),(8,34)], fill='#ce3024')
            word(103, 9, '135', 15, '#302424')
            word(103, 27, '36 EXP', 9, '#302424')
            draw.rectangle((0, 61, 143, 128), fill='#201f20')
            word(5, 69, 'KODAK', 15, '#ef5142')
            word(66, 69, 'GOLD', 17, '#fff8ee')
            draw.rectangle((0, 111, 64, 117), fill='#985588')
            word(68, 96, '200', 33, '#fff9ea')
            draw.rectangle((0, 129, 143, 134), fill='#985588')
        elif stock == 'colorplus':
            import math
            draw.rectangle((0, 0, 143, 143), fill='#f3ad36')
            for x in range(144):
                draw.line((x, 54+int(18*math.sin(math.pi*x/144)**2), x, 143), fill='#c12735')
            word(6, 12, 'Kodak', 28, '#b6262c')
            word(103, 14, '200', 18, '#352920')
            word(5, 83, 'ColorPlus', 30, '#fff5db', 'DejaVuSansCondensed.ttf')
        elif name:
            family, _, speed = name.partition(' ')
            body, accent, paper = STOCK_INKS[family]
            draw.rectangle((0, 0, 143, 143), fill=body)
            draw.rectangle((0, 0, 143, 39), fill=paper)
            word(5, 8, family.upper(), min(28, 215 // len(family)), body)
            draw.polygon([(0, 104), (143, 69), (143, 91), (0, 126)], fill=accent)
            word(7, 46, speed or family, 36 if len(speed) <= 4 else 25, paper)
            word(7, 122, '135 / 36', 16, paper)
        else:
            draw.rectangle((0, 22, 143, 30), fill='#5b6a62')
            word(10, 53, 'FILM', 39, '#393c34')
            word(12, 106, '35 mm', 19, '#53554a')
        # Preserve the original painted ends' full sixteen-ink artwork.
        colors = 16 if stock in ('custom','portra','gold','colorplus') or not name else 4
        indexed = im.resize((80, 80), Image.Resampling.LANCZOS).quantize(colors=colors)
        offsets.extend(len(tiles).to_bytes(2, 'little'))
        pixels = indexed.tobytes()
        bits = 4 if colors == 16 else 2
        stride = 8 // bits
        for i in range(0, len(pixels), stride):
            packed = 0
            for index in pixels[i:i+stride]:
                packed = (packed << bits) | index
            tiles.append(packed)
        palette = bytes(indexed.getpalette()[:48]).ljust(48, bytes(1))
        for y, cb, cr in Image.frombytes('RGB', (16, 1), palette).convert('YCbCr').getdata():
            inks.extend((y, cb, y, cr))
    return bytes(tiles), bytes(inks), bytes(offsets)


def gate_frames():
    """Seven stops slide through a stationary aperture. Side labels shrink on the same path."""
    import struct
    stops = [(22,10), (51,14), (82,22), (122,38), (177,22), (216,14), (252,10)]
    data = bytearray()
    for offset in (0, .8,.6,.4,.2, -.8,-.6,-.4,-.2):
        for i, (top, side) in enumerate(stops):
            other = stops[max(0, min(6, i + (1 if offset > 0 else -1)))]
            y = round(top + abs(offset) * (other[0] - top))
            size = round(side + abs(offset) * (other[1] - side)) // 2 * 2
            show = 39 <= y and y + size <= 244
            name_y = y + (size - 16) // 2
            native_side = round(size * 600/320) & ~1
            data.extend(struct.pack('<5H', round(y * 600/320), native_side if show else 0,
                                    58 + native_side, round(name_y * 600/320), int(i == 3)))
    return bytes(data)


def _draw_surround():
    """Both palettes share one geometry stream for live theme changes."""
    import random

    def px(v):
        return round(v * 15/8)

    def point(x, y):
        return (px(x), px(y))

    def box(x, y, xx, yy):
        return (*point(x, y), px(xx+1)-1, px(yy+1)-1)

    im_l = Image.new('RGB', (960, 600), '#121215')
    im_s = Image.new('RGB', (960, 600), '#333630')
    pl, ps = ImageDraw.Draw(im_l), ImageDraw.Draw(im_s)

    # 1. Top plate & bottom baseplate
    pl.rectangle(box(0, 0, 479, 26), fill='#17171b')
    ps.rectangle(box(0, 0, 479, 26), fill='#bcbeb2')
    for (y, cl), (_, cs) in zip(
        [(0, '#323238'), (1, '#232328'), (25, '#0e0e11'), (26, '#28282e'),
         (27, '#08080a'), (317, '#26262c'), (318, '#1a1a1f'), (319, '#121216')],
        [(0, '#dedccf'), (1, '#cbcdc0'), (25, '#a5a79b'), (26, '#d2d2c4'),
         (27, '#191c19'), (317, '#95988c'), (318, '#b5b7ab'), (319, '#cbcdc1')],
    ):
        pl.rectangle(box(0, y, 479, y), fill=cl)
        ps.rectangle(box(0, y, 479, y), fill=cs)

    # Classic red dot
    cx, cy, r = px(15), px(13), px(5)
    pl.ellipse((cx - r - 1, cy - r - 1, cx + r + 1, cy + r + 1), fill='#09090b')
    pl.ellipse((cx - r, cy - r, cx + r, cy + r), fill='#e2001a')

    # Film selector
    for pen, cols in (
        (pl, ('#111114', '#08080a', '#2c2c32', '#383840', '#09090b', '#2e2e35',
              '#19191e', '#ececef', '#ffffff', '#a6a6ad', '#0a0a0d', '#e2001a', '#2e2e35')),
        (ps, ('#282b26', '#151714', '#53564b', '#96998e', '#121511', '#56594d',
              '#2b2d28', '#e6dfcc', '#f5eedc', '#b2a891', '#151713', '#edb553', '#585b50')),
    ):
        pen.rectangle(box(0, 28, 143, 316), fill=cols[0])
        pen.rectangle(box(143, 28, 143, 316), fill=cols[1])
        pen.rectangle(box(144, 28, 144, 316), fill=cols[2])
        pen.rectangle(box(144, 7, 144, 19), fill=cols[3])
        pen.rounded_rectangle(box(6, 36, 137, 246), 6, fill=cols[4], outline=cols[5])
        pen.rounded_rectangle(box(9, 39, 134, 243), 4, fill=cols[6])
        pen.rectangle(box(11, 114, 132, 168), fill=cols[7])
        pen.rectangle(box(11, 114, 132, 114), fill=cols[8])
        pen.rectangle(box(11, 168, 132, 168), fill=cols[9])
        for y in range(44, 242, 8):
            for x in (13, 128):
                pen.rectangle(box(x, y, x+2, y+2), fill=cols[10])
        pen.polygon([point(2,138), point(5,141), point(2,144)], fill=cols[11])
        pen.rectangle(box(12, 281, 131, 281), fill=cols[12])

    # 4:3 aperture
    bezel_l = [(9,8,'#0b0b0e'),(8,7,'#4e4e56'),(7,6,'#2e2e35'),(6,6,'#111115'),
               (5,5,'#26262c'),(4,4,'#18181c'),(2,2,'#09090b'),(0,0,'#08080a')]
    bezel_s = [(9,8,'#1f211d'),(8,7,'#aeb1a4'),(7,6,'#6f7468'),(6,6,'#1a1d19'),
               (5,5,'#52564b'),(4,4,'#32362e'),(2,2,'#10120e'),(0,0,'#101010')]
    for (inset, rad, cl), (_, _, cs) in zip(bezel_l, bezel_s):
        b = box(160-inset, 50-inset, 465+inset, 279+inset)
        r_px = px(rad)
        pl.rounded_rectangle(b, r_px, fill=cl)
        ps.rounded_rectangle(b, r_px, fill=cs)

    # Subtle surface grain
    rng = random.Random(310)
    for _ in range(1200):
        x, y = rng.randrange(900), rng.randrange(600)
        if px(158) <= x <= px(467) and px(48) <= y <= px(281):
            continue
        if 56 <= y <= 76 or 529 <= y <= 546:
            continue
        if (x - cx) ** 2 + (y - cy) ** 2 <= (r + 4) ** 2 or (862 <= x <= 877 and 17 <= y <= 32):
            continue
        delta = rng.choice((-2, 2))
        end = min(899, x + (rng.randrange(2, 7) if y < px(25) else 2))
        rl, rs = im_l.getpixel((x, y)), im_s.getpixel((x, y))
        if all(
            im_l.getpixel((i, y)) == rl and im_s.getpixel((i, y)) == rs
            for i in range(x, end + 1)
        ):
            pl.line((x, y, end, y), fill=tuple(max(0, min(255, c + delta)) for c in rl))
            ps.line((x, y, end, y), fill=tuple(max(0, min(255, c + delta)) for c in rs))
    return im_l, im_s


def gate_surround():
    """Encode the 900 x 600 rim and the two palette pairs."""
    import struct
    from itertools import groupby
    import numpy as np

    im_l, im_s = _draw_surround()
    rl = np.asarray(im_l.crop((270, 0, 900, 600)), dtype=np.int32)
    rs = np.asarray(im_s.crop((270, 0, 900, 600)), dtype=np.int32)
    vis_mask = np.ones((600, 630), dtype=bool)
    vis_mask[94:524, 298 - 270 : 874 - 270] = False

    # Quantize both RGB triples together so each index works in either palette.
    points = np.concatenate([rl[vis_mask], rs[vis_mask]], axis=1)
    uniq, inv, counts = np.unique(points, axis=0, return_inverse=True, return_counts=True)
    clusters = [[i] for i in range(len(uniq))]

    def _cluster_rep(idxs):
        w = counts[idxs][:, None]
        return np.rint((uniq[idxs] * w).sum(axis=0) / w.sum()).astype(np.int32)

    while len(clusters) > 29:
        best = None
        for i in range(len(clusters)):
            for j in range(i + 1, len(clusters)):
                merged = clusters[i] + clusters[j]
                rep = _cluster_rep(merged)
                linf = int(np.abs(uniq[merged] - rep).max())
                l2 = float(((uniq[merged] - rep) ** 2 * counts[merged][:, None]).sum())
                cost = (linf, l2)
                if best is None or cost < best[0]:
                    best = (cost, i, j)
        _, bi, bj = best
        clusters[bi] = clusters[bi] + clusters[bj]
        clusters.pop(bj)

    pal_l, pal_s = [], []
    lut = np.zeros(len(uniq), dtype=np.uint8)
    for k, idxs in enumerate(clusters):
        rep = _cluster_rep(idxs)
        pal_l.append(tuple(int(x) for x in rep[0:3]))
        pal_s.append(tuple(int(x) for x in rep[3:6]))
        for idx in idxs:
            lut[idx] = 48 + k
    assert len(pal_l) == len(pal_s) == 29

    # OSD1 indices 77 (divider), 78 (metadata text), 79 (active physical-darkroom highlight)
    pal_l.extend([(0x68, 0x68, 0x72), (0xf6, 0xf6, 0xf8), (0xe2, 0x00, 0x1a)])
    pal_s.extend([(0x8c, 0x90, 0x84), (0xf2, 0xee, 0xe0), (0xed, 0xb5, 0x53)])

    def pack_osd_pal(p_list):
        c_im = Image.new('RGB', (32, 1))
        c_im.putdata(p_list)
        return b''.join(bytes((y, u, v, 31)) for y, u, v in c_im.convert('YCbCr').getdata())

    colors_l = pack_osd_pal(pal_l)
    colors_s = pack_osd_pal(pal_s)
    right_idx = np.zeros((600, 630), dtype=np.uint8)
    right_idx[vis_mask] = lut[inv]
    frame = Image.new('L', (900, 600), 0)
    frame.paste(Image.fromarray(right_idx, mode='L'), (270, 0))
    ImageDraw.Draw(frame).rectangle((298, 94, 873, 523), fill=0)
    rim_bg_idx = frame.getpixel((400, 560))
    rim = bytearray()
    rim_words = {}
    for y in range(600):
        row = frame.crop((0, y, 900, y+1)).tobytes() + bytes(124)
        for word, group in groupby(struct.iter_unpack('<I', row)):
            count = sum(1 for _ in group)
            index = rim_words.setdefault(word[0], len(rim_words))
            if count == 256:
                rim.extend((255, index))
                count = 1
            rim.extend((count, index))
    rim.extend(bytes(2))
    assert len(rim_words) <= 256, len(rim_words)

    def ycc_words(src_im):
        raw = src_im.crop((0, 0, 320, 600)).convert('YCbCr').tobytes()
        return [y0 | ((u0+u1)//2)<<8 | y1<<16 | ((v0+v1)//2)<<24
                for y0,u0,v0,y1,u1,v1 in zip(*[iter(raw)]*6)]

    pairs_l = ycc_words(im_l)
    pairs_s = ycc_words(im_s)
    palette = {}
    runs = bytearray()

    def warm_region(x, y):
        if 48 <= y < 476:
            return 40 <= x < 264
        if 4 <= y < 48:
            return 168 <= x < 264
        return 12 <= x < 264 and (476 <= y < 514 or 532 <= y < 590)

    marked = (((wl, ws), (i // 160, not warm_region(2 * (i % 160), i // 160)))
              for i, (wl, ws) in enumerate(zip(pairs_l, pairs_s)))
    for (_, fixed), region in groupby(marked, key=lambda item: item[1]):
        start = len(runs)
        if fixed:
            runs.extend(bytes(4))
        span = 0
        for (pair, _), group in groupby(region):
            count = sum(1 for _ in group)
            assert count < 32768
            index = palette.setdefault(pair, len(palette))
            runs.extend(struct.pack('<HH', count, index))
            span += count
        if fixed:
            size = len(runs) - start - 4
            assert span < 32768 and size <= 65535
            struct.pack_into('<HH', runs, start, 0x8000 | span, size)
    pal_l_bytes = b''.join(struct.pack('<I', wl) for wl, _ in palette)
    pal_s_bytes = b''.join(struct.pack('<I', ws) for _, ws in palette)
    return (bytes(runs) + bytes(4), pal_l_bytes, bytes(rim),
            b''.join(struct.pack('<I', word) for word in rim_words),
            colors_l, rim_bg_idx, pal_s_bytes, colors_s)
