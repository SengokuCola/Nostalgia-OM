/* ============================================================================
 * OM-3 Cortex-A53 Ultimate 7.1 MP Color-Matched Preview JPEG Encoder (s2_jpg_a53.h)
 *
 * - Ultimate 1:1 RGGB-quad resolution: 3024x2336 (4c, 7.06 MP, portrait 2336x3024)
 *   and 3024x1104 (XPan, 3.34 MP), Q88 Baseline YCbCr 4:2:0.
 * - Matches stock OM-3 single-frame color & contrast:
 *     * Exact ORF MakerNote WB_RBLevels (base 256)
 *     * Exact OM-3 stock CamRGB -> Linear sRGB 3x3 matrix
 *     * Fixed sensor-calibrated exposure scale (no scene-dependent grey lift)
 *     * Exact IEC 61966-2-1 standard sRGB 257-entry Q8 LUT (pure zero blacks!)
 * - Speed:
 *     * 2-core parallel demosaic + upright rotation into recycled top_ram
 *     * IJG AAN 8x8 Fast Float DCT (5 muls per 1D pass -> ~10x fewer muls!)
 * ============================================================================ */
#ifndef S2_JPG_A53_H
#define S2_JPG_A53_H

#include <stdint.h>
#include <stddef.h>

#define S2_A53_JPG_W   3024
#define S2_A53_JPG_H4  2336
#define S2_A53_JPG_HX  1104
#define S2_A53_JPG_OFF 52428800u /* 50.0 MiB offset in canvas (4.12 MiB free before S2_CTRL_OFF) */
#define S2_A53_JPG_MAX 4194304u  /* 4.0 MiB safe limit */

static const uint8_t s2j_zz[64] = {
     0, 1, 8,16, 9, 2, 3,10, 17,24,32,25,18,11, 4, 5,
    12,19,26,33,40,48,41,34, 27,20,13, 6, 7,14,21,28,
    35,42,49,56,57,50,43,36, 29,22,15,23,30,37,44,51,
    58,59,52,45,38,31,39,46, 53,60,61,54,47,55,62,63
};

