#ifndef TINY_JPEG_H
#define TINY_JPEG_H

/*
 * Compact Baseline JPEG Decoder + EXIF Thumbnail Extractor (pure C, zero deps).
 * Decodes baseline DCT JPEGs (4:4:4, 4:2:2, 4:2:0, grayscale) — specifically
 * designed to decode 160x120 EXIF thumbnails embedded in every OM-3 JPEG in < 2ms.
 */

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>

/* Find embedded EXIF JPEG thumbnail inside first ~64 KiB of an OM-3 JPEG file.
 * Returns pointer & length of inner FF D8 ... FF D9 thumbnail, or falls back to outer JPEG. */
static inline const uint8_t *find_exif_thumbnail(const uint8_t *buf, size_t len, size_t *out_len) {
    if (len < 16 || buf[0] != 0xff || buf[1] != 0xd8) return NULL;
    size_t pos = 2;
    while (pos + 4 < len) {
        if (buf[pos] != 0xff) break;
        while (pos < len && buf[pos] == 0xff) pos++;
        if (pos >= len) break;
        uint8_t m = buf[pos++];
        if (m == 0xd9 || m == 0xda) break; /* EOI or SOS */
        if (m == 0x01 || (m >= 0xd0 && m <= 0xd8)) continue;
        if (pos + 2 > len) break;
        size_t seglen = ((size_t)buf[pos] << 8) | buf[pos + 1];
        if (seglen < 2 || pos + seglen > len) break;
        if (m == 0xe1 && seglen > 14 && memcmp(buf + pos + 2, "Exif\0\0", 6) == 0) {
            /* Scan inside APP1 EXIF segment for embedded SOI (FF D8 FF) ... EOI (FF D9) */
            const uint8_t *ex = buf + pos + 8;
            size_t exlen = seglen - 8;
            for (size_t i = 0; i + 4 < exlen; i++) {
                if (ex[i] == 0xff && ex[i+1] == 0xd8 && ex[i+2] == 0xff &&
                    (ex[i+3] == 0xdb || ex[i+3] == 0xe0 || ex[i+3] == 0xc0 || ex[i+3] == 0xc4)) {
                    for (size_t j = exlen - 2; j > i + 16; j--) {
                        if (ex[j] == 0xff && ex[j+1] == 0xd9) {
                            *out_len = (j + 2) - i;
                            return ex + i;
                        }
                    }
                }
            }
        }
        pos += seglen;
    }
    /* Fallback: if whole small JPEG fits in buffer */
    if (len >= 64 && buf[len-2] == 0xff && buf[len-1] == 0xd9) {
        *out_len = len;
        return buf;
    }
    return NULL;
}

/* Read EXIF IFD0 Orientation tag (0x0112) -> returns 1..8 (1 = normal) */
static inline int find_exif_orientation(const uint8_t *buf, size_t len) {
    if (!buf || len < 32 || buf[0] != 0xff || buf[1] != 0xd8) return 1;
    size_t pos = 2;
    while (pos + 4 < len) {
        if (buf[pos] != 0xff) break;
        while (pos < len && buf[pos] == 0xff) pos++;
        if (pos >= len) break;
        uint8_t m = buf[pos++];
        if (m == 0xd9 || m == 0xda) break;
        if (m == 0x01 || (m >= 0xd0 && m <= 0xd8)) continue;
        if (pos + 2 > len) break;
        size_t seglen = ((size_t)buf[pos] << 8) | buf[pos + 1];
        if (seglen < 2 || pos + seglen > len) break;
        if (m == 0xe1 && seglen > 16 && memcmp(buf + pos + 2, "Exif\0\0", 6) == 0) {
            const uint8_t *t = buf + pos + 8;
            size_t tlen = seglen - 8;
            int le = (t[0] == 'I' && t[1] == 'I');
            int be = (t[0] == 'M' && t[1] == 'M');
            if (!le && !be) return 1;
            uint32_t ifd0 = le ? (uint32_t)(t[4] | (t[5] << 8) | (t[6] << 16) | (t[7] << 24))
                               : (uint32_t)((t[4] << 24) | (t[5] << 16) | (t[6] << 8) | t[7]);
            if (ifd0 + 2 <= tlen) {
                uint16_t cnt = le ? (uint16_t)(t[ifd0] | (t[ifd0 + 1] << 8))
                                  : (uint16_t)((t[ifd0] << 8) | t[ifd0 + 1]);
                for (uint16_t i = 0; i < cnt && ifd0 + 2 + (size_t)(i + 1) * 12 <= tlen; i++) {
                    const uint8_t *e = t + ifd0 + 2 + (size_t)i * 12;
                    uint16_t tag = le ? (uint16_t)(e[0] | (e[1] << 8)) : (uint16_t)((e[0] << 8) | e[1]);
                    if (tag == 0x0112) {
                        uint16_t val = le ? (uint16_t)(e[8] | (e[9] << 8)) : (uint16_t)((e[8] << 8) | e[9]);
                        return (val >= 1 && val <= 8) ? (int)val : 1;
                    }
                }
            }
            return 1;
        }
        pos += seglen;
    }
    return 1;
}

