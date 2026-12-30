#ifndef AIRDROP_GFX_H
#define AIRDROP_GFX_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include "compact_font/font.h"

#define UI_W 800
#define UI_H 600
#define TFT_PITCH 1664
#define EVF_W 1024
#define EVF_H 768
#define EVF_PITCH 2048

/* RGB888 staging canvas in normal A53 RAM (1.44 MB), then burst-converted to YC422 */
static uint8_t g_canvas[UI_H][UI_W * 3];

static inline void gfx_px(int x, int y, uint8_t r, uint8_t g, uint8_t b) {
    if ((unsigned)x >= UI_W || (unsigned)y >= UI_H) return;
    uint8_t *p = g_canvas[y] + x * 3;
    p[0] = r; p[1] = g; p[2] = b;
}

static inline void gfx_px_alpha(int x, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    if ((unsigned)x >= UI_W || (unsigned)y >= UI_H || a == 0) return;
    uint8_t *p = g_canvas[y] + x * 3;
    if (a == 255) { p[0] = r; p[1] = g; p[2] = b; return; }
    unsigned inv = 255u - a;
    p[0] = (uint8_t)((r * a + p[0] * inv + 127u) / 255u);
    p[1] = (uint8_t)((g * a + p[1] * inv + 127u) / 255u);
    p[2] = (uint8_t)((b * a + p[2] * inv + 127u) / 255u);
}

static void gfx_fill_rect(int x, int y, int w, int h, uint8_t r, uint8_t g, uint8_t b) {
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = x + w > UI_W ? UI_W : x + w;
    int y1 = y + h > UI_H ? UI_H : y + h;
    for (int py = y0; py < y1; py++) {
        uint8_t *row = g_canvas[py] + x0 * 3;
        for (int px = x0; px < x1; px++, row += 3) {
            row[0] = r; row[1] = g; row[2] = b;
        }
    }
}

static void gfx_fill_rect_alpha(int x, int y, int w, int h, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = x + w > UI_W ? UI_W : x + w;
    int y1 = y + h > UI_H ? UI_H : y + h;
    for (int py = y0; py < y1; py++)
        for (int px = x0; px < x1; px++)
            gfx_px_alpha(px, py, r, g, b, a);
}

static void gfx_fill_rrect(int x, int y, int w, int h, int rad, uint8_t r, uint8_t g, uint8_t b) {
    int r2 = rad * rad;
    for (int dy = 0; dy < h; dy++) {
        for (int dx = 0; dx < w; dx++) {
            int cx = (dx < rad) ? (rad - dx) : (dx >= w - rad ? dx - (w - rad - 1) : 0);
            int cy = (dy < rad) ? (rad - dy) : (dy >= h - rad ? dy - (h - rad - 1) : 0);
            if (cx * cx + cy * cy <= r2) gfx_px(x + dx, y + dy, r, g, b);
        }
    }
}

/* Sharp precision rectangle border (authentic OM-3 camera UI hairline / cursor frame) */
static void gfx_stroke_rect(int x, int y, int w, int h, int thick, uint8_t r, uint8_t g, uint8_t b) {
    if (w <= 0 || h <= 0 || thick <= 0) return;
    gfx_fill_rect(x, y, w, thick, r, g, b);
    gfx_fill_rect(x, y + h - thick, w, thick, r, g, b);
    gfx_fill_rect(x, y + thick, thick, h - 2 * thick, r, g, b);
    gfx_fill_rect(x + w - thick, y + thick, thick, h - 2 * thick, r, g, b);
}

/* Minimalist monochrome wireless / AirDrop wave glyph (no bubbly blue circle!) */


/* Decode 1 UTF-8 codepoint */
static uint32_t utf8_next(const char **sp) {
    const uint8_t *s = (const uint8_t *)*sp;
    if (!*s) return 0;
    uint32_t cp;
    if (*s < 0x80) { cp = *s++; }
    else if ((*s & 0xe0) == 0xc0 && s[1]) { cp = ((*s & 0x1f) << 6) | (s[1] & 0x3f); s += 2; }
    else if ((*s & 0xf0) == 0xe0 && s[1] && s[2]) { cp = ((*s & 0x0f) << 12) | ((s[1] & 0x3f) << 6) | (s[2] & 0x3f); s += 3; }
    else if ((*s & 0xf8) == 0xf0 && s[1] && s[2] && s[3]) { cp = ((*s & 0x07) << 18) | ((s[1] & 0x3f) << 12) | ((s[2] & 0x3f) << 6) | (s[3] & 0x3f); s += 4; }
    else { cp = '?'; s++; }
    *sp = (const char *)s;
    return cp;
}

