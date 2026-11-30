/* ============================================================================
 * OM-3 v0.5.0 Low-RAM Streaming 1-ORF-at-a-Time 4-Frame Bayer RAW Merger
 *
 * Designed for OM-3 Cortex-A53's 64 MB Linux RAM partition (~46 MB free):
 *   - NEVER copies 20 MB .ORF files into A53 RAM! Streams each .ORF directly
 *     from Pool-3 /dev/mem in 64 KB 16B-aligned NEON bursts.
 *   - Splits output 6048x4680 canvas at SPLIT_Y = 2200:
 *       * Top 2200 rows (25.38 MiB): A53 Normal RAM (top_ram)
 *       * Bottom 2480 rows (28.61 MiB): Pool-3 canvas+26.6MB (zero overlap
 *         with MN's 20-25 MB .ORF staging window at canvas+4096!)
 *   - Packs 4-bit running weight (0..15, Q2) in bits 12..15 of each uint16_t
 *     12-bit RAW pixel -> ZERO extra weight plane RAM!
 *   - Total A53 RAM = ~33.6 MiB (12+ MiB headroom on OM-3!).
 *   - Full V21 Pro quality: +-48px coarse -> +-6px 2px Bayer-safe alignment,
 *     4-channel linear gain matching, 220px cosine taper, 4th-order Wiener
 *     deghosting/denoising, and adaptive same-color-plane corner micro-denoise.
 * ============================================================================ */
#ifndef S2_V21_STREAM_H
#define S2_V21_STREAM_H

#include <stdint.h>
#include <stddef.h>
#include "s2_orf_decode.h"
#include "s2_v21_core.h"

#define S2S_SPLIT_Y4    2200        /* 2200 * 6048 * 2 = 26,611,200 B (fits <=26.6MB ORF!) */
#define S2S_IO_BUF_SZ   65536       /* 64 KB aligned DDR stream chunk */

/* Optional 2-core thread hook (NULL on single-core / PC fallback) */
typedef void (*s2s_thr_fn_t)(void *);
struct s2_stream_ctx {
    int       mode;                 /* 1=XPan, 2=4-corner */
    int       raw_w, raw_h;         /* 5220 x 3912 */
    int       out_w, out_h;         /* 6048 x 4680 (or 2224) */
    int       split_y;              /* 2200 (4c) or 2224 (XPan) */
    float     bl;                   /* 255.0f */
    uint16_t *ddr_canvas;           /* /dev/mem destination (canvas + 4096) */
    uint16_t *top_ram;              /* A53 RAM top split_y rows (25.4 MiB) */
    uint8_t  *work;                 /* A53 RAM 9 MiB scratch arena */
    void    (*ddr_read)(void *ram_dst, const void *ddr_src, size_t len);
    void    (*ddr_write)(void *ddr_dst, const void *ram_src, size_t len);
    void    (*set_prog)(uint32_t pct);
    /* Optional 2-core spawn/join (proven in a53raw64.c!) */
    int64_t (*spawn_core1)(s2s_thr_fn_t fn, void *arg, volatile int32_t *done);
    void    (*join_core1)(volatile int32_t *done);
    /* Optional live chunk-streaming overlap fields (MN10300 fread <-> A53 decode) */
    const uint8_t     *orf_stage;
    volatile uint32_t *orf_len_vol;
    void             (*sleep_ms)(int ms);

    /* Carved pointers inside work (9 MiB total) */
    uint16_t *q4_ref, *q4_cur;
    uint16_t *fine_ref, *fine_cur;
    uint16_t *q16_ref, *q16_cur;
    uint8_t  *io_buf;
    struct s2_orf_dec *dec;
    uint16_t *row_u16[2];
    uint16_t *canv_row[2];
    uint16_t *pipe_buf[2];          /* 2 x (16 * 5220 * 2 = 167 KB) ping-pong for 2-core Pass 2 */
    float    *tx, *ty;
    float    *d_blk;

    /* State across frames k=0..3 */
    int       fx0, fy0;
    int       frame_fx[4], frame_fy[4], frame_valid[4];
    float     base_noise;
    int32_t   align_xy[6];
    /* Computed black-edge-free DefaultCrop (even Bayer-safe coordinates) */
    uint16_t  crop_x0, crop_y0, crop_w, crop_h;
};

static inline void s2s_read_row(const struct s2_stream_ctx *st, int y, uint16_t *dst) {
    size_t rb = (size_t)st->out_w * 2u;
    if (y < st->split_y) {
        const uint16_t *s = st->top_ram + (size_t)y * st->out_w;
        for (int x = 0; x < st->out_w; x++) dst[x] = s[x];
    } else {
        st->ddr_read(dst, st->ddr_canvas + (size_t)y * st->out_w, rb);
    }
}

static inline void s2s_write_row(const struct s2_stream_ctx *st, int y, const uint16_t *src) {
    size_t rb = (size_t)st->out_w * 2u;
    if (y < st->split_y) {
        uint16_t *d = st->top_ram + (size_t)y * st->out_w;
        for (int x = 0; x < st->out_w; x++) d[x] = src[x];
    } else {
        st->ddr_write(st->ddr_canvas + (size_t)y * st->out_w, src, rb);
    }
}