/* Rotate RGB24 buffer upright according to EXIF Orientation (3=180, 6=90CW, 8=90CCW).
 * Returns newly malloc'd buffer if rotated (caller frees), or NULL if no rotation needed. */
static inline uint8_t *rgb_rotate_exif(const uint8_t *src, int w, int h, int orient, int *out_w, int *out_h) {
    *out_w = w;
    *out_h = h;
    if (!src || w <= 0 || h <= 0 || (orient != 3 && orient != 6 && orient != 8)) return NULL;
    uint8_t *dst = (uint8_t *)malloc((size_t)w * (size_t)h * 3u);
    if (!dst) return NULL;
    if (orient == 3) {
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                const uint8_t *p = src + ((size_t)(h - 1 - y) * (size_t)w + (size_t)(w - 1 - x)) * 3u;
                uint8_t *q = dst + ((size_t)y * (size_t)w + (size_t)x) * 3u;
                q[0] = p[0]; q[1] = p[1]; q[2] = p[2];
            }
        }
    } else if (orient == 6) {
        *out_w = h; *out_h = w;
        for (int y = 0; y < w; y++) {
            for (int x = 0; x < h; x++) {
                const uint8_t *p = src + ((size_t)(h - 1 - x) * (size_t)w + (size_t)y) * 3u;
                uint8_t *q = dst + ((size_t)y * (size_t)h + (size_t)x) * 3u;
                q[0] = p[0]; q[1] = p[1]; q[2] = p[2];
            }
        }
    } else if (orient == 8) {
        *out_w = h; *out_h = w;
        for (int y = 0; y < w; y++) {
            for (int x = 0; x < h; x++) {
                const uint8_t *p = src + ((size_t)x * (size_t)w + (size_t)(w - 1 - y)) * 3u;
                uint8_t *q = dst + ((size_t)y * (size_t)h + (size_t)x) * 3u;
                q[0] = p[0]; q[1] = p[1]; q[2] = p[2];
            }
        }
    }
    return dst;
}

/* ---- Compact Baseline JPEG Decoder ---- */
struct tj_huff {
    uint8_t  bits[17];
    uint8_t  vals[256];
    uint16_t maxcode[18];
    int32_t  delta[17];
    uint8_t  fast_sym[256];
    uint8_t  fast_len[256];
};

struct tj_comp {
    int id, hs, vs, qid, dc_id, ac_id, dc_pred;
};

struct tj_ctx {
    const uint8_t *src;
    size_t len, pos;
    uint32_t bitbuf;
    int bitcnt;
    int w, h, ncomp, hmax, vmax, rst_interval;
    struct tj_comp comp[4];
    int16_t qt[4][64];
    struct tj_huff dc_h[4], ac_h[4];
    int err;
};

