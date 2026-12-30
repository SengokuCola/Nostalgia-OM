/* Native-size Y0 Cb Y1 Cr stills for the rear panel and EVF. Only the
 * camera's temporary RAW copy can be reused, and only after both workers
 * finish. The animation and stock thumbnail have their own buffers. */
#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#define PANEL_NEON 1
#endif
#define PANEL_REQUEST 0x48445251u
#define PANEL_READY   0x48444f4bu
#define PANEL_EVF_OFF 0x100000u
#define PANEL_SPLIT   (MCU_SPLIT * STRIP_H)
#define SWEEP_REQUEST 0x53575251u
#define SWEEP_READY   0x53574f4bu
#define SWEEP_STEPS   11
#define PANEL_PAIR    0x280000u
#define LATENT_OFF    0x02ba8000u
static int panel_requested, sweep_requested;
static uint8_t rear_still[600][1664] __attribute__((aligned(128)));
static uint8_t evf_still[768][2048] __attribute__((aligned(128)));
_Static_assert(sizeof(rear_still) <= PANEL_EVF_OFF, "rear/EVF overlap");
_Static_assert(PANEL_EVF_OFF + sizeof(evf_still) <= PANEL_PAIR, "pair overlap");
_Static_assert((1 + SWEEP_STEPS) * PANEL_PAIR <= RAW_FRAME_B, "outside consumed RAW");

/* Each MCU strip is only 16 rows high. Preserve partial box sums across
 * strips, keeping the one row straddling the worker split private until
 * join. At most 7 x 7 samples of 8 bits fit comfortably in each sum. */
#ifdef PANEL_NEON
struct panel_span {
    uint16_t left, middle, chroma, width0, width1, width_c, index;
};
struct panel_div { uint16x4_t bias, scale; };
struct panel_grid {
    struct panel_span pair[512];
    struct panel_div div[5][27];
};
#endif

struct panel_sums {
#ifdef PANEL_NEON
    struct panel_grid grid[2];
#endif
    uint16_t row[2][2048], seam[2][2048];
};
static struct panel_sums rear_sums, evf_sums;

static inline int edge(int p, int src, int dst) {
    return (p * src + dst / 2) / dst;
}

static inline uint16_t panel_reciprocal(unsigned n) {
    return ((1u << 19) - 1) / n + 1;
}

static inline uint8_t mean8(unsigned sum, unsigned n) {
    return (sum + n / 2) / n;
}

/* Sum successive input rows before reducing horizontally. A partial
 * panel row can have no chroma rows when it straddles a strip edge. */
static inline void panel_columns(uint16_t *restrict out, const uint8_t *restrict src,
                                 int stride, int first, int last) {
    if (first == last) {
        memset(out, 0, stride * sizeof(*out));
        return;
    }
#ifdef PANEL_NEON
    _Static_assert(OUT_W % 16 == 0 && HALF_W % 16 == 0, "panel input stride");
    for (int x = 0; x < stride; x += 16) {
        uint8x16_t v = vld1q_u8(src + first * stride + x);
        uint16x8_t lo = vmovl_u8(vget_low_u8(v)), hi = vmovl_high_u8(v);
        for (int i = first + 1; i < last; ++i) {
            v = vld1q_u8(src + i * stride + x);
            lo = vaddw_u8(lo, vget_low_u8(v));
            hi = vaddw_high_u8(hi, v);
        }
        vst1q_u16(out + x, lo);
        vst1q_u16(out + x + 8, hi);
    }
#else
    for (int x = 0; x < stride; ++x) {
        unsigned sum = 0;
        for (int i = first; i < last; ++i) sum += src[i*stride + x];
        out[x] = sum;
    }
#endif
}

static inline unsigned panel_sum(const uint16_t *v, int first, int last) {
    unsigned sum = 0;
    for (int x = first; x < last; ++x) sum += v[x];
    return sum;
}

static inline void panel_pack(uint8_t *dst, const uint16_t *s, const uint16_t *t,
                              int w, int y0, int y1) {
    int dy = y1 - y0, dc = (y1 + 1) / 2 - (y0 + 1) / 2;
    for (int x = 0; x < w; x += 2, dst += 4, s += 4) {
        int l = edge(x, OUT_W, w), m = edge(x + 1, OUT_W, w), r = edge(x + 2, OUT_W, w);
        int nc = ((r + 1) / 2 - (l + 1) / 2) * dc;
        dst[0] = mean8(s[0] + (t ? t[0] : 0), (m - l) * dy);
        dst[1] = mean8(s[1] + (t ? t[1] : 0), nc);
        dst[2] = mean8(s[2] + (t ? t[2] : 0), (r - m) * dy);
        dst[3] = mean8(s[3] + (t ? t[3] : 0), nc);
        if (t) t += 4;
    }
}

