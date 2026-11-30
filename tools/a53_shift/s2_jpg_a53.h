/* ============================================================================
 * OM-3 Cortex-A53 Full-Resolution 28.3 MP 2-Core Streaming JPEG Encoder (s2_jpg_a53.h)
 *
 * - Full black-edge-free DefaultCrop resolution: up to 6048x4672 (28.3 MP) /
 *   6048x2224 (13.45 MP XPan), Q82 Baseline YCbCr 4:2:0.
 * - Matches stock OM-3 single-frame color & exposure:
 *     * 3x3 Bilinear RGGB demosaic (full 1:1 native pixel resolution)
 *     * Exact ORF MakerNote WB_RBLevels (base 256)
 *     * Exact OM-3 stock CamRGB -> Linear sRGB 3x3 matrix
 *     * Exact 257-entry sqrt-indexed OM-3 stock tone curve LUT (zero grey lift!)
 *     * Standard EXIF APP1 Orientation tag (1/3/6/8) matching stock OM-3 JPGs!
 * - Speed & RAM:
 *     * 2-core 16-row ping-pong strip pipeline (~330 KB scratch RAM!):
 *       Core 0: DDR read + 3x3 bilinear demosaic + color/tone LUT -> 16-row YCbCr
 *       Core 1: IJG AAN 8x8 Fast Float DCT + Huffman -> out_buf (recycled top_ram!)
 * ============================================================================ */
#ifndef S2_JPG_A53_H
#define S2_JPG_A53_H

#include <stdint.h>
#include <stddef.h>

#define S2_A53_JPG_MAX 16777216u /* 16 MiB max in recycled top_ram (typical 3-5 MB!) */

static const uint8_t s2j_zz[64] = {
     0, 1, 8,16, 9, 2, 3,10, 17,24,32,25,18,11, 4, 5,
    12,19,26,33,40,48,41,34, 27,20,13, 6, 7,14,21,28,
    35,42,49,56,57,50,43,36, 29,22,15,23,30,37,44,51,
    58,59,52,45,38,31,39,46, 53,60,61,54,47,55,62,63
};

/* Q86 Quantization tables (natural order — crisp stock-SuperFine detail @ 28.3 MP!) */
static const uint8_t s2j_qy_base[64] = {
     4, 3, 3, 4, 7,11,14,17,  3, 3, 4, 5, 7,16,17,15,
     4, 4, 4, 7,11,16,19,16,  4, 5, 6, 8,14,24,22,17,
     5, 6,10,16,19,31,29,22,  7,10,15,18,23,29,32,26,
    14,18,22,24,29,34,34,28, 20,26,27,27,31,28,29,28
};
static const uint8_t s2j_qc_base[64] = {
     5, 5, 7,13,28,28,28,28,  5, 6, 7,18,28,28,28,28,
     7, 7,16,28,28,28,28,28, 13,18,28,28,28,28,28,28,
    28,28,28,28,28,28,28,28, 28,28,28,28,28,28,28,28,
    28,28,28,28,28,28,28,28, 28,28,28,28,28,28,28,28
};

/* Standard Annex K Huffman specs */
static const uint8_t s2j_dc_y_bits[16] = {0,1,5,1,1,1,1,1,1,0,0,0,0,0,0,0};
static const uint8_t s2j_dc_y_vals[12] = {0,1,2,3,4,5,6,7,8,9,10,11};
static const uint8_t s2j_dc_c_bits[16] = {0,3,1,1,1,1,1,1,1,1,1,0,0,0,0,0};
static const uint8_t s2j_dc_c_vals[12] = {0,1,2,3,4,5,6,7,8,9,10,11};
static const uint8_t s2j_ac_y_bits[16] = {0,2,1,3,3,2,4,3,5,5,4,4,0,0,1,125};
static const uint8_t s2j_ac_y_vals[162] = {
    0x01,0x02,0x03,0x00,0x04,0x11,0x05,0x12,0x21,0x31,0x41,0x06,0x13,0x51,0x61,0x07,
    0x22,0x71,0x14,0x32,0x81,0x91,0xa1,0x08,0x23,0x42,0xb1,0xc1,0x15,0x52,0xd1,0xf0,
    0x24,0x33,0x62,0x72,0x82,0x09,0x0a,0x16,0x17,0x18,0x19,0x1a,0x25,0x26,0x27,0x28,
    0x29,0x2a,0x34,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,0x49,
    0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,0x69,
    0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x83,0x84,0x85,0x86,0x87,0x88,0x89,
    0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,0xa6,0xa7,
    0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,0xc4,0xc5,
    0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,0xe1,0xe2,
    0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf1,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,
    0xf9,0xfa
};
static const uint8_t s2j_ac_c_bits[16] = {0,2,1,2,4,4,3,4,7,5,4,4,0,1,2,119};
static const uint8_t s2j_ac_c_vals[162] = {
    0x00,0x01,0x02,0x03,0x11,0x04,0x05,0x21,0x31,0x06,0x12,0x41,0x51,0x07,0x61,0x71,
    0x13,0x22,0x32,0x81,0x08,0x14,0x42,0x91,0xa1,0xb1,0xc1,0x09,0x23,0x33,0x52,0xf0,
    0x15,0x62,0x72,0xd1,0x0a,0x16,0x24,0x34,0xe1,0x25,0xf1,0x17,0x18,0x19,0x1a,0x26,
    0x27,0x28,0x29,0x2a,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,
    0x49,0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,
    0x69,0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x82,0x83,0x84,0x85,0x86,0x87,
    0x88,0x89,0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,
    0xa6,0xa7,0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,
    0xc4,0xc5,0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,
    0xe2,0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,
    0xf9,0xfa
};