static const uint8_t TJ_ZZ[64] = {
     0, 1, 8,16, 9, 2, 3,10, 17,24,32,25,18,11, 4, 5,
    12,19,26,33,40,48,41,34, 27,20,13, 6, 7,14,21,28,
    35,42,49,56,57,50,43,36, 29,22,15,23,30,37,44,51,
    58,59,52,45,38,31,39,46, 53,60,61,54,47,55,62,63
};

static void tj_build_huff(struct tj_huff *h) {
    memset(h->fast_len, 0, sizeof(h->fast_len));
    int code = 0, k = 0;
    for (int l = 1; l <= 16; l++) {
        h->delta[l] = k - code;
        for (int j = 0; j < h->bits[l]; j++) {
            if (l <= 8) {
                int shift = 8 - l;
                int base = code << shift;
                int cnt = 1 << shift;
                for (int f = 0; f < cnt; f++) {
                    h->fast_sym[base + f] = h->vals[k];
                    h->fast_len[base + f] = (uint8_t)l;
                }
            }
            code++; k++;
        }
        h->maxcode[l] = (uint16_t)code;
        code <<= 1;
    }
    h->maxcode[17] = 0xffff;
}

static inline void tj_fill(struct tj_ctx *c) {
    while (c->bitcnt <= 24) {
        if (c->pos >= c->len) {
            c->bitbuf <<= 8;
            c->bitcnt += 8;
            continue;
        }
        uint8_t b = c->src[c->pos++];
        if (b == 0xff) {
            if (c->pos < c->len && c->src[c->pos] == 0x00) {
                c->pos++;
            } else if (c->pos < c->len) {
                c->pos--; /* marker reached */
                b = 0;
            }
        }
        c->bitbuf = (c->bitbuf << 8) | b;
        c->bitcnt += 8;
    }
}

static inline int tj_get_bits(struct tj_ctx *c, int n) {
    if (n == 0) return 0;
    if (c->bitcnt < n) tj_fill(c);
    c->bitcnt -= n;
    return (int)((c->bitbuf >> c->bitcnt) & ((1u << n) - 1u));
}

static inline int tj_extend(int v, int n) {
    if (n == 0) return 0;
    int vt = 1 << (n - 1);
    return (v < vt) ? (v + 1 - (1 << n)) : v;
}

static inline int tj_decode_sym(struct tj_ctx *c, const struct tj_huff *h) {
    if (c->bitcnt < 16) tj_fill(c);
    int top8 = (int)((c->bitbuf >> (c->bitcnt - 8)) & 0xff);
    int fl = h->fast_len[top8];
    if (fl) {
        c->bitcnt -= fl;
        return h->fast_sym[top8];
    }
    int code = 0;
    for (int l = 1; l <= 16; l++) {
        code = (code << 1) | tj_get_bits(c, 1);
        if (code < h->maxcode[l]) {
            int idx = code + h->delta[l];
            return (idx >= 0 && idx < 256) ? h->vals[idx] : 0;
        }
    }
    c->err = 1;
    return 0;
}

static inline uint8_t tj_clamp8(int v) {
    return (uint8_t)(v < 0 ? 0 : (v > 255 ? 255 : v));
}