/* Initialize streaming engine & zero both top_ram and bottom ddr_canvas */
static void s2s_init(struct s2_stream_ctx *st, int mode, int raw_w, int raw_h, float bl,
                     uint16_t *ddr_canvas, uint16_t *top_ram, uint8_t *work,
                     void (*ddr_read)(void *, const void *, size_t),
                     void (*ddr_write)(void *, const void *, size_t),
                     void (*set_prog)(uint32_t)) {
    st->mode = mode;
    st->raw_w = raw_w;
    st->raw_h = raw_h;
    st->out_w = S2_OUT_W;
    st->out_h = (mode == 1) ? S2_OUT_HX : S2_OUT_H4;
    st->split_y = (mode == 1) ? S2_OUT_HX : S2S_SPLIT_Y4;
    st->bl = bl;
    st->ddr_canvas = ddr_canvas;
    st->top_ram = top_ram;
    st->work = work;
    st->ddr_read = ddr_read;
    st->ddr_write = ddr_write;
    st->set_prog = set_prog;
    st->spawn_core1 = NULL;
    st->join_core1 = NULL;
    st->orf_stage = NULL;
    st->orf_len_vol = NULL;
    st->sleep_ms = NULL;
    st->base_noise = 32.0f;
    for (int i = 0; i < 6; i++) st->align_xy[i] = 0;
    for (int i = 0; i < 4; i++) { st->frame_fx[i] = 0; st->frame_fy[i] = 0; st->frame_valid[i] = 0; }
    st->crop_x0 = 0; st->crop_y0 = 0;
    st->crop_w = (uint16_t)st->out_w; st->crop_h = (uint16_t)st->out_h;

    /* Symmetric even F0 anchor on 6048x4680 (preserves RGGB parity!) */
    st->fx0 = -10;
    st->fy0 = (mode == 1) ? -S2_XPAN_Y0 : 772;

    /* Carve 9 MiB work arena */
    uint8_t *p = work;
    int w4 = raw_w / 4, h4 = raw_h / 4;
    int w16 = raw_w / 16, h16 = raw_h / 16;
    size_t q4_sz  = ((size_t)w4 * h4 * 2u + 63u) & ~63u;
    size_t fg_sz  = ((size_t)128 * (raw_w / 2) * 2u + 63u) & ~63u;
    size_t q16_sz = ((size_t)w16 * h16 * 4u * 2u + 63u) & ~63u;

    st->q4_ref   = (uint16_t *)p; p += q4_sz;
    st->q4_cur   = (uint16_t *)p; p += q4_sz;
    st->fine_ref = (uint16_t *)p; p += fg_sz;
    st->fine_cur = (uint16_t *)p; p += fg_sz;
    st->q16_ref  = (uint16_t *)p; p += q16_sz;
    st->q16_cur  = (uint16_t *)p; p += q16_sz;
    st->io_buf   = p;             p += S2S_IO_BUF_SZ;
    st->dec      = (struct s2_orf_dec *)p; p += (sizeof(struct s2_orf_dec) + 63u) & ~63u;
    st->row_u16[0]  = (uint16_t *)p; p += ((size_t)raw_w * 2u + 63u) & ~63u;
    st->row_u16[1]  = (uint16_t *)p; p += ((size_t)raw_w * 2u + 63u) & ~63u;
    st->canv_row[0] = (uint16_t *)p; p += ((size_t)S2_OUT_W * 2u + 63u) & ~63u;
    st->canv_row[1] = (uint16_t *)p; p += ((size_t)S2_OUT_W * 2u + 63u) & ~63u;
    size_t pbuf_sz  = ((size_t)16 * (size_t)raw_w * 2u + 63u) & ~63u;
    st->pipe_buf[0] = (uint16_t *)p; p += pbuf_sz;
    st->pipe_buf[1] = (uint16_t *)p; p += pbuf_sz;
    st->tx    = (float *)p; p += ((size_t)raw_w * 4u + 63u) & ~63u;
    st->ty    = (float *)p; p += ((size_t)raw_h * 4u + 63u) & ~63u;
    st->d_blk = (float *)p; p += ((size_t)(S2_OUT_W / 2) * 4u + 63u) & ~63u;

    /* Precompute 220px Cosine S-curve border taper */
    for (int x = 0; x < raw_w; x++) st->tx[x] = 1.0f;
    for (int y = 0; y < raw_h; y++) st->ty[y] = 1.0f;
    for (int k = 0; k < S2_BORDER_FADE; k++) {
        float wv = 0.05f + 0.95f * s2_smoothstep((float)k / (float)(S2_BORDER_FADE - 1));
        st->tx[k] = wv; st->tx[raw_w - 1 - k] = wv;
        st->ty[k] = wv; st->ty[raw_h - 1 - k] = wv;
    }

    /* Zero top_ram & bottom ddr_canvas (w_q2 = 0 marks empty pixels) */
    for (size_t i = 0; i < (size_t)st->split_y * st->out_w; i++) st->top_ram[i] = 0;
    for (int x = 0; x < st->out_w; x++) st->canv_row[0][x] = 0;
    for (int y = st->split_y; y < st->out_h; y++) {
        st->ddr_write(st->ddr_canvas + (size_t)y * st->out_w, st->canv_row[0], (size_t)st->out_w * 2u);
    }
}

static inline void s2s_orf_init(struct s2_stream_ctx *st, const uint8_t *ddr_strip, size_t strip_len) {
    s2_orf_init_ddr(st->dec, ddr_strip, strip_len, st->raw_w, st->raw_h,
                    st->io_buf, S2S_IO_BUF_SZ, st->ddr_read);
    st->dec->ddr_stage   = st->orf_stage;
    st->dec->orf_len_vol = st->orf_len_vol;
    st->dec->sleep_ms    = st->sleep_ms;
}

/* Pass 1: stream one .ORF directly from DDR -> extract q4, q16_rggb, fine_gr
 * Only decodes up to max_y (e.g. 2448) to cut Pass 1 decode time by 38%! */
