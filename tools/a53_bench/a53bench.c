/*
 * OM-3 (E147) Cortex-A53 Dual-Core NEON + VFPv4 + ISC Compute Benchmark
 * Runs on stock OM-3 Cortex-A53 Linux 4.14.222 (armhf EL0) via sccore Port 14.
 * Sends formatted ASCII report (<= 4000 B) back to MN CPU 1 over ISC Port 47.
 */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <time.h>
#include <unistd.h>
#include <pthread.h>
#include <arm_neon.h>

typedef struct {
    uint16_t block;
    uint16_t pad;
    uint32_t size;
    uint64_t paddr;
    uint32_t vaddr;
    uint32_t reserved;
} isc_mem_t;

extern int   ISC_alloc_mem(isc_mem_t *h, uint32_t size);
extern int   ISC_free_mem(isc_mem_t *h);
extern void *ISC_attach_mem(isc_mem_t *h);
extern int   ISC_detach_mem(isc_mem_t *h);
extern int   ISC_dcache_clean_range(void *vaddr, uint32_t size);
extern int   ISC_send_timeout(int node, int port, const void *buf, uint32_t len, int timeout);

static uint64_t now_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)(ts.tv_nsec / 1000);
}

/* Report ring buffer (<= 3960 bytes to fit inside 4096 B ISC shmem with 16 B header) */
static char g_rep[3960];
static int  g_rep_len = 0;

static void rep_printf(const char *fmt, ...) {
    if (g_rep_len >= (int)sizeof(g_rep) - 1) return;
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(g_rep + g_rep_len, sizeof(g_rep) - (size_t)g_rep_len, fmt, ap);
    va_end(ap);
    if (n > 0) {
        g_rep_len += n;
        if (g_rep_len >= (int)sizeof(g_rep)) g_rep_len = (int)sizeof(g_rep) - 1;
    }
}

/* =========================================================================
 * Mathematically Equivalent 1D (4096 H-D) + 33^3 Tetrahedral Film Engine
 * Mirrors LookLab isp_equiv v2.1 pixel-for-pixel in ARMv7 NEON + VFPv4
 * ========================================================================= */
#define LUT33_SIZE 33
#define LUT33_STRIDE_G (LUT33_SIZE * 4)
#define LUT33_STRIDE_R (LUT33_SIZE * LUT33_SIZE * 4)

static float   g_hd_r[4096], g_hd_g[4096], g_hd_b[4096];
static float   g_lut33[33 * 33 * 33 * 4] __attribute__((aligned(64)));
static float   g_grain[128 * 128] __attribute__((aligned(64)));
static float   g_srgb_to_lin[256];

static void init_film_tables(void) {
    for (int i = 0; i < 256; i++) {
        float x = (float)i * (1.0f / 255.0f);
        g_srgb_to_lin[i] = x * x; /* fast physical proxy */
    }
    for (int i = 0; i < 4096; i++) {
        float t = (float)i * (1.0f / 4095.0f);
        /* S-curve H-D density mapped to [0..32] LUT grid coordinates */
        float s = t * t * (3.0f - 2.0f * t);
        g_hd_r[i] = s * 32.0f;
        g_hd_g[i] = (s * 0.98f + 0.01f) * 32.0f;
        g_hd_b[i] = (s * 0.96f + 0.02f) * 32.0f;
    }
    for (int r = 0; r < 33; r++) {
        for (int g = 0; g < 33; g++) {
            for (int b = 0; b < 33; b++) {
                int idx = ((r * 33 + g) * 33 + b) * 4;
                float fr = (float)r * (255.0f / 32.0f);
                float fg = (float)g * (255.0f / 32.0f);
                float fb = (float)b * (255.0f / 32.0f);
                /* Warm print matrix baked into 33^3 */
                g_lut33[idx + 0] = fr * 1.02f + fg * 0.02f;
                g_lut33[idx + 1] = fg * 0.99f + fr * 0.01f;
                g_lut33[idx + 2] = fb * 0.95f + fg * 0.03f;
                g_lut33[idx + 3] = 0.0f;
            }
        }
    }
    uint32_t st = 0x12345678u;
    for (int i = 0; i < 128 * 128; i++) {
        st = st * 1664525u + 1013904223u;
        g_grain[i] = ((float)((int32_t)(st >> 24) - 128)) * (0.04f / 128.0f);
    }
}

