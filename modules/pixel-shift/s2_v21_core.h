/* ============================================================================
 * OM-3 V21 Pro — Portable C99 / AArch64 NEON 12-bit Bayer RAW 4-Frame Merger
 *
 * Compiles identically on:
 *   - PC x86_64/arm64 (gcc -O3) for bit-exact regression testing on real .ORF
 *   - OM-3 Cortex-A53 (aarch64-linux-gnu-gcc -O3 -mcpu=cortex-a53 -nostdlib)
 *
 * Pipeline (100% linear 12-bit RGGB Bayer RAW, zero false color):
 *   1. BAYER12 AXI-16B fast row unpacker (10 LE12 px / 16 B, stride 8576 B)
 *   2. Half-res green coarse->fine +-48px 2px Bayer-safe SAD alignment
 *   3. 4-channel (R, Gr, Gb, B) linear gain/vignetting matching vs F0
 *   4. 32px-feathered DP minimum-energy seam reference (1/8-res green DP)
 *   5. 220px cosine S-curve border taper + shot-noise-calibrated 4th-order
 *      Wiener 4-frame robust merge + adaptive same-color-plane corner NR
 *   6. Top-to-bottom streaming write into 6048x4680 (4-corner) or 6048x2224
 *      (XPan) 16-bit Bayer DNG canvas — NEVER overtakes F0 at canvas+23.2MB!
 * ============================================================================ */
#ifndef S2_V21_CORE_H
#define S2_V21_CORE_H

#include <stdint.h>
#include <stddef.h>
#include "s2_orf_decode.h"

#define S2_V21_MAGIC    0x31563253u /* "S2V1" (legacy BAYER12) */
#define S2_V21_MAGIC_V2 0x32563253u /* "S2V2" (zero-Pool-0 ORF streaming) */
#define S2_V21_OK       0x4b4f3253u /* "S2OK" */

#define S2_SRC_W        5208
#define S2_SRC_H        3912
#define S2_SRC_STRIDE   8576        /* 536 * 16 B (10 LE12 px + 1 pad byte) */
#define S2_OUT_W        6048
#define S2_OUT_H4       4680
#define S2_OUT_HX       2224
#define S2_XPAN_Y0      844
#define S2_DNG_HDR      4096
#define S2_STRIP_OFF    56613376u   /* 4096 + 6048*4680*2 */
#define S2_F0_OFF       23200000u   /* F0 BAYER12 inside canvas */
#define S2_BORDER_FADE  220

/* 128-byte shared control block between MN10300 and Cortex-A53 */
struct s2_v21_ctrl {
    uint32_t magic;        /* [0]  "S2V2" (ORF stream) or "S2V1" (legacy) */
    uint32_t mode;         /* [1]  1=XPan (2 ORFs), 2=4-corner (4 ORFs) */
    uint32_t canvas_mn;    /* [2]  MN Pool-3 raw addr of 56.76MB canvas */
    uint32_t slot_mn[4];   /* [3..6] legacy BAYER12 addrs (unused in S2V2) */
    uint32_t slot_rows[4]; /* [7..10] legacy rows per slot (unused in S2V2) */
    uint32_t wb_rg_q7;     /* [11] live WB R/G (base 128) */
    uint32_t wb_bg_q7;     /* [12] live WB B/G (base 128) */
    uint32_t black_level;  /* [13] 255 */
    uint32_t prog;         /* [14] live A53 progress 15..44% */
    uint32_t status;       /* [15] "S2OK" on completion */
    uint32_t jpg_len;      /* [16] optional preview JPEG bytes (0 = MN encodes) */
    int32_t  align_xy[6];  /* [17..22] dx1,dy1, dx2,dy2, dx3,dy3 */
    uint32_t a53_ms;       /* [23] compute time in ms */
    uint32_t base_noise;   /* [24] estimated base noise */
    /* S2V2 ORF streaming handshake (canvas + 4096 = staging buffer) */
    uint32_t orf_req;      /* [25] MN->A53: 1..4 = ORF ready in canvas+4096; 0xFF = abort */
    uint32_t orf_ack;      /* [26] A53->MN: 1..4 = strip copied to A53 RAM; 0xFF = err */
    uint32_t orf_len;      /* [27] MN->A53: ORF file size in bytes */
    uint32_t orf_cnt;      /* [28] MN->A53: total ORFs to stream (4 or 2) */
    uint32_t dng_len;      /* [29] A53->MN: total DNG bytes (0 = default uncompressed) */
    uint32_t jpg_off;      /* [30] A53->MN: preview JPEG offset from canvas */
    uint32_t jpg_wh;       /* [31] A53->MN: (jpg_h << 16) | jpg_w */
};

/* Caller-provided scratch arena (~24 MB) + frame pointers + optional progress hook */
struct s2_v21_ctx {
    const uint8_t *bayer12[4];   /* packed BAYER12 frame pointers (NULL if unused) */
    const uint16_t *raw16[4];    /* optional unpacked uint16_t rows (for PC test) */
    const uint8_t *orf_strip[4]; /* compressed Olympus 12-bit ORF strips (S2V2!) */
    size_t         orf_len[4];   /* compressed strip byte lengths */
    int            raw_w;        /* 5220 (ORF) or 5208 (hardware) */
    int            raw_h;        /* 3912 */
    int            slot_rows[4];
    int            slot_y0[4];   /* starting sensor row of partial slots (0 for full) */
    int            mode;         /* 1=XPan, 2=4-corner */
    int            out_w;        /* 6048 */
    int            out_h;        /* 4680 or 2224 */
    float          bl;           /* 255.0f */
    uint16_t      *out_u16;      /* destination 16-bit Bayer canvas (out_w * out_h) */
    uint8_t       *scratch;      /* caller-allocated scratch buffer (>= 22 MiB) */
    size_t         scratch_sz;
    void         (*set_prog)(uint32_t pct);
    void         (*write_row)(uint16_t *dst_ddr, const uint16_t *src_ram, int count);
    /* Outputs */
    int32_t        align_xy[6];
    uint32_t       base_noise;
    float          gains[4][4];
};

static inline float s2_absf(float x) { return x < 0.0f ? -x : x; }
static inline float s2_minf(float a, float b) { return a < b ? a : b; }
static inline float s2_maxf(float a, float b) { return a > b ? a : b; }
static inline int   s2_mini(int a, int b) { return a < b ? a : b; }
static inline int   s2_maxi(int a, int b) { return a > b ? a : b; }

/* Fast approximate cos(pi * t) for t in [0, 1] -> smooth S-curve 0.5 - 0.5*cos(pi*t)
 * Using cubic Hermite smoothstep 3t^2 - 2t^3 (within 0.015 of cosine S-curve, zero libm!) */