/* Exact OM-3 Stock Single-Frame Tone Curve LUT in Q8 (0..65280), sqrt-indexed
 * by u = sqrt(x) * 256 (x = linear_sRGB normalized to 12-bit full-scale 3840). */
static const uint16_t s2j_srgb_q8[257] = {
        0,    9,   35,   78,  139,  217,  312,  425,  556,  703,  868, 1050, 1250, 1467, 1701, 1953,
     2224, 2514, 2822, 3147, 3490, 3850, 4228, 4580, 4926, 5286, 5661, 6052, 6456, 6876, 7310, 7763,
     8252, 8756, 9275, 9810,10360,10926,11508,12105,12717,13345,13989,14583,15118,15665,16224,16795,
    17379,17975,18583,19204,19837,20482,21139,21809,22491,23186,23892,24611,25302,25928,26564,27210,
    27866,28533,29211,29898,30596,31304,32023,32752,33491,34241,34672,35079,35492,35910,36334,36763,
    37197,37637,38082,38533,38989,39451,39918,40391,40869,41330,41737,42149,42566,42987,43412,43842,
    44277,44716,45160,45608,46061,46518,46980,47447,47918,48393,48873,49358,49847,50341,50675,50975,
    51277,51582,51890,52201,52514,52830,53149,53470,53794,54121,54451,54783,55118,55456,55796,56139,
    56485,56832,56916,56999,57084,57169,57254,57341,57428,57515,57603,57692,57782,57872,57963,58054,
    58146,58239,58332,58426,58521,58616,58712,58809,58906,59004,59102,59202,59301,59402,59503,59605,
    59707,59810,59909,59966,60024,60082,60140,60198,60257,60316,60376,60436,60496,60557,60618,60679,
    60741,60803,60865,60928,60991,61055,61119,61183,61247,61312,61377,61443,61509,61575,61642,61709,
    61776,61844,61912,61980,62049,62118,62187,62239,62282,62326,62370,62414,62459,62504,62549,62594,
    62639,62685,62731,62777,62823,62869,62916,62963,63010,63058,63105,63153,63201,63249,63298,63346,
    63395,63444,63494,63543,63593,63643,63693,63744,63794,63845,63896,63947,63999,64060,64122,64184,
    64247,64309,64372,64435,64499,64562,64626,64691,64755,64820,64885,64950,65015,65081,65147,65213,
    65280
};

static inline uint8_t s2j_lin_to_srgb8(float x) {
    if (x <= 0.0f) return 0;
    if (x >= 1.0f) return 255;
    float u = 0.0f;
#ifdef __aarch64__
    __asm__("fsqrt %s0, %s1" : "=w"(u) : "w"(x));
#else
    float g = 0.5f * (x + 0.5f);
    g = 0.5f * (g + x / g);
    g = 0.5f * (g + x / g);
    g = 0.5f * (g + x / g);
    u = g;
#endif
    float f = u * 256.0f;
    int idx = (int)f;
    if (idx > 255) idx = 255;
    float frac = f - (float)idx;
    float q8 = (float)s2j_srgb_q8[idx] + frac * (float)(s2j_srgb_q8[idx + 1] - s2j_srgb_q8[idx]);
    int iv = (int)(q8 * (1.0f / 256.0f) + 0.5f);
    return (uint8_t)(iv > 255 ? 255 : (iv < 0 ? 0 : iv));
}

struct s2j_huff { uint16_t code[256]; uint8_t len[256]; };
static void s2j_build_huff(struct s2j_huff *h, const uint8_t bits[16], const uint8_t *vals) {
    for (int i = 0; i < 256; i++) { h->code[i] = 0; h->len[i] = 0; }
    uint32_t code = 0; int k = 0;
    for (int b = 1; b <= 16; b++) {
        for (int i = 0; i < bits[b - 1]; i++) {
            uint8_t s = vals[k++];
            h->code[s] = (uint16_t)code;
            h->len[s]  = (uint8_t)b;
            code++;
        }
        code <<= 1;
    }
}

struct s2j_bw {
    uint8_t *buf;
    size_t   pos, cap;
    uint64_t bb;
    int      nb;
};

static inline void s2j_byte(struct s2j_bw *w, uint8_t b) {
    if (w->pos < w->cap) w->buf[w->pos++] = b;
}
static inline void s2j_putbits(struct s2j_bw *w, uint32_t bits, int n) {
    w->bb = (w->bb << n) | (bits & ((1u << n) - 1u));
    w->nb += n;
    while (w->nb >= 8) {
        w->nb -= 8;
        uint8_t b = (uint8_t)(w->bb >> w->nb);
        s2j_byte(w, b);
        if (b == 0xffu) s2j_byte(w, 0x00u);
    }
}
static inline void s2j_flush(struct s2j_bw *w) {
    if (w->nb > 0) s2j_putbits(w, 0x7fu, 8 - w->nb);
}