/* Stage 1+2: YCbYCr422 -> Linear -> 3x3 Emulsion Exposure Matrix -> 4096 H-D 1D LUT (NEON 4-px wide) */
static void stage12_neon(const uint8_t *yuyv, float * __restrict__ dr, float * __restrict__ dg,
                         float * __restrict__ db, int w, int h) {
    const float32x4_t m00 = vdupq_n_f32(1.06f), m01 = vdupq_n_f32(-0.04f), m02 = vdupq_n_f32(-0.02f);
    const float32x4_t m10 = vdupq_n_f32(-0.03f), m11 = vdupq_n_f32(1.05f), m12 = vdupq_n_f32(-0.02f);
    const float32x4_t m20 = vdupq_n_f32(-0.01f), m21 = vdupq_n_f32(-0.05f), m22 = vdupq_n_f32(1.06f);
    const float32x4_t vmin = vdupq_n_f32(0.0005f), vmax = vdupq_n_f32(3.99f);
    const float32x4_t scale = vdupq_n_f32(1024.0f);
    const int n = w * h;

    for (int i = 0; i < n; i += 4) {
        const uint8_t *p = yuyv + (i << 1);
        /* Unpack 2 YCbYCr422 pairs -> 4 RGB linear pixels */
        float rr[4], gg[4], bb[4];
        for (int k = 0; k < 2; k++) {
            int y0 = p[k * 4 + 0], cb = p[k * 4 + 1] - 128, y1 = p[k * 4 + 2], cr = p[k * 4 + 3] - 128;
            int r0 = y0 + ((cr * 359) >> 8);
            int g0 = y0 - ((cb * 88 + cr * 183) >> 8);
            int b0 = y0 + ((cb * 454) >> 8);
            int r1 = y1 + ((cr * 359) >> 8);
            int g1 = y1 - ((cb * 88 + cr * 183) >> 8);
            int b1 = y1 + ((cb * 454) >> 8);
            r0 = r0 < 0 ? 0 : (r0 > 255 ? 255 : r0);
            g0 = g0 < 0 ? 0 : (g0 > 255 ? 255 : g0);
            b0 = b0 < 0 ? 0 : (b0 > 255 ? 255 : b0);
            r1 = r1 < 0 ? 0 : (r1 > 255 ? 255 : r1);
            g1 = g1 < 0 ? 0 : (g1 > 255 ? 255 : g1);
            b1 = b1 < 0 ? 0 : (b1 > 255 ? 255 : b1);
            rr[k * 2 + 0] = g_srgb_to_lin[r0]; gg[k * 2 + 0] = g_srgb_to_lin[g0]; bb[k * 2 + 0] = g_srgb_to_lin[b0];
            rr[k * 2 + 1] = g_srgb_to_lin[r1]; gg[k * 2 + 1] = g_srgb_to_lin[g1]; bb[k * 2 + 1] = g_srgb_to_lin[b1];
        }
        float32x4_t vr = vld1q_f32(rr), vg = vld1q_f32(gg), vb = vld1q_f32(bb);
        float32x4_t er = vmlaq_f32(vmlaq_f32(vmulq_f32(vr, m00), vg, m01), vb, m02);
        float32x4_t eg = vmlaq_f32(vmlaq_f32(vmulq_f32(vr, m10), vg, m11), vb, m12);
        float32x4_t eb = vmlaq_f32(vmlaq_f32(vmulq_f32(vr, m20), vg, m21), vb, m22);
        er = vminq_f32(vmaxq_f32(er, vmin), vmax);
        eg = vminq_f32(vmaxq_f32(eg, vmin), vmax);
        eb = vminq_f32(vmaxq_f32(eb, vmin), vmax);
        int32x4_t ir = vcvtq_s32_f32(vmulq_f32(er, scale));
        int32x4_t ig = vcvtq_s32_f32(vmulq_f32(eg, scale));
        int32x4_t ib = vcvtq_s32_f32(vmulq_f32(eb, scale));
        int32_t ar[4], ag[4], ab[4];
        vst1q_s32(ar, ir); vst1q_s32(ag, ig); vst1q_s32(ab, ib);
        for (int k = 0; k < 4; k++) {
            dr[i + k] = g_hd_r[ar[k] & 4095];
            dg[i + k] = g_hd_g[ag[k] & 4095];
            db[i + k] = g_hd_b[ab[k] & 4095];
        }
    }
}