static void s2s_pass1_orf(struct s2_stream_ctx *st, const uint8_t *ddr_strip, size_t strip_len,
                          uint16_t *q4, uint16_t *q16, uint16_t *fine, int fine_y0, int max_y) {
    int W = st->raw_w, H = st->raw_h;
    if (max_y > H) max_y = H;
    int w4 = W / 4, h4 = H / 4;
    int w16 = W / 16, h16 = H / 16;
    int w2 = W / 2;
    uint16_t *tmp = st->row_u16[0];
    s2s_orf_init(st, ddr_strip, strip_len);
    for (int y = 0; y < max_y; y++) {
        s2_orf_decode_row(st->dec, tmp);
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
                uint16_t *r16 = q16 + (size_t)y16 * w16 * 4;
                for (int x16 = 0; x16 < w16; x16++) {
                    r16[x16 * 4 + 0] = tmp[x16 * 16 + 0];
                    r16[x16 * 4 + 1] = tmp[x16 * 16 + 1];
                }
            }
        } else if ((y & 15) == 1) {
            int y16 = y >> 4;
            if (y16 < h16) {
                uint16_t *r16 = q16 + (size_t)y16 * w16 * 4;
                for (int x16 = 0; x16 < w16; x16++) {
                    r16[x16 * 4 + 2] = tmp[x16 * 16 + 0];
                    r16[x16 * 4 + 3] = tmp[x16 * 16 + 1];
                }
            }
        }
        if (y >= fine_y0 && y < fine_y0 + 256 && (y & 1) == 0) {
            int fr = (y - fine_y0) >> 1;
            uint16_t *rf = fine + (size_t)fr * w2;
            for (int x2 = 0; x2 < w2; x2++) rf[x2] = tmp[x2 * 2 + 1];
        }
    }
}

