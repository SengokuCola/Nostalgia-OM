"""Native-pixel artwork for the film gate (Dual-Style: Leica Wetzlar Minimalist + Skeuomorphic Film + Stock).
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


def _draw_surround_triple():
    """Render matched 960x600 RGB images (im_leica, im_film, im_stock) sharing identical
    zone geometry so ONE RLE stream + compact palettes switches all 3 UI styles live:
      - Style 1 (im_leica): Ultra-minimalist Wetzlar matte anodized black + #E2001A red dot
      - Style 2 (im_film):  Brushed champagne titanium top plate + slotted screws + vulcanite
                            leatherette + stainless steel Film Memo Holder + 35mm sprocket
                            perforation tracks + seasoned brass inner chamfer
      - Style 0 (im_stock): Classic OM-3 Silver-Olive chassis
    """
    import random

    def px(v):
        return round(v * 15/8)

    def point(x, y):
        return (px(x), px(y))

    def box(x, y, xx, yy):
        return (*point(x, y), px(xx+1)-1, px(yy+1)-1)

    im_l = Image.new('RGB', (960, 600), '#121215')
    im_f = Image.new('RGB', (960, 600), '#181915')
    im_s = Image.new('RGB', (960, 600), '#333630')
    pl, pf, ps = ImageDraw.Draw(im_l), ImageDraw.Draw(im_f), ImageDraw.Draw(im_s)

    # 1. Top plate & bottom baseplate
    pl.rectangle(box(0, 0, 479, 26), fill='#17171b')
    pf.rectangle(box(0, 0, 479, 26), fill='#c8c1b2')
    ps.rectangle(box(0, 0, 479, 26), fill='#bcbeb2')
    for (y, cl), (_, cf), (_, cs) in zip(
        [(0, '#323238'), (1, '#232328'), (25, '#0e0e11'), (26, '#28282e'),
         (27, '#08080a'), (317, '#26262c'), (318, '#1a1a1f'), (319, '#121216')],
        [(0, '#ebe4d5'), (1, '#d8d1c2'), (25, '#9e9788'), (26, '#dfd8c8'),
         (27, '#0d0e0b'), (317, '#8f8879'), (318, '#b8b1a2'), (319, '#ccc5b6')],
        [(0, '#dedccf'), (1, '#cbcdc0'), (25, '#a5a79b'), (26, '#d2d2c4'),
         (27, '#191c19'), (317, '#95988c'), (318, '#b5b7ab'), (319, '#cbcdc1')],
    ):
        pl.rectangle(box(0, y, 479, y), fill=cl)
        pf.rectangle(box(0, y, 479, y), fill=cf)
        ps.rectangle(box(0, y, 479, y), fill=cs)

    # 2. Top-left emblem: Leica Wetzlar Red Dot in Style 1; Machined Slotted Screw in Style 2; seamless silver in Stock
    cx, cy, r = px(15), px(13), px(5)
    pl.ellipse((cx - r - 1, cy - r - 1, cx + r + 1, cy + r + 1), fill='#09090b')
    pl.ellipse((cx - r, cy - r, cx + r, cy + r), fill='#e2001a')
    pf.ellipse((cx - r - 1, cy - r - 1, cx + r + 1, cy + r + 1), fill='#756e60')
    pf.ellipse((cx - r, cy - r, cx + r, cy + r), fill='#ded7c8')
    pf.rectangle((cx - r + 2, cy - 1, cx + r - 2, cy + 1), fill='#3c3830')
    # Right top-plate machined screw (4px X-aligned at x=864..875, y=19..30 -> invisible matte top plate in Leica & Stock!)
    pf.rectangle((864, 19, 875, 30), fill='#8a8374')
    pf.rectangle((866, 20, 873, 29), fill='#dfd8ca')
    pf.rectangle((866, 24, 873, 25), fill='#3c3830')

    # 3. Left Film Transport Bay & Stainless Steel Film Memo Holder (Style 2) vs Clean Wetzlar Card (Style 1)
    for pen, cols, memo in (
        (pl, ('#111114', '#08080a', '#2c2c32', '#383840', '#09090b', '#2e2e35',
              '#19191e', '#ececef', '#ffffff', '#a6a6ad', '#0a0a0d', '#e2001a', '#2e2e35'), None),
        (pf, ('#171814', '#0b0c09', '#4a483e', '#857e70', '#0c0d0a', '#5c584a',
              '#1e201a', '#efe3ca', '#fff6e2', '#b0a286', '#0e0f0c', '#df4a28', '#5c584a'),
         ('#c6c9c2', '#70746d', '#0e0f0c')),
        (ps, ('#282b26', '#151714', '#53564b', '#96998e', '#121511', '#56594d',
              '#2b2d28', '#e6dfcc', '#f5eedc', '#b2a891', '#151713', '#edb553', '#585b50'), None),
    ):
        pen.rectangle(box(0, 28, 143, 316), fill=cols[0])
        pen.rectangle(box(143, 28, 143, 316), fill=cols[1])
        pen.rectangle(box(144, 28, 144, 316), fill=cols[2])
        pen.rectangle(box(144, 7, 144, 19), fill=cols[3])
        pen.rounded_rectangle(box(6, 36, 137, 246), 6, fill=cols[4], outline=cols[5])
        pen.rounded_rectangle(box(9, 39, 134, 243), 4, fill=cols[6])
        # Stainless Steel Film Memo Holder outer pocket rails (visible brushed steel in Style 2; blends into cols[6] in Leica/Stock!)
        rail_hi, rail_bevel, rail_sh = memo if memo else (cols[6], cols[6], cols[6])
        pen.rectangle(box(9, 110, 134, 172), fill=rail_sh)
        pen.rectangle(box(9, 111, 134, 171), fill=rail_bevel)
        pen.rectangle(box(9, 112, 134, 170), fill=rail_hi)
        # Active film card window inside the memo holder + right-hand thumb notch
        pen.rectangle(box(11, 114, 132, 168), fill=cols[7])
        pen.rectangle(box(11, 114, 132, 114), fill=cols[8])
        pen.rectangle(box(11, 168, 132, 168), fill=cols[9])
        if memo:
            # Classic circular thumb-pull cutout on right steel rail of the Film Memo Holder
            pen.rectangle(box(131, 134, 134, 148), fill=cols[7])
        for y in range(44, 242, 8):
            for x in (13, 128):
                pen.rectangle(box(x, y, x+2, y+2), fill=cols[10])
        pen.polygon([point(2,138), point(5,141), point(2,144)], fill=cols[11])
        pen.rectangle(box(12, 281, 131, 281), fill=cols[12])

    # 4. 35mm Film Sprocket Perforation Tracks above (y=58..74) and below (y=531..545) the 4:3 film gate
    # Strict 4-pixel X alignment (x = 312 + 52*k, width = 24px = 6 u32 words) keeps rim_words tiny!
    # In Leica Style 1, sprocket pixels match #121215 matte black -> 100% invisible pure minimalist frame!
    for k in range(11):
        sx0 = 312 + 52 * k
        sx1 = sx0 + 23
        for sy0, sy1 in ((58, 73), (531, 544)):
            pf.rectangle((sx0, sy0, sx1, sy1), fill='#090908')
            pf.rectangle((sx0, sy0, sx1, sy0 + 1), fill='#030303')
            pf.rectangle((sx0, sy1, sx1, sy1), fill='#3c362a')

    # 5. Right 4:3 Live-View Aperture Bezel: Dark Anodized Wetzlar (Style 1) vs Seasoned Brass Chamfer (Style 2)
    bezel_l = [(9,8,'#0b0b0e'),(8,7,'#4e4e56'),(7,6,'#2e2e35'),(6,6,'#111115'),
               (5,5,'#26262c'),(4,4,'#18181c'),(2,2,'#09090b'),(0,0,'#08080a')]
    bezel_f = [(9,8,'#0d0e0b'),(8,7,'#5c584c'),(7,6,'#d8a448'),(6,6,'#8f6724'),
               (5,5,'#1d1c17'),(4,4,'#c48e36'),(2,2,'#0b0a08'),(0,0,'#080807')]
    bezel_s = [(9,8,'#1f211d'),(8,7,'#aeb1a4'),(7,6,'#6f7468'),(6,6,'#1a1d19'),
               (5,5,'#52564b'),(4,4,'#32362e'),(2,2,'#10120e'),(0,0,'#101010')]
    for (inset, rad, cl), (_, _, cf), (_, _, cs) in zip(bezel_l, bezel_f, bezel_s):
        b = box(160-inset, 50-inset, 465+inset, 279+inset)
        r_px = px(rad)
        pl.rounded_rectangle(b, r_px, fill=cl)
        pf.rounded_rectangle(b, r_px, fill=cf)
        ps.rounded_rectangle(b, r_px, fill=cs)

    # 6. Tactile brushed metal (top plate) & vulcanite leatherette micro-grain across all 3 themes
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
        rl, rf, rs = im_l.getpixel((x, y)), im_f.getpixel((x, y)), im_s.getpixel((x, y))
        if all(
            im_l.getpixel((i, y)) == rl and im_f.getpixel((i, y)) == rf and im_s.getpixel((i, y)) == rs
            for i in range(x, end + 1)
        ):
            pl.line((x, y, end, y), fill=tuple(max(0, min(255, c + delta)) for c in rl))
            pf.line((x, y, end, y), fill=tuple(max(0, min(255, c + delta * 2)) for c in rf))
            ps.line((x, y, end, y), fill=tuple(max(0, min(255, c + delta)) for c in rs))
    return im_l, im_f, im_s


def gate_surround():
    """Draw on the 900 x 600 LCD grid (Leica Wetzlar + Skeuomorphic Brass Film + Stock Silver-Olive).
    Encode ONE shared geometry stream + 3 compact palette pairs for zero-overhead live switching."""
    import struct
    from itertools import groupby
    import numpy as np

    im_l, im_f, im_s = _draw_surround_triple()
    rl = np.asarray(im_l.crop((270, 0, 900, 600)), dtype=np.int32)
    rf = np.asarray(im_f.crop((270, 0, 900, 600)), dtype=np.int32)
    rs = np.asarray(im_s.crop((270, 0, 900, 600)), dtype=np.int32)
    vis_mask = np.ones((600, 630), dtype=bool)
    vis_mask[94:524, 298 - 270 : 874 - 270] = False

    # Quantize in joint 9D (RGB_leica, RGB_film, RGB_stock) space so features unique to one theme
    # (such as 35mm sprocket holes & brass chamfer in Film mode, or red dot in Leica) never alias!
    pts9 = np.concatenate([rl[vis_mask], rf[vis_mask], rs[vis_mask]], axis=1)
    uniq, inv, counts = np.unique(pts9, axis=0, return_inverse=True, return_counts=True)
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

    pal_l, pal_f, pal_s = [], [], []
    lut = np.zeros(len(uniq), dtype=np.uint8)
    for k, idxs in enumerate(clusters):
        rep = _cluster_rep(idxs)
        pal_l.append(tuple(int(x) for x in rep[0:3]))
        pal_f.append(tuple(int(x) for x in rep[3:6]))
        pal_s.append(tuple(int(x) for x in rep[6:9]))
        for idx in idxs:
            lut[idx] = 48 + k
    assert len(pal_l) == len(pal_f) == len(pal_s) == 29

    # OSD1 indices 77 (divider), 78 (metadata text), 79 (active physical-darkroom highlight)
    pal_l.extend([(0x68, 0x68, 0x72), (0xf6, 0xf6, 0xf8), (0xe2, 0x00, 0x1a)])
    pal_f.extend([(0x6e, 0x5d, 0x3f), (0xf5, 0xeb, 0xd6), (0xf2, 0xb8, 0x4b)])
    pal_s.extend([(0x8c, 0x90, 0x84), (0xf2, 0xee, 0xe0), (0xed, 0xb5, 0x53)])

    def pack_osd_pal(p_list):
        c_im = Image.new('RGB', (32, 1))
        c_im.putdata(p_list)
        return b''.join(bytes((y, u, v, 31)) for y, u, v in c_im.convert('YCbCr').getdata())

    colors_l = pack_osd_pal(pal_l)
    colors_f = pack_osd_pal(pal_f)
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
    pairs_f = ycc_words(im_f)
    pairs_s = ycc_words(im_s)
    palette = {}
    runs = bytearray()

    def warm_region(x, y):
        if 48 <= y < 476:
            return 40 <= x < 264
        if 4 <= y < 48:
            return 168 <= x < 264
        return 12 <= x < 264 and (476 <= y < 514 or 540 <= y < 576)

    marked = (((wl, wf, ws), (i // 160, not warm_region(2 * (i % 160), i // 160)))
              for i, (wl, wf, ws) in enumerate(zip(pairs_l, pairs_f, pairs_s)))
    for (_, fixed), region in groupby(marked, key=lambda item: item[1]):
        start = len(runs)
        if fixed:
            runs.extend(bytes(4))
        span = 0
        for (triple, _), group in groupby(region):
            count = sum(1 for _ in group)
            assert count < 32768
            index = palette.setdefault(triple, len(palette))
            runs.extend(struct.pack('<HH', count, index))
            span += count
        if fixed:
            size = len(runs) - start - 4
            assert span < 32768 and size <= 65535
            struct.pack_into('<HH', runs, start, 0x8000 | span, size)
    pal_l_bytes = b''.join(struct.pack('<I', wl) for wl, _, _ in palette)
    pal_f_bytes = b''.join(struct.pack('<I', wf) for _, wf, _ in palette)
    pal_s_bytes = b''.join(struct.pack('<I', ws) for _, _, ws in palette)
    return (bytes(runs) + bytes(4), pal_l_bytes, bytes(rim),
            b''.join(struct.pack('<I', word) for word in rim_words),
            colors_l, rim_bg_idx, pal_s_bytes, colors_s, pal_f_bytes, colors_f)