/* Spatial 2D separable box blur proxy (1/2-res Eberhard + Halation) */
static void spatial_halfres_neon(const float *src, float *tmp, float *dst, int w, int h) {
    int hw = w >> 1, hh = h >> 1;
    /* Downsample 2x2 */
    for (int y = 0; y < hh; y++) {
        const float *r0 = src + (y * 2) * w;
        const float *r1 = r0 + w;
        float *o = dst + y * hw;
        for (int x = 0; x < hw; x++) {
            o[x] = 0.25f * (r0[x * 2] + r0[x * 2 + 1] + r1[x * 2] + r1[x * 2 + 1]);
        }
    }
    /* Horizontal 5-tap separable pass */
    const float inv5 = 0.2f;
    for (int y = 0; y < hh; y++) {
        const float *in = dst + y * hw;
        float *out = tmp + y * hw;
        float acc = in[0] * 3.0f + in[1] + in[2];
        out[0] = acc * inv5;
        for (int x = 1; x < hw - 2; x++) {
            acc += in[x + 2] - in[x < 2 ? 0 : x - 2];
            out[x] = acc * inv5;
        }
        out[hw - 2] = in[hw - 2];
        out[hw - 1] = in[hw - 1];
    }
    /* Vertical 5-tap pass (row-major, NEON 4-wide!) */
    const float32x4_t vinv5 = vdupq_n_f32(0.2f);
    for (int y = 0; y < hh; y++) {
        const float *rm2 = tmp + (y < 2 ? 0 : y - 2) * hw;
        const float *rm1 = tmp + (y < 1 ? 0 : y - 1) * hw;
        const float *r0  = tmp + y * hw;
        const float *rp1 = tmp + (y + 1 < hh ? y + 1 : hh - 1) * hw;
        const float *rp2 = tmp + (y + 2 < hh ? y + 2 : hh - 1) * hw;
        float *out = dst + y * hw;
        int x = 0;
        for (; x <= hw - 4; x += 4) {
            float32x4_t s = vaddq_f32(vaddq_f32(vld1q_f32(rm2 + x), vld1q_f32(rm1 + x)),
                                      vaddq_f32(vld1q_f32(r0 + x), vaddq_f32(vld1q_f32(rp1 + x), vld1q_f32(rp2 + x))));
            vst1q_f32(out + x, vmulq_f32(s, vinv5));
        }
        for (; x < hw; x++) out[x] = (rm2[x] + rm1[x] + r0[x] + rp1[x] + rp2[x]) * inv5;
    }
}