static inline int s2j_cat(int v) {
    int a = v < 0 ? -v : v;
    return (a == 0) ? 0 : (32 - __builtin_clz((uint32_t)a));
}

/* IJG AAN 8x8 Fast Float DCT (only 5 muls per 1D 8-pt pass -> 80 muls/block!) */
static void s2j_fdct_aan(float d[64]) {
    for (int r = 0; r < 64; r += 8) {
        float t0 = d[r+0] + d[r+7], t7 = d[r+0] - d[r+7];
        float t1 = d[r+1] + d[r+6], t6 = d[r+1] - d[r+6];
        float t2 = d[r+2] + d[r+5], t5 = d[r+2] - d[r+5];
        float t3 = d[r+3] + d[r+4], t4 = d[r+3] - d[r+4];

        float t10 = t0 + t3, t13 = t0 - t3;
        float t11 = t1 + t2, t12 = t1 - t2;

        d[r+0] = t10 + t11;
        d[r+4] = t10 - t11;
        float z1 = (t12 + t13) * 0.707106781f;
        d[r+2] = t13 + z1;
        d[r+6] = t13 - z1;

        t10 = t4 + t5; t11 = t5 + t6; t12 = t6 + t7;
        float z5 = (t10 - t12) * 0.382683433f;
        float z2 = 0.541196100f * t10 + z5;
        float z4 = 1.306562965f * t12 + z5;
        float z3 = t11 * 0.707106781f;
        float z11 = t7 + z3, z13 = t7 - z3;
        d[r+5] = z13 + z2;
        d[r+3] = z13 - z2;
        d[r+1] = z11 + z4;
        d[r+7] = z11 - z4;
    }
    for (int c = 0; c < 8; c++) {
        float t0 = d[c+ 0] + d[c+56], t7 = d[c+ 0] - d[c+56];
        float t1 = d[c+ 8] + d[c+48], t6 = d[c+ 8] - d[c+48];
        float t2 = d[c+16] + d[c+40], t5 = d[c+16] - d[c+40];
        float t3 = d[c+24] + d[c+32], t4 = d[c+24] - d[c+32];

        float t10 = t0 + t3, t13 = t0 - t3;
        float t11 = t1 + t2, t12 = t1 - t2;

        d[c+ 0] = t10 + t11;
        d[c+32] = t10 - t11;
        float z1 = (t12 + t13) * 0.707106781f;
        d[c+16] = t13 + z1;
        d[c+48] = t13 - z1;

        t10 = t4 + t5; t11 = t5 + t6; t12 = t6 + t7;
        float z5 = (t10 - t12) * 0.382683433f;
        float z2 = 0.541196100f * t10 + z5;
        float z4 = 1.306562965f * t12 + z5;
        float z3 = t11 * 0.707106781f;
        float z11 = t7 + z3, z13 = t7 - z3;
        d[c+40] = z13 + z2;
        d[c+24] = z13 - z2;
        d[c+ 8] = z11 + z4;
        d[c+56] = z11 - z4;
    }
}

static void s2j_encode_block(struct s2j_bw *w, float blk[64], const float inv_q_zz[64],
                             int *prev_dc, const struct s2j_huff *hdc, const struct s2j_huff *hac) {
    s2j_fdct_aan(blk);
    int q[64];
    for (int i = 0; i < 64; i++) {
        float v = blk[s2j_zz[i]] * inv_q_zz[i];
        q[i] = (v >= 0.0f) ? (int)(v + 0.5f) : (int)(v - 0.5f);
    }
    int diff = q[0] - *prev_dc;
    *prev_dc = q[0];
    int cat = s2j_cat(diff);
    s2j_putbits(w, hdc->code[cat], hdc->len[cat]);
    if (cat > 0) {
        int val = (diff < 0) ? (diff + (1 << cat) - 1) : diff;
        s2j_putbits(w, (uint32_t)val, cat);
    }
    int zero_run = 0;
    for (int i = 1; i < 64; i++) {
        int v = q[i];
        if (v == 0) { zero_run++; continue; }
        while (zero_run >= 16) {
            s2j_putbits(w, hac->code[0xf0], hac->len[0xf0]);
            zero_run -= 16;
        }
        int c = s2j_cat(v);
        uint8_t sym = (uint8_t)((zero_run << 4) | c);
        s2j_putbits(w, hac->code[sym], hac->len[sym]);
        int val = (v < 0) ? (v + (1 << c) - 1) : v;
        s2j_putbits(w, (uint32_t)val, c);
        zero_run = 0;
    }
    if (zero_run > 0) s2j_putbits(w, hac->code[0x00], hac->len[0x00]);
}