static const struct ad_glyph *font_find(const struct ad_glyph *tab, int n, uint32_t cp) {
    int lo = 0, hi = n - 1;
    while (lo <= hi) {
        int mid = (lo + hi) >> 1;
        if (tab[mid].cp == cp) return &tab[mid];
        if (tab[mid].cp < cp) lo = mid + 1; else hi = mid - 1;
    }
    return NULL;
}

static int gfx_text_width(const char *s, int big) {
    const struct ad_glyph *tab = big ? FONT24_GLYPHS : FONT18_GLYPHS;
    int n = big ? FONT24_COUNT : FONT18_COUNT;
    int w = 0;
    while (*s) {
        uint32_t cp = utf8_next(&s);
        const struct ad_glyph *g = font_find(tab, n, cp);
        w += g ? g->adv : (big ? 16 : 13);
    }
    return w;
}

static void gfx_text(int x, int y, const char *s, int big, uint8_t r, uint8_t g, uint8_t b) {
    const struct ad_glyph *tab = big ? FONT24_GLYPHS : FONT18_GLYPHS;
    const uint8_t *bits = big ? FONT24_BITS : FONT18_BITS;
    int n = big ? FONT24_COUNT : FONT18_COUNT;
    int cx = x;
    while (*s) {
        uint32_t cp = utf8_next(&s);
        const struct ad_glyph *gl = font_find(tab, n, cp);
        if (!gl) {
            int fw = big ? 16 : 13;
            gfx_stroke_rect(cx + 2, y + (big ? 7 : 6), fw - 4, fw - 4, 1, r, g, b);
            cx += fw;
            continue;
        }
        if (gl->w && gl->h) {
            int gx0 = cx + gl->xoff;
            int gy0 = y + gl->yoff;
            const uint8_t *bp = bits + gl->off;
            for (int py = 0; py < gl->h; py++) {
                for (int px = 0; px < gl->w; px++) {
                    uint8_t alpha = ad_glyph_alpha(gl, bp, px, py);
                    if (alpha) gfx_px_alpha(gx0 + px, gy0 + py, r, g, b, alpha);
                }
            }
        }
        cx += gl->adv;
    }
}

/* Copy UTF-8 prefix of `s` into `out` that strictly fits within `max_w` pixels (appending "..." if clipped) */
static int gfx_fit_text(const char *s, int big, int max_w, char *out, size_t out_cap) {
    if (!out || out_cap == 0) return 0;
    out[0] = 0;
    if (!s || max_w <= 0) return 0;
    int full_w = gfx_text_width(s, big);
    if (full_w <= max_w) {
        strncpy(out, s, out_cap - 1);
        out[out_cap - 1] = 0;
        return full_w;
    }
    int dots_w = gfx_text_width("...", big);
    int budget = max_w - dots_w;
    if (budget < 0) budget = 0;
    const struct ad_glyph *tab = big ? FONT24_GLYPHS : FONT18_GLYPHS;
    int n = big ? FONT24_COUNT : FONT18_COUNT;
    const char *cur = s;
    int w = 0;
    size_t used = 0;
    while (*cur) {
        const char *prev = cur;
        uint32_t cp = utf8_next(&cur);
        const struct ad_glyph *g = font_find(tab, n, cp);
        int adv = g ? g->adv : (big ? 16 : 13);
        size_t clen = (size_t)(cur - prev);
        if (w + adv > budget || used + clen + 4 > out_cap) break;
        memcpy(out + used, prev, clen);
        used += clen;
        w += adv;
    }
    if (used + 4 <= out_cap) {
        memcpy(out + used, "...", 4);
        w += dots_w;
    } else {
        out[used] = 0;
    }
    return w;
}

static void gfx_text_clip(int x, int y, const char *s, int big, int max_w, uint8_t r, uint8_t g, uint8_t b) {
    char fit[160];
    gfx_fit_text(s, big, max_w, fit, sizeof(fit));
    if (fit[0]) gfx_text(x, y, fit, big, r, g, b);
}