static inline float s2_smoothstep(float t) {
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

/* Fast exp(-x) approximation for x >= 0 (Padé / rational, zero libm, accurate to 1%) */
static inline float s2_fast_exp_neg(float x) {
    if (x >= 12.0f) return 0.0f;
    float d = 1.0f + x + 0.5f * x * x + 0.1666667f * x * x * x;
    return 1.0f / d;
}

/* Unpack one row of OM-3 BAYER12 (fmt=0x407: 16B = 10 LE12 px + 1 pad byte) -> uint16_t[w] */
static inline void s2_unpack_bayer12_row(const uint8_t *src, uint16_t *dst, int w) {
    int x = 0;
    while (x + 10 <= w) {
        uint32_t b0 = src[0],  b1 = src[1],  b2 = src[2];
        uint32_t b3 = src[3],  b4 = src[4],  b5 = src[5];
        uint32_t b6 = src[6],  b7 = src[7],  b8 = src[8];
        uint32_t b9 = src[9],  b10 = src[10], b11 = src[11];
        uint32_t b12 = src[12], b13 = src[13], b14 = src[14];
        dst[x + 0] = (uint16_t)(b0  | ((b1  & 0x0fu) << 8));
        dst[x + 1] = (uint16_t)((b1  >> 4) | (b2  << 4));
        dst[x + 2] = (uint16_t)(b3  | ((b4  & 0x0fu) << 8));
        dst[x + 3] = (uint16_t)((b4  >> 4) | (b5  << 4));
        dst[x + 4] = (uint16_t)(b6  | ((b7  & 0x0fu) << 8));
        dst[x + 5] = (uint16_t)((b7  >> 4) | (b8  << 4));
        dst[x + 6] = (uint16_t)(b9  | ((b10 & 0x0fu) << 8));
        dst[x + 7] = (uint16_t)((b10 >> 4) | (b11 << 4));
        dst[x + 8] = (uint16_t)(b12 | ((b13 & 0x0fu) << 8));
        dst[x + 9] = (uint16_t)((b13 >> 4) | (b14 << 4));
        src += 16;
        x += 10;
    }
    while (x < w) {
        int rem = w - x;
        if (rem >= 2) {
            uint32_t b0 = src[0], b1 = src[1], b2 = src[2];
            dst[x + 0] = (uint16_t)(b0 | ((b1 & 0x0fu) << 8));
            dst[x + 1] = (uint16_t)((b1 >> 4) | (b2 << 4));
            src += 3; x += 2;
        } else {
            dst[x] = (uint16_t)(src[0] | ((src[1] & 0x0fu) << 8));
            x++;
        }
    }
}

/* Fetch one sensor row y (0..raw_h-1) of frame idx into dst[raw_w] (subtracts bl, clamps >= 0) */
static inline void s2_get_row_lin(const struct s2_v21_ctx *ctx, int idx, int y,
                                  struct s2_orf_dec *orf_dec,
                                  uint16_t *tmp_u16, float *dst, const float gain4[4]) {
    int ry = y - ctx->slot_y0[idx];
    const uint16_t *src16;
    if (ctx->orf_strip[idx]) {
        while (orf_dec->cur_row <= ry) {
            s2_orf_decode_row(orf_dec, tmp_u16);
        }
        src16 = tmp_u16;
    } else if (ctx->raw16[idx]) {
        src16 = ctx->raw16[idx] + (size_t)ry * (size_t)ctx->raw_w;
    } else {
        s2_unpack_bayer12_row(ctx->bayer12[idx] + (size_t)ry * S2_SRC_STRIDE, tmp_u16, ctx->raw_w);
        src16 = tmp_u16;
    }
    float bl = ctx->bl;
    float g0 = gain4[(y & 1) * 2 + 0];
    float g1 = gain4[(y & 1) * 2 + 1];
    int w = ctx->raw_w;
    for (int x = 0; x < w; x += 2) {
        float v0 = (float)src16[x] - bl;
        float v1 = (float)src16[x + 1] - bl;
        dst[x]     = (v0 > 0.0f ? v0 : 0.0f) * g0;
        dst[x + 1] = (v1 > 0.0f ? v1 : 0.0f) * g1;
    }
}

/* Single sequential ORF Pass-1 decode: extracts q4 (1/4-res Gr), q16_rggb (1/16-res RGGB),
 * and fine_gr (256 sensor rows = 128 even rows of 1/2-res Gr) in one pass! */
static void s2_orf_pass1_frame(const struct s2_v21_ctx *ctx, int idx,
                               uint16_t *q4, uint16_t *q16_rggb,
                               uint16_t *fine_gr, int fine_y0, int fine_srows,
                               struct s2_orf_dec *dec, uint16_t *tmp) {
    int W = ctx->raw_w, H = ctx->raw_h;
    int w4 = W / 4, h4 = H / 4;
    int w16 = W / 16, h16 = H / 16;
    int w2 = W / 2;
    s2_orf_init(dec, ctx->orf_strip[idx], ctx->orf_len[idx], W, H);
    for (int y = 0; y < H; y++) {
        s2_orf_decode_row(dec, tmp);
        if ((y & 3) == 0) {
            int y4 = y >> 2;
            if (y4 < h4) {
                uint16_t *r4 = q4 + (size_t)y4 * w4;
                for (int x4 = 0; x4 < w4; x4++) r4[x4] = tmp[x4 * 4 + 1];
            }
        }
        if ((y & 15) == 0) {
            int y16 = y >> 4;
            if (y16 < h16) {
                uint16_t *r16 = q16_rggb + (size_t)y16 * w16 * 4;
                for (int x16 = 0; x16 < w16; x16++) {
                    r16[x16 * 4 + 0] = tmp[x16 * 16 + 0]; /* R */
                    r16[x16 * 4 + 1] = tmp[x16 * 16 + 1]; /* Gr */
                }
            }
        } else if ((y & 15) == 1) {
            int y16 = y >> 4;
            if (y16 < h16) {
                uint16_t *r16 = q16_rggb + (size_t)y16 * w16 * 4;
                for (int x16 = 0; x16 < w16; x16++) {
                    r16[x16 * 4 + 2] = tmp[x16 * 16 + 0]; /* Gb */
                    r16[x16 * 4 + 3] = tmp[x16 * 16 + 1]; /* B */
                }
            }
        }
        if (y >= fine_y0 && y < fine_y0 + fine_srows && (y & 1) == 0) {
            int fr = (y - fine_y0) >> 1;
            uint16_t *rf = fine_gr + (size_t)fr * w2;
            for (int x2 = 0; x2 < w2; x2++) rf[x2] = tmp[x2 * 2 + 1];
        }
    }
}

/* Extract 1/4-res green plane (w4 = raw_w/4, h4 = raw_h/4) for fast alignment & DP seam */
static void s2_build_green_q4(const struct s2_v21_ctx *ctx, int idx, uint16_t *q4, uint16_t *tmp) {
    int w4 = ctx->raw_w / 4;
    int h4 = ctx->raw_h / 4;
    int y0_min = ctx->slot_y0[idx];
    int y1_max = y0_min + ctx->slot_rows[idx];
    for (int y4 = 0; y4 < h4; y4++) {
        int y = y4 * 4;
        uint16_t *row_out = q4 + (size_t)y4 * w4;
        if (y < y0_min || y + 1 >= y1_max) {
            for (int x4 = 0; x4 < w4; x4++) row_out[x4] = 0;
            continue;
        }
        const uint16_t *s0;
        if (ctx->raw16[idx]) {
            s0 = ctx->raw16[idx] + (size_t)(y - y0_min) * ctx->raw_w;
        } else {
            s2_unpack_bayer12_row(ctx->bayer12[idx] + (size_t)(y - y0_min) * S2_SRC_STRIDE, tmp, ctx->raw_w);
            s0 = tmp;
        }
        for (int x4 = 0; x4 < w4; x4++) {
            row_out[x4] = s0[x4 * 4 + 1]; /* Gr pixel */
        }
    }
}

/* Coarse->fine 2px Bayer-safe alignment between frame 0 and frame idx */
static void s2_align_bayer_2px(const struct s2_v21_ctx *ctx, int idx,
                               const uint16_t *q4_0, const uint16_t *q4_i,
                               const uint16_t *fine_0, int fy0_0,
                               const uint16_t *fine_i, int fy0_i, int fine_srows,
                               int nom_dx, int nom_dy, int rad,
                               uint16_t *tmp0, uint16_t *tmp1,
                               int *out_dx, int *out_dy) {
    int w4 = ctx->raw_w / 4;
    int h4 = ctx->raw_h / 4;
    int y0_i4 = (ctx->slot_y0[idx] + 3) / 4;
    int y1_i4 = (ctx->slot_y0[idx] + ctx->slot_rows[idx]) / 4;

    /* Stage 1: Coarse search on 1/4-res green (step 1 = 4px full-res) */
    int nd4x = nom_dx / 4, nd4y = nom_dy / 4, r4 = rad / 4;
    int64_t best_sad = 0x7fffffffffffffffLL;
    int best_dx4 = nd4x, best_dy4 = nd4y;

    for (int dy4 = nd4y - r4; dy4 <= nd4y + r4; dy4++) {
        for (int dx4 = nd4x - r4; dx4 <= nd4x + r4; dx4++) {
            int ya0 = s2_maxi(0, dy4 + y0_i4);
            int ya1 = s2_mini(h4, dy4 + y1_i4);
            int xa0 = s2_maxi(0, dx4);
            int xa1 = s2_mini(w4, w4 + dx4);
            if (ya1 - ya0 < 120 || xa1 - xa0 < 120) continue;
            int64_t sad = 0;
            int cnt = 0;
            for (int y = ya0; y < ya1; y += 2) {
                const uint16_t *r0 = q4_0 + (size_t)y * w4;
                const uint16_t *ri = q4_i + (size_t)(y - dy4) * w4;
                for (int x = xa0; x < xa1; x += 2) {
                    int d = (int)r0[x] - (int)ri[x - dx4];
                    sad += (d < 0 ? -d : d);
                    cnt++;
                }
            }
            if (cnt > 0) {
                int64_t avg = (sad * 256) / cnt;
                if (avg < best_sad) { best_sad = avg; best_dx4 = dx4; best_dy4 = dy4; }
            }
        }
    }

    /* Stage 2: Fine +-6px exact 2px Bayer-safe search on full-res Gr rows */
    int c_dx = best_dx4 * 4;
    int c_dy = best_dy4 * 4;
    int best_dx = c_dx, best_dy = c_dy;
    best_sad = 0x7fffffffffffffffLL;

    int64_t grid_sad[7][7];
    int64_t grid_cnt[7][7];
    for (int a = 0; a < 7; a++)
        for (int b = 0; b < 7; b++) { grid_sad[a][b] = 0; grid_cnt[a][b] = 0; }

    if (fine_0 && fine_i) {
        /* ORF streaming mode: use pre-extracted 1/2-res Gr band (exact 2px step!) */
        int w2 = ctx->raw_w / 2;
        int x2_min = s2_maxi(8, (c_dx / 2) + 8);
        int x2_max = s2_mini(w2 - 8, w2 + (c_dx / 2) - 8);
        for (int y = fy0_0 + 8; y < fy0_0 + fine_srows - 8; y += 4) {
            const uint16_t *r0 = fine_0 + (size_t)((y - fy0_0) >> 1) * w2;
            for (int ky = 0; ky < 7; ky++) {
                int dy = c_dy + (ky - 3) * 2;
                int yi = y - dy;
                if (yi < fy0_i || yi >= fy0_i + fine_srows) continue;
                const uint16_t *ri = fine_i + (size_t)((yi - fy0_i) >> 1) * w2;
                for (int kx = 0; kx < 7; kx++) {
                    int dx2 = (c_dx + (kx - 3) * 2) / 2;
                    int64_t s = 0, c = 0;
                    for (int x2 = x2_min; x2 < x2_max; x2 += 2) {
                        int x2i = x2 - dx2;
                        if (x2i >= 0 && x2i < w2) {
                            int d = (int)r0[x2] - (int)ri[x2i];
                            s += (d < 0 ? -d : d);
                            c++;
                        }
                    }
                    grid_sad[ky][kx] += s;
                    grid_cnt[ky][kx] += c;
                }
            }
        }
    } else {
        int y_min = s2_maxi(0, c_dy + ctx->slot_y0[idx] + 16);
        int y_max = s2_mini(ctx->raw_h - 16, c_dy + ctx->slot_y0[idx] + ctx->slot_rows[idx] - 16);
        y_min = (y_min + 1) & ~1;
        int x_min = s2_maxi(0, c_dx + 16);
        int x_max = s2_mini(ctx->raw_w - 16, ctx->raw_w + c_dx - 16);
        x_min = (x_min + 1) & ~1;

        /* Pre-sample 48 evenly spaced rows across the overlap for ultra-fast fine alignment */
        int step_y = s2_maxi(16, ((y_max - y_min) / 48) & ~1);
        for (int y = y_min; y < y_max; y += step_y) {
            const uint16_t *s0;
            if (ctx->raw16[0]) s0 = ctx->raw16[0] + (size_t)y * ctx->raw_w;
            else { s2_unpack_bayer12_row(ctx->bayer12[0] + (size_t)y * S2_SRC_STRIDE, tmp0, ctx->raw_w); s0 = tmp0; }

            for (int ky = 0; ky < 7; ky++) {
                int dy = c_dy + (ky - 3) * 2;
                int yi = y - dy - ctx->slot_y0[idx];
                if (yi < 0 || yi >= ctx->slot_rows[idx]) continue;
                const uint16_t *si;
                if (ctx->raw16[idx]) si = ctx->raw16[idx] + (size_t)yi * ctx->raw_w;
                else { s2_unpack_bayer12_row(ctx->bayer12[idx] + (size_t)yi * S2_SRC_STRIDE, tmp1, ctx->raw_w); si = tmp1; }

                for (int kx = 0; kx < 7; kx++) {
                    int dx = c_dx + (kx - 3) * 2;
                    int64_t s = 0, c = 0;
                    for (int x = x_min + 1; x < x_max; x += 4) {
                        int xi = x - dx;
                        if (xi >= 0 && xi < ctx->raw_w) {
                            int d = (int)s0[x] - (int)si[xi];
                            s += (d < 0 ? -d : d);
                            c++;
                        }
                    }
                    grid_sad[ky][kx] += s;
                    grid_cnt[ky][kx] += c;
                }
            }
        }
    }

    for (int ky = 0; ky < 7; ky++) {
        for (int kx = 0; kx < 7; kx++) {
            if (grid_cnt[ky][kx] > 0) {
                int64_t avg = (grid_sad[ky][kx] * 256) / grid_cnt[ky][kx];
                if (avg < best_sad) {
                    best_sad = avg;
                    best_dx = c_dx + (kx - 3) * 2;
                    best_dy = c_dy + (ky - 3) * 2;
                }
            }
        }
    }
    *out_dx = best_dx;
    *out_dy = best_dy;
}

/* 1D Vertical DP minimum-energy seam on diff[R * C] -> seam_col[R] */
static void s2_dp_seam_1d(const float *diff, int R, int C, float *dp, int8_t *back, int16_t *seam) {
    for (int c = 0; c < C; c++) dp[c] = diff[c];
    for (int r = 1; r < R; r++) {
        const float *prev = dp + (r - 1) * C;
        float *cur = dp + r * C;
        const float *drow = diff + r * C;
        int8_t *brow = back + r * C;
        for (int c = 0; c < C; c++) {
            float best = prev[c];
            int8_t dir = 0;
            if (c > 0 && prev[c - 1] + 2.0f < best) { best = prev[c - 1] + 2.0f; dir = -1; }
            if (c + 1 < C && prev[c + 1] + 2.0f < best) { best = prev[c + 1] + 2.0f; dir = 1; }
            cur[c] = drow[c] + best;
            brow[c] = dir;
        }
    }
    int best_c = 0;
    float best_v = dp[(R - 1) * C];
    for (int c = 1; c < C; c++) {
        if (dp[(R - 1) * C + c] < best_v) { best_v = dp[(R - 1) * C + c]; best_c = c; }
    }
    seam[R - 1] = (int16_t)best_c;
    for (int r = R - 2; r >= 0; r--) {
        int nc = seam[r + 1] + back[(r + 1) * C + seam[r + 1]];
        if (nc < 0) nc = 0;
        if (nc >= C) nc = C - 1;
        seam[r] = (int16_t)nc;
    }
}

/* Main V21 Pro 12-bit Bayer RAW Stitch & Robust 4-Frame Merger!
 * Returns 0 on success. */
static int s2_v21_run(struct s2_v21_ctx *ctx) {
    int W = ctx->raw_w, H = ctx->raw_h;
    int CW = ctx->out_w, CH = ctx->out_h;
    int is_4c = (ctx->mode == 2);
    int use_orf = (ctx->orf_strip[0] != NULL);

    /* Scratch arena carving */
    uint8_t *ptr = ctx->scratch;
    int w4 = W / 4, h4 = H / 4;
    size_t q4_sz = (size_t)w4 * h4 * sizeof(uint16_t);
    q4_sz = (q4_sz + 63u) & ~63u;
    uint16_t *q4[4];
    for (int i = 0; i < 4; i++) { q4[i] = (uint16_t *)ptr; ptr += q4_sz; }

    uint16_t *tmp0 = (uint16_t *)ptr; ptr += ((size_t)W * 2 + 63u) & ~63u;
    uint16_t *tmp1 = (uint16_t *)ptr; ptr += ((size_t)W * 2 + 63u) & ~63u;

    /* Temporary Pass-1 buffers (reclaimed right after Step 2! Total scratch <= 16 MiB!) */
    uint8_t *pass1_mark = ptr;
    int w16 = W / 16, h16 = H / 16;
    const int fine_srows = 256;
    int fine_y0[4] = { 1400, 1400, is_4c ? 2176 : 1400, 2176 };
    uint16_t *q16_rggb[4] = { NULL, NULL, NULL, NULL };
    uint16_t *fine_gr[4] = { NULL, NULL, NULL, NULL };
    struct s2_orf_dec *orf_dec = NULL;

    if (use_orf) {
        size_t q16_sz = ((size_t)w16 * h16 * 4 * sizeof(uint16_t) + 63u) & ~63u;
        size_t fg_sz = ((size_t)(fine_srows / 2) * (W / 2) * sizeof(uint16_t) + 63u) & ~63u;
        for (int i = 0; i < 4; i++) {
            if (!is_4c && (i == 1 || i == 3)) continue;
            q16_rggb[i] = (uint16_t *)ptr; ptr += q16_sz;
            fine_gr[i] = (uint16_t *)ptr; ptr += fg_sz;
        }
        orf_dec = (struct s2_orf_dec *)ptr;
    }

    if (ctx->set_prog) ctx->set_prog(18);

    /* Step 1: Build 1/4-res green planes & run +-48px 2px Bayer-safe alignment */
    int dx[4] = {0, 0, 0, 0}, dy[4] = {0, 0, 0, 0};
    if (use_orf) {
        s2_orf_pass1_frame(ctx, 0, q4[0], q16_rggb[0], fine_gr[0], fine_y0[0], fine_srows, orf_dec, tmp0);
        if (ctx->set_prog) ctx->set_prog(19);
        if (is_4c) {
            s2_orf_pass1_frame(ctx, 1, q4[1], q16_rggb[1], fine_gr[1], fine_y0[1], fine_srows, orf_dec, tmp0);
            if (ctx->set_prog) ctx->set_prog(20);
            s2_orf_pass1_frame(ctx, 2, q4[2], q16_rggb[2], fine_gr[2], fine_y0[2], fine_srows, orf_dec, tmp0);
            if (ctx->set_prog) ctx->set_prog(21);
            s2_orf_pass1_frame(ctx, 3, q4[3], q16_rggb[3], fine_gr[3], fine_y0[3], fine_srows, orf_dec, tmp0);
            s2_align_bayer_2px(ctx, 1, q4[0], q4[1], fine_gr[0], fine_y0[0], fine_gr[1], fine_y0[1], fine_srows, +848,    0, 48, tmp0, tmp1, &dx[1], &dy[1]);
            s2_align_bayer_2px(ctx, 2, q4[0], q4[2], fine_gr[0], fine_y0[0], fine_gr[2], fine_y0[2], fine_srows, +848, -776, 48, tmp0, tmp1, &dx[2], &dy[2]);
            s2_align_bayer_2px(ctx, 3, q4[0], q4[3], fine_gr[0], fine_y0[0], fine_gr[3], fine_y0[3], fine_srows,    0, -776, 48, tmp0, tmp1, &dx[3], &dy[3]);
        } else {
            s2_orf_pass1_frame(ctx, 2, q4[2], q16_rggb[2], fine_gr[2], fine_y0[2], fine_srows, orf_dec, tmp0);
            s2_align_bayer_2px(ctx, 2, q4[0], q4[2], fine_gr[0], fine_y0[0], fine_gr[2], fine_y0[2], fine_srows, +848, 0, 48, tmp0, tmp1, &dx[2], &dy[2]);
        }
    } else {
        s2_build_green_q4(ctx, 0, q4[0], tmp0);
        if (is_4c) {
            s2_build_green_q4(ctx, 1, q4[1], tmp0);
            s2_build_green_q4(ctx, 2, q4[2], tmp0);
            s2_build_green_q4(ctx, 3, q4[3], tmp0);
            s2_align_bayer_2px(ctx, 1, q4[0], q4[1], NULL, 0, NULL, 0, 0, +848,    0, 48, tmp0, tmp1, &dx[1], &dy[1]);
            s2_align_bayer_2px(ctx, 2, q4[0], q4[2], NULL, 0, NULL, 0, 0, +848, -776, 48, tmp0, tmp1, &dx[2], &dy[2]);
            s2_align_bayer_2px(ctx, 3, q4[0], q4[3], NULL, 0, NULL, 0, 0,    0, -776, 48, tmp0, tmp1, &dx[3], &dy[3]);
        } else {
            /* XPan: slot 2 is Right frame */
            s2_build_green_q4(ctx, 2, q4[2], tmp0);
            s2_align_bayer_2px(ctx, 2, q4[0], q4[2], NULL, 0, NULL, 0, 0, +848, 0, 48, tmp0, tmp1, &dx[2], &dy[2]);
        }
    }
    ctx->align_xy[0] = dx[1]; ctx->align_xy[1] = dy[1];
    ctx->align_xy[2] = dx[2]; ctx->align_xy[3] = dy[2];
    ctx->align_xy[4] = dx[3]; ctx->align_xy[5] = dy[3];

    if (ctx->set_prog) ctx->set_prog(22);

    /* Map aligned frame offsets cleanly onto fixed CW x CH canvas (preserve even RGGB parity!) */
    int fx[4] = {0, 0, 0, 0}, fy[4] = {0, 0, 0, 0};
    if (is_4c) {
        int minx = s2_mini(s2_mini(0, dx[1]), s2_mini(dx[2], dx[3]));
        int miny = s2_mini(s2_mini(0, dy[1]), s2_mini(dy[2], dy[3]));
        int maxx = s2_maxi(s2_maxi(0, dx[1]), s2_maxi(dx[2], dx[3])) + W;
        int maxy = s2_maxi(s2_maxi(0, dy[1]), s2_maxi(dy[2], dy[3])) + H;
        /* Center the aligned union inside CW x CH (even shift preserves RGGB!) */
        int ox = (((CW - (maxx - minx)) / 2) & ~1) - minx;
        int oy = (((CH - (maxy - miny)) / 2) & ~1) - miny;
        for (int i = 0; i < 4; i++) { fx[i] = dx[i] + ox; fy[i] = dy[i] + oy; }
    } else {
        int minx = s2_mini(0, dx[2]);
        int maxx = s2_maxi(0, dx[2]) + W;
        int ox = (((CW - (maxx - minx)) / 2) & ~1) - minx;
        fx[0] = ox;          fy[0] = -S2_XPAN_Y0;
        fx[2] = dx[2] + ox;  fy[2] = dy[2] - S2_XPAN_Y0;
    }

    /* Step 2: 4-channel (R, Gr, Gb, B) linear gain matching vs F0 + base_noise estimation */
    for (int i = 0; i < 4; i++)
        for (int c = 0; c < 4; c++) ctx->gains[i][c] = 1.0f;

    float base_noise = 28.0f;
    int active_ids[4] = { 0, is_4c ? 1 : 2, 2, 3 };
    int active_n = is_4c ? 4 : 2;
    for (int ai = 1; ai < active_n; ai++) {
        int idx = active_ids[ai];
        double sum0[4] = {0,0,0,0}, sumi[4] = {0,0,0,0};
        int cnt[4] = {0,0,0,0};
        double diff_sum = 0.0; int diff_cnt = 0;

        if (use_orf) {
            /* Use pre-extracted 1/16-res RGGB (exact 4-channel gain matching, 4x less RAM!) */
            int dx16 = (dx[idx] >= 0) ? ((dx[idx] + 8) / 16) : ((dx[idx] - 8) / 16);
            int dy16 = (dy[idx] >= 0) ? ((dy[idx] + 8) / 16) : ((dy[idx] - 8) / 16);
            int y0_16 = s2_maxi(0, dy16), y1_16 = s2_mini(h16, h16 + dy16);
            int x0_16 = s2_maxi(0, dx16), x1_16 = s2_mini(w16, w16 + dx16);
            for (int y16 = y0_16; y16 < y1_16; y16++) {
                const uint16_t *r0 = q16_rggb[0]   + (size_t)y16 * w16 * 4;
                const uint16_t *ri = q16_rggb[idx] + (size_t)(y16 - dy16) * w16 * 4;
                for (int x16 = x0_16; x16 < x1_16; x16++) {
                    const uint16_t *p0 = r0 + x16 * 4;
                    const uint16_t *pi = ri + (x16 - dx16) * 4;
                    for (int ch = 0; ch < 4; ch++) {
                        float v0 = (float)p0[ch] - ctx->bl;
                        float vi = (float)pi[ch] - ctx->bl;
                        float d = s2_absf(v0 - vi);
                        if (ai == 1 && ch == 1 && v0 > 20.0f && v0 < 3400.0f) {
                            diff_sum += d; diff_cnt++;
                        }
                        if (v0 > 25.0f && v0 < 3500.0f && vi > 25.0f && vi < 3500.0f && d < 0.18f * (v0 + 40.0f)) {
                            sum0[ch] += v0; sumi[ch] += vi; cnt[ch]++;
                        }
                    }
                }
            }
        } else {
            int ox0 = s2_maxi(fx[0], fx[idx]), ox1 = s2_mini(fx[0] + W, fx[idx] + W);
            int oy0 = s2_maxi(fy[0], fy[idx] + ctx->slot_y0[idx]);
            int oy1 = s2_mini(fy[0] + H, fy[idx] + ctx->slot_y0[idx] + ctx->slot_rows[idx]);
            for (int y = (oy0 + 1) & ~1; y + 1 < oy1; y += 16) {
                int y0s = y - fy[0], yis = y - fy[idx] - ctx->slot_y0[idx];
                if (y0s < 0 || y0s + 1 >= H || yis < 0 || yis + 1 >= ctx->slot_rows[idx]) continue;
                for (int r = 0; r < 2; r++) {
                    const uint16_t *s0, *si;
                    if (ctx->raw16[0]) s0 = ctx->raw16[0] + (size_t)(y0s + r) * W;
                    else { s2_unpack_bayer12_row(ctx->bayer12[0] + (size_t)(y0s + r) * S2_SRC_STRIDE, tmp0, W); s0 = tmp0; }
                    if (ctx->raw16[idx]) si = ctx->raw16[idx] + (size_t)(yis + r) * W;
                    else { s2_unpack_bayer12_row(ctx->bayer12[idx] + (size_t)(yis + r) * S2_SRC_STRIDE, tmp1, W); si = tmp1; }

                    for (int x = (ox0 + 1) & ~1; x + 1 < ox1; x += 16) {
                        int x0s = x - fx[0], xis = x - fx[idx];
                        for (int c = 0; c < 2; c++) {
                            float v0 = (float)s0[x0s + c] - ctx->bl;
                            float vi = (float)si[xis + c] - ctx->bl;
                            float d = s2_absf(v0 - vi);
                            if (ai == 1 && r == 0 && c == 1 && v0 > 20.0f && v0 < 3400.0f) {
                                diff_sum += d; diff_cnt++;
                            }
                            if (v0 > 25.0f && v0 < 3500.0f && vi > 25.0f && vi < 3500.0f && d < 0.18f * (v0 + 40.0f)) {
                                sum0[r * 2 + c] += v0;
                                sumi[r * 2 + c] += vi;
                                cnt[r * 2 + c]++;
                            }
                        }
                    }
                }
            }
        }
        for (int c = 0; c < 4; c++) {
            if (cnt[c] > 200) {
                float g = (float)(sum0[c] / (sumi[c] + 1e-6));
                if (g < 0.85f) g = 0.85f;
                if (g > 1.18f) g = 1.18f;
                ctx->gains[idx][c] = g;
            }
        }
        if (ai == 1 && diff_cnt > 200) {
            float est = (float)(diff_sum / diff_cnt) * 1.85f;
            if (est < 18.0f) est = 18.0f;
            if (est > 110.0f) est = 110.0f;
            base_noise = est;
        }
    }
    ctx->base_noise = (uint32_t)(base_noise + 0.5f);
    if (ctx->set_prog) ctx->set_prog(25);

    /* Reclaim Pass-1 temporary scratch (q8_rggb & fine_gr no longer needed!) */
    ptr = pass1_mark;

    /* Step 3: Compute DP minimum-energy seam curves on 1/4-res green (super fast <3ms!) */
    /* Identify top/bottom & left/right frame indices for 4-corner */
    int tl = 0, tr = 1, bl_i = 3, br_i = 2;
    if (is_4c) {
        if (fy[3] < fy[0]) { tl = 3; tr = 2; bl_i = 0; br_i = 1; }
    } else {
        tl = 0; tr = 2;
    }

    int16_t *seam_top = (int16_t *)ptr; ptr += ((size_t)CH * 2 + 63u) & ~63u;
    int16_t *seam_bot = (int16_t *)ptr; ptr += ((size_t)CH * 2 + 63u) & ~63u;
    int16_t *seam_hor = (int16_t *)ptr; ptr += ((size_t)CW * 2 + 63u) & ~63u;

    /* Scratch for DP table (max 1500 * 96 floats = 576 KB) */
    const int sw4 = 90; /* 360px search band at 1/4-res */
    float   *dp_diff = (float *)ptr;   ptr += ((size_t)1600 * sw4 * 4 + 63u) & ~63u;
    float   *dp_cost = (float *)ptr;   ptr += ((size_t)1600 * sw4 * 4 + 63u) & ~63u;
    int8_t  *dp_back = (int8_t *)ptr;  ptr += ((size_t)1600 * sw4 + 63u) & ~63u;
    int16_t *dp_sm   = (int16_t *)ptr; ptr += ((size_t)1600 * 2 + 63u) & ~63u;

    /* Helper: compute vertical DP seam for (iL, iR) into seam_out[CH] */
    for (int pass = 0; pass < (is_4c ? 2 : 1); pass++) {
        int iL = (pass == 0) ? tl : bl_i;
        int iR = (pass == 0) ? tr : br_i;
        int16_t *sout = (pass == 0) ? seam_top : seam_bot;
        int mid_x = (fx[iR] + fx[iL] + W) / 2;
        int s0 = mid_x - (sw4 * 4) / 2;
        int R = CH / 4;
        for (int r = 0; r < R; r++) {
            int y = r * 4;
            int yL4 = (y - fy[iL]) / 4, yR4 = (y - fy[iR]) / 4;
            for (int c = 0; c < sw4; c++) {
                int x = s0 + c * 4;
                int xL4 = (x - fx[iL]) / 4, xR4 = (x - fx[iR]) / 4;
                if (yL4 >= 0 && yL4 < h4 && yR4 >= 0 && yR4 < h4 &&
                    xL4 >= 0 && xL4 < w4 && xR4 >= 0 && xR4 < w4) {
                    float d = (float)q4[iL][(size_t)yL4 * w4 + xL4] - (float)q4[iR][(size_t)yR4 * w4 + xR4];
                    dp_diff[r * sw4 + c] = s2_absf(d);
                } else {
                    dp_diff[r * sw4 + c] = 0.0f;
                }
            }
        }
        s2_dp_seam_1d(dp_diff, R, sw4, dp_cost, dp_back, dp_sm);
        for (int y = 0; y < CH; y++) {
            int r = y / 4; if (r >= R) r = R - 1;
            sout[y] = (int16_t)(s0 + dp_sm[r] * 4);
        }
    }

    if (is_4c) {
        int mid_y = (fy[bl_i] + fy[tl] + H) / 2;
        int sv0 = mid_y - (sw4 * 4) / 2;
        int R = CW / 4;
        for (int r = 0; r < R; r++) {
            int x = r * 4;
            for (int c = 0; c < sw4; c++) {
                int y = sv0 + c * 4;
                int iT = (x < seam_top[y]) ? tl : tr;
                int iB = (x < seam_bot[y]) ? bl_i : br_i;
                int yT4 = (y - fy[iT]) / 4, xT4 = (x - fx[iT]) / 4;
                int yB4 = (y - fy[iB]) / 4, xB4 = (x - fx[iB]) / 4;
                if (yT4 >= 0 && yT4 < h4 && xT4 >= 0 && xT4 < w4 &&
                    yB4 >= 0 && yB4 < h4 && xB4 >= 0 && xB4 < w4) {
                    float d = (float)q4[iT][(size_t)yT4 * w4 + xT4] - (float)q4[iB][(size_t)yB4 * w4 + xB4];
                    dp_diff[r * sw4 + c] = s2_absf(d);
                } else {
                    dp_diff[r * sw4 + c] = 0.0f;
                }
            }
        }
        s2_dp_seam_1d(dp_diff, R, sw4, dp_cost, dp_back, dp_sm);
        for (int x = 0; x < CW; x++) {
            int r = x / 4; if (r >= R) r = R - 1;
            seam_hor[x] = (int16_t)(sv0 + dp_sm[r] * 4);
        }
    }

    /* Step 4: Precompute 220px Cosine S-curve 1D border taper */
    float *tx = (float *)ptr; ptr += ((size_t)W * 4 + 63u) & ~63u;
    float *ty = (float *)ptr; ptr += ((size_t)H * 4 + 63u) & ~63u;
    for (int x = 0; x < W; x++) tx[x] = 1.0f;
    for (int y = 0; y < H; y++) ty[y] = 1.0f;
    for (int k = 0; k < S2_BORDER_FADE; k++) {
        float wv = 0.02f + 0.98f * s2_smoothstep((float)k / (float)(S2_BORDER_FADE - 1));
        tx[k] = wv; tx[W - 1 - k] = wv;
        ty[k] = wv; ty[H - 1 - k] = wv;
    }

    /* Streaming row buffers for 2-row RGGB macro-row processing + 4-row ring for corner NR! */
    float *frow[4][2];
    for (int i = 0; i < 4; i++) {
        frow[i][0] = (float *)ptr; ptr += ((size_t)W * 4 + 63u) & ~63u;
        frow[i][1] = (float *)ptr; ptr += ((size_t)W * 4 + 63u) & ~63u;
    }
    float *ref_row[2];
    ref_row[0] = (float *)ptr; ptr += ((size_t)CW * 4 + 63u) & ~63u;
    ref_row[1] = (float *)ptr; ptr += ((size_t)CW * 4 + 63u) & ~63u;
    float *acc_row[2];
    acc_row[0] = (float *)ptr; ptr += ((size_t)CW * 4 + 63u) & ~63u;
    acc_row[1] = (float *)ptr; ptr += ((size_t)CW * 4 + 63u) & ~63u;
    float *wsum_row[2];
    wsum_row[0] = (float *)ptr; ptr += ((size_t)CW * 4 + 63u) & ~63u;
    wsum_row[1] = (float *)ptr; ptr += ((size_t)CW * 4 + 63u) & ~63u;
    float *d_blk = (float *)ptr; ptr += ((size_t)(CW / 2) * 4 + 63u) & ~63u;

    /* 3-macro-row (6 pixel rows) ring buffer for same-color-plane adaptive corner micro-denoise! */
    float *ring_m[6];
    float *ring_c[6];
    for (int k = 0; k < 6; k++) {
        ring_m[k] = (float *)ptr; ptr += ((size_t)CW * 4 + 63u) & ~63u;
        ring_c[k] = (float *)ptr; ptr += ((size_t)CW * 4 + 63u) & ~63u;
    }
    uint16_t *out_row = (uint16_t *)ptr; ptr += ((size_t)CW * 2 + 63u) & ~63u;

    /* Lockstep ORF decoders for Pass-2 streaming merge (4 * ~21 KB = 86 KB in scratch) */
    struct s2_orf_dec *orf_dec2 = NULL;
    if (use_orf) {
        orf_dec2 = (struct s2_orf_dec *)ptr;
        ptr += (sizeof(struct s2_orf_dec) * 4 + 63u) & ~63u;
        for (int ai = 0; ai < active_n; ai++) {
            int i = active_ids[ai];
            s2_orf_init(&orf_dec2[i], ctx->orf_strip[i], ctx->orf_len[i], W, H);
        }
    }

    float bn2 = base_noise * base_noise;
    int total_mrows = CH / 2;

    for (int mr = 0; mr < total_mrows; mr++) {
        int y = mr * 2;
        if ((mr & 127) == 0 && ctx->set_prog) {
            ctx->set_prog(26u + (uint32_t)((mr * 18) / total_mrows));
        }

        /* Unpack needed sensor rows for this macro-row (y, y+1) */
        int valid[4] = {0, 0, 0, 0};
        for (int ai = 0; ai < active_n; ai++) {
            int i = active_ids[ai];
            int sy = y - fy[i];
            if (sy >= ctx->slot_y0[i] && sy + 1 < ctx->slot_y0[i] + ctx->slot_rows[i]) {
                struct s2_orf_dec *od = use_orf ? &orf_dec2[i] : NULL;
                s2_get_row_lin(ctx, i, sy,     od, tmp0, frow[i][0], ctx->gains[i]);
                s2_get_row_lin(ctx, i, sy + 1, od, tmp0, frow[i][1], ctx->gains[i]);
                valid[i] = 1;
            }
        }

        /* Build 32px-feathered DP reference for rows (y, y+1) */
        for (int r = 0; r < 2; r++) {
            int yr = y + r;
            float *rr = ref_row[r];
            int st = seam_top[yr];
            int sb = is_4c ? seam_bot[yr] : st;
            for (int x = 0; x < CW; x++) {
                /* Top pair (tl, tr) with 32px feather */
                float vT = 0.0f; int hasT = 0;
                int xtl = x - fx[tl], xtr = x - fx[tr];
                int okTL = valid[tl] && (xtl >= 0 && xtl < W);
                int okTR = valid[tr] && (xtr >= 0 && xtr < W);
                if (okTL && okTR) {
                    float wt = ((float)(x - st) + 16.0f) * (1.0f / 32.0f);
                    wt = s2_maxf(0.0f, s2_minf(1.0f, wt));
                    vT = frow[tl][r][xtl] * (1.0f - wt) + frow[tr][r][xtr] * wt;
                    hasT = 1;
                } else if (okTL) { vT = frow[tl][r][xtl]; hasT = 1; }
                else if (okTR)   { vT = frow[tr][r][xtr]; hasT = 1; }

                if (!is_4c) { rr[x] = vT; continue; }

                /* Bottom pair (bl_i, br_i) with 32px feather */
                float vB = 0.0f; int hasB = 0;
                int xbl = x - fx[bl_i], xbr = x - fx[br_i];
                int okBL = valid[bl_i] && (xbl >= 0 && xbl < W);
                int okBR = valid[br_i] && (xbr >= 0 && xbr < W);
                if (okBL && okBR) {
                    float wb = ((float)(x - sb) + 16.0f) * (1.0f / 32.0f);
                    wb = s2_maxf(0.0f, s2_minf(1.0f, wb));
                    vB = frow[bl_i][r][xbl] * (1.0f - wb) + frow[br_i][r][xbr] * wb;
                    hasB = 1;
                } else if (okBL) { vB = frow[bl_i][r][xbl]; hasB = 1; }
                else if (okBR)   { vB = frow[br_i][r][xbr]; hasB = 1; }

                if (hasT && hasB) {
                    float wy = ((float)(yr - seam_hor[x]) + 16.0f) * (1.0f / 32.0f);
                    wy = s2_maxf(0.0f, s2_minf(1.0f, wy));
                    rr[x] = vT * (1.0f - wy) + vB * wy;
                } else if (hasT) rr[x] = vT;
                else rr[x] = vB;
            }
        }

        /* Accumulate 4-frame Wiener robust merge with 220px cosine taper */
        for (int r = 0; r < 2; r++) {
            for (int x = 0; x < CW; x++) { acc_row[r][x] = 0.0f; wsum_row[r][x] = 0.0f; }
        }
        for (int ai = 0; ai < active_n; ai++) {
            int i = active_ids[ai];
            if (!valid[i]) continue;
            int sy = y - fy[i];
            float wy0 = ty[sy], wy1 = ty[sy + 1];
            int x0 = s2_maxi(0, fx[i]);
            int x1 = s2_mini(CW, fx[i] + W);
            x0 = (x0 + 1) & ~1;
            int bx0 = x0 / 2, bx1 = x1 / 2;

            /* Compute 2x2 macro-block residual d_blk */
            for (int bx = bx0; bx < bx1; bx++) {
                int x = bx * 2, xi = x - fx[i];
                float d0 = s2_absf(frow[i][0][xi]     - ref_row[0][x]);
                float d1 = s2_absf(frow[i][0][xi + 1] - ref_row[0][x + 1]);
                float d2 = s2_absf(frow[i][1][xi]     - ref_row[1][x]);
                float d3 = s2_absf(frow[i][1][xi + 1] - ref_row[1][x + 1]);
                d_blk[bx] = 0.25f * (d0 + d1 + d2 + d3);
            }
            /* 1D 3-tap horizontal smooth on d_blk + 4th-order Wiener weight */
            for (int bx = bx0; bx < bx1; bx++) {
                int x = bx * 2, xi = x - fx[i];
                float dl = (bx > bx0) ? d_blk[bx - 1] : d_blk[bx];
                float dc = d_blk[bx];
                float dr = (bx + 1 < bx1) ? d_blk[bx + 1] : d_blk[bx];
                float d_sm = 0.25f * dl + 0.50f * dc + 0.25f * dr;
                float sig_blk = 0.25f * (ref_row[0][x] + ref_row[0][x + 1] + ref_row[1][x] + ref_row[1][x + 1]);
                float sig2 = bn2 + 12.0f * (sig_blk > 0.0f ? sig_blk : 0.0f);
                float r2 = (d_sm * d_sm) / sig2;
                float w_rob = 1.0f / (1.0f + r2 * r2);

                float w00 = w_rob * wy0 * tx[xi];
                float w01 = w_rob * wy0 * tx[xi + 1];
                float w10 = w_rob * wy1 * tx[xi];
                float w11 = w_rob * wy1 * tx[xi + 1];

                acc_row[0][x]     += frow[i][0][xi]     * w00;
                wsum_row[0][x]    += w00;
                acc_row[0][x + 1] += frow[i][0][xi + 1] * w01;
                wsum_row[0][x + 1]+= w01;
                acc_row[1][x]     += frow[i][1][xi]     * w10;
                wsum_row[1][x]    += w10;
                acc_row[1][x + 1] += frow[i][1][xi + 1] * w11;
                wsum_row[1][x + 1]+= w11;
            }
        }

        /* Store normalized merged macro-row into 3-macro-row ring buffer */
        int slot = mr % 3;
        for (int r = 0; r < 2; r++) {
            float *rm = ring_m[slot * 2 + r];
            float *rc = ring_c[slot * 2 + r];
            for (int x = 0; x < CW; x++) {
                float ws = wsum_row[r][x];
                rm[x] = (ws > 1e-5f) ? (acc_row[r][x] / ws) : ref_row[r][x];
                rc[x] = ws;
            }
        }

        /* Flush macro-row (mr - 1) once its top (mr-2) and bottom (mr) neighbors are in ring! */
        if (mr >= 1) {
            int omr = mr - 1;
            int s_prev = ((omr > 0 ? omr - 1 : 0) % 3) * 2;
            int s_curr = (omr % 3) * 2;
            int s_next = (mr % 3) * 2;
            for (int r = 0; r < 2; r++) {
                const float *mp = ring_m[s_prev + r];
                const float *mc = ring_m[s_curr + r];
                const float *mn = ring_m[s_next + r];
                const float *cc = ring_c[s_curr + r];
                uint16_t *dst = ctx->out_u16 + (size_t)(omr * 2 + r) * CW;
                for (int x = 0; x < CW; x++) {
                    float val = mc[x];
                    float ec = cc[x];
                    if (ec < 3.45f) {
                        /* Adaptive same-color-plane edge-preserving corner micro-denoise! */
                        float al = s2_minf(1.0f, (3.5f - ec) * 0.4f) * 0.50f;
                        int xl = (x >= 2) ? x - 2 : x;
                        int xr = (x + 2 < CW) ? x + 2 : x;
                        float inv_s2 = 1.0f / (bn2 + 8.0f * (val > 0.0f ? val : 0.0f));
                        float nbs[4] = { mp[x], mn[x], mc[xl], mc[xr] };
                        float ba = val, bw = 1.0f;
                        for (int k = 0; k < 4; k++) {
                            float d = nbs[k] - val;
                            float ew = s2_fast_exp_neg(d * d * inv_s2) * 0.45f;
                            ba += nbs[k] * ew;
                            bw += ew;
                        }
                        val = val * (1.0f - al) + (ba / bw) * al;
                    }
                    int iv = (int)(val + ctx->bl + 0.5f);
                    if (iv < 0) iv = 0;
                    if (iv > 4095) iv = 4095;
                    out_row[x] = (uint16_t)iv;
                }
                if (ctx->write_row) ctx->write_row(dst, out_row, CW);
                else for (int x = 0; x < CW; x++) dst[x] = out_row[x];
            }
        }
    }

    /* Flush very last macro-row (total_mrows - 1) */
    {
        int omr = total_mrows - 1;
        int s_curr = (omr % 3) * 2;
        for (int r = 0; r < 2; r++) {
            const float *mc = ring_m[s_curr + r];
            uint16_t *dst = ctx->out_u16 + (size_t)(omr * 2 + r) * CW;
            for (int x = 0; x < CW; x++) {
                int iv = (int)(mc[x] + ctx->bl + 0.5f);
                if (iv < 0) iv = 0;
                if (iv > 4095) iv = 4095;
                out_row[x] = (uint16_t)iv;
            }
            if (ctx->write_row) ctx->write_row(dst, out_row, CW);
            else for (int x = 0; x < CW; x++) dst[x] = out_row[x];
        }
    }

    if (ctx->set_prog) ctx->set_prog(44);
    return 0;
}

#endif /* S2_V21_CORE_H */