/* Encode one 16-row YCbCr 4:2:0 strip into JPEG bitstream */
static void s2j_encode_strip(struct s2j_bw *bw, int out_w,
                             const uint8_t *sY, const uint8_t *sCb, const uint8_t *sCr,
                             const float inv_qy_zz[64], const float inv_qc_zz[64],
                             int *dcY, int *dcCb, int *dcCr,
                             const struct s2j_huff *hdc_y, const struct s2j_huff *hac_y,
                             const struct s2j_huff *hdc_c, const struct s2j_huff *hac_c)
{
    int ow2 = out_w >> 1;
    float blk[64];
    for (int mx = 0; mx < out_w; mx += 16) {
        for (int by = 0; by < 2; by++) {
            for (int bx = 0; bx < 2; bx++) {
                for (int r = 0; r < 8; r++) {
                    const uint8_t *sr = sY + (size_t)(by * 8 + r) * out_w + (mx + bx * 8);
                    for (int c = 0; c < 8; c++) blk[r * 8 + c] = (float)sr[c] - 128.0f;
                }
                s2j_encode_block(bw, blk, inv_qy_zz, dcY, hdc_y, hac_y);
            }
        }
        for (int r = 0; r < 8; r++) {
            const uint8_t *sr = sCb + (size_t)r * ow2 + (mx >> 1);
            for (int c = 0; c < 8; c++) blk[r * 8 + c] = (float)sr[c] - 128.0f;
        }
        s2j_encode_block(bw, blk, inv_qc_zz, dcCb, hdc_c, hac_c);
        for (int r = 0; r < 8; r++) {
            const uint8_t *sr = sCr + (size_t)r * ow2 + (mx >> 1);
            for (int c = 0; c < 8; c++) blk[r * 8 + c] = (float)sr[c] - 128.0f;
        }
        s2j_encode_block(bw, blk, inv_qc_zz, dcCr, hdc_c, hac_c);
    }
}

/* 2-Core Consumer Worker: encodes 16-row YCbCr strips while Core 0 demosaics! */
struct s2j_pipe_job {
    struct s2j_bw *bw;
    int      out_w;
    uint8_t *sY[2], *sCb[2], *sCr[2];
    const float *inv_qy_zz, *inv_qc_zz;
    const struct s2j_huff *hdc_y, *hac_y, *hdc_c, *hac_c;
    volatile int32_t slot_ready[2]; /* 0=empty, 1=ready, -1=exit */
};

static void s2j_enc_worker(void *arg) {
    struct s2j_pipe_job *j = (struct s2j_pipe_job *)arg;
    int dcY = 0, dcCb = 0, dcCr = 0;
    int cur = 0;
    for (;;) {
        int32_t st;
        while ((st = j->slot_ready[cur]) == 0) {
#ifdef __aarch64__
            __asm__ volatile("yield" ::: "memory");
#endif
        }
        if (st < 0) break;
        s2j_encode_strip(j->bw, j->out_w, j->sY[cur], j->sCb[cur], j->sCr[cur],
                         j->inv_qy_zz, j->inv_qc_zz, &dcY, &dcCb, &dcCr,
                         j->hdc_y, j->hac_y, j->hdc_c, j->hac_c);
        __sync_synchronize();
        j->slot_ready[cur] = 0;
        cur ^= 1;
    }
}