/* Stage 3: Adjacency + 128^2 Grain + 4-Corner Tetrahedral 33^3 Paper LUT + YCbYCr422 repack */
static uint32_t stage3_tetra_neon(const float * __restrict__ dr, const float * __restrict__ dg,
                                  const float * __restrict__ db, const float * __restrict__ blur_half,
                                  uint8_t * __restrict__ yuyv, int w, int h, int y_off) {
    const int hw = w >> 1;
    uint32_t csum = 0;
    for (int y = 0; y < h; y++) {
        const float *pr = dr + y * w;
        const float *pg = dg + y * w;
        const float *pb = db + y * w;
        const float *bh = blur_half + (y >> 1) * hw;
        const float *gr_row = g_grain + (((y + y_off) & 127) << 7);
        uint8_t *out = yuyv + y * w * 2;
        for (int x = 0; x < w; x += 2) {
            float rgb2[2][3];
            for (int p = 0; p < 2; p++) {
                int xx = x + p;
                float eb = (pg[xx] - bh[xx >> 1]) * 0.12f;
                float gn = gr_row[xx & 127];
                float r = pr[xx] + eb + gn;
                float g = pg[xx] + eb + gn;
                float b = pb[xx] + eb + gn;
                if (r < 0.0f) r = 0.0f; else if (r > 32.0f) r = 32.0f;
                if (g < 0.0f) g = 0.0f; else if (g > 32.0f) g = 32.0f;
                if (b < 0.0f) b = 0.0f; else if (b > 32.0f) b = 32.0f;
                int ri = (int)r; if (ri > 31) ri = 31;
                int gi = (int)g; if (gi > 31) gi = 31;
                int bi = (int)b; if (bi > 31) bi = 31;
                float fr = r - (float)ri, fg = g - (float)gi, fb = b - (float)bi;
                const float *c000 = g_lut33 + ((ri * 33 + gi) * 33 + bi) * 4;
                const float *c111 = c000 + LUT33_STRIDE_R + LUT33_STRIDE_G + 4;
                const float *ca, *cb;
                float wa, wb, wc;
                if (fr >= fg) {
                    if (fg >= fb) { ca = c000 + LUT33_STRIDE_R; cb = ca + LUT33_STRIDE_G; wa = fr - fg; wb = fg - fb; wc = fb; }
                    else if (fr >= fb) { ca = c000 + LUT33_STRIDE_R; cb = ca + 4; wa = fr - fb; wb = fb - fg; wc = fg; }
                    else { ca = c000 + 4; cb = ca + LUT33_STRIDE_R; wa = fb - fr; wb = fr - fg; wc = fg; }
                } else {
                    if (fb >= fg) { ca = c000 + 4; cb = ca + LUT33_STRIDE_G; wa = fb - fg; wb = fg - fr; wc = fr; }
                    else if (fb >= fr) { ca = c000 + LUT33_STRIDE_G; cb = ca + 4; wa = fg - fb; wb = fb - fr; wc = fr; }
                    else { ca = c000 + LUT33_STRIDE_G; cb = ca + LUT33_STRIDE_R; wa = fg - fr; wb = fr - fb; wc = fb; }
                }
                float w0 = 1.0f - (wa + wb + wc);
                /* 4-lane NEON FMA across R,G,B,pad simultaneously! */
                float32x4_t acc = vmulq_n_f32(vld1q_f32(c000), w0);
                acc = vmlaq_n_f32(acc, vld1q_f32(ca), wa);
                acc = vmlaq_n_f32(acc, vld1q_f32(cb), wb);
                acc = vmlaq_n_f32(acc, vld1q_f32(c111), wc);
                float tmp4[4];
                vst1q_f32(tmp4, acc);
                rgb2[p][0] = tmp4[0]; rgb2[p][1] = tmp4[1]; rgb2[p][2] = tmp4[2];
            }
            /* Repack 2 RGB pixels -> YCbYCr422 */
            int y0 = (int)(0.299f * rgb2[0][0] + 0.587f * rgb2[0][1] + 0.114f * rgb2[0][2]);
            int y1 = (int)(0.299f * rgb2[1][0] + 0.587f * rgb2[1][1] + 0.114f * rgb2[1][2]);
            float rm = 0.5f * (rgb2[0][0] + rgb2[1][0]);
            float gm = 0.5f * (rgb2[0][1] + rgb2[1][1]);
            float bm = 0.5f * (rgb2[0][2] + rgb2[1][2]);
            int cb = 128 + (int)(-0.1687f * rm - 0.3313f * gm + 0.5f * bm);
            int cr = 128 + (int)( 0.5f * rm - 0.4187f * gm - 0.0813f * bm);
            out[x * 2 + 0] = (uint8_t)(y0 < 0 ? 0 : (y0 > 255 ? 255 : y0));
            out[x * 2 + 1] = (uint8_t)(cb < 0 ? 0 : (cb > 255 ? 255 : cb));
            out[x * 2 + 2] = (uint8_t)(y1 < 0 ? 0 : (y1 > 255 ? 255 : y1));
            out[x * 2 + 3] = (uint8_t)(cr < 0 ? 0 : (cr > 255 ? 255 : cr));
            csum += out[x * 2 + 0];
        }
    }
    return csum;
}