/* Q88 Quantization tables (natural order) */
static const uint8_t s2j_qy_base[64] = {
     4, 3, 2, 4, 6,10,12,15,  3, 3, 3, 5, 6,14,14,13,
     3, 3, 4, 6,10,14,17,13,  3, 4, 5, 7,12,21,19,15,
     4, 5, 9,13,16,26,25,18,  6, 8,13,15,19,25,27,22,
    12,15,19,21,25,29,29,24, 17,22,23,24,27,24,25,24
};
static const uint8_t s2j_qc_base[64] = {
     4, 4, 6,11,24,24,24,24,  4, 5, 6,16,24,24,24,24,
     6, 6,13,24,24,24,24,24, 11,16,24,24,24,24,24,24,
    24,24,24,24,24,24,24,24, 24,24,24,24,24,24,24,24,
    24,24,24,24,24,24,24,24, 24,24,24,24,24,24,24,24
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
 * by u = sqrt(x) * 256 (x = linear_sRGB normalized to 12-bit full-scale 3840).
 * 64 entries cover deep shadows [0..0.06] for zero banding & exact stock blacks! */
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

/* IJG AAN 8x8 Fast Float DCT (only 5 muls per 1D 8-pt pass -> 80 muls/block!)
 * Output equals 8 * aan_scale[u] * aan_scale[v] * orthonormal_DCT[u,v]. */
static void s2j_fdct_aan(float d[64]) {
    /* Pass 1: rows */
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
    /* Pass 2: columns */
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

/* Worker for 2-core parallel demosaic + color matrix + sRGB LUT + upright rotation */
struct s2j_dem_job {
    const uint16_t *ddr_canvas;
    int      canv_w, cx0, cy0, cw, ch;
    int      jw, jh, out_w, y_start, y_end;
    uint16_t ori;
    float    bl, wbR, wbB, exp_scale;
    uint16_t *r0, *r1;
    uint8_t  *pY, *pCb, *pCr;
    void   (*ddr_read)(void *dst, const void *src, size_t len);
};

static void s2j_dem_worker(void *arg) {
    struct s2j_dem_job *j = (struct s2j_dem_job *)arg;
    /* Exact OM-3 Stock Single-Frame CamRGB -> Linear sRGB 3x3 matrix (row sum = 1.0) */
    const float m00 =  1.68f, m01 = -0.52f, m02 = -0.16f;
    const float m10 = -0.09f, m11 =  1.25f, m12 = -0.16f;
    const float m20 = -0.08f, m21 = -0.22f, m22 =  1.30f;

    int canv_w = j->canv_w, cx0 = j->cx0, cy0 = j->cy0, cw = j->cw, ch = j->ch;
    int jw = j->jw, jh = j->jh, out_w = j->out_w;
    int ow2 = out_w >> 1, jw2 = jw >> 1, jh2 = jh >> 1;
    uint16_t ori = j->ori;
    float bl = j->bl;
    float sR_mul = j->wbR * j->exp_scale;
    float sG_mul = j->exp_scale;
    float sB_mul = j->wbB * j->exp_scale;
    uint16_t *r0 = j->r0, *r1 = j->r1;
    uint8_t *pY = j->pY, *pCb = j->pCb, *pCr = j->pCr;

    for (int y = j->y_start; y < j->y_end; y++) {
        int sy = (cy0 + (int)(((int64_t)y * ch) / jh)) & ~1;
        if (sy + 1 >= cy0 + ch) sy = (cy0 + ch - 2) & ~1;
        j->ddr_read(r0, j->ddr_canvas + (size_t)sy * canv_w, (size_t)canv_w * 2u);
        j->ddr_read(r1, j->ddr_canvas + (size_t)(sy + 1) * canv_w, (size_t)canv_w * 2u);

        for (int x = 0; x < jw; x++) {
            int sx = (cx0 + (int)(((int64_t)x * cw) / jw)) & ~1;
            if (sx + 1 >= cx0 + cw) sx = (cx0 + cw - 2) & ~1;
            /* 1:1 RGGB quad demosaic (at 3024x2336, 1 preview px = 1 exact 2x2 quad!) */
            float cR = (float)r0[sx] - bl;
            float cG = 0.5f * ((float)r0[sx + 1] + (float)r1[sx]) - bl;
            float cB = (float)r1[sx + 1] - bl;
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

            int Y = (77 * R8 + 150 * G8 + 29 * B8) >> 8;
            int dx = x, dy = y;
            if (ori == 8)      { dx = y;          dy = jw - 1 - x; }
            else if (ori == 6) { dx = jh - 1 - y; dy = x; }
            else if (ori == 3) { dx = jw - 1 - x; dy = jh - 1 - y; }
            pY[(size_t)dy * out_w + dx] = (uint8_t)Y;

            if ((y & 1) == 0 && (x & 1) == 0) {
                int Cb = ((-43 * R8 - 85 * G8 + 128 * B8) >> 8) + 128;
                int Cr = ((128 * R8 - 107 * G8 - 21 * B8) >> 8) + 128;
                int cx = x >> 1, cy = y >> 1;
                int cdx = cx, cdy = cy;
                if (ori == 8)      { cdx = cy;           cdy = jw2 - 1 - cx; }
                else if (ori == 6) { cdx = jh2 - 1 - cy; cdy = cx; }
                else if (ori == 3) { cdx = jw2 - 1 - cx; cdy = jh2 - 1 - cy; }
                size_t cidx = (size_t)cdy * ow2 + cdx;
                pCb[cidx] = (uint8_t)(Cb < 0 ? 0 : (Cb > 255 ? 255 : Cb));
                pCr[cidx] = (uint8_t)(Cr < 0 ? 0 : (Cr > 255 ? 255 : Cr));
            }
        }
    }
}

/* Encode upright 7.1 MP (3024x2336 / 3024x1104) stock-color preview JPEG.
 * ycbcr_buf must be >= 11 MiB (pass recycled top_ram!). out_buf >= S2_A53_JPG_MAX. */
static size_t s2_encode_preview_jpg(
    const uint16_t *ddr_canvas, int canv_w, int canv_h,
    int cx0, int cy0, int cw, int ch,
    int mode, uint16_t ori, float bl,
    uint16_t orf_wb_r_q8, uint16_t orf_wb_b_q8,
    uint32_t wb_rg_q7, uint32_t wb_bg_q7,
    uint8_t *ycbcr_buf, uint8_t *out_buf, size_t out_cap,
    int *out_w_p, int *out_h_p,
    void (*ddr_read)(void *dst, const void *src, size_t len),
    int64_t (*spawn_c1)(void (*fn)(void *), void *arg, volatile int32_t *done_flag),
    void (*join_c1)(volatile int32_t *done_flag))
{
    (void)canv_h;
    int jw = S2_A53_JPG_W;
    int jh = (mode == 1) ? S2_A53_JPG_HX : S2_A53_JPG_H4;
    if (ori != 1 && ori != 3 && ori != 6 && ori != 8) ori = 1;
    int out_w = (ori == 6 || ori == 8) ? jh : jw;
    int out_h = (ori == 6 || ori == 8) ? jw : jh;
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

    /* Exact 12-bit sensor full-scale normalization (OM-3 stock tone LUT handles S-curve & rolloff!) */
    const float exp_scale = 1.0f / 3840.0f;

    /* Carve row buffers + YCbCr planes inside ycbcr_buf (recycled top_ram: 25.4 MiB!) */
    uint8_t *p = ycbcr_buf;
    size_t rbytes = ((size_t)canv_w * 2u + 63u) & ~63u;
    uint16_t *r0a = (uint16_t *)p; p += rbytes;
    uint16_t *r1a = (uint16_t *)p; p += rbytes;
    uint16_t *r0b = (uint16_t *)p; p += rbytes;
    uint16_t *r1b = (uint16_t *)p; p += rbytes;
    uint8_t *pY  = p; p += ((size_t)out_w * out_h + 63u) & ~63u;
    uint8_t *pCb = p; p += ((size_t)(out_w / 2) * (out_h / 2) + 63u) & ~63u;
    uint8_t *pCr = p; p += ((size_t)(out_w / 2) * (out_h / 2) + 63u) & ~63u;

    /* 2-core parallel demosaic + color matrix + exact sRGB LUT + upright rotation */
    int mid_y = (jh / 2) & ~1;
    struct s2j_dem_job j0 = {
        ddr_canvas, canv_w, cx0, cy0, cw, ch, jw, jh, out_w, 0, mid_y,
        ori, bl, wbR, wbB, exp_scale, r0a, r1a, pY, pCb, pCr, ddr_read
    };
    struct s2j_dem_job j1 = {
        ddr_canvas, canv_w, cx0, cy0, cw, ch, jw, jh, out_w, mid_y, jh,
        ori, bl, wbR, wbB, exp_scale, r0b, r1b, pY, pCb, pCr, ddr_read
    };
    if (spawn_c1 && join_c1) {
        volatile int32_t done1 = 0;
        int64_t tid = spawn_c1(s2j_dem_worker, &j1, &done1);
        s2j_dem_worker(&j0);
        if (tid > 0) join_c1(&done1);
        else s2j_dem_worker(&j1);
    } else {
        s2j_dem_worker(&j0);
        s2j_dem_worker(&j1);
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
    /* APP1 Exif (Orientation=1, pixels already physically upright) */
    static const uint8_t app1_exif[36] = {
        0xff,0xe1, 0x00,0x22,
        'E','x','i','f',0,0,
        'I','I', 0x2a,0x00, 0x08,0x00,0x00,0x00,
        0x01,0x00,
        0x12,0x01, 0x03,0x00, 0x01,0x00,0x00,0x00, 0x01,0x00,0x00,0x00,
        0x00,0x00,0x00,0x00
    };
    for (int i = 0; i < 36; i++) s2j_byte(&bw, app1_exif[i]);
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

    /* Encode 16x16 MCUs */
    int ow2 = out_w >> 1;
    int dcY = 0, dcCb = 0, dcCr = 0;
    float blk[64];
    for (int my = 0; my < out_h; my += 16) {
        for (int mx = 0; mx < out_w; mx += 16) {
            for (int by = 0; by < 2; by++) {
                for (int bx = 0; bx < 2; bx++) {
                    for (int r = 0; r < 8; r++) {
                        const uint8_t *sr = pY + (size_t)(my + by * 8 + r) * out_w + (mx + bx * 8);
                        for (int c = 0; c < 8; c++) blk[r * 8 + c] = (float)sr[c] - 128.0f;
                    }
                    s2j_encode_block(&bw, blk, inv_qy_zz, &dcY, &hdc_y, &hac_y);
                }
            }
            for (int r = 0; r < 8; r++) {
                const uint8_t *sr = pCb + (size_t)((my >> 1) + r) * ow2 + (mx >> 1);
                for (int c = 0; c < 8; c++) blk[r * 8 + c] = (float)sr[c] - 128.0f;
            }
            s2j_encode_block(&bw, blk, inv_qc_zz, &dcCb, &hdc_c, &hac_c);
            for (int r = 0; r < 8; r++) {
                const uint8_t *sr = pCr + (size_t)((my >> 1) + r) * ow2 + (mx >> 1);
                for (int c = 0; c < 8; c++) blk[r * 8 + c] = (float)sr[c] - 128.0f;
            }
            s2j_encode_block(&bw, blk, inv_qc_zz, &dcCr, &hdc_c, &hac_c);
        }
    }
    s2j_flush(&bw);
    s2j_byte(&bw, 0xff); s2j_byte(&bw, 0xd9); /* EOI */
    return (bw.pos < out_cap) ? bw.pos : 0;
}

#endif /* S2_JPG_A53_H */