/* Aspect-preserving cover/fit RGB thumbnail blit into card rectangle */
static void gfx_blit_thumb(int dx, int dy, int dw, int dh, const uint8_t *src, int sw, int sh) {
    if (!src || sw <= 0 || sh <= 0) return;
    /* Fit inside (dw, dh) with clean dark letterbox */
    int tw = dw, th = dw * sh / sw;
    if (th > dh) { th = dh; tw = dh * sw / sh; }
    int ox = dx + (dw - tw) / 2;
    int oy = dy + (dh - th) / 2;
    for (int y = 0; y < th; y++) {
        int sy = y * sh / th;
        const uint8_t *srow = src + (size_t)sy * (size_t)sw * 3;
        uint8_t *drow = g_canvas[oy + y] + ox * 3;
        for (int x = 0; x < tw; x++) {
            int sx = x * sw / tw;
            const uint8_t *sp = srow + sx * 3;
            drow[x*3+0] = sp[0]; drow[x*3+1] = sp[1]; drow[x*3+2] = sp[2];
        }
    }
}

static inline uint32_t rgb_pair_yc422(const uint8_t *p0, const uint8_t *p1) {
    int r0 = p0[0], g0 = p0[1], b0 = p0[2];
    int r1 = p1[0], g1 = p1[1], b1 = p1[2];
    int y0 = (19595 * r0 + 38470 * g0 + 7471 * b0 + 32768) >> 16;
    int y1 = (19595 * r1 + 38470 * g1 + 7471 * b1 + 32768) >> 16;
    int r = (r0 + r1) >> 1, g = (g0 + g1) >> 1, b = (b0 + b1) >> 1;
    int cb = ((-11056 * r - 21712 * g + 32768 * b + 32768) >> 16) + 128;
    int cr = ((32768 * r - 27440 * g - 5328 * b + 32768) >> 16) + 128;
    if (y0 < 0) y0 = 0; else if (y0 > 255) y0 = 255;
    if (y1 < 0) y1 = 0; else if (y1 > 255) y1 = 255;
    if (cb < 0) cb = 0; else if (cb > 255) cb = 255;
    if (cr < 0) cr = 0; else if (cr > 255) cr = 255;
    return (uint32_t)y0 | ((uint32_t)cb << 8) | ((uint32_t)y1 << 16) | ((uint32_t)cr << 24);
}

/* Alignment-safe 32-bit burst write to /dev/mem (ARM MT_DEVICE_nGnRnE safe!) */
static void ddr_copy_u32(volatile uint32_t *dst, const uint32_t *src, size_t nwords) {
    for (size_t i = 0; i < nwords; i++) dst[i] = src[i];
}

/* Convert rows [y0..y1) of 800x600 RGB888 canvas -> Rear TFT & EVF YC422 in staging buffer */
static void gfx_publish_band_to_pool3(uint8_t *fb_pair_base, int y0, int y1) {
    static uint32_t row_buf[EVF_PITCH / 4] __attribute__((aligned(16)));
    if (y0 < 0) y0 = 0;
    if (y1 > UI_H) y1 = UI_H;
    if (y0 >= y1) return;
    /* 1. Rear TFT: 800x600, pitch = 1664 bytes (416 u32 words) */
    for (int y = y0; y < y1; y++) {
        const uint8_t *src = g_canvas[y];
        for (int x = 0; x < UI_W; x += 2) {
            row_buf[x >> 1] = rgb_pair_yc422(src + x * 3, src + (x + 1) * 3);
        }
        for (int i = UI_W / 2; i < TFT_PITCH / 4; i++) row_buf[i] = 0x80108010u;
        ddr_copy_u32((volatile uint32_t *)(fb_pair_base + (size_t)y * TFT_PITCH), row_buf, TFT_PITCH / 4);
    }
    /* 2. EVF: 1024x768, pitch = 2048 bytes (512 u32 words), crisp 1.28x scale from 800x600 */
    int ey0 = (y0 * EVF_H) / UI_H;
    int ey1 = ((y1 * EVF_H) + UI_H - 1) / UI_H;
    if (ey0 < 0) ey0 = 0;
    if (ey1 > EVF_H) ey1 = EVF_H;
    uint8_t *evf_base = fb_pair_base + 0x100000u;
    for (int y = ey0; y < ey1; y++) {
        int sy = (y * UI_H) / EVF_H;
        const uint8_t *src = g_canvas[sy];
        for (int x = 0; x < EVF_W; x += 2) {
            int sx0 = (x * UI_W) / EVF_W;
            int sx1 = ((x + 1) * UI_W) / EVF_W;
            row_buf[x >> 1] = rgb_pair_yc422(src + sx0 * 3, src + sx1 * 3);
        }
        ddr_copy_u32((volatile uint32_t *)(evf_base + (size_t)y * EVF_PITCH), row_buf, EVF_PITCH / 4);
    }
}

#endif