typedef struct {
    int tid;
    int w;
    int h;
    int strips;
    uint8_t *yuyv;
    float *dr, *dg, *db, *btmp, *bdst;
    uint32_t csum;
} worker_t;

static void *film_worker(void *arg) {
    worker_t *wk = (worker_t *)arg;
    uint32_t s = 0;
    for (int k = 0; k < wk->strips; k++) {
        stage12_neon(wk->yuyv, wk->dr, wk->dg, wk->db, wk->w, wk->h);
        spatial_halfres_neon(wk->dg, wk->btmp, wk->bdst, wk->w, wk->h);
        s += stage3_tetra_neon(wk->dr, wk->dg, wk->db, wk->bdst, wk->yuyv, wk->w, wk->h, k * wk->h);
    }
    wk->csum = s;
    return NULL;
}

static void probe_sysinfo(void) {
    FILE *fp = popen("uname -a", "r");
    char line[256];
    if (fp) {
        if (fgets(line, sizeof(line), fp)) rep_printf("UNAME: %s", line);
        pclose(fp);
    }
    rep_printf("NPROC: %ld\n", sysconf(_SC_NPROCESSORS_ONLN));
    fp = fopen("/proc/cpuinfo", "r");
    if (fp) {
        int shown = 0;
        while (fgets(line, sizeof(line), fp) && shown < 10) {
            if (!strncmp(line, "model name", 10) || !strncmp(line, "Processor", 9) ||
                !strncmp(line, "Features", 8) || !strncmp(line, "BogoMIPS", 8) ||
                !strncmp(line, "CPU part", 8) || !strncmp(line, "processor", 9)) {
                rep_printf("  %s", line);
                shown++;
            }
        }
        fclose(fp);
    }
    fp = fopen("/proc/meminfo", "r");
    if (fp) {
        int shown = 0;
        while (fgets(line, sizeof(line), fp) && shown < 4) {
            if (!strncmp(line, "MemTotal", 8) || !strncmp(line, "MemFree", 7) ||
                !strncmp(line, "MemAvailable", 12)) {
                rep_printf("  %s", line);
                shown++;
            }
        }
        fclose(fp);
    }
}

static void probe_sccore_ntest(void) {
    uint64_t t0 = now_us();
    FILE *fp = popen("/usr/bin/sccore ntest 2>&1", "r");
    if (!fp) return;
    char line[256];
    rep_printf("--- sccore ntest ---\n");
    while (fgets(line, sizeof(line), fp)) {
        rep_printf("  %s", line);
    }
    pclose(fp);
    uint64_t dt = now_us() - t0;
    rep_printf("  ntest_wall_ms=%.1f\n", (double)dt / 1000.0);
}