#ifdef PANEL_NEON
/* For 800x600 and 1024x768 the horizontal boxes are 5..7 columns.
 * The possible (Y rows, chroma rows) are (5,2), (5,3), (6,3), (7,3)
 * and (7,4). Their row index is dy + dc - 7. */
static void panel_grid_init(struct panel_grid *grid, int w) {
    for (int x = 0; x < w; x += 2) {
        int l = edge(x, OUT_W, w), m = edge(x + 1, OUT_W, w), r = edge(x + 2, OUT_W, w);
        int a = m - l, b = r - m, c = (r + 1) / 2 - (l + 1) / 2;
        grid->pair[x / 2] = (struct panel_span){
            l, m, (l + 1) / 2, a, b, c, (a - 5) + 3*(b - 5) + 9*(c - 5)
        };
    }
    for (int i = 0; i < 5; ++i) {
        const int height[] = { 5, 5, 6, 7, 7 };
        int dy = height[i], dc = i + 7 - dy;
        for (int j = 0; j < 27; ++j) {
            int a = (5 + j % 3) * dy, b = (5 + (j / 3) % 3) * dy, c = (5 + j / 9) * dc;
            struct panel_div *p = &grid->div[i][j];
            p->bias = (uint16x4_t){ a/2, c/2, b/2, c/2 };
            /* ceil(2^19/n) gives exact integer quotients over 0..255*n+n/2
             * for every box size used here. Exhaustively checked in the host test. */
            p->scale = (uint16x4_t){ panel_reciprocal(a), panel_reciprocal(c),
                                     panel_reciprocal(b), panel_reciprocal(c) };
        }
    }
}

static inline uint16x8_t panel_box(const uint16_t *row, int i, int n) {
    static const uint16_t mask[16] = {65535,65535,65535,65535,65535,65535,65535,65535};
    return vandq_u16(vld1q_u16(row + i), vld1q_u16(mask + 8 - n));
}
#endif

