#ifndef AD_TINY_JP2_H
#define AD_TINY_JP2_H
/*
 * Small JPEG 2000 Part 1 encoder for RGB24 FileIcon previews. One layer,
 * LRCP, reversible colour transform, one 64x64 (or smaller) LL code-block
 * per tile/component. For large thumbnails encode only the low-resolution
 * image, leaving detail packets empty for the decoder's 5/3 interpolation.
 * The caller handles EXIF orientation before passing the RGB pixels.
 *
 * MQ probability transitions adapted from OpenJPEG 2.5.0 (mqc.c).
 */
/*
 * The copyright in this software is being made available under the 2-clauses
 * BSD License, included below. This software may be subject to other third
 * party and contributor rights, including patent rights, and no such rights
 * are granted under this license.
 *
 * Copyright (c) 2002-2014, Universite catholique de Louvain (UCL), Belgium
 * Copyright (c) 2002-2014, Professor Benoit Macq
 * Copyright (c) 2001-2003, David Janssens
 * Copyright (c) 2002-2003, Yannick Verschueren
 * Copyright (c) 2003-2007, Francois-Olivier Devaux
 * Copyright (c) 2003-2014, Antonin Descampe
 * Copyright (c) 2005, Herve Drolon, FreeImage Team
 * Copyright (c) 2008, Jerome Fimes, Communications & Systemes <jerome.fimes@c-s.fr>
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS `AS IS'
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifndef AD_ICON_SAMPLES
#define AD_ICON_SAMPLES 20000
#endif

typedef struct {
    uint32_t a, c;
    int ct, len;
    uint8_t ctx[19]; /* state index in high seven bits, MPS in bit 0 */
    uint8_t data[8193]; /* data[0] absorbs carry before the first output */
} tjp_mq;

static void tjp_byte(tjp_mq *m) {
    if (m->len >= (int)sizeof(m->data)-1) { m->ct = 8; return; }
    uint8_t *prev = &m->data[m->len];
    if (*prev != 255 && m->c >= (1u << 27)) {
        ++*prev;
        m->c &= (1u << 27)-1;
    }
    m->ct = *prev == 255 ? 7 : 8;
    int shift = 27 - m->ct;
    m->data[++m->len] = (uint8_t)(m->c >> shift);
    m->c &= (1u << shift)-1;
}

static void tjp_bit(tjp_mq *m, int context, unsigned bit) {
    static const struct { uint16_t qe; uint8_t mps, lps; } states[] = {
        {0x5601, 2, 3}, {0x3401, 4,12}, {0x1801, 6,18}, {0x0ac1, 8,24},
        {0x0521,10,58}, {0x0221,76,66}, {0x5601,14,13}, {0x5401,16,28},
        {0x4801,18,28}, {0x3801,20,28}, {0x3001,22,34}, {0x2401,24,36},
        {0x1c01,26,40}, {0x1601,58,42}, {0x5601,30,29}, {0x5401,32,28},
        {0x5101,34,30}, {0x4801,36,32}, {0x3801,38,34}, {0x3401,40,36},
        {0x3001,42,38}, {0x2801,44,38}, {0x2401,46,40}, {0x2201,48,42},
        {0x1c01,50,44}, {0x1801,52,46}, {0x1601,54,48}, {0x1401,56,50},
        {0x1201,58,52}, {0x1101,60,54}, {0x0ac1,62,56}, {0x09c1,64,58},
        {0x08a1,66,60}, {0x0521,68,62}, {0x0441,70,64}, {0x02a1,72,66},
        {0x0221,74,68}, {0x0141,76,70}, {0x0111,78,72}, {0x0085,80,74},
        {0x0049,82,76}, {0x0025,84,78}, {0x0015,86,80}, {0x0009,88,82},
        {0x0005,90,84}, {0x0001,90,86}, {0x5601,92,92}
    };
    unsigned i = m->ctx[context] >> 1, pred = m->ctx[context] & 1;
    unsigned q = states[i].qe;
    m->a -= q;
    if (bit == pred && m->a >= 0x8000) { m->c += q; return; }
    if ((m->a < q) == (bit != pred)) m->c += q;
    else m->a = q;
    m->ctx[context] = pred ^ (bit == pred ? states[i].mps : states[i].lps);
    do {
        m->a <<= 1;
        m->c <<= 1;
        if (!--m->ct) tjp_byte(m);
    } while (m->a < 0x8000);
}

/* One-pixel inactive border simplifies the eight-neighbour contexts. */
enum { TJP_STRIDE = 66 };
typedef struct {
    int16_t value;
    int8_t sign;  /* zero until the coefficient becomes significant */
    uint8_t visited;
} tjp_pixel;
typedef struct {
    tjp_pixel plane[TJP_STRIDE*TJP_STRIDE];
    tjp_mq mq;
} tjp_block;