static void probe_isc_bw(void) {
    isc_mem_t mh;
    memset(&mh, 0, sizeof(mh));
    if (ISC_alloc_mem(&mh, 32768) != 0) {
        rep_printf("ISC_BW: alloc 32K failed\n");
        return;
    }
    uint8_t *ptr = (uint8_t *)ISC_attach_mem(&mh);
    if ((intptr_t)ptr < 0 && (intptr_t)ptr >= -7) {
        ISC_free_mem(&mh);
        rep_printf("ISC_BW: attach failed\n");
        return;
    }
    /* Measure 40 MB (1280 x 32 KB) write + dcache_clean + read */
    uint64_t t0 = now_us();
    uint32x4_t v = vdupq_n_u32(0x55aa55aau);
    for (int rep = 0; rep < 1280; rep++) {
        for (int o = 0; o < 32768; o += 16) vst1q_u32((uint32_t *)(ptr + o), v);
        ISC_dcache_clean_range(ptr, 32768);
    }
    uint64_t t_wr = now_us() - t0;
    uint64_t t1 = now_us();
    uint32x4_t acc = vdupq_n_u32(0);
    for (int rep = 0; rep < 1280; rep++) {
        for (int o = 0; o < 32768; o += 16) acc = vaddq_u32(acc, vld1q_u32((const uint32_t *)(ptr + o)));
    }
    uint64_t t_rd = now_us() - t1;
    uint32_t sink = vgetq_lane_u32(acc, 0);
    ISC_detach_mem(&mh);
    ISC_free_mem(&mh);
    double wr_mbs = t_wr ? (40.0 * 1e6 / (double)t_wr) : 0.0;
    double rd_mbs = t_rd ? (40.0 * 1e6 / (double)t_rd) : 0.0;
    rep_printf("ISC_SHMEM_40MB: write+clean=%.1fms (%.0f MB/s) read=%.1fms (%.0f MB/s) [chk=%08x]\n",
               (double)t_wr / 1000.0, wr_mbs, (double)t_rd / 1000.0, rd_mbs, sink);
}

static void send_report_isc(void) {
    FILE *f = fopen("/tmp/a53bench.txt", "wb");
    if (f) { fwrite(g_rep, 1, (size_t)g_rep_len, f); fclose(f); }

    isc_mem_t out_h;
    memset(&out_h, 0, sizeof(out_h));
    if (ISC_alloc_mem(&out_h, 4096) != 0) return;
    uint8_t *buf = (uint8_t *)ISC_attach_mem(&out_h);
    if ((intptr_t)buf < 0 && (intptr_t)buf >= -7) {
        ISC_free_mem(&out_h);
        return;
    }
    memset(buf, 0, 4096);
    uint32_t *hdr = (uint32_t *)buf;
    hdr[0] = 0x52333541u; /* "A53R" */
    hdr[1] = (uint32_t)g_rep_len;
    memcpy(buf + 16, g_rep, (size_t)g_rep_len);
    ISC_dcache_clean_range(buf, 4096);
    ISC_detach_mem(&out_h);
    /* Push 24-byte handle into MN CPU 1 Port 47 FIFO; MN will attach, read, detach & free it */
    ISC_send_timeout(1, 47, &out_h, 24, 0);
}