static HOT_O3 void panel_strip(struct panel_sums *acc, uint8_t *dst, int w, int h,
                               int pitch, int y, const uint8_t *Y,
                               const uint8_t *Cb, const uint8_t *Cr) {
    int worker = y >= PANEL_SPLIT;
    /* Vector reductions read up to three masked columns past the last box. */
    uint16_t luma[OUT_W + 8], blue[HALF_W + 8], red[HALF_W + 8];
#ifdef PANEL_NEON
    struct panel_grid *grid = &acc->grid[worker];
    if (y == worker * PANEL_SPLIT) panel_grid_init(grid, w);
    vst1q_u16(luma + OUT_W, vdupq_n_u16(0));
    vst1q_u16(blue + HALF_W, vdupq_n_u16(0));
    vst1q_u16(red + HALF_W, vdupq_n_u16(0));
#endif
    for (int p = y * h / OUT_H; p < h; ++p) {
        int top = edge(p, OUT_H, h), bottom = edge(p + 1, OUT_H, h);
        if (top >= y + STRIP_H) break;
        if (bottom <= y) continue;
        int first = top > y ? top - y : 0;
        int last = bottom < y + STRIP_H ? bottom - y : STRIP_H;
        int seam = top < PANEL_SPLIT && bottom > PANEL_SPLIT;
        uint16_t *s = seam ? acc->seam[worker] : acc->row[worker];
        panel_columns(luma, Y, OUT_W, first, last);
        panel_columns(blue, Cb, HALF_W, (first + 1) / 2, (last + 1) / 2);
        panel_columns(red, Cr, HALF_W, (first + 1) / 2, (last + 1) / 2);
#ifdef PANEL_NEON
        int dy = bottom - top, dc = (bottom + 1) / 2 - (top + 1) / 2;
        const struct panel_div *div = grid->div[dy + dc - 7];
        uint8_t *out = dst + p * pitch;
        for (int x = 0; x < w; x += 2) {
            const struct panel_span *f = grid->pair + x / 2;
            uint16x8_t a = panel_box(luma, f->left, f->width0);
            uint16x8_t b = panel_box(luma, f->middle, f->width1);
            uint16x8_t u = panel_box(blue, f->chroma, f->width_c);
            uint16x8_t v = panel_box(red, f->chroma, f->width_c);
            uint16x8_t h2 = vpaddq_u16(vpaddq_u16(a, u), vpaddq_u16(b, v));
            uint16x4_t sum = vpadd_u16(vget_low_u16(h2), vget_high_u16(h2));
            uint16_t *q = s + 2 * x;
            if (top < y && !seam) sum = vadd_u16(sum, vld1_u16(q));
            if (seam || bottom > y + STRIP_H) {
                vst1_u16(q, sum);
            } else {
                const struct panel_div *d = div + f->index;
                uint32x4_t prod = vmull_u16(vadd_u16(sum, d->bias), d->scale);
                uint16x4_t hi = vshrn_n_u32(prod, 16);
                uint8x8_t packed = vshrn_n_u16(vcombine_u16(hi, hi), 3);
                uint32_t pair = vget_lane_u32(vreinterpret_u32_u8(packed), 0);
                __builtin_memcpy(out + 2*x, &pair, sizeof pair);
            }
        }
#else
        for (int x = 0; x < w; x += 2) {
            int l = edge(x, OUT_W, w), m = edge(x + 1, OUT_W, w), r = edge(x + 2, OUT_W, w);
            unsigned a = panel_sum(luma, l, m), b = panel_sum(luma, m, r);
            unsigned u = panel_sum(blue, (l + 1) / 2, (r + 1) / 2);
            unsigned v = panel_sum(red, (l + 1) / 2, (r + 1) / 2);
            uint16_t *q = s + 2 * x;
            if (top < y && !seam) {
                a += q[0]; u += q[1]; b += q[2]; v += q[3];
            }
            q[0] = a; q[1] = u; q[2] = b; q[3] = v;
        }
        if (!seam && bottom <= y + STRIP_H)
            panel_pack(dst + p * pitch, s, NULL, w, top, bottom);
#endif
    }
}

static void panel_join(struct panel_sums *acc, uint8_t *dst, int w, int h, int pitch) {
    int p = PANEL_SPLIT * h / OUT_H;
    int top = edge(p, OUT_H, h), bottom = edge(p + 1, OUT_H, h);
    if (top < PANEL_SPLIT && bottom > PANEL_SPLIT)
        panel_pack(dst + p * pitch, acc->seam[0], acc->seam[1], w, top, bottom);
}

/* Pair 0 is always the untouched print. Pairs 1..11 form the moving
 * reveal. Both panels use the same normalized slit position. The film
 * side comes from the very same latent image as the developer bath. */
static uint8_t latent[240][640] __attribute__((aligned(128)));