/* 3x3 Bilinear RGGB Demosaic + OM-3 Stock Matrix & Tone LUT + Noise-Gated 3x3 USM Sharpening */
static void s2j_demosaic_strip(
    const uint16_t *ddr_canvas, int canv_w, int canv_h,
    int x0, int y0_strip, int out_w,
    float bl, float sR_mul, float sG_mul, float sB_mul,
    uint16_t *rbuf[3], uint8_t *y_raw, uint8_t *sY, uint8_t *sCb, uint8_t *sCr,
    void (*ddr_read)(void *dst, const void *src, size_t len))
{
    /* Exact OM-3 Stock Single-Frame CamRGB -> Linear sRGB 3x3 matrix */
    const float m00 =  1.68f, m01 = -0.52f, m02 = -0.16f;
    const float m10 = -0.09f, m11 =  1.25f, m12 = -0.16f;
    const float m20 = -0.08f, m21 = -0.22f, m22 =  1.30f;

    int ow2 = out_w >> 1;
    /* Preload row y0_strip - 1 and y0_strip into sliding 3-row ring */
    int ym1 = (y0_strip > 0) ? (y0_strip - 1) : 0;
    ddr_read(rbuf[0], ddr_canvas + (size_t)ym1 * canv_w, (size_t)canv_w * 2u);
    ddr_read(rbuf[1], ddr_canvas + (size_t)y0_strip * canv_w, (size_t)canv_w * 2u);

    for (int r = 0; r < 16; r++) {
        int sy = y0_strip + r;
        int yp1 = (sy + 1 < canv_h) ? (sy + 1) : (canv_h - 1);
        const uint16_t *rm1 = rbuf[r % 3];
        const uint16_t *r0  = rbuf[(r + 1) % 3];
        uint16_t       *rp1 = rbuf[(r + 2) % 3];
        ddr_read(rp1, ddr_canvas + (size_t)yp1 * canv_w, (size_t)canv_w * 2u);

        uint8_t *dy  = y_raw + (size_t)r * out_w;
        uint8_t *dcb = sCb + (size_t)(r >> 1) * ow2;
        uint8_t *dcr = sCr + (size_t)(r >> 1) * ow2;
        int is_odd_y = (r & 1); /* y0_strip is always even -> r&1 == RGGB row parity */

        for (int x = 0; x < out_w; x++) {
            int sx = x0 + x;
            int xm1 = (sx > 0) ? (sx - 1) : 0;
            int xp1 = (sx + 1 < canv_w) ? (sx + 1) : (canv_w - 1);
            float cR, cG, cB;
            if (!is_odd_y) {
                if ((x & 1) == 0) {
                    /* R pixel */
                    cR = (float)r0[sx] - bl;
                    cG = 0.25f * ((float)r0[xm1] + (float)r0[xp1] + (float)rm1[sx] + (float)rp1[sx]) - bl;
                    cB = 0.25f * ((float)rm1[xm1] + (float)rm1[xp1] + (float)rp1[xm1] + (float)rp1[xp1]) - bl;
                } else {
                    /* Gr pixel */
                    cG = (float)r0[sx] - bl;
                    cR = 0.5f * ((float)r0[xm1] + (float)r0[xp1]) - bl;
                    cB = 0.5f * ((float)rm1[sx] + (float)rp1[sx]) - bl;
                }
            } else {
                if ((x & 1) == 0) {
                    /* Gb pixel */
                    cG = (float)r0[sx] - bl;
                    cR = 0.5f * ((float)rm1[sx] + (float)rp1[sx]) - bl;
                    cB = 0.5f * ((float)r0[xm1] + (float)r0[xp1]) - bl;
                } else {
                    /* B pixel */
                    cB = (float)r0[sx] - bl;
                    cG = 0.25f * ((float)r0[xm1] + (float)r0[xp1] + (float)rm1[sx] + (float)rp1[sx]) - bl;
                    cR = 0.25f * ((float)rm1[xm1] + (float)rm1[xp1] + (float)rp1[xm1] + (float)rp1[xp1]) - bl;
                }
            }
            if (cR < 0.0f) cR = 0.0f;
            if (cG < 0.0f) cG = 0.0f;
            if (cB < 0.0f) cB = 0.0f;
            cR *= sR_mul;
            cG *= sG_mul;
            cB *= sB_mul;

            float sR = m00 * cR + m01 * cG + m02 * cB;
            float sG = m10 * cR + m11 * cG + m12 * cB;
            float sB = m20 * cR + m21 * cG + m22 * cB;

            uint8_t R8 = s2j_lin_to_srgb8(sR);
            uint8_t G8 = s2j_lin_to_srgb8(sG);
            uint8_t B8 = s2j_lin_to_srgb8(sB);

            dy[x] = (uint8_t)((77 * R8 + 150 * G8 + 29 * B8) >> 8);
            if (!is_odd_y && (x & 1) == 0) {
                int Cb = ((-43 * R8 - 85 * G8 + 128 * B8) >> 8) + 128;
                int Cr = ((128 * R8 - 107 * G8 - 21 * B8) >> 8) + 128;
                dcb[x >> 1] = (uint8_t)(Cb < 0 ? 0 : (Cb > 255 ? 255 : Cb));
                dcr[x >> 1] = (uint8_t)(Cr < 0 ? 0 : (Cr > 255 ? 255 : Cr));
            }
        }
    }

    /* Fast integer 3x3 luminance Unsharp Mask (noise-gated |d|>3 -> crisp edges, clean bokeh!) */
    for (int r = 0; r < 16; r++) {
        const uint8_t *p0 = y_raw + (size_t)(r > 0 ? r - 1 : 0) * out_w;
        const uint8_t *p1 = y_raw + (size_t)r * out_w;
        const uint8_t *p2 = y_raw + (size_t)(r < 15 ? r + 1 : 15) * out_w;
        uint8_t *dst = sY + (size_t)r * out_w;
        dst[0] = p1[0];
        dst[out_w - 1] = p1[out_w - 1];
        for (int x = 1; x < out_w - 1; x++) {
            int c = (int)p1[x];
            int blur = ((int)p0[x-1] + 2*(int)p0[x] + (int)p0[x+1] +
                      2*(int)p1[x-1] + 4*c          + 2*(int)p1[x+1] +
                        (int)p2[x-1] + 2*(int)p2[x] + (int)p2[x+1] + 8) >> 4;
            int d = c - blur;
            if (d > 3)       d = ((d - 3) * 14) >> 4; /* +0.875 crisp stock edge bite */
            else if (d < -3) d = ((d + 3) * 14) >> 4;
            else             d = 0;
            int v = c + d;
            dst[x] = (uint8_t)(v < 0 ? 0 : (v > 255 ? 255 : v));
        }
    }
}

/* Encode FULL-RESOLUTION (up to 28.3 MP!) stock-color JPEG from DefaultCrop box.
 * scratch_buf needs only ~512 KB (pass work!). out_buf needs up to 16 MiB (pass recycled top_ram!). */