static int tjp_zc(const tjp_pixel *p) {
    int h = !!p[-1].sign + !!p[1].sign;
    int v = !!p[-TJP_STRIDE].sign + !!p[TJP_STRIDE].sign;
    int d = !!p[-TJP_STRIDE-1].sign + !!p[-TJP_STRIDE+1].sign +
            !!p[TJP_STRIDE-1].sign + !!p[TJP_STRIDE+1].sign;
    if (h == 2) return 8;
    if (h) return v ? 7 : 5 + !!d;
    if (v) return 2 + v;
    return d > 2 ? 2 : d;
}

static void tjp_sign(tjp_mq *m, tjp_pixel *p) {
    int h = p[-1].sign + p[1].sign;
    int v = p[-TJP_STRIDE].sign + p[TJP_STRIDE].sign;
    int ctx = h ? 12 + (h*v > 0) - (h*v < 0) : 9 + !!v;
    int neg = p->value < 0;
    tjp_bit(m, ctx, neg ^ ((h ? h : v) < 0));
    p->sign = neg ? -1 : 1;
}

/* Significance propagation, magnitude refinement, then cleanup. Each
 * stripe is scanned down columns of four, including cleanup run mode. */
static void tjp_pass(tjp_block *b, int w, int h, int plane, int pass) {
    tjp_mq *m = &b->mq;
    for (int y = 0; y < h; y += 4) {
        int n = h-y < 4 ? h-y : 4;
        for (int x = 0; x < w; x++) {
            tjp_pixel *col = b->plane + (y+1)*TJP_STRIDE + x+1;
            int run = -1;
            if (pass == 2 && n == 4) {
                int k;
                for (k = 0; k < 4; k++) {
                    tjp_pixel *p = col+k*TJP_STRIDE;
                    if (p->visited || p->sign || tjp_zc(p)) break;
                }
                if (k == 4) {
                    for (run = 0; run < 4; run++)
                        if (abs(col[run*TJP_STRIDE].value) & (1 << plane)) break;
                    tjp_bit(m, 17, run < 4);
                    if (run == 4) continue;
                    tjp_bit(m, 18, run >> 1);
                    tjp_bit(m, 18, run & 1);
                }
            }
            for (int k = run < 0 ? 0 : run; k < n; k++) {
                tjp_pixel *p = col+k*TJP_STRIDE;
                int mag = abs(p->value), bit = (mag >> plane) & 1;
                if (pass == 1) {
                    if (p->sign && !p->visited)
                        tjp_bit(m, (mag >> (plane+2)) ? 16 : 14 + !!tjp_zc(p), bit);
                    continue;
                }
                if (p->sign || p->visited) {
                    if (pass == 2) p->visited = 0;
                    continue;
                }
                int ctx = tjp_zc(p);
                if (pass == 0 && !ctx) continue;
                p->visited = pass == 0;
                if (k != run) tjp_bit(m, ctx, bit);
                if (bit) tjp_sign(m, p);
            }
        }
    }
}

static int tjp_bits(unsigned value) {
    int n = 0;
    while (value) { n++; value >>= 1; }
    return n;
}

/* One packet contains at most one block. The two tag trees have just
 * their root. At most 44 header bits plus stuffing (leave eight bytes). */
static int tjp_packet(tjp_block *b, int w, int h, int bits, int trim,
                      uint8_t *out, size_t cap) {
    if (!cap) return 0;
    if (bits <= trim) { out[0] = 0; return 1; }
    tjp_mq *m = &b->mq;
    memset(m, 0, offsetof(tjp_mq, data)+1);
    m->a = 0x8000;
    m->ct = 12;
    m->ctx[0] = 8;
    m->ctx[17] = 6;
    m->ctx[18] = 92;
    for (int z = bits-1; z >= trim; --z)
        for (int pass = z == bits-1 ? 2 : 0; pass < 3; pass++)
            tjp_pass(b, w, h, z, pass);
    uint32_t end = m->c + m->a;
    m->c |= 0xffffu;
    if (m->c >= end) m->c -= 0x8000;
    for (int i = 0; i < 2; i++) { m->c <<= m->ct; tjp_byte(m); }
    if (m->len >= (int)sizeof(m->data)-1) return 0;
    int len = m->len - (m->data[m->len] == 255);

    int passes = (bits-trim)*3-2; /* 1, 4, 7 ... 22 */
    int nlen = 2 + tjp_bits(passes);
    int more = tjp_bits(len)-nlen;
    if (more < 0) more = 0;
    int sizes[] = {2, 10-bits, passes == 1 ? 1 : passes == 4 ? 4 : 9,
                   more+1, nlen+more};
    int values[] = {3, 1, passes == 1 ? 0 : passes == 4 ? 13 : 480+passes-6,
                    (2 << more)-2, len};
    int bytes = 0, left = 8;
    uint8_t header[8] = {0};
    for (int i = 0; i < 5; i++) {
        for (int j = sizes[i]-1; j >= 0; j--) {
            header[bytes] |= ((values[i] >> j) & 1) << --left;
            if (!left) {
                left = header[bytes] == 255 ? 7 : 8;
                bytes++;
            }
        }
    }
    if (left != 8) bytes++;
    if ((size_t)(bytes+len) > cap) return 0;
    memcpy(out, header, bytes);
    memcpy(out+bytes, m->data+1, len);
    return bytes+len;
}

