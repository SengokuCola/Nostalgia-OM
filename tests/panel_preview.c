/* Host regression test: cc -std=c11 -O2 tests/panel_preview.c -o /tmp/panel && /tmp/panel */
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define ddr_write_aligned memcpy
#define HOT_O3
#define OUT_W 5184
#define OUT_H 3888
#define HALF_W (OUT_W / 2)
#define STRIP_H 16
#define MCU_SPLIT 122
#define RAW_FRAME_B (3912 * 8576)
#include "../modules/film-engine/panel_preview.h"

static uint8_t Y[OUT_W * OUT_H], U[HALF_W * (OUT_H / 2)], V[sizeof U];

/* Reference averages are computed on full planes, independent of strip
 * boundaries, worker order, and the split row shared by both workers. */
static int avg(const uint8_t *p, int stride, int x0, int x1, int y0, int y1) {
    int n = (x1 - x0) * (y1 - y0), sum = 0;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) sum += p[y * stride + x];
    return (sum + n / 2) / n;
}

static void check(struct panel_sums *acc, uint8_t *dst, int w, int h, int pitch) {
    for (int worker = 1; worker >= 0; --worker) {
        int end = worker ? OUT_H : PANEL_SPLIT;
        for (int y = worker ? PANEL_SPLIT : 0; y < end; y += STRIP_H)
            panel_strip(acc, dst, w, h, pitch, y, Y + OUT_W * y,
                        U + HALF_W * (y / 2), V + HALF_W * (y / 2));
    }
    panel_join(acc, dst, w, h, pitch);
    for (int y = 0; y < h; ++y) {
        int top = (int)(y * (double)OUT_H / h + 0.5);
        int bottom = (int)((y + 1) * (double)OUT_H / h + 0.5);
        for (int x = 0; x < w; ++x) {
            int l = (int)(x * (double)OUT_W / w + 0.5);
            int r = (int)((x + 1) * (double)OUT_W / w + 0.5);
            const uint8_t *p = dst + pitch * y + 2 * x;
            assert(p[0] == avg(Y, OUT_W, l, r, top, bottom));
            if (x & 1) continue;
            int end = (int)((x + 2) * (double)OUT_W / w + 0.5);
            for (int c = 0; c < 2; ++c)
                assert(p[1 + 2*c] == avg(c ? V : U, HALF_W, (l+1)/2, (end+1)/2,
                                         (top+1)/2, (bottom+1)/2));
        }
    }
}

static uint8_t pool[(1+SWEEP_STEPS)*PANEL_PAIR];

static void reveal(unsigned off, uint8_t *src, int w, int h, int pitch) {
    panel_reveal(pool + off, src, w, h, pitch);
    for (int k = 0; k < SWEEP_STEPS; ++k) {
        const uint8_t *frame = pool + off + (k+1)*PANEL_PAIR;
        int printed = k ? ((k*32-26)*w/320 & ~1) : 0;
        for (int y = 0; y < h; ++y) {
            assert(!memcmp(frame + y*pitch, src + y*pitch, printed*2));
            if (k == 0) assert(frame[y*pitch+2*w-2] == 166-50);
        }
        assert(memcmp(frame, src, pitch*h));
    }
}

/* Evaluate the original bilinear interpolation directly, with no reuse
 * across lines or steps. Compare every component including row padding. */
static void check_sweep(unsigned off, uint8_t *src, int w, int h, int pitch) {
    panel_reveal(pool + off, src, w, h, pitch);
    for (int y = 0; y < h; ++y) {
        int fy = y * 239 * 256 / (h - 1), v = fy % 256, py = fy / 256 - 120;
        const uint8_t *a = latent[fy / 256], *b = latent[fy / 256 + (fy / 256 < 239)];
        const uint8_t *still = src + y * pitch;
        uint8_t mask[2048];
        for (int x = 0; x < 2*w; ++x) {
            int step = (x & 1) ? 4 : 2;
            int fx = (x / step) * (640 / step - 1) * 256 / (2*w / step - 1);
            int u = fx % 256, i = fx / 256 * step + x % step, j = i + step < 640 ? i + step : i;
            int top = a[i]*(256-u) + a[j]*u, bottom = b[i]*(256-u) + b[j]*u;
            mask[x] = (top*(256-v) + bottom*v + 32768) >> 16;
        }
        for (int k = 0; k < SWEEP_STEPS; ++k) {
            const uint8_t *row = pool + off + (k+1)*PANEL_PAIR + y*pitch;
            for (int x = 0; x < w; x += 2) {
                int slit = 32*k + 12 - (py*py >> 10);
                int d = film_clamp(slit*256 - x*(320*256)/w, -6144, 6144);
                int alpha = (d + 6144 + 24) / 48, glow = (6144 - (d < 0 ? -d : d)) >> 6;
                for (int c = 0; c < 4; ++c) {
                    int i = 2*x + c;
                    int add = !(c & 1) ? glow : c == 1 ? -(glow >> 3) : glow >> 3;
                    int mix = (still[i]*alpha + mask[i]*(256-alpha) + 128) >> 8;
                    assert(row[i] == film_clamp(mix + add, 0, 255));
                }
            }
            assert(!memcmp(row + 2*w, still + 2*w, pitch - 2*w));
        }
    }
}

int main(void) {
    /* The NEON packer replaces each integer division with multiplication
     * and a shift. Check every possible sum for both native panel grids. */
    for (unsigned w = 5; w <= 7; ++w) {
        for (unsigned h = 2; h <= 7; ++h) {
            unsigned n = w * h;
            for (unsigned v = 0; v <= 255 * n; ++v)
                assert(((v + n / 2) * panel_reciprocal(n) >> 19) == mean8(v, n));
        }
    }
    panel_requested = 1;
    for (size_t i = 0; i < sizeof Y; ++i) Y[i] = i * 13 + i / OUT_W;
    for (size_t i = 0; i < sizeof U; ++i) {
        U[i] = i * 29 + i / HALF_W;
        V[i] = 255 - U[i];
    }
    check(&rear_sums, (uint8_t *)rear_still, 800, 600, sizeof rear_still[0]);
    check(&evf_sums, (uint8_t *)evf_still, 1024, 768, sizeof evf_still[0]);
    sweep_requested = 1;
    memset(latent, 100, sizeof latent);
    negative_mask();
    reveal(0, (uint8_t *)rear_still, 800, 600, sizeof rear_still[0]);
    reveal(PANEL_EVF_OFF, (uint8_t *)evf_still, 1024, 768, sizeof evf_still[0]);
    for (int y = 0; y < 240; ++y)
        for (int x = 0; x < 640; ++x) latent[y][x] = x*37 + y*131 + (x*y >> 3);
    check_sweep(0, (uint8_t *)rear_still, 800, 600, sizeof rear_still[0]);
    check_sweep(PANEL_EVF_OFF, (uint8_t *)evf_still, 1024, 768, sizeof evf_still[0]);
    puts("PASS native rear and EVF YCbCr, worker seam and print reveal");
}