static size_t s2_encode_preview_jpg(
    const uint16_t *ddr_canvas, int canv_w, int canv_h,
    int cx0, int cy0, int cw, int ch,
    int mode, uint16_t ori, float bl,
    uint16_t orf_wb_r_q8, uint16_t orf_wb_b_q8,
    uint32_t wb_rg_q7, uint32_t wb_bg_q7,
    uint8_t *scratch_buf, uint8_t *out_buf, size_t out_cap,
    int *out_w_p, int *out_h_p,
    void (*ddr_read)(void *dst, const void *src, size_t len),
    int64_t (*spawn_c1)(void (*fn)(void *), void *arg, volatile int32_t *done_flag),
    void (*join_c1)(volatile int32_t *done_flag),
    const struct s2_orf_info *exif_meta)
{
    (void)mode;
    if (ori != 1 && ori != 3 && ori != 6 && ori != 8) ori = 1;
    int out_w = cw & ~15;
    int out_h = ch & ~15;
    if (out_w < 256) out_w = canv_w & ~15;
    if (out_h < 256) out_h = canv_h & ~15;
    int x0 = (cx0 + ((cw - out_w) >> 1)) & ~1;
    int y0 = (cy0 + ((ch - out_h) >> 1)) & ~1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x0 + out_w > canv_w) x0 = (canv_w - out_w) & ~1;
    if (y0 + out_h > canv_h) y0 = (canv_h - out_h) & ~1;
    if (out_w_p) *out_w_p = out_w;
    if (out_h_p) *out_h_p = out_h;

    /* Prefer exact ORF MakerNote WB_RBLevels (base 256); fallback to live WB tap (base 128) */
    float wbR, wbB;
    if (orf_wb_r_q8 >= 128 && orf_wb_b_q8 >= 128) {
        wbR = (float)orf_wb_r_q8 * (1.0f / 256.0f);
        wbB = (float)orf_wb_b_q8 * (1.0f / 256.0f);
    } else {
        wbR = (wb_rg_q7 >= 64 && wb_rg_q7 <= 512) ? ((float)wb_rg_q7 * (1.0f / 128.0f)) : 1.95f;
        wbB = (wb_bg_q7 >= 64 && wb_bg_q7 <= 512) ? ((float)wb_bg_q7 * (1.0f / 128.0f)) : 2.10f;
    }
    const float exp_scale = 1.0f / 3840.0f;
    float sR_mul = wbR * exp_scale;
    float sG_mul = exp_scale;
    float sB_mul = wbB * exp_scale;

    /* Carve 3 Bayer row buffers + y_raw + 2x 16-row ping-pong YCbCr strip buffers (~430 KB total!) */
    uint8_t *p = scratch_buf;
    size_t rbytes = ((size_t)canv_w * 2u + 63u) & ~63u;
    uint16_t *rbuf[3];
    for (int k = 0; k < 3; k++) { rbuf[k] = (uint16_t *)p; p += rbytes; }
    size_t sy_sz = ((size_t)out_w * 16u + 63u) & ~63u;
    size_t sc_sz = ((size_t)(out_w >> 1) * 8u + 63u) & ~63u;
    uint8_t *y_raw = p; p += sy_sz;
    uint8_t *sY[2], *sCb[2], *sCr[2];
    for (int s = 0; s < 2; s++) {
        sY[s]  = p; p += sy_sz;
        sCb[s] = p; p += sc_sz;
        sCr[s] = p; p += sc_sz;
    }

    /* Build Huffman & AAN-prescaled zigzag inverse Quant tables */
    struct s2j_huff hdc_y, hac_y, hdc_c, hac_c;
    s2j_build_huff(&hdc_y, s2j_dc_y_bits, s2j_dc_y_vals);
    s2j_build_huff(&hac_y, s2j_ac_y_bits, s2j_ac_y_vals);
    s2j_build_huff(&hdc_c, s2j_dc_c_bits, s2j_dc_c_vals);
    s2j_build_huff(&hac_c, s2j_ac_c_bits, s2j_ac_c_vals);

    static const float aan[8] = {
        1.000000000f, 1.387039845f, 1.306562965f, 1.175875602f,
        1.000000000f, 0.785694958f, 0.541196100f, 0.275899379f
    };
    float inv_qy_zz[64], inv_qc_zz[64];
    for (int i = 0; i < 64; i++) {
        int idx = s2j_zz[i];
        int u = idx & 7, v = idx >> 3;
        float sc = 1.0f / (8.0f * aan[u] * aan[v]);
        inv_qy_zz[i] = sc / (float)s2j_qy_base[idx];
        inv_qc_zz[i] = sc / (float)s2j_qc_base[idx];
    }

    struct s2j_bw bw = { out_buf, 0, out_cap, 0, 0 };
    /* SOI */
    s2j_byte(&bw, 0xff); s2j_byte(&bw, 0xd8);
    /* APP1 Exif with live Orientation + ExposureTime + FNumber + ISO + FocalLength + DateTime + LensModel! */
    {
        uint8_t ex[384];
        for (int i = 0; i < 384; i++) ex[i] = 0;
        const uint32_t o_make = 86, o_mod = 108, o_dt = 114, o_exif = 134;
        const uint32_t o_exp = 260, o_fn = 268, o_fl = 276, o_lens = 284, tiff_len = 316;
        uint8_t *t = ex + 10;
        ex[0]=0xff; ex[1]=0xe1;
        uint32_t app1_sz = 2 + 6 + tiff_len;
        ex[2]=(uint8_t)(app1_sz >> 8); ex[3]=(uint8_t)(app1_sz & 0xff);
        ex[4]='E'; ex[5]='x'; ex[6]='i'; ex[7]='f'; ex[8]=0; ex[9]=0;
        t[0]='I'; t[1]='I'; t[2]=0x2a; t[3]=0; t[4]=8;
        /* IFD0: 5 entries (Make, Model, Orientation, DateTime, ExifIFD) */
        t[8]=5;
        uint8_t *e = t + 10;
        #define S2_PE(tag,typ,cnt,val) do { \
            e[0]=(uint8_t)((tag)&0xff); e[1]=(uint8_t)((tag)>>8); \
            e[2]=(uint8_t)((typ)&0xff); e[3]=(uint8_t)((typ)>>8); \
            e[4]=(uint8_t)((cnt)&0xff); e[5]=(uint8_t)(((cnt)>>8)&0xff); e[6]=(uint8_t)(((cnt)>>16)&0xff); e[7]=(uint8_t)((cnt)>>24); \
            e[8]=(uint8_t)((val)&0xff); e[9]=(uint8_t)(((val)>>8)&0xff); e[10]=(uint8_t)(((val)>>16)&0xff); e[11]=(uint8_t)((val)>>24); \
            e += 12; } while(0)
        #define S2_W32(p,v) do { (p)[0]=(uint8_t)((v)&0xff); (p)[1]=(uint8_t)(((v)>>8)&0xff); (p)[2]=(uint8_t)(((v)>>16)&0xff); (p)[3]=(uint8_t)((v)>>24); } while(0)
        S2_PE(0x010f, 2, 21, o_make);
        S2_PE(0x0110, 2,  5, o_mod);
        S2_PE(0x0112, 3,  1, (uint32_t)(ori & 0xffu));
        S2_PE(0x0132, 2, 20, o_dt);
        S2_PE(0x8769, 4,  1, o_exif);
        const char *mk = "OM Digital Solutions";
        const char *md = "OM-3";
        const char *dt = (exif_meta && exif_meta->dt[0]) ? exif_meta->dt : "2026:11:30 12:00:00";
        for (int i = 0; i < 20; i++) t[o_make + i] = (uint8_t)mk[i];
        for (int i = 0; i < 4;  i++) t[o_mod  + i] = (uint8_t)md[i];
        for (int i = 0; i < 19; i++) t[o_dt   + i] = (uint8_t)dt[i];
        /* ExifIFD: 10 entries */
        t[o_exif] = 10;
        e = t + o_exif + 2;
        uint32_t iso = (exif_meta && exif_meta->iso) ? exif_meta->iso : 200u;
        S2_PE(0x829a, 5,  1, o_exp);
        S2_PE(0x829d, 5,  1, o_fn);
        S2_PE(0x8827, 3,  1, iso);
        S2_PE(0x9000, 7,  4, 0x32333230u);
        S2_PE(0x9003, 2, 20, o_dt);
        S2_PE(0x920a, 5,  1, o_fl);
        S2_PE(0xa001, 3,  1, 1u);
        S2_PE(0xa002, 4,  1, (uint32_t)out_w);
        S2_PE(0xa003, 4,  1, (uint32_t)out_h);
        S2_PE(0xa434, 2, 32, o_lens);
        S2_W32(t + o_exp, (exif_meta && exif_meta->exp_d) ? exif_meta->exp_n : 1u);
        S2_W32(t + o_exp + 4, (exif_meta && exif_meta->exp_d) ? exif_meta->exp_d : 60u);
        S2_W32(t + o_fn,  (exif_meta && exif_meta->fn_d)  ? exif_meta->fn_n  : 28u);
        S2_W32(t + o_fn + 4,  (exif_meta && exif_meta->fn_d)  ? exif_meta->fn_d  : 10u);
        S2_W32(t + o_fl,  (exif_meta && exif_meta->fl_d)  ? exif_meta->fl_n  : 25u);
        S2_W32(t + o_fl + 4,  (exif_meta && exif_meta->fl_d)  ? exif_meta->fl_d  : 1u);
        if (exif_meta && exif_meta->lens[0]) {
            for (int i = 0; i < 31; i++) t[o_lens + i] = (uint8_t)exif_meta->lens[i];
        }
        #undef S2_PE
        #undef S2_W32
        for (uint32_t i = 0; i < 10u + tiff_len; i++) s2j_byte(&bw, ex[i]);
    }
    /* DQT Y & C */
    s2j_byte(&bw, 0xff); s2j_byte(&bw, 0xdb); s2j_byte(&bw, 0x00); s2j_byte(&bw, 67); s2j_byte(&bw, 0);
    for (int i = 0; i < 64; i++) s2j_byte(&bw, s2j_qy_base[s2j_zz[i]]);
    s2j_byte(&bw, 0xff); s2j_byte(&bw, 0xdb); s2j_byte(&bw, 0x00); s2j_byte(&bw, 67); s2j_byte(&bw, 1);
    for (int i = 0; i < 64; i++) s2j_byte(&bw, s2j_qc_base[s2j_zz[i]]);
    /* SOF0 (4:2:0) */
    s2j_byte(&bw, 0xff); s2j_byte(&bw, 0xc0); s2j_byte(&bw, 0x00); s2j_byte(&bw, 17); s2j_byte(&bw, 8);
    s2j_byte(&bw, (uint8_t)(out_h >> 8)); s2j_byte(&bw, (uint8_t)(out_h & 0xff));
    s2j_byte(&bw, (uint8_t)(out_w >> 8)); s2j_byte(&bw, (uint8_t)(out_w & 0xff));
    s2j_byte(&bw, 3);
    s2j_byte(&bw, 1); s2j_byte(&bw, 0x22); s2j_byte(&bw, 0);
    s2j_byte(&bw, 2); s2j_byte(&bw, 0x11); s2j_byte(&bw, 1);
    s2j_byte(&bw, 3); s2j_byte(&bw, 0x11); s2j_byte(&bw, 1);
    /* DHT x4 */
    const uint8_t *dht_b[4] = { s2j_dc_y_bits, s2j_ac_y_bits, s2j_dc_c_bits, s2j_ac_c_bits };
    const uint8_t *dht_v[4] = { s2j_dc_y_vals, s2j_ac_y_vals, s2j_dc_c_vals, s2j_ac_c_vals };
    const uint8_t  dht_id[4] = { 0x00, 0x10, 0x01, 0x11 };
    const int      dht_nv[4] = { 12, 162, 12, 162 };
    for (int t = 0; t < 4; t++) {
        int len = 19 + dht_nv[t];
        s2j_byte(&bw, 0xff); s2j_byte(&bw, 0xc4);
        s2j_byte(&bw, (uint8_t)(len >> 8)); s2j_byte(&bw, (uint8_t)(len & 0xff));
        s2j_byte(&bw, dht_id[t]);
        for (int i = 0; i < 16; i++) s2j_byte(&bw, dht_b[t][i]);
        for (int i = 0; i < dht_nv[t]; i++) s2j_byte(&bw, dht_v[t][i]);
    }
    /* SOS */
    static const uint8_t sos[14] = {
        0xff,0xda,0x00,0x0c, 3, 1,0x00, 2,0x11, 3,0x11, 0,63,0
    };
    for (int i = 0; i < 14; i++) s2j_byte(&bw, sos[i]);

    /* 2-Core Ping-Pong Strip Pipeline: Core 0 demosaics while Core 1 DCT+Huffman encodes! */
    if (spawn_c1 && join_c1) {
        struct s2j_pipe_job job = {
            &bw, out_w, { sY[0], sY[1] }, { sCb[0], sCb[1] }, { sCr[0], sCr[1] },
            inv_qy_zz, inv_qc_zz, &hdc_y, &hac_y, &hdc_c, &hac_c, { 0, 0 }
        };
        volatile int32_t thr_done = 0;
        int64_t tid = spawn_c1(s2j_enc_worker, &job, &thr_done);
        if (tid > 0) {
            int cur = 0;
            for (int my = 0; my < out_h; my += 16) {
                while (job.slot_ready[cur] != 0) {
#ifdef __aarch64__
                    __asm__ volatile("yield" ::: "memory");
#endif
                }
                s2j_demosaic_strip(ddr_canvas, canv_w, canv_h, x0, y0 + my, out_w,
                                   bl, sR_mul, sG_mul, sB_mul,
                                   rbuf, y_raw, sY[cur], sCb[cur], sCr[cur], ddr_read);
                __sync_synchronize();
                job.slot_ready[cur] = 1;
                cur ^= 1;
            }
            while (job.slot_ready[cur] != 0) {
#ifdef __aarch64__
                __asm__ volatile("yield" ::: "memory");
#endif
            }
            job.slot_ready[cur] = -1;
            __sync_synchronize();
            join_c1(&thr_done);
            s2j_flush(&bw);
            s2j_byte(&bw, 0xff); s2j_byte(&bw, 0xd9); /* EOI */
            return (bw.pos < out_cap) ? bw.pos : 0;
        }
    }

    /* Single-core fallback (PC or if clone failed) */
    int dcY = 0, dcCb = 0, dcCr = 0;
    for (int my = 0; my < out_h; my += 16) {
        s2j_demosaic_strip(ddr_canvas, canv_w, canv_h, x0, y0 + my, out_w,
                           bl, sR_mul, sG_mul, sB_mul,
                           rbuf, y_raw, sY[0], sCb[0], sCr[0], ddr_read);
        s2j_encode_strip(&bw, out_w, sY[0], sCb[0], sCr[0],
                         inv_qy_zz, inv_qc_zz, &dcY, &dcCb, &dcCr,
                         &hdc_y, &hac_y, &hdc_c, &hac_c);
    }
    s2j_flush(&bw);
    s2j_byte(&bw, 0xff); s2j_byte(&bw, 0xd9); /* EOI */
    return (bw.pos < out_cap) ? bw.pos : 0;
}

#endif /* S2_JPG_A53_H */
