"""OM-3 finishing operations on display RGB, with a floating point base image."""
from functools import lru_cache

import numpy as np
from scipy.ndimage import convolve1d


LUMA = np.array([.299, .587, .114], dtype=np.float32)
FULL_WIDTH = 5184


def sharpness(image, level):
    h, w = image.shape[:2]
    strength = .05*level if level > 0 else -(0, .07, .14, .22, .31, .4)[-level]
    amount = max(-1, strength * min(4, (max(w, h)/1296)**2))
    y = image @ LUMA
    kernel = [.25, .5, .25]
    blurred = convolve1d(convolve1d(y, kernel, axis=1), kernel, axis=0)
    for start in range(1, h-1, 128):
        rows = slice(start, min(start+128, h-1))
        delta = amount * (y[rows, 1:-1] - blurred[rows, 1:-1])
        image[rows, 1:-1] = np.clip(image[rows, 1:-1] + delta[..., None], 0, 1)


@lru_cache(maxsize=3)
def grain_integrals(model, size):
    # Exact g6 camera tile. Its second half repeats the first 768 rows.
    tile = model.g6_tile(size, 0x9e3779b9 ^ size)[:768]
    channels = (tile[:, ::2], tile[:, 1::4], tile[:, 3::4])
    tables = []
    for plane, neutral in zip(channels, (48, 128, 128)):
        signed = plane.astype(np.int32) - neutral
        area = signed.cumsum(axis=0, dtype=np.int32).cumsum(axis=1, dtype=np.int32)
        tables.append(np.pad(area, ((1, 0), (1, 0))))
    return tables


def tile_average(table, xs, ys):
    """Average the periodic camera tile over each output pixel's sensor footprint."""
    h, w = np.array(table.shape)-1
    def integral(x, y):
        tx, rx = np.divmod(x, w)
        ty, ry = np.divmod(y[:, None], h)
        return ty*tx*table[h, w] + ty*table[h, rx] + tx*table[ry, w] + table[ry, rx]

    x0, y0 = xs[:-1], ys[:-1]
    x1, y1 = np.maximum(x0+1, xs[1:]), np.maximum(y0+1, ys[1:])
    total = integral(x1, y1) - integral(x1, y0) - integral(x0, y1) + integral(x0, y0)
    return (total / ((y1-y0)[:, None] * (x1-x0))).astype(np.float32)


def film_grain(image, film, model):
    strength = film.get("grain_strength", (0, 2, 3, 5)[film["film_grain"]])
    gain = (0, 400, 650, 1024, 1280, 1536)[strength] / (1024*255)
    color_gain = .86 * .4375 * gain
    h, w = image.shape[:2]
    scale = max(1, FULL_WIDTH/max(h, w))
    xs = [97 + np.floor(np.arange(w+1)*scale/k+.5).astype(int) for k in (1, 2, 2)]
    ys = 211 + np.floor(np.arange(h+1)*scale+.5).astype(int)
    planes = grain_integrals(model, film.get("grain_size", 2))
    for start in range(0, h, 64):
        end = min(start+64, h)
        row = image[start:end]
        ny, cb, cr = [tile_average(p, x, ys[start:end+1]) for p, x in zip(planes, xs)]
        y = row @ LUMA
        dy = np.clip(y + gain*ny, 0, 1) - y
        row[..., 0] += dy + color_gain * 1.402*cr
        row[..., 1] += dy - color_gain * (.344136*cb + .714136*cr)
        row[..., 2] += dy + color_gain * 1.772*cb
        np.clip(row, 0, 1, out=row)


def halation(image, level, hl):
    # Measure threshold excess and cell means as in firmware/halation.py. Only
    # the low-resolution fields describe the glow; the original RGB stays float.
    h, w = image.shape[:2]
    cell = max(1, 64 * max(w, h) / FULL_WIDTH)
    x = (np.arange(w)+.5) / cell
    y = (np.arange(h)+.5) / cell
    bx, by = x.astype(int), y.astype(int)
    starts = np.r_[0, np.flatnonzero(np.diff(bx))+1]
    n = np.outer(np.bincount(by), np.bincount(bx))
    excess = np.zeros(n.shape, dtype=np.float64)
    light = np.zeros_like(excess)
    for start in range(0, h, 128):
        rows = slice(start, start+128)
        lum = (image[rows] @ LUMA) * 255
        np.add.at(light, by[rows], np.add.reduceat(lum, starts, axis=1))
        np.add.at(excess, by[rows], np.add.reduceat(np.maximum(lum-hl.T, 0), starts, axis=1))
    light /= n
    excess *= 1024 * np.minimum(n/cell**2, 1) / n

    def blur(passes):
        result = excess
        for axis in (1, 0):
            for _ in range(passes):
                result = convolve1d(result, [.25, .5, .25], axis=axis, mode="nearest")
        return result

    v = (blur(hl.BLUR)*(256-hl.MIX) + blur(hl.BLUR2)*hl.MIX) / 256
    u = 255*v/(v+hl.K)
    fraction = 100*np.mean(u >= hl.COV_U)
    coverage = np.clip((hl.COV_HI-fraction)/(hl.COV_HI-hl.COV_LO), 0, 1)
    glow = u * (hl.GMAX[level]/256) * coverage
    if glow.max() < 1:
        return
    weight = np.minimum(255, hl.WMUL*(255-light))
    def horizontal(grid):
        return np.stack([np.interp(x-.5, np.arange(row.size), row) for row in grid])

    glow, weight = horizontal(glow), horizontal(weight)
    for start in range(0, h, 128):
        rows = slice(start, start+128)
        yr = np.clip(y[rows]-.5, 0, glow.shape[0]-1)
        i = yr.astype(int)
        j = np.minimum(i+1, glow.shape[0]-1)
        t = (yr-i)[:, None]
        intensity = glow[i]*(1-t) + glow[j]*t
        chroma = intensity*(weight[i]*(1-t) + weight[j]*t) / (256**2*255)
        row = image[rows]
        dy = (1 - row @ LUMA) * intensity * hl.KY / 65536
        cb, cr = chroma * hl.KCB, chroma * hl.KCR
        row[..., 0] += dy + 1.402*cr
        row[..., 1] += dy - .344136*cb - .714136*cr
        row[..., 2] += dy + 1.772*cb
        np.clip(row, 0, 1, out=row)