/* Coarse +-160px (8px -> 4px on q4) -> Fine +-6px 2px Bayer-safe alignment (fine_gr) */
static void s2s_align(const struct s2_stream_ctx *st, int fy0_ref, int fy0_cur,
                      int nom_dx, int nom_dy, int max_y4, int *out_dx, int *out_dy) {
    int W = st->raw_w;
    int w4 = W / 4, h4 = max_y4;
    int nd4x = nom_dx / 4, nd4y = nom_dy / 4, r4 = 40; /* +-160px search range! */
    int64_t best_sad = 0x7fffffffffffffffLL;
    int best_dx4 = nd4x, best_dy4 = nd4y;

    /* Stage 1a: Wide +-160px sweep at step 2 (= 8px grid, sampled every 4th q4 px -> <35ms!) */
    for (int dy4 = nd4y - r4; dy4 <= nd4y + r4; dy4 += 2) {
        for (int dx4 = nd4x - r4; dx4 <= nd4x + r4; dx4 += 2) {
            int ya0 = s2_maxi(0, dy4), ya1 = s2_mini(h4, h4 + dy4);
            int xa0 = s2_maxi(0, dx4), xa1 = s2_mini(w4, w4 + dx4);
            if (ya1 - ya0 < 100 || xa1 - xa0 < 100) continue;
            int64_t sad = 0; int cnt = 0;
            for (int y = ya0; y < ya1; y += 4) {
                const uint16_t *r0 = st->q4_ref + (size_t)y * w4;
                const uint16_t *ri = st->q4_cur + (size_t)(y - dy4) * w4;
                for (int x = xa0; x < xa1; x += 4) {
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

    /* Stage 1b: Refine +-8px around 8px peak at step 1 (= 4px grid) */
    int p_dx4 = best_dx4, p_dy4 = best_dy4;
    best_sad = 0x7fffffffffffffffLL;
    for (int dy4 = p_dy4 - 2; dy4 <= p_dy4 + 2; dy4++) {
        for (int dx4 = p_dx4 - 2; dx4 <= p_dx4 + 2; dx4++) {
            int ya0 = s2_maxi(0, dy4), ya1 = s2_mini(h4, h4 + dy4);
            int xa0 = s2_maxi(0, dx4), xa1 = s2_mini(w4, w4 + dx4);
            if (ya1 - ya0 < 100 || xa1 - xa0 < 100) continue;
            int64_t sad = 0; int cnt = 0;
            for (int y = ya0; y < ya1; y += 2) {
                const uint16_t *r0 = st->q4_ref + (size_t)y * w4;
                const uint16_t *ri = st->q4_cur + (size_t)(y - dy4) * w4;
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

    int c_dx = best_dx4 * 4, c_dy = best_dy4 * 4;
    int best_dx = c_dx, best_dy = c_dy;
    best_sad = 0x7fffffffffffffffLL;
    int64_t grid_sad[7][7], grid_cnt[7][7];
    for (int a = 0; a < 7; a++)
        for (int b = 0; b < 7; b++) { grid_sad[a][b] = 0; grid_cnt[a][b] = 0; }

    int w2 = W / 2;
    int x2_min = s2_maxi(8, (c_dx / 2) + 8);
    int x2_max = s2_mini(w2 - 8, w2 + (c_dx / 2) - 8);
    for (int y = fy0_ref + 8; y < fy0_ref + 256 - 8; y += 4) {
        const uint16_t *r0 = st->fine_ref + (size_t)((y - fy0_ref) >> 1) * w2;
        for (int ky = 0; ky < 7; ky++) {
            int dy = c_dy + (ky - 3) * 2;
            int yi = y - dy;
            if (yi < fy0_cur || yi >= fy0_cur + 256) continue;
            const uint16_t *ri = st->fine_cur + (size_t)((yi - fy0_cur) >> 1) * w2;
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

/* Merge one 2-row macro-row (sy, sy+1) from decoded row buffers r0, r1 into canvas */
static void s2s_fuse_mrow(struct s2_stream_ctx *st, int fx, int fy, int sy,
                          const uint16_t *r0, const uint16_t *r1,
                          const float gain[4], float bn2) {
    int W = st->raw_w, CW = st->out_w, CH = st->out_h;
    float bl = st->bl;
    int cy = fy + sy;
    if (cy < 0 || cy + 1 >= CH) return;

    int x0 = s2_maxi(0, fx);
    int x1 = s2_mini(CW, fx + W);
    x0 = (x0 + 1) & ~1;
    int bx0 = x0 / 2, bx1 = x1 / 2;

    uint16_t *cr0 = st->canv_row[0];
    uint16_t *cr1 = st->canv_row[1];
    s2s_read_row(st, cy,     cr0);
    s2s_read_row(st, cy + 1, cr1);
    float wy0 = st->ty[sy], wy1 = st->ty[sy + 1];

    /* Compute 2x2 macro-block residual d_blk against running canvas */
    for (int bx = bx0; bx < bx1; bx++) {
        int x = bx * 2, sx = x - fx;
        uint16_t c00 = cr0[x], c01 = cr0[x + 1], c10 = cr1[x], c11 = cr1[x + 1];
        if ((c00 >> 12) == 0) { st->d_blk[bx] = 0.0f; continue; }
        float f00 = s2_maxf(0.0f, (float)r0[sx]     - bl) * gain[0] + bl;
        float f01 = s2_maxf(0.0f, (float)r0[sx + 1] - bl) * gain[1] + bl;
        float f10 = s2_maxf(0.0f, (float)r1[sx]     - bl) * gain[2] + bl;
        float f11 = s2_maxf(0.0f, (float)r1[sx + 1] - bl) * gain[3] + bl;
        float d0 = s2_absf(f00 - (float)(c00 & 0x0fffu));
        float d1 = s2_absf(f01 - (float)(c01 & 0x0fffu));
        float d2 = s2_absf(f10 - (float)(c10 & 0x0fffu));
        float d3 = s2_absf(f11 - (float)(c11 & 0x0fffu));
        st->d_blk[bx] = 0.25f * (d0 + d1 + d2 + d3);
    }

    for (int bx = bx0; bx < bx1; bx++) {
        int x = bx * 2, sx = x - fx;
        float dl = (bx > bx0) ? st->d_blk[bx - 1] : st->d_blk[bx];
        float dc = st->d_blk[bx];
        float dr = (bx + 1 < bx1) ? st->d_blk[bx + 1] : st->d_blk[bx];
        float d_sm = 0.25f * dl + 0.50f * dc + 0.25f * dr;

        uint16_t c00 = cr0[x], c01 = cr0[x + 1], c10 = cr1[x], c11 = cr1[x + 1];
        float sig_blk = 0.25f * ((float)(c00 & 0x0fffu) + (float)(c01 & 0x0fffu) +
                                 (float)(c10 & 0x0fffu) + (float)(c11 & 0x0fffu)) - bl;
        float sig2 = bn2 + 12.0f * (sig_blk > 0.0f ? sig_blk : 0.0f);
        float r2 = (d_sm * d_sm) / sig2;
        float w_rob = 1.0f / (1.0f + r2 * r2);

        float fvals[4] = {
            s2_maxf(0.0f, (float)r0[sx]     - bl) * gain[0] + bl,
            s2_maxf(0.0f, (float)r0[sx + 1] - bl) * gain[1] + bl,
            s2_maxf(0.0f, (float)r1[sx]     - bl) * gain[2] + bl,
            s2_maxf(0.0f, (float)r1[sx + 1] - bl) * gain[3] + bl
        };
        float wt[4] = {
            wy0 * st->tx[sx], wy0 * st->tx[sx + 1],
            wy1 * st->tx[sx], wy1 * st->tx[sx + 1]
        };
        uint16_t *ptrs[4] = { &cr0[x], &cr0[x + 1], &cr1[x], &cr1[x + 1] };

        for (int m = 0; m < 4; m++) {
            uint16_t cur = *ptrs[m];
            int pw = cur >> 12;
            float fv = fvals[m];
            if (pw == 0) {
                int nw = (int)(wt[m] * 4.0f + 0.5f); if (nw < 1) nw = 1;
                int iv = (int)(fv + 0.5f);
                if (iv < 0) iv = 0;
                if (iv > 4095) iv = 4095;
                *ptrs[m] = (uint16_t)((uint16_t)iv | ((uint16_t)nw << 12));
            } else {
                float wf = w_rob * wt[m] * 4.0f;
                float pv = (float)(cur & 0x0fffu);
                float nv = (pv * (float)pw + fv * wf) / ((float)pw + wf);
                int nw = (int)((float)pw + wf + 0.5f);
                if (nw < pw) nw = pw;
                if (nw > 15) nw = 15;
                int iv = (int)(nv + 0.5f);
                if (iv < 0) iv = 0;
                if (iv > 4095) iv = 4095;
                *ptrs[m] = (uint16_t)((uint16_t)iv | ((uint16_t)nw << 12));
            }
        }
    }
    s2s_write_row(st, cy,     cr0);
    s2s_write_row(st, cy + 1, cr1);
}

/* 2-Core Pass-2 Consumer Worker: Wiener-fuses 16-row batches while Core 0 decodes ORF! */
struct s2s_pipe_job {
    struct s2_stream_ctx *st;
    int    fx, fy;
    float  gain[4];
    float  bn2;
    volatile int32_t slot_sy[2];    /* >=0: ready with starting sy; -1: empty; -2: exit */
    volatile int32_t slot_cnt[2];   /* number of rows in batch (<=16, even) */
};

static void s2s_pipe_consumer(void *arg) {
    struct s2s_pipe_job *j = (struct s2s_pipe_job *)arg;
    struct s2_stream_ctx *st = j->st;
    int W = st->raw_w;
    int cur = 0;
    for (;;) {
        int32_t sy;
        while ((sy = j->slot_sy[cur]) == -1) {
#ifdef __aarch64__
            __asm__ volatile("yield" ::: "memory");
#endif
        }
        if (sy == -2) break;
        int cnt = j->slot_cnt[cur];
        const uint16_t *buf = st->pipe_buf[cur];
        for (int r = 0; r < cnt; r += 2) {
            s2s_fuse_mrow(st, j->fx, j->fy, sy + r,
                          buf + (size_t)r * W, buf + (size_t)(r + 1) * W,
                          j->gain, j->bn2);
        }
        __sync_synchronize();
        j->slot_sy[cur] = -1;
        cur ^= 1;
    }
}

/* Process one incoming .ORF frame (k = 0..3 for 4-corner, 0..1 for XPan) */
static void s2s_process_frame(struct s2_stream_ctx *st, int k,
                              const uint8_t *ddr_strip, size_t strip_len) {
    int W = st->raw_w, H = st->raw_h;
    int CW = st->out_w, CH = st->out_h;
    int is_4c = (st->mode == 2);
    float bl = st->bl;

    int fine_y0 = (is_4c && k >= 2) ? 2176 : 1400;
    float gain[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    int fx = st->fx0, fy = st->fy0;

    if (k == 0) {
        st->frame_fx[0] = fx; st->frame_fy[0] = fy; st->frame_valid[0] = 1;
        /* F0 SINGLE-PASS: decode ORF[0] ONCE — extract q4_ref/q16_ref/fine_ref
         * AND write F0 directly into top_ram / ddr_canvas in one pass! */
        int w4 = W / 4, h4 = H / 4;
        int w16 = W / 16, h16 = H / 16;
        int w2 = W / 2;
        int x0 = s2_maxi(0, fx), x1 = s2_mini(CW, fx + W);
        s2s_orf_init(st, ddr_strip, strip_len);
        for (int sy = 0; sy < H; sy++) {
            uint16_t *tmp = st->row_u16[0];
            s2_orf_decode_row(st->dec, tmp);
            if ((sy & 3) == 0) {
                int y4 = sy >> 2;
                if (y4 < h4) {
                    uint16_t *r4 = st->q4_ref + (size_t)y4 * w4;
                    for (int x4 = 0; x4 < w4; x4++) r4[x4] = tmp[x4 * 4 + 1];
                }
            }
            if ((sy & 15) == 0) {
                int y16 = sy >> 4;
                if (y16 < h16) {
                    uint16_t *r16 = st->q16_ref + (size_t)y16 * w16 * 4;
                    for (int x16 = 0; x16 < w16; x16++) {
                        r16[x16 * 4 + 0] = tmp[x16 * 16 + 0];
                        r16[x16 * 4 + 1] = tmp[x16 * 16 + 1];
                    }
                }
            } else if ((sy & 15) == 1) {
                int y16 = sy >> 4;
                if (y16 < h16) {
                    uint16_t *r16 = st->q16_ref + (size_t)y16 * w16 * 4;
                    for (int x16 = 0; x16 < w16; x16++) {
                        r16[x16 * 4 + 2] = tmp[x16 * 16 + 0];
                        r16[x16 * 4 + 3] = tmp[x16 * 16 + 1];
                    }
                }
            }
            if (sy >= 1400 && sy < 1400 + 256 && (sy & 1) == 0) {
                int fr = (sy - 1400) >> 1;
                uint16_t *rf = st->fine_ref + (size_t)fr * w2;
                for (int x2 = 0; x2 < w2; x2++) rf[x2] = tmp[x2 * 2 + 1];
            }
            int cy = fy + sy;
            if (cy >= 0 && cy < CH) {
                uint16_t *cr = st->canv_row[0];
                for (int x = 0; x < x0; x++) cr[x] = 0;
                for (int x = x1; x < CW; x++) cr[x] = 0;
                float wy = st->ty[sy];
                for (int x = x0; x < x1; x++) {
                    int sx = x - fx;
                    int w = (int)(wy * st->tx[sx] * 4.0f + 0.5f);
                    if (w < 1) w = 1;
                    cr[x] = (uint16_t)((tmp[sx] & 0x0fffu) | ((uint16_t)w << 12));
                }
                s2s_write_row(st, cy, cr);
            }
        }
        return;
    }

    /* Frame k >= 1: Pass 1 decodes only rows 0..2448 (38% faster!), aligns vs F0, matches 4-ch gain */
    const int p1_rows = 2448;
    s2s_pass1_orf(st, ddr_strip, strip_len, st->q4_cur, st->q16_cur, st->fine_cur, fine_y0, p1_rows);
    int nom_dx = 848, nom_dy = 0;
    if (is_4c) {
        if (k == 1)      { nom_dx = +848; nom_dy =    0; }
        else if (k == 2) { nom_dx = +848; nom_dy = -776; }
        else             { nom_dx =    0; nom_dy = -776; }
    }
    int dx = nom_dx, dy = nom_dy;
    s2s_align(st, 1400, fine_y0, nom_dx, nom_dy, p1_rows / 4, &dx, &dy);
    if (is_4c) {
        st->align_xy[(k - 1) * 2 + 0] = dx;
        st->align_xy[(k - 1) * 2 + 1] = dy;
    } else {
        st->align_xy[2] = dx;
        st->align_xy[3] = dy;
    }
    fx = st->fx0 + dx;
    fy = st->fy0 + dy;
    st->frame_fx[k] = fx; st->frame_fy[k] = fy; st->frame_valid[k] = 1;

    /* 4-channel linear gain matching & base_noise estimation (within 0..p1_rows) */
    int w16 = W / 16, h16 = p1_rows / 16;
    int dx16 = (dx >= 0) ? ((dx + 8) / 16) : ((dx - 8) / 16);
    int dy16 = (dy >= 0) ? ((dy + 8) / 16) : ((dy - 8) / 16);
    int y0_16 = s2_maxi(0, dy16), y1_16 = s2_mini(h16, h16 + dy16);
    int x0_16 = s2_maxi(0, dx16), x1_16 = s2_mini(w16, w16 + dx16);
    double sum0[4] = {0,0,0,0}, sumi[4] = {0,0,0,0};
    int cnt[4] = {0,0,0,0};
    double diff_sum = 0.0; int diff_cnt = 0;
    for (int y16 = y0_16; y16 < y1_16; y16++) {
        const uint16_t *r0 = st->q16_ref + (size_t)y16 * w16 * 4;
        const uint16_t *ri = st->q16_cur + (size_t)(y16 - dy16) * w16 * 4;
        for (int x16 = x0_16; x16 < x1_16; x16++) {
            const uint16_t *p0 = r0 + x16 * 4;
            const uint16_t *pi = ri + (x16 - dx16) * 4;
            for (int ch = 0; ch < 4; ch++) {
                float v0 = (float)p0[ch] - bl;
                float vi = (float)pi[ch] - bl;
                float d = s2_absf(v0 - vi);
                if (k == 1 && ch == 1 && v0 > 20.0f && v0 < 3400.0f) {
                    diff_sum += d; diff_cnt++;
                }
                if (v0 > 25.0f && v0 < 3500.0f && vi > 25.0f && vi < 3500.0f && d < 0.18f * (v0 + 40.0f)) {
                    sum0[ch] += v0; sumi[ch] += vi; cnt[ch]++;
                }
            }
        }
    }
    for (int ch = 0; ch < 4; ch++) {
        if (cnt[ch] > 200) {
            float g = (float)(sum0[ch] / (sumi[ch] + 1e-6));
            if (g < 0.85f) g = 0.85f;
            if (g > 1.18f) g = 1.18f;
            gain[ch] = g;
        }
    }
    if (k == 1 && diff_cnt > 200) {
        float est = (float)(diff_sum / diff_cnt) * 1.85f;
        if (est < 18.0f) est = 18.0f;
        if (est > 110.0f) est = 110.0f;
        st->base_noise = est;
    }

    /* Pass 2: 2-Core 16-row ping-pong pipeline (Core 0 decodes ORF, Core 1 Wiener-fuses!) */
    float bn2 = st->base_noise * st->base_noise;
    s2s_orf_init(st, ddr_strip, strip_len);

    if (st->spawn_core1 && st->join_core1) {
        struct s2s_pipe_job job;
        job.st = st; job.fx = fx; job.fy = fy; job.bn2 = bn2;
        for (int c = 0; c < 4; c++) job.gain[c] = gain[c];
        job.slot_sy[0] = -1; job.slot_sy[1] = -1;
        job.slot_cnt[0] = 0; job.slot_cnt[1] = 0;
        volatile int32_t thr_done = 0;
        int64_t tid = st->spawn_core1(s2s_pipe_consumer, &job, &thr_done);
        if (tid > 0) {
            int cur = 0;
            for (int sy = 0; sy < H; sy += 16) {
                int cnt_r = (sy + 16 <= H) ? 16 : (H - sy);
                while (job.slot_sy[cur] != -1) {
#ifdef __aarch64__
                    __asm__ volatile("yield" ::: "memory");
#endif
                }
                uint16_t *dst_b = st->pipe_buf[cur];
                for (int r = 0; r < cnt_r; r++) {
                    s2_orf_decode_row(st->dec, dst_b + (size_t)r * W);
                }
                job.slot_cnt[cur] = cnt_r;
                __sync_synchronize();
                job.slot_sy[cur] = sy;
                cur ^= 1;
            }
            while (job.slot_sy[cur] != -1) {
#ifdef __aarch64__
                __asm__ volatile("yield" ::: "memory");
#endif
            }
            job.slot_sy[cur] = -2;
            __sync_synchronize();
            st->join_core1(&thr_done);
            return;
        }
    }

    /* Single-core fallback (PC or if clone failed) */
    for (int sy = 0; sy < H; sy += 2) {
        s2_orf_decode_row(st->dec, st->row_u16[0]);
        s2_orf_decode_row(st->dec, st->row_u16[1]);
        s2s_fuse_mrow(st, fx, fy, sy, st->row_u16[0], st->row_u16[1], gain, bn2);
    }
}

/* Compute largest even Bayer-safe black-edge-free inscribed rectangle from aligned frames */
static void s2s_compute_crop(struct s2_stream_ctx *st) {
    int CW = st->out_w, CH = st->out_h;
    int W = st->raw_w, H = st->raw_h;
    /* Check coverage of each pixel (x,y) by union of valid frames; shrink 4 edges until 0 gaps! */
    int x0 = 0, x1 = CW, y0 = 0, y1 = CH;
    for (int iter = 0; iter < 128; iter++) {
        int bad_l = 0, bad_r = 0, bad_t = 0, bad_b = 0;
        /* Check top & bottom edges */
        for (int x = x0; x < x1; x += 4) {
            int ok_t = 0, ok_b = 0;
            for (int i = 0; i < 4; i++) {
                if (!st->frame_valid[i]) continue;
                int fx = st->frame_fx[i], fy = st->frame_fy[i];
                if (x >= fx && x < fx + W) {
                    if (y0 >= fy && y0 < fy + H) ok_t = 1;
                    if (y1 - 1 >= fy && y1 - 1 < fy + H) ok_b = 1;
                }
            }
            if (!ok_t) bad_t++;
            if (!ok_b) bad_b++;
        }
        /* Check left & right edges */
        for (int y = y0; y < y1; y += 4) {
            int ok_l = 0, ok_r = 0;
            for (int i = 0; i < 4; i++) {
                if (!st->frame_valid[i]) continue;
                int fx = st->frame_fx[i], fy = st->frame_fy[i];
                if (y >= fy && y < fy + H) {
                    if (x0 >= fx && x0 < fx + W) ok_l = 1;
                    if (x1 - 1 >= fx && x1 - 1 < fx + W) ok_r = 1;
                }
            }
            if (!ok_l) bad_l++;
            if (!ok_r) bad_r++;
        }
        if (!bad_l && !bad_r && !bad_t && !bad_b) break;
        /* Shrink whichever edge(s) have uncovered pixels by 2px (preserves RGGB!) */
        if (bad_t && y0 + 2 < y1) y0 += 2;
        if (bad_b && y1 - 2 > y0) y1 -= 2;
        if (bad_l && x0 + 2 < x1) x0 += 2;
        if (bad_r && x1 - 2 > x0) x1 -= 2;
    }
    st->crop_x0 = (uint16_t)x0;
    st->crop_y0 = (uint16_t)y0;
    st->crop_w  = (uint16_t)(x1 - x0);
    st->crop_h  = (uint16_t)(y1 - y0);
}

/* Fill any w_q2==0 border pixels horizontally (same X parity) & vertically (last_valid_row) */
static void s2s_fill_row_edges(uint16_t *row, int CW, uint16_t *last_valid) {
    /* 1. Horizontal same-parity fill: find first valid even/odd x, fill left; fill right */
    int first_v = -1, last_v = -1;
    for (int x = 0; x < CW; x++) {
        if ((row[x] >> 12) > 0) {
            if (first_v < 0) first_v = x;
            last_v = x;
        }
    }
    if (first_v < 0) {
        /* Entire row empty: copy from last_valid same-Y-parity row */
        for (int x = 0; x < CW; x++) row[x] = last_valid[x];
        return;
    }
    /* Fill left gap [0..first_v-1] with nearest valid pixel of same X parity */
    for (int x = 0; x < first_v; x++) {
        int src = first_v + ((first_v ^ x) & 1);
        if (src < CW && (row[src] >> 12) > 0) row[x] = row[src];
        else row[x] = last_valid[x];
    }
    /* Fill right gap [last_v+1..CW-1] with nearest valid pixel of same X parity */
    for (int x = last_v + 1; x < CW; x++) {
        int src = last_v - ((last_v ^ x) & 1);
        if (src >= 0 && (row[src] >> 12) > 0) row[x] = row[src];
        else row[x] = last_valid[x];
    }
    /* Update last_valid for valid pixels, and fill any internal 0 holes from last_valid */
    for (int x = 0; x < CW; x++) {
        if ((row[x] >> 12) > 0) last_valid[x] = row[x];
        else row[x] = last_valid[x];
    }
}

/* Worker for half-range of s2s_finalize (supports 2-core parallel execution!) */
struct s2s_fin_job {
    struct s2_stream_ctx *st;
    int      mr_start, mr_end;      /* macro-row range [mr_start, mr_end) */
    uint8_t *buf;                   /* >= 200 KB per worker */
    int      report_prog;
};

static void s2s_fin_worker(void *arg) {
    struct s2s_fin_job *j = (struct s2s_fin_job *)arg;
    struct s2_stream_ctx *st = j->st;
    int CW = st->out_w, CH = st->out_h;
    float bl = st->bl;
    float bn2 = st->base_noise * st->base_noise;

    uint8_t *p = j->buf;
    uint16_t *ring[6];
    for (int k = 0; k < 6; k++) {
        ring[k] = (uint16_t *)p; p += ((size_t)CW * 2u + 63u) & ~63u;
    }
    uint16_t *last_v[2];
    last_v[0] = (uint16_t *)p; p += ((size_t)CW * 2u + 63u) & ~63u;
    last_v[1] = (uint16_t *)p; p += ((size_t)CW * 2u + 63u) & ~63u;
    uint16_t *out_row = (uint16_t *)p;

    /* Seed last_v from the first row in this worker's range (or row 0) */
    s2s_read_row(st, j->mr_start * 2,     last_v[0]);
    s2s_read_row(st, j->mr_start * 2 + 1, last_v[1]);

    int total_mrows = CH / 2;
    int mr0 = j->mr_start, mr1 = j->mr_end;
    int first_in = (mr0 > 0) ? (mr0 - 1) : 0;
    int last_in  = (mr1 < total_mrows) ? mr1 : (total_mrows - 1);

    for (int mr = first_in; mr <= last_in; mr++) {
        if (j->report_prog && (mr & 127) == 0 && st->set_prog) {
            st->set_prog(24u + (uint32_t)(((mr - mr0) * 20) / (mr1 - mr0)));
        }
        int slot = mr % 3;
        s2s_read_row(st, mr * 2,     ring[slot * 2 + 0]);
        s2s_read_row(st, mr * 2 + 1, ring[slot * 2 + 1]);
        s2s_fill_row_edges(ring[slot * 2 + 0], CW, last_v[0]);
        s2s_fill_row_edges(ring[slot * 2 + 1], CW, last_v[1]);

        int omr = mr - 1;
        if (omr >= mr0 && omr < mr1) {
            int sp = ((omr > first_in ? omr - 1 : first_in) % 3) * 2;
            int sc = (omr % 3) * 2;
            int sn = (mr % 3) * 2;
            for (int r = 0; r < 2; r++) {
                const uint16_t *rp = ring[sp + r];
                const uint16_t *rc = ring[sc + r];
                const uint16_t *rn = ring[sn + r];
                for (int x = 0; x < CW; x++) {
                    uint16_t raw = rc[x];
                    int wq2 = raw >> 12;
                    if (wq2 >= 14 || wq2 == 0) {
                        out_row[x] = raw & 0x0fffu;
                        continue;
                    }
                    float val = (float)(raw & 0x0fffu);
                    float ec = (float)wq2 * 0.25f;
                    float al = s2_minf(1.0f, (3.5f - ec) * 0.4f) * 0.50f;
                    int xl = (x >= 2) ? x - 2 : x;
                    int xr = (x + 2 < CW) ? x + 2 : x;
                    float lin = val - bl;
                    float inv_s2 = 1.0f / (bn2 + 8.0f * (lin > 0.0f ? lin : 0.0f));
                    float nbs[4] = {
                        (float)(rp[x] & 0x0fffu), (float)(rn[x] & 0x0fffu),
                        (float)(rc[xl] & 0x0fffu), (float)(rc[xr] & 0x0fffu)
                    };
                    float ba = val, bw = 1.0f;
                    for (int k = 0; k < 4; k++) {
                        float d = nbs[k] - val;
                        float ew = s2_fast_exp_neg(d * d * inv_s2) * 0.45f;
                        ba += nbs[k] * ew;
                        bw += ew;
                    }
                    val = val * (1.0f - al) + (ba / bw) * al;
                    int iv = (int)(val + 0.5f);
                    if (iv < 0) iv = 0;
                    if (iv > 4095) iv = 4095;
                    out_row[x] = (uint16_t)iv;
                }
                st->ddr_write(st->ddr_canvas + (size_t)(omr * 2 + r) * CW, out_row, (size_t)CW * 2u);
            }
        }
    }
    /* Flush very last macro-row if this worker owns the end of the image */
    if (mr1 == total_mrows) {
        int omr = total_mrows - 1;
        int sc = (omr % 3) * 2;
        for (int r = 0; r < 2; r++) {
            const uint16_t *rc = ring[sc + r];
            for (int x = 0; x < CW; x++) out_row[x] = rc[x] & 0x0fffu;
            st->ddr_write(st->ddr_canvas + (size_t)(omr * 2 + r) * CW, out_row, (size_t)CW * 2u);
        }
    }
}

/* Patch 4 KB DNG TIFF header in RAM: relocate IFD0 to 0x400
 * (inserting/updating Orientation 0x0112 + DNG 1.4 DefaultCropOrigin 0xC61F &
 * DefaultCropSize 0xC620 in ascending tag order, preserving next_ifd=0x300
 * so MN10300's IFD1 preview JPEG links seamlessly!) */
static void s2s_patch_dng_crop_hdr(uint8_t *hdr4k, uint16_t cx0, uint16_t cy0,
                                   uint16_t cw, uint16_t ch, uint16_t ori) {
    if (hdr4k[0] != 'I' || hdr4k[1] != 'I') return;
    uint32_t old_ifd0 = s2_rd32le(hdr4k + 4);
    if (old_ifd0 != 8) return;
    uint16_t old_n = s2_rd16le(hdr4k + old_ifd0);
    if (old_n < 10 || old_n > 32) return;
    if (ori != 1 && ori != 3 && ori != 6 && ori != 8) ori = 1;

    int has_ori = 0;
    for (uint16_t i = 0; i < old_n; i++) {
        if (s2_rd16le(hdr4k + old_ifd0 + 2 + (size_t)i * 12) == 0x0112) { has_ori = 1; break; }
    }

    uint8_t *dst = hdr4k + 0x400;
    uint16_t new_n = (uint16_t)(old_n + 2 + (has_ori ? 0 : 1));
    dst[0] = (uint8_t)(new_n & 0xffu);
    dst[1] = (uint8_t)(new_n >> 8);
    uint8_t *wp = dst + 2;
    int ins_ori = has_ori;
    int inserted = 0;

    for (uint16_t i = 0; i < old_n; i++) {
        const uint8_t *src = hdr4k + old_ifd0 + 2 + (size_t)i * 12;
        uint16_t tag = s2_rd16le(src);
        if (!ins_ori && tag > 0x0112) {
            wp[0]=0x12; wp[1]=0x01; wp[2]=3; wp[3]=0; wp[4]=1; wp[5]=0; wp[6]=0; wp[7]=0;
            wp[8]=(uint8_t)(ori & 0xffu); wp[9]=(uint8_t)(ori >> 8); wp[10]=0; wp[11]=0;
            wp += 12;
            ins_ori = 1;
        }
        if (!inserted && tag > 0xc620) {
            /* Insert 0xC61F DefaultCropOrigin (SHORT[2]: x0, y0) */
            uint32_t v_org = (uint32_t)cx0 | ((uint32_t)cy0 << 16);
            wp[0]=0x1f; wp[1]=0xc6; wp[2]=3; wp[3]=0; wp[4]=2; wp[5]=0; wp[6]=0; wp[7]=0;
            wp[8]=(uint8_t)v_org; wp[9]=(uint8_t)(v_org>>8); wp[10]=(uint8_t)(v_org>>16); wp[11]=(uint8_t)(v_org>>24);
            wp += 12;
            /* Insert 0xC620 DefaultCropSize (SHORT[2]: w, h) */
            uint32_t v_sz = (uint32_t)cw | ((uint32_t)ch << 16);
            wp[0]=0x20; wp[1]=0xc6; wp[2]=3; wp[3]=0; wp[4]=2; wp[5]=0; wp[6]=0; wp[7]=0;
            wp[8]=(uint8_t)v_sz; wp[9]=(uint8_t)(v_sz>>8); wp[10]=(uint8_t)(v_sz>>16); wp[11]=(uint8_t)(v_sz>>24);
            wp += 12;
            inserted = 1;
        }
        for (int b = 0; b < 12; b++) wp[b] = src[b];
        if (tag == 0x0112) {
            wp[8] = (uint8_t)(ori & 0xffu); wp[9] = (uint8_t)(ori >> 8); wp[10] = 0; wp[11] = 0;
        }
        wp += 12;
    }
    /* No duplicate IFD1 embed for full-res A53 JPEG -> next_ifd = 0 (clean standalone P*.JPG!) */
    wp[0] = 0x00; wp[1] = 0x00; wp[2] = 0x00; wp[3] = 0x00;
    /* Point TIFF header IFD0 offset (bytes 4..7) -> 0x400 */
    hdr4k[4] = 0x00; hdr4k[5] = 0x04; hdr4k[6] = 0x00; hdr4k[7] = 0x00;
}

/* Final Pass: compute DefaultCrop, run 2-core corner NR + edge fill + DDR flush */
static void s2s_finalize(struct s2_stream_ctx *st) {
    s2s_compute_crop(st);
    int total_mrows = st->out_h / 2;
    int mid_mr = st->split_y / 2; /* split right at top_ram / ddr_canvas boundary! */

    if (st->spawn_core1 && st->join_core1 && mid_mr > 8 && mid_mr < total_mrows - 8) {
        struct s2s_fin_job j0 = { st, 0, mid_mr, st->work, 1 };
        struct s2s_fin_job j1 = { st, mid_mr, total_mrows, st->work + 256 * 1024, 0 };
        volatile int32_t done1 = 0;
        int64_t tid = st->spawn_core1(s2s_fin_worker, &j1, &done1);
        s2s_fin_worker(&j0);
        if (tid > 0) st->join_core1(&done1);
        else s2s_fin_worker(&j1);
    } else {
        struct s2s_fin_job j0 = { st, 0, total_mrows, st->work, 1 };
        s2s_fin_worker(&j0);
    }
    if (st->set_prog) st->set_prog(44);
}

#endif /* S2_V21_STREAM_H */