/* Standard integer AAN / LLM 8x8 IDCT */
static void tj_idct_block(const int16_t coef[64], uint8_t out[64]) {
    int tmp[64];
    for (int i = 0; i < 8; i++) {
        int s0 = coef[i + 0],  s1 = coef[i + 8],  s2 = coef[i + 16], s3 = coef[i + 24];
        int s4 = coef[i + 32], s5 = coef[i + 40], s6 = coef[i + 48], s7 = coef[i + 56];
        if ((s1 | s2 | s3 | s4 | s5 | s6 | s7) == 0) {
            int dc = s0 * 4;
            tmp[i+0]=tmp[i+8]=tmp[i+16]=tmp[i+24]=tmp[i+32]=tmp[i+40]=tmp[i+48]=tmp[i+56]=dc;
            continue;
        }
        int p2 = s2, p3 = s6;
        int p1 = (p2 + p3) * 2217;
        int t2 = p1 + p3 * (-7567);
        int t3 = p1 + p2 * 3135;
        int t0 = (s0 + s4) * 4096;
        int t1 = (s0 - s4) * 4096;
        int x0 = t0 + t3 + 512, x3 = t0 - t3 + 512;
        int x1 = t1 + t2 + 512, x2 = t1 - t2 + 512;

        t0 = s7; t1 = s5; t2 = s3; t3 = s1;
        p3 = t0 + t2; int p4 = t1 + t3; p1 = t0 + t3; p2 = t1 + t2;
        int p5 = (p3 + p4) * 4816;
        t0 *= 1223; t1 *= 8410; t2 *= 12586; t3 *= 6149;
        p1 = p5 + p1 * (-3685); p2 = p5 + p2 * (-10497);
        p3 *= (-8034); p4 *= (-1597);
        t3 += p1 + p4; t2 += p2 + p3; t1 += p2 + p4; t0 += p1 + p3;

        tmp[i+0]  = (x0 + t3) >> 10; tmp[i+56] = (x0 - t3) >> 10;
        tmp[i+8]  = (x1 + t2) >> 10; tmp[i+48] = (x1 - t2) >> 10;
        tmp[i+16] = (x2 + t1) >> 10; tmp[i+40] = (x2 - t1) >> 10;
        tmp[i+24] = (x3 + t0) >> 10; tmp[i+32] = (x3 - t0) >> 10;
    }
    for (int i = 0; i < 64; i += 8) {
        int s0 = tmp[i+0], s1 = tmp[i+1], s2 = tmp[i+2], s3 = tmp[i+3];
        int s4 = tmp[i+4], s5 = tmp[i+5], s6 = tmp[i+6], s7 = tmp[i+7];
        if ((s1 | s2 | s3 | s4 | s5 | s6 | s7) == 0) {
            uint8_t dc = tj_clamp8(((s0 + 16) >> 5) + 128);
            memset(out + i, dc, 8);
            continue;
        }
        int p2 = s2, p3 = s6;
        int p1 = (p2 + p3) * 2217;
        int t2 = p1 + p3 * (-7567);
        int t3 = p1 + p2 * 3135;
        int t0 = (s0 + s4) * 4096;
        int t1 = (s0 - s4) * 4096;
        int x0 = t0 + t3 + 65536 + (128 << 17), x3 = t0 - t3 + 65536 + (128 << 17);
        int x1 = t1 + t2 + 65536 + (128 << 17), x2 = t1 - t2 + 65536 + (128 << 17);

        t0 = s7; t1 = s5; t2 = s3; t3 = s1;
        p3 = t0 + t2; int p4 = t1 + t3; p1 = t0 + t3; p2 = t1 + t2;
        int p5 = (p3 + p4) * 4816;
        t0 *= 1223; t1 *= 8410; t2 *= 12586; t3 *= 6149;
        p1 = p5 + p1 * (-3685); p2 = p5 + p2 * (-10497);
        p3 *= (-8034); p4 *= (-1597);
        t3 += p1 + p4; t2 += p2 + p3; t1 += p2 + p4; t0 += p1 + p3;

        out[i+0] = tj_clamp8((x0 + t3) >> 17); out[i+7] = tj_clamp8((x0 - t3) >> 17);
        out[i+1] = tj_clamp8((x1 + t2) >> 17); out[i+6] = tj_clamp8((x1 - t2) >> 17);
        out[i+2] = tj_clamp8((x2 + t1) >> 17); out[i+5] = tj_clamp8((x2 - t1) >> 17);
        out[i+3] = tj_clamp8((x3 + t0) >> 17); out[i+4] = tj_clamp8((x3 - t0) >> 17);
    }
}