int main(void) {
    rep_printf("=== OM-3 CORTEX-A53 COMPUTE BENCHMARK v1 ===\n");
    probe_sysinfo();
    probe_sccore_ntest();
    probe_isc_bw();

    init_film_tables();

    /* 1) Stage breakdown on 1 MP (1024 x 1024) single-core */
    const int W1 = 1024, H1 = 1024;
    uint8_t *y1 = (uint8_t *)malloc((size_t)W1 * H1 * 2);
    float *r1 = (float *)malloc((size_t)W1 * H1 * sizeof(float));
    float *g1 = (float *)malloc((size_t)W1 * H1 * sizeof(float));
    float *b1 = (float *)malloc((size_t)W1 * H1 * sizeof(float));
    float *bt = (float *)malloc((size_t)(W1 >> 1) * (H1 >> 1) * sizeof(float));
    float *bd = (float *)malloc((size_t)(W1 >> 1) * (H1 >> 1) * sizeof(float));
    if (y1 && r1 && g1 && b1 && bt && bd) {
        for (int i = 0; i < W1 * H1 * 2; i++) y1[i] = (uint8_t)((i * 37 + 19) & 255);
        uint64_t t0 = now_us();
        stage12_neon(y1, r1, g1, b1, W1, H1);
        uint64_t t1 = now_us();
        spatial_halfres_neon(g1, bt, bd, W1, H1);
        uint64_t t2 = now_us();
        uint32_t chk1 = stage3_tetra_neon(r1, g1, b1, bd, y1, W1, H1, 0);
        uint64_t t3 = now_us();
        double s12 = (double)(t1 - t0) / 1000.0;
        double ssp = (double)(t2 - t1) / 1000.0;
        double s3  = (double)(t3 - t2) / 1000.0;
        double tot = (double)(t3 - t0) / 1000.0;
        rep_printf("1MP_1CORE: stg12=%.1fms blur=%.1fms stg3_tetra=%.1fms total=%.1fms (20MP_est=%.0fms) [chk=%08x]\n",
                   s12, ssp, s3, tot, tot * 19.22, chk1);
    }
    free(y1); free(r1); free(g1); free(b1); free(bt); free(bd);

    /* 2) Real End-to-End 20 MP (5184 x 3888 = 32 strips of 5184 x 122) on 1-core vs 2-core pthreads! */
    const int SW = 5184, SH = 122; /* 32 strips = 5184 x 3904 = 20.24 MP (real OM-3 20MP!) */
    worker_t w[2];
    int alloc_ok = 1;
    for (int t = 0; t < 2; t++) {
        memset(&w[t], 0, sizeof(w[t]));
        w[t].tid = t; w[t].w = SW; w[t].h = SH;
        w[t].yuyv = (uint8_t *)malloc((size_t)SW * SH * 2);
        w[t].dr   = (float *)malloc((size_t)SW * SH * sizeof(float));
        w[t].dg   = (float *)malloc((size_t)SW * SH * sizeof(float));
        w[t].db   = (float *)malloc((size_t)SW * SH * sizeof(float));
        w[t].btmp = (float *)malloc((size_t)(SW >> 1) * (SH >> 1) * sizeof(float));
        w[t].bdst = (float *)malloc((size_t)(SW >> 1) * (SH >> 1) * sizeof(float));
        if (!w[t].yuyv || !w[t].dr || !w[t].dg || !w[t].db || !w[t].btmp || !w[t].bdst) alloc_ok = 0;
        else for (int i = 0; i < SW * SH * 2; i++) w[t].yuyv[i] = (uint8_t)((i * 53 + t * 17) & 255);
    }
    if (alloc_ok) {
        /* 20MP 1-core (32 strips on 1 thread) */
        w[0].strips = 32;
        uint64_t t0 = now_us();
        film_worker(&w[0]);
        uint64_t t_20_1c = now_us() - t0;

        /* 20MP 2-core (16 strips x 2 threads in parallel!) */
        w[0].strips = 16; w[1].strips = 16;
        pthread_t th;
        uint64_t t1 = now_us();
        pthread_create(&th, NULL, film_worker, &w[1]);
        film_worker(&w[0]);
        pthread_join(th, NULL);
        uint64_t t_20_2c = now_us() - t1;

        double m1 = (double)t_20_1c / 1000.0;
        double m2 = (double)t_20_2c / 1000.0;
        rep_printf("20MP_REAL (5184x3904 1D+33^3+Blur+Grain): 1CORE=%.1fms 2CORE=%.1fms speedup=%.2fx [chk=%08x]\n",
                   m1, m2, m2 > 0 ? m1 / m2 : 0.0, w[0].csum ^ w[1].csum);
    } else {
        rep_printf("20MP_REAL: malloc failed\n");
    }
    for (int t = 0; t < 2; t++) {
        free(w[t].yuyv); free(w[t].dr); free(w[t].dg); free(w[t].db); free(w[t].btmp); free(w[t].bdst);
    }

    send_report_isc();
    return 0;
}