static void tjp_be32(uint8_t *p, unsigned x) {
    p[0] = x >> 24; p[1] = x >> 16; p[2] = x >> 8; p[3] = x;
}

static size_t jp2_encode_rgb_icon(const uint8_t *rgb, int w, int h,
                                  uint8_t *out, size_t cap) {
    if (!rgb || !out || w < 5 || h < 5 || w > 2048 || h > 2048 || cap < 175)
        return 0;
    int levels = 0;
    while (((w + (1 << levels)-1) >> levels) *
           ((h + (1 << levels)-1) >> levels) > AD_ICON_SAMPLES) levels++;
    int step = 1 << levels, tile = 64*step;
    /* JP2 signature, file type, header (sRGB), codestream, SOC, SIZ,
     * COD (RCT, 5/3), QCD (no quantization, two guard bits). */
    static const uint8_t header[] = {
        0,0,0,12,'j','P',' ',' ',13,10,135,10,
        0,0,0,20,'f','t','y','p','j','p','2',' ',0,0,0,0,'j','p','2',' ',
        0,0,0,45,'j','p','2','h',0,0,0,22,'i','h','d','r',
        0,0,0,0,0,0,0,0,0,3,7,7,0,0,
        0,0,0,15,'c','o','l','r',1,0,0,0,0,0,16,
        0,0,0,0,'j','p','2','c',255,79,255,81,0,47,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,3,7,1,1,7,1,1,7,1,1,
        255,82,0,12,0,0,0,1,1,0,4,4,0,1,255,92,0,4,64,64
    };
    memcpy(out, header, sizeof(header));
    tjp_be32(out+48, h); tjp_be32(out+52, w);
    tjp_be32(out+93, w); tjp_be32(out+97, h);
    tjp_be32(out+109, tile); tjp_be32(out+113, tile);
    out[145] = levels;
    out[153] += 3*levels;
    size_t pos = sizeof(header);
    for (int i = 0; i < levels; i++) {
        out[pos++] = 72; out[pos++] = 72; out[pos++] = 80;
    }
    tjp_block *b = malloc(sizeof(*b));
    if (!b) return 0;
    int index = 0;
    for (int y = 0; y < h; y += tile) {
        for (int x = 0; x < w; x += tile) {
            int tw = w-x < tile ? w-x : tile, th = h-y < tile ? h-y : tile;
            int cw = (tw+step-1)/step, ch = (th+step-1)/step;
            static const uint8_t sot[] = {255,144,0,10,0,0,0,0,0,0,0,1,255,147};
            size_t start = pos;
            if (cap-pos < sizeof(sot)) goto fail;
            memcpy(out+pos, sot, sizeof(sot));
            out[pos+4] = index >> 8;
            out[pos+5] = index++;
            pos += sizeof(sot);
            for (int c = 0; c < 3; c++) {
                memset(b->plane, 0, sizeof(b->plane));
                int peak = 0;
                for (int j = 0; j < ch; j++) {
                    for (int i = 0; i < cw; i++) {
                        int r=0, g=0, blue=0, n=0;
                        for (int v=j*step; v < (j+1)*step && v < th; v++) {
                            for (int u=i*step; u < (i+1)*step && u < tw; u++) {
                                const uint8_t *p = rgb + ((y+v)*w + x+u)*3;
                                r += p[0]; g += p[1]; blue += p[2]; n++;
                            }
                        }
                        int value = c == 0 ? (r+2*g+blue)/(4*n)-128
                                           : ((c == 1 ? blue : r)-g)/n;
                        peak |= abs(value);
                        b->plane[(j+1)*TJP_STRIDE+i+1].value = value;
                    }
                }
                /* Omit two low bit-planes for luma, three for chroma.
                 * Full 8-bit samples are reconstructed by the decoder. */
                int trim = c == 0 ? 2 : 3;
                int written = tjp_packet(b, cw, ch, tjp_bits(peak), trim, out+pos, cap-pos);
                if (!written) goto fail;
                pos += written;
            }
            if (cap-pos < (size_t)(3*levels+2)) goto fail;
            memset(out+pos, 0, 3*levels);
            pos += 3*levels;
            tjp_be32(out+start+6, pos-start);
        }
    }
    out[pos++] = 255;
    out[pos++] = 217;
    tjp_be32(out+77, pos-77);
    free(b);
    return pos;
fail:
    free(b);
    return 0;
}

#endif