static void tj_decode_block(struct tj_ctx *c, struct tj_comp *cp, uint8_t out[64]) {
    int16_t coef[64];
    memset(coef, 0, sizeof(coef));
    const int16_t *q = c->qt[cp->qid & 3];
    int s = tj_decode_sym(c, &c->dc_h[cp->dc_id & 3]);
    int diff = tj_extend(tj_get_bits(c, s & 0xf), s & 0xf);
    cp->dc_pred += diff;
    coef[0] = (int16_t)(cp->dc_pred * q[0]);
    for (int k = 1; k < 64; ) {
        int rs = tj_decode_sym(c, &c->ac_h[cp->ac_id & 3]);
        if (rs == 0) break;
        int r = rs >> 4, sz = rs & 0xf;
        if (rs == 0xf0) { k += 16; continue; }
        k += r;
        if (k >= 64) break;
        int v = tj_extend(tj_get_bits(c, sz), sz);
        coef[TJ_ZZ[k]] = (int16_t)(v * q[k]);
        k++;
    }
    tj_idct_block(coef, out);
}

/* Decode baseline JPEG into caller-allocated RGB buffer (or malloc'd RGB888).
 * Returns 0 on success, sets *out_w, *out_h, *out_rgb (caller frees). */
static int tj_decode_rgb(const uint8_t *data, size_t len, int *out_w, int *out_h, uint8_t **out_rgb) {
    struct tj_ctx c;
    memset(&c, 0, sizeof(c));
    c.src = data; c.len = len;
    if (len < 16 || data[0] != 0xff || data[1] != 0xd8) return -1;
    c.pos = 2;
    int got_sos = 0;
    while (c.pos + 2 < len) {
        if (data[c.pos] != 0xff) { c.pos++; continue; }
        while (c.pos < len && data[c.pos] == 0xff) c.pos++;
        if (c.pos >= len) break;
        uint8_t m = data[c.pos++];
        if (m == 0xd9) break;
        if (m == 0x01 || (m >= 0xd0 && m <= 0xd8)) continue;
        if (c.pos + 2 > len) break;
        size_t slen = ((size_t)data[c.pos] << 8) | data[c.pos + 1];
        if (slen < 2 || c.pos + slen > len) break;
        const uint8_t *p = data + c.pos + 2;
        size_t plen = slen - 2;
        if (m == 0xdb) { /* DQT */
            size_t i = 0;
            while (i < plen) {
                uint8_t pq = p[i] >> 4, tq = p[i] & 0xf; i++;
                if (tq >= 4) break;
                for (int k = 0; k < 64 && i < plen; k++) {
                    if (pq == 0) { c.qt[tq][k] = p[i++]; }
                    else { c.qt[tq][k] = (int16_t)((p[i] << 8) | p[i+1]); i += 2; }
                }
            }
        } else if (m == 0xc0) { /* SOF0 baseline */
            if (plen < 6) return -2;
            c.h = (p[1] << 8) | p[2];
            c.w = (p[3] << 8) | p[4];
            c.ncomp = p[5];
            if (c.w <= 0 || c.h <= 0 || c.w > 2048 || c.h > 2048 || (c.ncomp != 1 && c.ncomp != 3)) return -3;
            c.hmax = 1; c.vmax = 1;
            for (int i = 0; i < c.ncomp; i++) {
                c.comp[i].id = p[6 + i*3];
                c.comp[i].hs = p[7 + i*3] >> 4;
                c.comp[i].vs = p[7 + i*3] & 0xf;
                c.comp[i].qid = p[8 + i*3];
                if (c.comp[i].hs > c.hmax) c.hmax = c.comp[i].hs;
                if (c.comp[i].vs > c.vmax) c.vmax = c.comp[i].vs;
            }
        } else if (m == 0xc4) { /* DHT */
            size_t i = 0;
            while (i + 17 <= plen) {
                int tc = p[i] >> 4, th = p[i] & 0xf; i++;
                if (th >= 4) break;
                struct tj_huff *h = tc ? &c.ac_h[th] : &c.dc_h[th];
                int tot = 0;
                for (int l = 1; l <= 16; l++) { h->bits[l] = p[i++]; tot += h->bits[l]; }
                if (i + (size_t)tot > plen || tot > 256) break;
                memcpy(h->vals, p + i, (size_t)tot);
                i += (size_t)tot;
                tj_build_huff(h);
            }
        } else if (m == 0xdd && plen >= 2) { /* DRI */
            c.rst_interval = (p[0] << 8) | p[1];
        } else if (m == 0xda) { /* SOS */
            int ns = p[0];
            for (int i = 0; i < ns && i < c.ncomp; i++) {
                int cid = p[1 + i*2];
                for (int k = 0; k < c.ncomp; k++) {
                    if (c.comp[k].id == cid) {
                        c.comp[k].dc_id = p[2 + i*2] >> 4;
                        c.comp[k].ac_id = p[2 + i*2] & 0xf;
                    }
                }
            }
            c.pos += slen;
            got_sos = 1;
            break;
        }
        c.pos += slen;
    }
    if (!got_sos || c.w <= 0 || c.h <= 0) return -4;

    uint8_t *rgb = (uint8_t *)malloc((size_t)c.w * (size_t)c.h * 3);
    if (!rgb) return -5;

    int mcu_w = c.hmax * 8, mcu_h = c.vmax * 8;
    int mcus_x = (c.w + mcu_w - 1) / mcu_w;
    int mcus_y = (c.h + mcu_h - 1) / mcu_h;
    uint8_t blk_y[4][64], blk_cb[64], blk_cr[64];
    int mcu_cnt = 0;

    for (int my = 0; my < mcus_y; my++) {
        for (int mx = 0; mx < mcus_x; mx++) {
            if (c.rst_interval && mcu_cnt > 0 && (mcu_cnt % c.rst_interval) == 0) {
                c.bitbuf = 0; c.bitcnt = 0;
                for (int k = 0; k < c.ncomp; k++) c.comp[k].dc_pred = 0;
                while (c.pos + 1 < c.len && !(c.src[c.pos] == 0xff && (c.src[c.pos+1] >= 0xd0 && c.src[c.pos+1] <= 0xd7))) c.pos++;
                if (c.pos + 2 <= c.len) c.pos += 2;
            }
            int yb = 0;
            for (int v = 0; v < c.comp[0].vs; v++)
                for (int h = 0; h < c.comp[0].hs; h++)
                    tj_decode_block(&c, &c.comp[0], blk_y[yb++]);
            if (c.ncomp == 3) {
                tj_decode_block(&c, &c.comp[1], blk_cb);
                tj_decode_block(&c, &c.comp[2], blk_cr);
            }
            for (int y = 0; y < mcu_h; y++) {
                int py = my * mcu_h + y;
                if (py >= c.h) break;
                uint8_t *row = rgb + ((size_t)py * (size_t)c.w + (size_t)(mx * mcu_w)) * 3;
                int yv = (y >> 3), yl = y & 7;
                int cy = (c.vmax == 2) ? (y >> 1) : y;
                for (int x = 0; x < mcu_w; x++) {
                    int px = mx * mcu_w + x;
                    if (px >= c.w) break;
                    int xh = (x >> 3), xl = x & 7;
                    int Y = blk_y[yv * c.comp[0].hs + xh][(yl << 3) + xl];
                    if (c.ncomp == 1) {
                        row[x*3+0] = row[x*3+1] = row[x*3+2] = (uint8_t)Y;
                    } else {
                        int cx = (c.hmax == 2) ? (x >> 1) : x;
                        int Cb = (int)blk_cb[(cy << 3) + cx] - 128;
                        int Cr = (int)blk_cr[(cy << 3) + cx] - 128;
                        int R = Y + ((91881 * Cr + 32768) >> 16);
                        int G = Y - ((22554 * Cb + 46802 * Cr - 32768) >> 16);
                        int B = Y + ((116130 * Cb + 32768) >> 16);
                        row[x*3+0] = tj_clamp8(R);
                        row[x*3+1] = tj_clamp8(G);
                        row[x*3+2] = tj_clamp8(B);
                    }
                }
            }
            mcu_cnt++;
        }
    }
    *out_w = c.w; *out_h = c.h; *out_rgb = rgb;
    return 0;
}

#endif