static inline int film_clamp(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static void negative_mask(void) {
    for (int y = 0; y < 240; ++y) {
        for (int x = 0; x < 640; x += 4) {
            uint8_t *p = latent[y] + x;
            int dy = 255 - ((p[0] + p[2]) >> 1);
            p[0] = 166 - (p[0] >> 1);
            p[2] = 166 - (p[2] >> 1);
            p[1] = film_clamp(136 - ((p[1]-128)*3 >> 2) - (dy*54 >> 8), 16, 240);
            p[3] = film_clamp(120 - ((p[3]-128)*3 >> 2) + (dy*52 >> 8), 16, 240);
        }
    }
}

/* The slit moves horizontally only when the integer arc changes.
 * At 1024 pixels the active strip is at most ceil(48*1024/320) plus
 * rounding to 16-byte DDR boundaries. Each pixel holds two YCbCr bytes. */
#define SWEEP_WIDTH 168
struct sweep_span {
    int left, right;
    uint16_t alpha[2*SWEEP_WIDTH];
    int16_t add[2*SWEEP_WIDTH];
};

static void sweep_spans(struct sweep_span *spans, int w, int arc) {
    for (int k = 0; k < SWEEP_STEPS; ++k) {
        struct sweep_span *s = spans + k;
        int slit = 32*k + arc;
        int l = film_clamp((slit - 24)*w / 320, 0, w) & ~1;
        int r = film_clamp(((slit + 24)*w + 319) / 320 + 1, 0, w) & ~1;
        s->left = l & ~7;
        s->right = (r + 7) & ~7;
        for (int x = s->left; x < s->right; x += 2) {
            int d = film_clamp(slit*256 - x*(320*256)/w, -6144, 6144);
            if (x < l) d = 6144;   /* still */
            if (x >= r) d = -6144; /* mask */
            int glow = (6144 - (d < 0 ? -d : d)) >> 6;
            int i = 2 * (x - s->left);
            for (int c = 0; c < 4; ++c) s->alpha[i+c] = (d + 6144 + 24) / 48;
            s->add[i] = s->add[i+2] = glow;
            s->add[i+1] = -(glow >> 3);
            s->add[i+3] = glow >> 3;
        }
    }
}

/* A source line contributes to several destination lines. Keep two
 * horizontal sums at full Q8 precision and round only after the Y blend. */
static HOT_O3 void panel_reveal(uint8_t *pool, const uint8_t *still, int w, int h, int pitch) {
    uint8_t mask[2048], band[2*SWEEP_WIDTH] __attribute__((aligned(128)));
    uint16_t sums[2][2048];
    struct sweep_span spans[SWEEP_STEPS];
    struct mask_tap { uint16_t i, j, u; } taps[2048];
    for (int x = 0; x < w * 2; ++x) {
        int step = (x & 1) ? 4 : 2;
        int fx = (x/step) * ((640/step-1) * 256) / (2*w/step-1);
        int i = (fx >> 8) * step + x % step;
        taps[x] = (struct mask_tap){ i, i + step < 640 ? i + step : i, fx & 255 };
    }
    int loaded = -1, last_arc = -100;
    for (int y = 0; y < h; ++y, still += pitch) {
        int fy = y * (239 * 256) / (h - 1);
        int iy = fy >> 8, v = fy & 255;
        int next = iy + (iy < 239);
        while (loaded < next) {
            const uint8_t *src = latent[++loaded];
            uint16_t *dst = sums[loaded & 1];
            for (int x = 0; x < w * 2; ++x) {
                int i = taps[x].i, j = taps[x].j, u = taps[x].u;
                dst[x] = src[i]*(256-u) + src[j]*u;
            }
        }
        const uint16_t *a = sums[iy & 1], *b = sums[next & 1];
        for (int x = 0; x < w * 2; ++x)
            mask[x] = (a[x]*(256-v) + b[x]*v + 32768) >> 16;
        if (pitch > w*2) memcpy(mask + w*2, still + w*2, pitch - w*2);
        int py = (fy >> 8) - 120;
        int arc = 12 - (py * py >> 10);
        if (arc != last_arc) {
            sweep_spans(spans, w, arc);
            last_arc = arc;
        }
        for (int k = 0; k < SWEEP_STEPS; ++k) {
            const struct sweep_span *s = spans + k;
            int start = s->left * 2, end = s->right * 2;
            uint8_t *out = pool + (k+1)*PANEL_PAIR + y*pitch;
            /* The flat regions are already complete in RAM. Only the
             * moving band needs an intermediate buffer. */
            ddr_write_aligned(out, still, start);
#ifdef PANEL_NEON
            for (int x = start; x < end; x += 8) {
                uint16x8_t a8 = vmovl_u8(vld1_u8(still + x));
                uint16x8_t b8 = vmovl_u8(vld1_u8(mask + x));
                /* alpha in [0,256], so the weighted sum fits in 16 bits. */
                uint16x8_t alpha = vld1q_u16(s->alpha + x - start);
                uint16x8_t mix = vmlaq_u16(vshlq_n_u16(b8, 8), vsubq_u16(a8, b8), alpha);
                int16x8_t val = vreinterpretq_s16_u16(vrshrq_n_u16(mix, 8));
                val = vaddq_s16(val, vld1q_s16(s->add + x - start));
                vst1_u8(band + (x - start), vqmovun_s16(val));
            }
#else
            for (int x = start; x < end; ++x) {
                int alpha = s->alpha[x - start];
                int mix = (still[x]*alpha + mask[x]*(256-alpha) + 128) >> 8;
                band[x - start] = film_clamp(mix + s->add[x - start], 0, 255);
            }
#endif
            ddr_write_aligned(out + start, band, end - start);
            ddr_write_aligned(out + end, mask + end, pitch - end);
        }
    }
}
