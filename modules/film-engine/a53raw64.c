/* ============================================================================
 * OM-3 Cortex-A53 Native 64-bit (aarch64) LookLab Physical Film Engine (v4)
 * Zero Mathematical Compromise — Direct 12-bit BAYER12 RAW -> 20MP Q92 JPEG
 *
 * Full 1:1 parity with LookLab `full` 81-Band Engine (Kodak Gold 200 + Ultra Endura):
 *   1. Exact camera asShot WB (WB_RBLevels from MN EXIF block) & exact BlackLevel2 (255)
 *   2. Exact LookLab `recoverRawHighlights()` (1-ch local ratio integral image + multi-ch
 *      neutral illuminant fade -> ZERO magenta highlight collapse!)
 *   3. Exact LookLab Dual-Gaussian Tri-pack Emulsion MTF (`0.82*core + 0.18*skirt`,
 *      scale = 5184/1400 = 3.703: core [3.15, 2.04, 1.30]px + skirt [8.89, 5.92, 4.07]px)
 *      with 16-row sliding-window reuse (zero redundant demosaic!)
 *   4. Exact post-MTF box-averaged 260x195 Bounce+Fresnel TIR Halation & 1/4+1/8 Eberhard
 *   5. Exact 4x physical-scale 256x256 toroidal Dye-Cloud Grain (exact LookLab PSD & std!)
 *   6. On-chip 2-core 81-band 33^3 Optical Enlarger Print LUT (lossless Q15 tetrahedral)
 *   7. Fast L1-buffered 64-byte NEON `/dev/mem` burst reads & all-cached Pass 1/2 RAM (<28MB)
 * ============================================================================ */
#include <stdint.h>
#include <stddef.h>
#include <arm_neon.h>
#include "looklab_stock.h"

void *memcpy(void *dst, const void *src, size_t n);
void *memset(void *dst, int c, size_t n);

/* ---- Multi-Roll Cortex-A53 Stock Pack ("APHF", v2 = 226,304 B or legacy v1 = 10,240 B at Pool-3 +0x02b40000) ---- */
#define A53_PACK_MAGIC      0x46485041u
#define A53_PACK_VERSION    1u
#define A53_PACK_V2_VERSION 2u
#define A53_PACK_OFF        0x02b40000ULL
#define A53_PACK_LEN        10240u
#define A53_PACK_LUT33_N    33u
#define A53_PACK_LUT33_ELEM (A53_PACK_LUT33_N * A53_PACK_LUT33_N * A53_PACK_LUT33_N)
#define A53_PACK_LUT33_OFF  10240u
#define A53_PACK_LUT33_LEN  (A53_PACK_LUT33_ELEM * 3u * 2u) /* 215,622 B */
#define A53_PACK_V2_LEN     226304u                         /* 0x37400 B (221 KiB, fits in 256 KiB window) */

struct a53_stock_pack {
    uint32_t magic;            /* +0   "APHF" */
    uint32_t version;          /* +4   1 */
    uint32_t crc32;            /* +8   CRC-32 of bytes[12..10239] */
    uint8_t  category;         /* +12  0=color_neg, 1=slide, 2=cinema, 3=instant */
    uint8_t  kind;             /* +13  0=datasheet, 1=instant */
    uint8_t  has_paper;        /* +14  0=slide/instant, 1=negative+paper */
    uint8_t  flags;            /* +15  b0=autoExp, b1=mtf, b2=hal, b3=adj, b4=grain, b5=algC */
    char     stock_name[16];   /* +16  ASCII name */
    float    exposure_gain;    /* +32  2^exposureEv */
    float    dir_scale;        /* +36 */
    float    grain_amt;        /* +40 */
    float    hal_str;          /* +44 */
    float    hal_thev;         /* +48 */
    float    hal_rad;          /* +52 */
    float    hal_tint[3];      /* +56 */
    float    neg_mid_dens[3];  /* +68 */
    float    layer_mat[9];     /* +80 */
    float    stage3_max_d;     /* +116 3.2 (neg/instant) or 4.2 (slide) */
    uint32_t reserved[2];      /* +120 */
    float    neg_lx[129];      /* +128 */
    float    neg_dc[387];      /* +644 */
    float    pap_lx[129];      /* +2192 */
    float    pap_dc[387];      /* +2708 */
    float    neg_bd[81];       /* +4256 */
    float    neg_cd[243];      /* +4580 */
    float    lamp_pap_sens[243]; /* +5552 */
    float    pap_bd[81];       /* +6524 */
    float    pap_cd[243];      /* +6848 */
    float    spec_to_lin[243]; /* +7820 */
    uint8_t  pad[1448];        /* +8792..10239 */
};
_Static_assert(sizeof(struct a53_stock_pack) == A53_PACK_LEN, "a53_stock_pack must be 10240 bytes");

static struct a53_stock_pack g_pack __attribute__((aligned(64)));
static int g_pack_from_card = 0;
static int g_lut33_prebaked = 0;
static uint16_t g_lut33_q15[33 * 33 * 33 * 4] __attribute__((aligned(64)));
static uint16_t g_ori = 1u; /* Live camera EXIF Orientation (1/3/6/8, unified with Shift Mode!) */
static uint32_t g_exp_n = 0, g_exp_d = 0;
static uint32_t g_fn_n  = 0, g_fn_d  = 0;
static uint32_t g_fl_n  = 0, g_fl_d  = 0;
static uint16_t g_iso   = 0;
static int      g_date_back; /* Enabled only for a live, tagged physical capture. */
static char     g_dt[20]   = "2026:11:30 12:00:00";
static char     g_lens[32] = "";

static uint32_t a53_crc32(const uint8_t *buf, size_t len) {
    uint32_t crc = 0xffffffffu;
    for (size_t i = 0; i < len; i++) {
        crc ^= buf[i];
        for (int b = 0; b < 8; b++) {
            uint32_t mask = (uint32_t)-(int32_t)(crc & 1u);
            crc = (crc >> 1) ^ (0xedb88320u & mask);
        }
    }
    return ~crc;
}

static void init_default_stock_pack(void) {
    memset(&g_pack, 0, sizeof(g_pack));
    g_pack.magic = A53_PACK_MAGIC;
    g_pack.version = A53_PACK_VERSION;
    g_pack.category = 0; /* color_neg */
    g_pack.kind = 0;     /* datasheet */
    g_pack.has_paper = 1;
    g_pack.flags = 0x3fu; /* all enabled + Alg C */
    const char *nm = LL_STOCK_NAME;
    for (int i = 0; i < 15 && nm[i]; i++) g_pack.stock_name[i] = nm[i];
    g_pack.exposure_gain = 1.0f;
    g_pack.dir_scale = LL_DIR_SCALE;
    g_pack.grain_amt = LL_GRAIN_AMT;
    g_pack.hal_str = LL_HAL_STR;
    g_pack.hal_thev = LL_HAL_THEV;
    g_pack.hal_rad = LL_HAL_RAD;
    g_pack.hal_tint[0] = LL_HAL_TR; g_pack.hal_tint[1] = LL_HAL_TG; g_pack.hal_tint[2] = LL_HAL_TB;
    for (int i = 0; i < 3; i++) g_pack.neg_mid_dens[i] = LL_NEG_MID_DENS[i];
    for (int i = 0; i < 9; i++) g_pack.layer_mat[i] = LL_LAYER_MAT[i];
    g_pack.stage3_max_d = 3.2f;
    memcpy(g_pack.neg_lx, LL_NEG_LX, sizeof(LL_NEG_LX));
    memcpy(g_pack.neg_dc, LL_NEG_DC, sizeof(LL_NEG_DC));
    memcpy(g_pack.pap_lx, LL_PAP_LX, sizeof(LL_PAP_LX));
    memcpy(g_pack.pap_dc, LL_PAP_DC, sizeof(LL_PAP_DC));
    memcpy(g_pack.neg_bd, LL_NEG_BD, sizeof(LL_NEG_BD));
    memcpy(g_pack.neg_cd, LL_NEG_CD, sizeof(LL_NEG_CD));
    memcpy(g_pack.lamp_pap_sens, LL_LAMP_PAP_SENS, sizeof(LL_LAMP_PAP_SENS));
    memcpy(g_pack.pap_bd, LL_PAP_BD, sizeof(LL_PAP_BD));
    memcpy(g_pack.pap_cd, LL_PAP_CD, sizeof(LL_PAP_CD));
    memcpy(g_pack.spec_to_lin, LL_SPEC_TO_LIN, sizeof(LL_SPEC_TO_LIN));
}

static int validate_and_accept_pack_buf(const uint8_t *buf, size_t len) {
    if (len < sizeof(struct a53_stock_pack)) return 0;
    const struct a53_stock_pack *cand = (const struct a53_stock_pack *)buf;
    if (cand->magic != A53_PACK_MAGIC) return 0;
    int is_v2 = (cand->version == A53_PACK_V2_VERSION && len >= A53_PACK_V2_LEN);
    if (!is_v2 && cand->version != A53_PACK_VERSION) return 0;
    size_t crc_len = is_v2 ? (A53_PACK_V2_LEN - 12u) : (sizeof(struct a53_stock_pack) - 12u);
    uint32_t calc = a53_crc32(buf + 12, crc_len);
    if (calc != cand->crc32) return 0;
    memcpy(&g_pack, cand, sizeof(g_pack));
    if (g_pack.stage3_max_d < 1.0f || g_pack.stage3_max_d > 6.0f) {
        g_pack.stage3_max_d = g_pack.has_paper ? 3.2f : (g_pack.kind == 1 ? 3.2f : 4.2f);
    }
    if (g_pack.exposure_gain < 0.1f || g_pack.exposure_gain > 16.0f) g_pack.exposure_gain = 1.0f;
    g_pack.stock_name[15] = '\0';
    g_pack_from_card = 1;
    g_lut33_prebaked = 0;
#if !defined(OPT_LUT17) && !defined(OPT_ALG_B)
    if (is_v2) {
        const uint16_t *src = (const uint16_t *)(buf + A53_PACK_LUT33_OFF);
        for (uint32_t i = 0; i < A53_PACK_LUT33_ELEM; i++) {
            uint16_t *dst = g_lut33_q15 + i * 4u;
            dst[0] = src[i * 3u + 0u];
            dst[1] = src[i * 3u + 1u];
            dst[2] = src[i * 3u + 2u];
            dst[3] = 0u;
        }
        g_lut33_prebaked = 1;
    }
#endif
    return 1;
}


/* ---- Linux AArch64 syscalls ---- */
#define SYS_openat        56
#define SYS_close         57
#define SYS_read          63
#define SYS_write         64
#define SYS_futex         98
#define SYS_clock_gettime 113
#define SYS_munmap        215
#define SYS_clone         220
#define SYS_mmap          222
#define SYS_wait4         260
#define SYS_exit          93
#define SYS_exit_group    94

#define AT_FDCWD          (-100)
#define O_RDONLY          0
#define O_WRONLY          1
#define O_RDWR            2
#define O_CREAT           0x40
#define O_TRUNC           0x200
#define O_SYNC            0x101000
#define PROT_READ         1
#define PROT_WRITE        2
#define MAP_SHARED        1
#define MAP_PRIVATE       2
#define MAP_ANONYMOUS     0x20
#define CLOCK_MONOTONIC   1
#define FUTEX_WAIT        0
#define FUTEX_WAKE        1
#define SIGCHLD           17

struct timespec_a64 { int64_t tv_sec; int64_t tv_nsec; };

static inline int64_t sc1(int64_t n, int64_t a0) {
    register int64_t x8 __asm__("x8") = n;
    register int64_t x0 __asm__("x0") = a0;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8) : "memory", "cc");
    return x0;
}
static inline int64_t sc2(int64_t n, int64_t a0, int64_t a1) {
    register int64_t x8 __asm__("x8") = n;
    register int64_t x0 __asm__("x0") = a0;
    register int64_t x1 __asm__("x1") = a1;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1) : "memory", "cc");
    return x0;
}
static inline int64_t sc3(int64_t n, int64_t a0, int64_t a1, int64_t a2) {
    register int64_t x8 __asm__("x8") = n;
    register int64_t x0 __asm__("x0") = a0;
    register int64_t x1 __asm__("x1") = a1;
    register int64_t x2 __asm__("x2") = a2;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory", "cc");
    return x0;
}
static inline int64_t sc4(int64_t n, int64_t a0, int64_t a1, int64_t a2, int64_t a3) {
    register int64_t x8 __asm__("x8") = n;
    register int64_t x0 __asm__("x0") = a0;
    register int64_t x1 __asm__("x1") = a1;
    register int64_t x2 __asm__("x2") = a2;
    register int64_t x3 __asm__("x3") = a3;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3) : "memory", "cc");
    return x0;
}
static inline int64_t sc6(int64_t n, int64_t a0, int64_t a1, int64_t a2,
                          int64_t a3, int64_t a4, int64_t a5) {
    register int64_t x8 __asm__("x8") = n;
    register int64_t x0 __asm__("x0") = a0;
    register int64_t x1 __asm__("x1") = a1;
    register int64_t x2 __asm__("x2") = a2;
    register int64_t x3 __asm__("x3") = a3;
    register int64_t x4 __asm__("x4") = a4;
    register int64_t x5 __asm__("x5") = a5;
    __asm__ volatile("svc #0" : "+r"(x0)
        : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory", "cc");
    return x0;
}

static inline int64_t sys_openat(const char *p, int flags, int mode) {
    return sc4(SYS_openat, AT_FDCWD, (int64_t)p, flags, mode);
}
static inline int64_t sys_close(int fd) { return sc1(SYS_close, fd); }
static inline int64_t sys_read(int fd, void *b, size_t n) { return sc3(SYS_read, fd, (int64_t)b, (int64_t)n); }
static inline int64_t sys_write(int fd, const void *b, size_t n) { return sc3(SYS_write, fd, (int64_t)b, (int64_t)n); }
static inline void *sys_mmap(void *addr, size_t len, int prot, int flags, int fd, int64_t off) {
    return (void *)sc6(SYS_mmap, (int64_t)addr, (int64_t)len, prot, flags, fd, off);
}
static inline int64_t sys_munmap(void *addr, size_t len) { return sc2(SYS_munmap, (int64_t)addr, (int64_t)len); }
static inline uint64_t now_us(void) {
    struct timespec_a64 ts;
    sc2(SYS_clock_gettime, CLOCK_MONOTONIC, (int64_t)&ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)(ts.tv_nsec / 1000);
}

#define HOT_O3 __attribute__((optimize("O3"), noinline))

void *memcpy(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst; const uint8_t *s = (const uint8_t *)src;
    if ((((uintptr_t)d ^ (uintptr_t)s) & 7u) == 0 && n >= 16) {
        while (((uintptr_t)d & 7u) && n) { *d++ = *s++; n--; }
        uint64_t *d8 = (uint64_t *)d; const uint64_t *s8 = (const uint64_t *)s;
        while (n >= 32) {
            d8[0] = s8[0]; d8[1] = s8[1]; d8[2] = s8[2]; d8[3] = s8[3];
            d8 += 4; s8 += 4; n -= 32;
        }
        while (n >= 8) { *d8++ = *s8++; n -= 8; }
        d = (uint8_t *)d8; s = (const uint8_t *)s8;
    }
    while (n--) *d++ = *s++;
    return dst;
}
void *memset(void *dst, int c, size_t n) {
    uint8_t *d = (uint8_t *)dst; uint8_t b = (uint8_t)c;
    if (n >= 16) {
        while (((uintptr_t)d & 7u) && n) { *d++ = b; n--; }
        uint64_t v = (uint64_t)b * 0x0101010101010101ULL;
        uint64_t *d8 = (uint64_t *)d;
        while (n >= 32) { d8[0] = v; d8[1] = v; d8[2] = v; d8[3] = v; d8 += 4; n -= 32; }
        while (n >= 8) { *d8++ = v; n -= 8; }
        d = (uint8_t *)d8;
    }
    while (n--) *d++ = b;
    return dst;
}

/* 100% ARMv8 Device-Memory (/dev/mem) alignment-safe 64-byte NEON burst transfers!
 * On ARM64 MT_DEVICE_nGnRnE (/dev/mem), ANY unaligned >=8B load/store raises SIGBUS.
 * Always byte-align the /dev/mem side to 16 bytes first; the Normal RAM side allows unaligned NEON. */
static HOT_O3 void ddr_read_aligned(void *restrict ram_dst, const void *restrict ddr_src, size_t len) {
    uint8_t *d = (uint8_t *)ram_dst;
    const uint8_t *s = (const uint8_t *)ddr_src;
    while (len > 0 && ((uintptr_t)s & 15u)) { *d++ = *s++; len--; }
    while (len >= 64) {
        uint8x16_t a = vld1q_u8(s + 0);
        uint8x16_t b = vld1q_u8(s + 16);
        uint8x16_t c = vld1q_u8(s + 32);
        uint8x16_t e = vld1q_u8(s + 48);
        vst1q_u8(d + 0, a);
        vst1q_u8(d + 16, b);
        vst1q_u8(d + 32, c);
        vst1q_u8(d + 48, e);
        s += 64; d += 64; len -= 64;
    }
    while (len >= 16) { vst1q_u8(d, vld1q_u8(s)); s += 16; d += 16; len -= 16; }
    while (len--) *d++ = *s++;
}

static HOT_O3 void ddr_write_aligned(void *restrict ddr_dst, const void *restrict ram_src, size_t len) {
    uint8_t *d = (uint8_t *)ddr_dst;
    const uint8_t *s = (const uint8_t *)ram_src;
    while (len > 0 && ((uintptr_t)d & 15u)) { *d++ = *s++; len--; }
    while (len >= 64) {
        uint8x16_t a = vld1q_u8(s + 0);
        uint8x16_t b = vld1q_u8(s + 16);
        uint8x16_t c = vld1q_u8(s + 32);
        uint8x16_t e = vld1q_u8(s + 48);
        vst1q_u8(d + 0, a);
        vst1q_u8(d + 16, b);
        vst1q_u8(d + 32, c);
        vst1q_u8(d + 48, e);
        s += 64; d += 64; len -= 64;
    }
    while (len >= 16) { vst1q_u8(d, vld1q_u8(s)); s += 16; d += 16; len -= 16; }
    while (len--) *d++ = *s++;
}

/* Live progress slot in uncached Pool-3 control page (u0[12], 0..100%) for OM-3 LCD/EVF bar */
static volatile uint32_t *g_prog_slot = NULL;
static volatile uint32_t  g_p2_done[2] = { 0, 0 };
static inline void set_prog(uint32_t pct) {
    if (g_prog_slot) {
        *g_prog_slot = pct;
        __asm__ volatile("dsb sy" ::: "memory");
    }
}

/* Native ARMv8.0-A FP16 <-> FP32 vector pack/unpack (single-instruction fcvtn/fcvtl!) */
static inline void pack_f32_to_f16(const float *restrict src, uint16_t *restrict dst, int n) {
    int i = 0;
    for (; i + 4 <= n; i += 4) {
        float16x4_t h = vcvt_f16_f32(vld1q_f32(src + i));
        vst1_u16(dst + i, vreinterpret_u16_f16(h));
    }
    for (; i < n; i++) {
        float tmp[4] = { src[i], 0, 0, 0 };
        uint16_t out[4];
        vst1_u16(out, vreinterpret_u16_f16(vcvt_f16_f32(vld1q_f32(tmp))));
        dst[i] = out[0];
    }
}
static inline void unpack_f16_to_f32(const uint16_t *restrict src, float *restrict dst, int n) {
    int i = 0;
    for (; i + 4 <= n; i += 4) {
        float32x4_t f = vcvt_f32_f16(vreinterpret_f16_u16(vld1_u16(src + i)));
        vst1q_f32(dst + i, f);
    }
    for (; i < n; i++) {
        uint16_t in[4] = { src[i], 0, 0, 0 };
        float out[4];
        vst1q_f32(out, vcvt_f32_f16(vreinterpret_f16_u16(vld1_u16(in))));
        dst[i] = out[0];
    }
}

/* ---- AArch64 clone() + futex() 2-thread launcher ---- */
typedef void (*thr_fn_t)(void *);
int64_t a64_spawn(thr_fn_t fn, void *arg, void *stack_top, volatile int32_t *done);
__asm__(
".text\n"
".global a64_spawn\n"
".type a64_spawn, %function\n"
"a64_spawn:\n"
"  and x2, x2, #-16\n"
"  sub x2, x2, #32\n"
"  stp x0, x1, [x2]\n"
"  str x3, [x2, #16]\n"
"  movz x0, #0x0f00\n"
"  movk x0, #0x0005, lsl #16\n"
"  mov x1, x2\n"
"  mov x2, #0\n"
"  mov x3, #0\n"
"  mov x4, #0\n"
"  mov x8, #220\n"
"  svc #0\n"
"  cbnz x0, 1f\n"
"  ldp x19, x0, [sp]\n"
"  ldr x20, [sp, #16]\n"
"  add sp, sp, #32\n"
"  blr x19\n"
"  mov w1, #1\n"
"  stlr w1, [x20]\n"
"  mov x0, x20\n"
"  mov x1, #1\n"
"  mov x2, #1\n"
"  mov x3, #0\n"
"  mov x4, #0\n"
"  mov x5, #0\n"
"  mov x8, #98\n"
"  svc #0\n"
"  mov x0, #0\n"
"  mov x8, #93\n"
"  svc #0\n"
"1:\n"
"  ret\n"
);

static inline void a64_join(volatile int32_t *done) {
    while (__atomic_load_n(done, __ATOMIC_ACQUIRE) == 0)
        sc6(SYS_futex, (int64_t)done, FUTEX_WAIT, 0, 0, 0, 0);
}

static inline void dcache_clean_range_el0(const void *addr, size_t len) {
    uintptr_t p = (uintptr_t)addr & ~(uintptr_t)63;
    uintptr_t e = (uintptr_t)addr + len;
    while (p < e) { __asm__ volatile("dc cvac, %0" :: "r"(p) : "memory"); p += 64; }
    __asm__ volatile("dsb sy" ::: "memory");
}

static int test_dc_cvac_safe(volatile uint32_t *cached_slot) {
    int64_t pid = sc6(SYS_clone, SIGCHLD, 0, 0, 0, 0, 0);
    if (pid == 0) {
        if (cached_slot) { *cached_slot = 0x4b435643u; dcache_clean_range_el0((const void *)cached_slot, 64); }
        else { volatile uint32_t d = 1; dcache_clean_range_el0((const void *)&d, 64); }
        sc1(SYS_exit_group, 0);
    }
    if (pid < 0) return 0;
    int32_t status = -1;
    sc4(SYS_wait4, pid, (int64_t)&status, 0, 0);
    return (status == 0) ? 1 : 0;
}

/* ---- High-precision -nostdlib IEEE-754 Math (~1e-6 accuracy) ---- */
static inline float ll_sqrtf(float x) {
    float r;
    __asm__("fsqrt %s0, %s1" : "=w"(r) : "w"(x));
    return r;
}
static inline float ll_pow2f(float x) {
    if (x < -126.0f) return 0.0f;
    if (x > 126.0f) x = 126.0f;
    int k = (int)x;
    if ((float)k > x) k--;
    float f = x - (float)k;
    float p = 1.0f + f * (0.69314718f + f * (0.24022651f + f * (0.05550411f + f * (0.00961813f + f * 0.00133336f))));
    union { uint32_t u; float f; } sc;
    sc.u = (uint32_t)(k + 127) << 23;
    return p * sc.f;
}
static inline float ll_exp10f(float x) { return ll_pow2f(x * 3.321928094887362f); }
static inline float ll_expf(float x)   { return ll_pow2f(x * 1.4426950408889634f); }
static inline float32x4_t vpow2q_f32(float32x4_t x) {
    x = vmaxq_f32(vminq_f32(x, vdupq_n_f32(126.0f)), vdupq_n_f32(-126.0f));
    float32x4_t kf = vrndmq_f32(x);
    int32x4_t k = vcvtq_s32_f32(kf);
    float32x4_t f = vsubq_f32(x, kf);
    float32x4_t p = vfmaq_f32(vdupq_n_f32(0.00961813f), f, vdupq_n_f32(0.00133336f));
    p = vfmaq_f32(vdupq_n_f32(0.05550411f), f, p);
    p = vfmaq_f32(vdupq_n_f32(0.24022651f), f, p);
    p = vfmaq_f32(vdupq_n_f32(0.69314718f), f, p);
    p = vfmaq_f32(vdupq_n_f32(1.0f), f, p);
    float32x4_t sc = vreinterpretq_f32_s32(vshlq_n_s32(vaddq_s32(k, vdupq_n_s32(127)), 23));
    return vmulq_f32(p, sc);
}
static inline float32x4_t vexp10q_f32(float32x4_t x) {
    return vpow2q_f32(vmulq_f32(x, vdupq_n_f32(3.321928094887362f)));
}
static inline float32x4_t vrcpq_exact_f32(float32x4_t d) {
    float32x4_t r = vrecpeq_f32(d);
    r = vmulq_f32(r, vrecpsq_f32(d, r));
    r = vmulq_f32(r, vrecpsq_f32(d, r));
    return r;
}
static inline float ll_log2f(float x) {
    if (x <= 1e-30f) return -100.0f;
    union { float f; uint32_t u; } v = { x };
    int e = (int)((v.u >> 23) & 0xffu) - 127;
    v.u = (v.u & 0x007fffffu) | 0x3f800000u;
    float u = (v.f - 1.0f) / (v.f + 1.0f);
    float u2 = u * u;
    float ln_m = 2.0f * u * (1.0f + u2 * (0.33333333f + u2 * (0.20000000f + u2 * 0.14285714f)));
    return (float)e + ln_m * 1.4426950408889634f;
}
static inline float ll_log10f(float x) { return ll_log2f(x) * 0.3010299956639812f; }
static inline float ll_powf(float x, float y) { return (x <= 0.0f) ? 0.0f : ll_pow2f(y * ll_log2f(x)); }
static inline float smoothstep_f(float lo, float hi, float x) {
    float t = (x - lo) / (hi - lo);
    if (t <= 0.0f) return 0.0f;
    if (t >= 1.0f) return 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

/* ---- Report Formatting ---- */
static char g_rep[4096];
static size_t g_rep_len = 0;

static void r_ch(char c) { if (g_rep_len + 1 < sizeof(g_rep)) g_rep[g_rep_len++] = c; }
static void r_str(const char *s) { while (*s) r_ch(*s++); }
static void r_u64(uint64_t v) {
    char b[24]; int n = 0;
    if (!v) { r_ch('0'); return; }
    while (v) { b[n++] = (char)('0' + (v % 10)); v /= 10; }
    while (n--) r_ch(b[n]);
}
static void r_hex(uint64_t v, int digits) {
    static const char H[] = "0123456789abcdef";
    for (int i = digits - 1; i >= 0; i--) r_ch(H[(v >> (i * 4)) & 0xf]);
}
static void r_ms1(uint64_t us) { uint64_t t = (us + 50) / 100; r_u64(t / 10); r_ch('.'); r_u64(t % 10); }
static void r_f4(double v) {
    if (v < 0.0) { r_ch('-'); v = -v; }
    uint64_t s = (uint64_t)(v * 10000.0 + 0.5);
    r_u64(s / 10000); r_ch('.');
    uint64_t f = s % 10000;
    r_ch((char)('0' + (f / 1000) % 10)); r_ch((char)('0' + (f / 100) % 10));
    r_ch((char)('0' + (f / 10) % 10));   r_ch((char)('0' + f % 10));
}
static void r_file_line(const char *label, const char *path) {
    int fd = (int)sys_openat(path, O_RDONLY, 0);
    if (fd < 0) return;
    char buf[96]; int64_t n = sys_read(fd, buf, sizeof(buf) - 1); sys_close(fd);
    if (n <= 0) return;
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) n--;
    buf[n] = '\0';
    r_str(label); r_str(buf); r_ch(' ');
}
static uint64_t parse_hex(const char *s) {
    uint64_t v = 0;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    while (*s) {
        char c = *s++; uint64_t d;
        if (c >= '0' && c <= '9') d = (uint64_t)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (uint64_t)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (uint64_t)(c - 'A' + 10);
        else break;
        v = (v << 4) | d;
    }
    return v;
}
static uint64_t parse_dec(const char *s) {
    uint64_t v = 0;
    while (*s >= '0' && *s <= '9') { v = v * 10 + (uint64_t)(*s - '0'); s++; }
    return v;
}
static int str_eq(const char *a, const char *b) {
    while (*a && *b && *a == *b) { a++; b++; }
    return *a == 0 && *b == 0;
}

/* ============================================================================
 * Geometry, Pool-3 Offsets & Exact LookLab Constants
 * ============================================================================ */
#define RAW_W        5208
#define RAW_H        3912
#define RAW_STRIDE   8576
#define RAW_FRAME_B  (RAW_H * RAW_STRIDE)
#define CTRL_OFF     0x01fff000ULL
#define JPG_OFF      0x02000000ULL
#define JPG_MAX_B    0x00b40000U          /* 11.25 MiB (0x02b40000 = PHF v2, 0x02b80000 = preview, 0x02be0000 = DAT) */
#define PREV_OFF     0x02b80000ULL        /* 320x240 YC422 (153,600 B) developed darkroom preview */
#define OUT_W        5184
#define OUT_H        3888
#define MCU_W        (OUT_W / 16)         /* 324 */
#define MCU_H        (OUT_H / 16)         /* 243 */
#define MCU_SPLIT    122
#define CROP_X0      12
#define CROP_Y0      12
#define STRIP_H      16                   /* 1 JPEG 4:2:0 MCU row */
#define MTF_PAD      8                    /* 8-row overlap for exact 17-tap Red core MTF! */
#define STRIP_PAD_H  (STRIP_H + 2 * MTF_PAD) /* 32 */
#define HALF_W       (OUT_W / 2)          /* 2592 */
#define HALF_SH      (STRIP_H / 2)        /* 8 */

#include "date_back.h"
#include "panel_preview.h"

/* 1/4-res & 1/8-res Full-Frame Pyramid Dimensions (exact LookLab Eberhard + MTF Skirt!) */
#define Q4_W         (OUT_W / 4)          /* 1296 */
#define Q4_H         (OUT_H / 4)          /* 972 */
#define HALF_H       (OUT_H / 2)          /* 1944 */
#define Q8_W         (OUT_W / 8)          /* 648 */
#define Q8_H         (OUT_H / 8)          /* 486 */

/* Exact LookLab Halation Grid Dimensions (targetLong = 260) */
#define HAL_W        260
#define HAL_H        195
#define HAL_BLOCK    20

/* Highlight Recovery 8x8-cell local ratio grid (on Q4_W x Q4_H -> 162 x 122) */
#define HI_GW        162
#define HI_GH        122
#define HI_STR       163

/* 256x256 Toroidal Dye-Cloud Grain Tile (scaled 4x -> repeats every 1024px, ZERO tiling!) */
#define GRAIN_N      256
#define GRAIN_MASK   255

/* Static LookLab Film Tables */
static float    g_hd_lut[3][4096] __attribute__((aligned(64)));
#ifdef OPT_LUT17
#define LUT_N 17
#else
#define LUT_N 33
#endif
/* g_lut33_q15 declared above for v2 pre-baked PHF direct unpack */
static uint16_t g_grain_f16[3][GRAIN_N * GRAIN_N] __attribute__((aligned(64))); /* 384 KB FP16 */
static float    g_grain_env[256] __attribute__((aligned(64)));

/* Exact LookLab Core MTF symmetric Gaussian kernels at 5184px (scale = 5184/1400 = 3.70286):
 *   R: sigma=3.1474 (rad=8), G: sigma=2.0366 (rad=5), B: sigma=1.2960 (rad=3) */
static float g_mtf_ker[3][9] __attribute__((aligned(64)));
#if defined(OPT_ALG_A) || defined(OPT_ALG_C)
static float g_mtf_ker_h[3][6] __attribute__((aligned(64)));
static const int g_mtf_rad_h[3] = { 4, 3, 2 };
#endif
#ifdef OPT_S1_3TAP
static const int g_mtf_rad[3] = { 2, 1, 1 };
#elif defined(OPT_S1_FAST_MTF)
static const int g_mtf_rad[3] = { 5, 3, 2 };
#else
static const int g_mtf_rad[3] = { 8, 5, 3 };
#endif

/* Exact Halation Grid (~600 KB) */
static float g_hal_r[HAL_W * HAL_H], g_hal_g[HAL_W * HAL_H], g_hal_b[HAL_W * HAL_H];
static float g_hal_gr = 0.0f, g_hal_gg = 0.0f, g_hal_gb = 0.0f;
static int   g_hal_active = 0;

/* Exact LookLab Highlight Recovery local ratio tables (6 off-diagonal pairs = 474 KB) */
static float g_hi_ratio[6][HI_GW * HI_GH]; /* index: c*2 + (ref > c ? ref-1 : ref) */
static int   g_any_clipped = 0;

/* Persistent 1/4-res Pyramids (cached A53 RAM: 7.56 MB + 7.56 MB = 15.12 MB) */
static uint16_t *g_adj_comb[3]  = { NULL, NULL, NULL }; /* Q13 uint16 Eberhard comb */
static uint16_t *g_mtf_skirt[3] = { NULL, NULL, NULL }; /* FP16 uint16 MTF 18% skirt */
static const float G_ADJ_KSELF = 1.38f;
static const float G_Q13_TO_F  = 1.0f / 8192.0f;

/* Precomputed X bilinear LUTs for Halation (260) and Q4 (1296) */
static uint16_t g_hx0[OUT_W], g_hx1[OUT_W];
static float    g_thx[OUT_W];
#ifdef OPT_ALG_C
/* Four consecutive half-width samples span at most two source cells.
 * Gather their left taps from a single three-value window per channel. */
static uint8_t g_hal_indices[HALF_W / 4][16] __attribute__((aligned(16)));
static float g_hal_frac[HALF_W];
static uint16_t g_hal_blocks[HALF_W / 4], g_hal_live[HAL_H];
#endif
static uint16_t g_x40[OUT_W], g_x41[OUT_W];
static float    g_tx4[OUT_W];

/* Dynamic per-shot BlackLevel2, asShot WB & LookLab Scanner Auto-Exposure Gain */
static float g_bl[4] = { 255.0f, 255.0f, 255.0f, 255.0f }; /* R, Gr, Gb, B */
static float g_inv_rng[4] = { 1.0f/3840.0f, 1.0f/3840.0f, 1.0f/3840.0f, 1.0f/3840.0f };
static float g_wb[3] = { 2.015625f, 1.0f, 2.21875f };      /* asShot [R, G, B] */
static float g_auto_gain = 1.0f;

/* ============================================================================
 * 1. Exact LookLab 81-Band On-Chip Table Builder (2-Core Parallel)
 * ============================================================================ */
static float interp_hd_curve(const float *xs, const float *ys, int m, float logE, int ch) {
    if (logE <= xs[0]) return ys[ch];
    if (logE >= xs[m - 1]) return ys[(m - 1) * 3 + ch];
    int lo = 0, hi = m - 1;
    while (hi - lo > 1) {
        int mid = (lo + hi) >> 1;
        if (xs[mid] <= logE) lo = mid; else hi = mid;
    }
    float dx = xs[hi] - xs[lo];
    float t = (logE - xs[lo]) / (dx > 1e-8f ? dx : 1e-8f);
    return ys[lo * 3 + ch] + t * (ys[hi * 3 + ch] - ys[lo * 3 + ch]);
}

/* Exact IEC 61966-2-1 standard sRGB LUT in Q15 (0..32768) for c = i/256 */
static const uint16_t srgb_q15_lut[257] = {
        0, 1628, 2776, 3619, 4309, 4904, 5434, 5914, 6355, 6766, 7150, 7513, 7857, 8184, 8497, 8798,
     9087, 9365, 9634, 9895,10148,10393,10632,10864,11091,11312,11528,11739,11946,12149,12347,12542,
    12733,12920,13105,13286,13464,13639,13812,13982,14149,14314,14477,14637,14795,14951,15105,15258,
    15408,15556,15703,15848,15992,16133,16274,16412,16550,16685,16820,16953,17085,17215,17345,17473,
    17600,17725,17850,17974,18096,18217,18338,18457,18576,18693,18810,18925,19040,19154,19267,19379,
    19490,19601,19710,19819,19927,20035,20141,20247,20353,20457,20561,20664,20767,20869,20970,21071,
    21171,21270,21369,21467,21565,21662,21758,21854,21950,22045,22139,22233,22326,22419,22511,22603,
    22695,22785,22876,22966,23055,23144,23233,23321,23409,23496,23583,23670,23756,23842,23927,24012,
    24096,24180,24264,24347,24430,24513,24595,24677,24759,24840,24921,25001,25081,25161,25241,25320,
    25399,25477,25556,25634,25711,25789,25866,25942,26019,26095,26171,26246,26321,26396,26471,26545,
    26620,26693,26767,26840,26914,26986,27059,27131,27203,27275,27347,27418,27489,27560,27631,27701,
    27771,27841,27911,27980,28049,28118,28187,28256,28324,28392,28460,28528,28595,28662,28729,28796,
    28863,28929,28996,29062,29127,29193,29259,29324,29389,29454,29519,29583,29647,29711,29775,29839,
    29903,29966,30030,30093,30155,30218,30281,30343,30405,30467,30529,30591,30653,30714,30775,30836,
    30897,30958,31018,31079,31139,31199,31259,31319,31379,31438,31498,31557,31616,31675,31734,31792,
    31851,31909,31967,32025,32083,32141,32199,32256,32314,32371,32428,32485,32542,32599,32655,32712,
    32768
};

static inline float linear_to_srgb_ll(float c) {
    if (c <= 0.0f) return 0.0f;
    if (c >= 1.0f) return 1.0f;
    if (c <= 0.0031308f) return 12.92f * c;
    float f = c * 256.0f;
    int idx = (int)f;
    if (idx > 255) idx = 255;
    float frac = f - (float)idx;
    float q15 = (float)srgb_q15_lut[idx] + frac * (float)(srgb_q15_lut[idx + 1] - srgb_q15_lut[idx]);
    return q15 * (1.0f / 32768.0f);
}

static HOT_O3 void print_density_pixel_81(float d0, float d1, float d2, uint16_t out[4]) {
    float lr = 0.0f, lg = 0.0f, lb = 0.0f;
    if (g_pack.kind == 1) {
        /* Exact LookLab Instax receiver chemistry (broad unmasked dye crosstalk + lifted shadow floor) */
        const float kp = 1.68f * 2.30258509f;
        const float x0p = 0.2250365f; /* ln((1-0.295)/0.295) / kp */
        float c0 = d0 - g_pack.neg_mid_dens[0];
        float c1 = d1 - g_pack.neg_mid_dens[1];
        float c2 = d2 - g_pack.neg_mid_dens[2];
        float lep0 = -(0.84f * c0 + 0.10f * c1 + 0.06f * c2);
        float lep1 = -(0.07f * c0 + 0.85f * c1 + 0.08f * c2);
        float lep2 = -(0.04f * c0 + 0.11f * c1 + 0.85f * c2);
        float z0 = -kp * (lep0 - x0p); if (z0 < -20.0f) z0 = -20.0f; else if (z0 > 20.0f) z0 = 20.0f;
        float z1 = -kp * (lep1 - x0p); if (z1 < -20.0f) z1 = -20.0f; else if (z1 > 20.0f) z1 = 20.0f;
        float z2 = -kp * (lep2 - x0p); if (z2 < -20.0f) z2 = -20.0f; else if (z2 > 20.0f) z2 = 20.0f;
        float s0 = 1.0f / (1.0f + ll_expf(z0));
        float s1 = 1.0f / (1.0f + ll_expf(z1));
        float s2 = 1.0f / (1.0f + ll_expf(z2));
        float t = (s0 + s1 + s2) * (1.0f / 3.0f);
        float midLift = 4.0f * t * (1.0f - t);
        float shLift = ll_powf(t > 1e-6f ? t : 1e-6f, 2.2f) * (1.0f - 0.65f * ll_powf(t > 1e-6f ? t : 1e-6f, 6.0f));
        float dp0 = 0.022f + 2.43f * s0 - 0.032f * midLift - 0.040f * shLift; if (dp0 < 0.01f) dp0 = 0.01f;
        float dp1 = 0.018f + 2.50f * s1 - 0.008f * midLift + 0.018f * shLift; if (dp1 < 0.01f) dp1 = 0.01f;
        float dp2 = 0.020f + 2.48f * s2 + 0.030f * midLift + 0.010f * shLift; if (dp2 < 0.01f) dp2 = 0.01f;
        float rr = ll_exp10f(-(0.82f * dp0 + 0.12f * dp1 + 0.06f * dp2));
        float gg = ll_exp10f(-(0.09f * dp0 + 0.83f * dp1 + 0.08f * dp2));
        float bb = ll_exp10f(-(0.06f * dp0 + 0.11f * dp1 + 0.83f * dp2));
        lr = rr * 0.96f + 0.014f; if (lr > 1.0f) lr = 1.0f;
        lg = gg * 0.96f + 0.013f; if (lg > 1.0f) lg = 1.0f;
        lb = bb * 0.96f + 0.015f; if (lb > 1.0f) lb = 1.0f;
    } else if (g_pack.has_paper) {
        float pe0 = 0.0f, pe1 = 0.0f, pe2 = 0.0f;
        for (int i = 0; i < 81; i++) {
            const float *cd = g_pack.neg_cd + i * 3;
            float od = g_pack.neg_bd[i] + d0 * cd[0] + d1 * cd[1] + d2 * cd[2];
            float tr = ll_exp10f(-od);
            const float *ps = g_pack.lamp_pap_sens + i * 3;
            pe0 += tr * ps[0]; pe1 += tr * ps[1]; pe2 += tr * ps[2];
        }
        float le0 = ll_log10f(pe0 > 1e-5f ? pe0 : 1e-5f);
        float le1 = ll_log10f(pe1 > 1e-5f ? pe1 : 1e-5f);
        float le2 = ll_log10f(pe2 > 1e-5f ? pe2 : 1e-5f);
        float dp0 = interp_hd_curve(g_pack.pap_lx, g_pack.pap_dc, 129, le0, 0);
        float dp1 = interp_hd_curve(g_pack.pap_lx, g_pack.pap_dc, 129, le1, 1);
        float dp2 = interp_hd_curve(g_pack.pap_lx, g_pack.pap_dc, 129, le2, 2);
        for (int i = 0; i < 81; i++) {
            const float *pcd = g_pack.pap_cd + i * 3;
            float odp = g_pack.pap_bd[i] + dp0 * pcd[0] + dp1 * pcd[1] + dp2 * pcd[2];
            float rp = ll_exp10f(-odp);
            const float *m = g_pack.spec_to_lin + i * 3;
            lr += rp * m[0]; lg += rp * m[1]; lb += rp * m[2];
        }
    } else {
        /* Positive Reversal / Slide film: direct D50 light-table transmission through slide dyes! */
        for (int i = 0; i < 81; i++) {
            const float *cd = g_pack.neg_cd + i * 3;
            float od = g_pack.neg_bd[i] + d0 * cd[0] + d1 * cd[1] + d2 * cd[2];
            float rp = ll_exp10f(-od);
            const float *m = g_pack.spec_to_lin + i * 3;
            lr += rp * m[0]; lg += rp * m[1]; lb += rp * m[2];
        }
    }
    float mx = lr > lg ? lr : lg; if (lb > mx) mx = lb; if (mx < 1e-6f) mx = 1e-6f;
    float mn = lr < lg ? lr : lg; if (lb < mn) mn = lb;
    if (mn < 0.0f) {
        float t = -mn / (mx - mn + 1e-6f);
        float k = t * 0.92f; if (k > 0.95f) k = 0.95f;
        lr = lr * (1.0f - k) + mx * k;
        lg = lg * (1.0f - k) + mx * k;
        lb = lb * (1.0f - k) + mx * k;
    }
    out[0] = (uint16_t)(linear_to_srgb_ll(lr) * 32768.0f + 0.5f);
    out[1] = (uint16_t)(linear_to_srgb_ll(lg) * 32768.0f + 0.5f);
    out[2] = (uint16_t)(linear_to_srgb_ll(lb) * 32768.0f + 0.5f);
    out[3] = 0;
}

/* Factorized 81-band (padded to 84 = 21x4 NEON) tables for exact zero-exp10f Stage-3A LUT baking */
static float g_f_t0[LUT_N][84] __attribute__((aligned(64)));
static float g_f_t1[LUT_N][84] __attribute__((aligned(64)));
static float g_f_t2[LUT_N][84] __attribute__((aligned(64)));
static float g_f_lps[3][84]    __attribute__((aligned(64)));
static float g_f_stl[3][84]    __attribute__((aligned(64)));
static float g_f_pap_bd[84]    __attribute__((aligned(64)));
static float g_f_pap_cd[3][84] __attribute__((aligned(64)));

static void prepare_lut33_factor_tables(void) {
    const float step = g_pack.stage3_max_d / (float)(LUT_N - 1);
    memset(g_f_t0, 0, sizeof(g_f_t0));
    memset(g_f_t1, 0, sizeof(g_f_t1));
    memset(g_f_t2, 0, sizeof(g_f_t2));
    memset(g_f_lps, 0, sizeof(g_f_lps));
    memset(g_f_stl, 0, sizeof(g_f_stl));
    memset(g_f_pap_bd, 0, sizeof(g_f_pap_bd));
    memset(g_f_pap_cd, 0, sizeof(g_f_pap_cd));
    for (int i = 0; i < 81; i++) {
        for (int c = 0; c < 3; c++) {
            g_f_lps[c][i] = g_pack.lamp_pap_sens[i * 3 + c];
            g_f_stl[c][i] = g_pack.spec_to_lin[i * 3 + c];
            g_f_pap_cd[c][i] = g_pack.pap_cd[i * 3 + c];
        }
        g_f_pap_bd[i] = g_pack.pap_bd[i];
        float bd = g_pack.neg_bd[i];
        float c0 = g_pack.neg_cd[i * 3 + 0];
        float c1 = g_pack.neg_cd[i * 3 + 1];
        float c2 = g_pack.neg_cd[i * 3 + 2];
        for (int k = 0; k < LUT_N; k++) {
            float dk = (float)k * step;
            g_f_t0[k][i] = ll_exp10f(-(bd + dk * c0));
            g_f_t1[k][i] = ll_exp10f(-(dk * c1));
            g_f_t2[k][i] = ll_exp10f(-(dk * c2));
        }
    }
}

static inline void finalize_lut33_rgb(float lr, float lg, float lb, uint16_t out[4]) {
    float mx = lr > lg ? lr : lg; if (lb > mx) mx = lb; if (mx < 1e-6f) mx = 1e-6f;
    float mn = lr < lg ? lr : lg; if (lb < mn) mn = lb;
    if (mn < 0.0f) {
        float t = -mn / (mx - mn + 1e-6f);
        float k = t * 0.92f; if (k > 0.95f) k = 0.95f;
        lr = lr * (1.0f - k) + mx * k;
        lg = lg * (1.0f - k) + mx * k;
        lb = lb * (1.0f - k) + mx * k;
    }
    out[0] = (uint16_t)(linear_to_srgb_ll(lr) * 32768.0f + 0.5f);
    out[1] = (uint16_t)(linear_to_srgb_ll(lg) * 32768.0f + 0.5f);
    out[2] = (uint16_t)(linear_to_srgb_ll(lb) * 32768.0f + 0.5f);
    out[3] = 0;
}

struct lut_build_arg { int i0_start, i0_end; };
static HOT_O3 void lut33_build_worker(void *arg) {
    struct lut_build_arg *a = (struct lut_build_arg *)arg;
#ifdef OPT_ALG_B
    /* Pre-bake Joint Log2-Exposure -> H-D -> DIR -> 81-Band Optical Print sRGB 33^3 LUT! */
    const float kstep = 4095.0f / (float)(LUT_N - 1);
    const float d00 = 1.0f + 0.22f * g_pack.dir_scale, dOff = -0.11f * g_pack.dir_scale;
    const float mid0 = g_pack.neg_mid_dens[0], mid1 = g_pack.neg_mid_dens[1], mid2 = g_pack.neg_mid_dens[2];
    for (int i0 = a->i0_start; i0 < a->i0_end; i0++) {
        float fk0 = (float)i0 * kstep;
        int k0a = (int)fk0; int k0b = k0a < 4095 ? k0a + 1 : 4095; float t0 = fk0 - (float)k0a;
        float hd0 = g_hd_lut[0][k0a] + (g_hd_lut[0][k0b] - g_hd_lut[0][k0a]) * t0;
        for (int i1 = 0; i1 < LUT_N; i1++) {
            float fk1 = (float)i1 * kstep;
            int k1a = (int)fk1; int k1b = k1a < 4095 ? k1a + 1 : 4095; float t1 = fk1 - (float)k1a;
            float hd1 = g_hd_lut[1][k1a] + (g_hd_lut[1][k1b] - g_hd_lut[1][k1a]) * t1;
            for (int i2 = 0; i2 < LUT_N; i2++) {
                float fk2 = (float)i2 * kstep;
                int k2a = (int)fk2; int k2b = k2a < 4095 ? k2a + 1 : 4095; float t2 = fk2 - (float)k2a;
                float hd2 = g_hd_lut[2][k2a] + (g_hd_lut[2][k2b] - g_hd_lut[2][k2a]) * t2;
                float d0 = mid0 + d00 * hd0 + dOff * (hd1 + hd2); if (d0 < 0.0f) d0 = 0.0f;
                float d1 = mid1 + d00 * hd1 + dOff * (hd0 + hd2); if (d1 < 0.0f) d1 = 0.0f;
                float d2 = mid2 + d00 * hd2 + dOff * (hd0 + hd1); if (d2 < 0.0f) d2 = 0.0f;
                int idx = (i0 * LUT_N * LUT_N + i1 * LUT_N + i2) * 4;
                print_density_pixel_81(d0, d1, d2, g_lut33_q15 + idx);
            }
        }
    }
#else
    if (g_pack.kind == 1) {
        const float step = g_pack.stage3_max_d / (float)(LUT_N - 1);
        for (int i0 = a->i0_start; i0 < a->i0_end; i0++) {
            float d0 = (float)i0 * step;
            for (int i1 = 0; i1 < LUT_N; i1++) {
                float d1 = (float)i1 * step;
                for (int i2 = 0; i2 < LUT_N; i2++) {
                    float d2 = (float)i2 * step;
                    int idx = (i0 * LUT_N * LUT_N + i1 * LUT_N + i2) * 4;
                    print_density_pixel_81(d0, d1, d2, g_lut33_q15 + idx);
                }
            }
        }
        return;
    }
    float t01[84] __attribute__((aligned(64)));
    for (int i0 = a->i0_start; i0 < a->i0_end; i0++) {
        const float *pt0 = g_f_t0[i0];
        for (int i1 = 0; i1 < LUT_N; i1++) {
            const float *pt1 = g_f_t1[i1];
            for (int i = 0; i < 84; i += 4)
                vst1q_f32(t01 + i, vmulq_f32(vld1q_f32(pt0 + i), vld1q_f32(pt1 + i)));
            for (int i2 = 0; i2 < LUT_N; i2++) {
                const float *pt2 = g_f_t2[i2];
                int idx = (i0 * LUT_N * LUT_N + i1 * LUT_N + i2) * 4;
                if (g_pack.has_paper) {
                    float32x4_t vpe0 = vdupq_n_f32(0.0f), vpe1 = vdupq_n_f32(0.0f), vpe2 = vdupq_n_f32(0.0f);
                    for (int i = 0; i < 84; i += 4) {
                        float32x4_t tr = vmulq_f32(vld1q_f32(t01 + i), vld1q_f32(pt2 + i));
                        vpe0 = vfmaq_f32(vpe0, tr, vld1q_f32(g_f_lps[0] + i));
                        vpe1 = vfmaq_f32(vpe1, tr, vld1q_f32(g_f_lps[1] + i));
                        vpe2 = vfmaq_f32(vpe2, tr, vld1q_f32(g_f_lps[2] + i));
                    }
                    float pe0 = vaddvq_f32(vpe0), pe1 = vaddvq_f32(vpe1), pe2 = vaddvq_f32(vpe2);
                    float le0 = ll_log10f(pe0 > 1e-5f ? pe0 : 1e-5f);
                    float le1 = ll_log10f(pe1 > 1e-5f ? pe1 : 1e-5f);
                    float le2 = ll_log10f(pe2 > 1e-5f ? pe2 : 1e-5f);
                    float32x4_t vdp0 = vdupq_n_f32(interp_hd_curve(g_pack.pap_lx, g_pack.pap_dc, 129, le0, 0));
                    float32x4_t vdp1 = vdupq_n_f32(interp_hd_curve(g_pack.pap_lx, g_pack.pap_dc, 129, le1, 1));
                    float32x4_t vdp2 = vdupq_n_f32(interp_hd_curve(g_pack.pap_lx, g_pack.pap_dc, 129, le2, 2));
                    float32x4_t vlr = vdupq_n_f32(0.0f), vlg = vdupq_n_f32(0.0f), vlb = vdupq_n_f32(0.0f);
                    for (int i = 0; i < 84; i += 4) {
                        float32x4_t odp = vld1q_f32(g_f_pap_bd + i);
                        odp = vfmaq_f32(odp, vdp0, vld1q_f32(g_f_pap_cd[0] + i));
                        odp = vfmaq_f32(odp, vdp1, vld1q_f32(g_f_pap_cd[1] + i));
                        odp = vfmaq_f32(odp, vdp2, vld1q_f32(g_f_pap_cd[2] + i));
                        float32x4_t rp = vexp10q_f32(vnegq_f32(odp));
                        vlr = vfmaq_f32(vlr, rp, vld1q_f32(g_f_stl[0] + i));
                        vlg = vfmaq_f32(vlg, rp, vld1q_f32(g_f_stl[1] + i));
                        vlb = vfmaq_f32(vlb, rp, vld1q_f32(g_f_stl[2] + i));
                    }
                    finalize_lut33_rgb(vaddvq_f32(vlr), vaddvq_f32(vlg), vaddvq_f32(vlb), g_lut33_q15 + idx);
                } else {
                    float32x4_t vlr = vdupq_n_f32(0.0f), vlg = vdupq_n_f32(0.0f), vlb = vdupq_n_f32(0.0f);
                    for (int i = 0; i < 84; i += 4) {
                        float32x4_t rp = vmulq_f32(vld1q_f32(t01 + i), vld1q_f32(pt2 + i));
                        vlr = vfmaq_f32(vlr, rp, vld1q_f32(g_f_stl[0] + i));
                        vlg = vfmaq_f32(vlg, rp, vld1q_f32(g_f_stl[1] + i));
                        vlb = vfmaq_f32(vlb, rp, vld1q_f32(g_f_stl[2] + i));
                    }
                    finalize_lut33_rgb(vaddvq_f32(vlr), vaddvq_f32(vlg), vaddvq_f32(vlb), g_lut33_q15 + idx);
                }
            }
        }
    }
#endif
}

static uint64_t hash_stock_pack(void) {
    const uint8_t *p = (const uint8_t *)&g_pack;
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < sizeof(g_pack); i++) {
        h ^= (uint64_t)p[i];
        h *= 1099511628211ULL;
    }
    return h;
}
static void make_cache_path(char out[64], uint64_t h) {
    static const char H[] = "0123456789abcdef";
    const char *pre = "/tmp/phf_cache_";
    int k = 0;
    while (pre[k]) { out[k] = pre[k]; k++; }
    for (int i = 15; i >= 0; i--) out[k++] = H[(h >> (i * 4)) & 0xfu];
    out[k++] = '.'; out[k++] = 'b'; out[k++] = 'i'; out[k++] = 'n'; out[k] = '\0';
}
static int read_exact(int fd, void *buf, size_t len) {
    size_t got = 0;
    while (got < len) {
        int64_t n = sys_read(fd, (uint8_t *)buf + got, len - got);
        if (n <= 0) return 0;
        got += (size_t)n;
    }
    return 1;
}
static int write_exact(int fd, const void *buf, size_t len) {
    size_t put = 0;
    while (put < len) {
        int64_t n = sys_write(fd, (const uint8_t *)buf + put, len - put);
        if (n <= 0) return 0;
        put += (size_t)n;
    }
    return 1;
}

static void init_looklab_tables(void *thr_stack) {
    /* 0. Fast /tmp (RAM tmpfs) cache check!
     *    - Grain tile (/tmp/phf_grain_v1.bin) is stock-independent: built once per boot, reused across ALL rolls!
     *    - When v2 PHF already delivered pre-baked g_lut33_q15, skip 81-band LUT build completely (~1 ms cold!).
     *    - Legacy v1 PHF / builtin falls back to per-stock /tmp/phf_cache_<hash>.bin + factorized NEON build. */
    const uint64_t phf_hash = hash_stock_pack();
    char cache_path[64];
    make_cache_path(cache_path, phf_hash);
    int lut_ready = g_lut33_prebaked;
    int hd_ready = 0;
    int grain_ready = 0;

    /* Try stock-independent grain cache first */
    {
        int gfd = (int)sys_openat("/tmp/phf_grain_v1.bin", O_RDONLY, 0);
        if (gfd >= 0) {
            uint64_t ghdr = 0;
            if (read_exact(gfd, &ghdr, sizeof(ghdr)) && ghdr == 0x5048475241494e31ULL &&
                read_exact(gfd, g_grain_f16, sizeof(g_grain_f16))) {
                grain_ready = 1;
            }
            sys_close(gfd);
        }
    }
    /* If LUT was not pre-baked in v2 PHF, check legacy per-stock /tmp/phf_cache_<hash>.bin */
    if (!lut_ready) {
        int cfd = (int)sys_openat(cache_path, O_RDONLY, 0);
        if (cfd >= 0) {
            uint64_t hdr[2] = { 0, 0 };
            if (read_exact(cfd, hdr, sizeof(hdr)) && hdr[0] == 0x504843314c555431ULL && hdr[1] == phf_hash &&
                read_exact(cfd, g_hd_lut, sizeof(g_hd_lut)) &&
                read_exact(cfd, g_grain_f16, sizeof(g_grain_f16)) &&
                read_exact(cfd, g_lut33_q15, sizeof(g_lut33_q15))) {
                lut_ready = 1;
                hd_ready = 1;
                grain_ready = 1;
            }
            sys_close(cfd);
        }
    }

    /* 1. Exact LookLab 4096-entry 1D H-D LUT (<0.5 ms) */
    if (!hd_ready) {
    for (int i = 0; i < 4096; i++) {
        float rel = ll_pow2f((float)((i >> 8) - 10)) * (1.0f + (float)(i & 255) * (1.0f / 256.0f));
        float logE = ll_log10f(rel);
        g_hd_lut[0][i] = interp_hd_curve(g_pack.neg_lx, g_pack.neg_dc, 129, logE, 0) - g_pack.neg_mid_dens[0];
        g_hd_lut[1][i] = interp_hd_curve(g_pack.neg_lx, g_pack.neg_dc, 129, logE, 1) - g_pack.neg_mid_dens[1];
        g_hd_lut[2][i] = interp_hd_curve(g_pack.neg_lx, g_pack.neg_dc, 129, logE, 2) - g_pack.neg_mid_dens[2];
    }
    }

    /* 2. Exact LookLab GRAIN_ENV_LUT[256] */
    for (int i = 0; i < 256; i++) {
        float dn = (float)i / 255.0f;
        float v = dn * (1.0f - 0.5f * dn);
        g_grain_env[i] = ll_sqrtf(v > 0.01f ? v : 0.01f);
    }

    /* 3. Exact LookLab Core MTF Gaussian kernels at 5184px (scale = 5184/1400 = 3.70286) */
    const float sig_core[3] = { 0.85f * (5184.0f / 1400.0f), 0.55f * (5184.0f / 1400.0f), 0.35f * (5184.0f / 1400.0f) };
    for (int c = 0; c < 3; c++) {
        int rad = g_mtf_rad[c];
        float inv2s2 = 1.0f / (2.0f * sig_core[c] * sig_core[c]);
        float sum = 1.0f;
        g_mtf_ker[c][0] = 1.0f;
        for (int k = 1; k <= rad; k++) {
            float v = ll_expf(-(float)(k * k) * inv2s2);
            g_mtf_ker[c][k] = v;
            sum += 2.0f * v;
        }
        for (int k = 0; k <= rad; k++) g_mtf_ker[c][k] /= sum;
    }
#if defined(OPT_ALG_A) || defined(OPT_ALG_C)
    /* Half-res (2592px) MTF kernels compensating 2x2 downsample + bilinear upsample variance (~0.50 px^2):
     *   R: sqrt((3.1474^2 - 0.50)/4) = 1.5335 (rad=4)
     *   G: sqrt((2.0366^2 - 0.50)/4) = 0.9550 (rad=3)
     *   B: sqrt((1.2960^2 - 0.50)/4) = 0.5431 (rad=2, used by Alg C) */
    const float sig_half[3] = { 1.5335f, 0.9550f, 0.5431f };
    for (int c = 0; c < 3; c++) {
        int rad = g_mtf_rad_h[c];
        float inv2s2 = 1.0f / (2.0f * sig_half[c] * sig_half[c]);
        float sum = 1.0f;
        g_mtf_ker_h[c][0] = 1.0f;
        for (int k = 1; k <= rad; k++) {
            float v = ll_expf(-(float)(k * k) * inv2s2);
            g_mtf_ker_h[c][k] = v;
            sum += 2.0f * v;
        }
        for (int k = 0; k <= rad; k++) g_mtf_ker_h[c][k] /= sum;
    }
#endif

    /* 4. Exact 4x Physical-Scale 256x256 Toroidal Dye-Cloud Grain Tile (stock-independent; cached once per boot!) */
    if (!grain_ready) {
    const size_t g_bytes = GRAIN_N * GRAIN_N * sizeof(float);
    float *base = (float *)sys_mmap(NULL, g_bytes * 3, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    float *tmp  = base + GRAIN_N * GRAIN_N;
    float *raw  = tmp  + GRAIN_N * GRAIN_N;

    uint32_t s = 42u * 1664525u + 1013904223u;
    for (int i = 0; i < GRAIN_N * GRAIN_N; i++) {
        s = s * 1664525u + 1013904223u; uint32_t a = s >> 16;
        s = s * 1664525u + 1013904223u; uint32_t b = s >> 16;
        s = s * 1664525u + 1013904223u; uint32_t c = s >> 16;
        base[i] = ((float)(a + b + c) - 98302.5f) * 3.0517578125e-5f;
    }
    /* Pre-compensate 4x bilinear upsample variance (sigma_bi ≈ 0.41):
     * sqrt([0.60, 0.72, 0.96]^2 - 0.41^2) = [0.44, 0.59, 0.87] -> exact LookLab PSD! */
    const float sigmas[3] = { 0.44f, 0.59f, 0.87f };
    for (int ch = 0; ch < 3; ch++) {
        for (int i = 0; i < GRAIN_N * GRAIN_N; i++) {
            s = s * 1664525u + 1013904223u; uint32_t a = s >> 16;
            s = s * 1664525u + 1013904223u; uint32_t b = s >> 16;
            s = s * 1664525u + 1013904223u; uint32_t c = s >> 16;
            float rg = ((float)(a + b + c) - 98302.5f) * 3.0517578125e-5f;
            raw[i] = 0.62f * base[i] + 0.38f * rg;
        }
        float sig = sigmas[ch];
        int rad = (int)(sig * 3.0f + 0.999f); if (rad < 1) rad = 1;
        float ker[16]; float sum = 0.0f;
        for (int k = -rad; k <= rad; k++) {
            float v = ll_expf(-(float)(k * k) / (2.0f * sig * sig));
            ker[k + rad] = v; sum += v;
        }
        for (int k = 0; k <= 2 * rad; k++) ker[k] /= sum;
        for (int y = 0; y < GRAIN_N; y++) {
            int r = y * GRAIN_N;
            for (int x = 0; x < GRAIN_N; x++) {
                float acc = 0.0f;
                for (int k = -rad; k <= rad; k++) acc += raw[r + ((x + k) & GRAIN_MASK)] * ker[k + rad];
                tmp[r + x] = acc;
            }
        }
        for (int y = 0; y < GRAIN_N; y++) {
            for (int x = 0; x < GRAIN_N; x++) {
                float acc = 0.0f;
                for (int k = -rad; k <= rad; k++) acc += tmp[(((y + k) & GRAIN_MASK) * GRAIN_N) + x] * ker[k + rad];
                raw[y * GRAIN_N + x] = acc;
            }
        }
        /* Normalize to exact unit variance AFTER 4x bilinear upsampling!
         * Average squared value across all 4x4 sub-texel bilinear weights:
         * E[v^2] = sum_{dx,dy in {0,.25,.5,.75}} E[( (1-dx)(1-dy)v00 + dx(1-dy)v01 + ... )^2] / 16 */
        double sq_bi = 0.0;
        for (int y = 0; y < GRAIN_N; y++) {
            int r0 = y * GRAIN_N, r1 = ((y + 1) & GRAIN_MASK) * GRAIN_N;
            for (int x = 0; x < GRAIN_N; x++) {
                int x1 = (x + 1) & GRAIN_MASK;
                float v00 = raw[r0 + x], v01 = raw[r0 + x1];
                float v10 = raw[r1 + x], v11 = raw[r1 + x1];
                /* Mean of 4x4 bilinear cell equals 0.25*(v00+v01+v10+v11) -> matches 1296 viewing std!
                 * Wait: normalize on 0.25-step bilinear samples (or 4x4 cell mean? Let's match exact LookLab
                 * 1296px std = 1.000 -> normalize by post-4x4-box-mean std? No! On 1296x972, LookLab grain
                 * has std=1.000 at 1296px, and 1 cell in 4x-bilinear IS 1 pixel at 1296px!
                 * Compute variance of the 4x4 average of bilinear samples so 1296px view has EXACT std=1.000!) */
                float cell_avg = 0.25f * (v00 + v01 + v10 + v11); /* exact mean over bilinear [0..1)^2 */
                sq_bi += (double)cell_avg * (double)cell_avg;
            }
        }
        float std_1296 = ll_sqrtf((float)(sq_bi / (double)(GRAIN_N * GRAIN_N)));
        float inv_std = 1.00f / (std_1296 > 1e-4f ? std_1296 : 1e-4f);
        for (int i = 0; i < GRAIN_N * GRAIN_N; i++) raw[i] *= inv_std;
        pack_f32_to_f16(raw, g_grain_f16[ch], GRAIN_N * GRAIN_N);
    }
    sys_munmap(base, g_bytes * 3);
    {
        int gfd = (int)sys_openat("/tmp/phf_grain_v1.bin", O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (gfd >= 0) {
            uint64_t ghdr = 0x5048475241494e31ULL;
            write_exact(gfd, &ghdr, sizeof(ghdr));
            write_exact(gfd, g_grain_f16, sizeof(g_grain_f16));
            sys_close(gfd);
        }
    }
    } /* end if (!grain_ready) */

    /* 5. Exact 81-band LUT_N^3 Stage 3 Optical Enlarger Paper Print LUT (skipped when v2 PHF pre-baked!) */
    if (!lut_ready) {
#ifndef OPT_ALG_B
    if (g_pack.kind != 1) prepare_lut33_factor_tables();
#endif
    struct lut_build_arg a0 = { 0, (LUT_N + 1) / 2 }, a1 = { (LUT_N + 1) / 2, LUT_N };
    volatile int32_t done = 0;
    int64_t tid = a64_spawn(lut33_build_worker, &a1, (uint8_t *)thr_stack + 128 * 1024, &done);
    lut33_build_worker(&a0);
    if (tid > 0) a64_join(&done);
    else lut33_build_worker(&a1);

    /* Persist baked stock tables into /tmp (RAM tmpfs) for <1 ms subsequent shots on legacy v1 roll! */
    {
        int cfd = (int)sys_openat(cache_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (cfd >= 0) {
            uint64_t hdr[2] = { 0x504843314c555431ULL, phf_hash };
            write_exact(cfd, hdr, sizeof(hdr));
            write_exact(cfd, g_hd_lut, sizeof(g_hd_lut));
            write_exact(cfd, g_grain_f16, sizeof(g_grain_f16));
            write_exact(cfd, g_lut33_q15, sizeof(g_lut33_q15));
            sys_close(cfd);
        }
    }
    } /* end if (!lut_ready) */

#ifdef OPT_ALG_C
    /* 5B. Pre-bake RGB16 33^3 LUT -> exact YCbCr_Q7 (uint16_t 0..32640, 1/128-LSB precision, < 1ms!):
     *     YCbCr is a linear transform of RGB, so M*(sum w_i*V_i) == sum w_i*(M*V_i).
     *     Eliminates 100% of per-pixel 64-bit scalar YCbCr multiplies in stage23_half_and_fuse20! */
    for (int i = 0; i < LUT_N * LUT_N * LUT_N; i++) {
        uint16_t *p = g_lut33_q15 + i * 4;
        int64_t r = p[0], g = p[1], b = p[2];
        int64_t y  = (r * 19519LL + g * 38319LL + b *  7442LL + (1LL << 15)) >> 16;
        int64_t cb = ((128LL << 23) - 11015LL * r - 21625LL * g + 32640LL * b + (1LL << 15)) >> 16;
        int64_t cr = ((128LL << 23) + 32640LL * r - 27332LL * g -  5308LL * b + (1LL << 15)) >> 16;
        if (y  < 0) y  = 0; else if (y  > 32640) y  = 32640;
        if (cb < 0) cb = 0; else if (cb > 32640) cb = 32640;
        if (cr < 0) cr = 0; else if (cr > 32640) cr = 32640;
        p[0] = (uint16_t)y;
        p[1] = (uint16_t)cb;
        p[2] = (uint16_t)cr;
        p[3] = 0;
    }
#endif

    /* 6. Precompute X bilinear lookup tables for Halation (260) and Q4 (1296) */
    const float hx_scale = (float)HAL_W / (float)OUT_W;
    for (int x = 0; x < OUT_W; x++) {
        float fhx = ((float)x + 0.5f) * hx_scale - 0.5f;
        if (fhx < 0.0f) fhx = 0.0f; else if (fhx > (float)(HAL_W - 1)) fhx = (float)(HAL_W - 1);
        int h0 = (int)fhx, h1 = (h0 + 1 < HAL_W) ? h0 + 1 : h0;
        g_hx0[x] = (uint16_t)h0; g_hx1[x] = (uint16_t)h1; g_thx[x] = fhx - (float)h0;
#ifdef OPT_ALG_C
        if (!(x & 1)) {
            g_hal_frac[x / 2] = g_thx[x];
            g_hal_blocks[x / 8] |= (1u << (h0 / HAL_BLOCK)) | (1u << (h1 / HAL_BLOCK));
            int delta = h0 - g_hx0[x & ~7];
            for (int i = 0; i < 4; i++)
                g_hal_indices[x / 8][(x / 2 % 4)*4 + i] = (uint8_t)(delta*4 + i);
        }
#endif

        float fx4 = ((float)x + 0.5f) * 0.25f - 0.5f;
        if (fx4 < 0.0f) fx4 = 0.0f; else if (fx4 > (float)(Q4_W - 1)) fx4 = (float)(Q4_W - 1);
        int x0 = (int)fx4, x1 = (x0 + 1 < Q4_W) ? x0 + 1 : x0;
        g_x40[x] = (uint16_t)x0; g_x41[x] = (uint16_t)x1; g_tx4[x] = fx4 - (float)x0;
    }
}

/* ============================================================================
 * 2. Exact LookLab `recoverRawHighlights()` (raw-highlights.ts:9-100)
 * ============================================================================ */
static inline int hi_pair_idx(int c, int ref) { return c * 2 + (ref > c ? ref - 1 : ref); }

static inline void recover_hl_pixel(float *cr, float *cg, float *cb, float g_peak, float gx_f, float gy_f) {
    float r = *cr, g = *cg, b = *cb;
    if (r <= 0.985f && g_peak <= 0.985f && b <= 0.985f) return;

    float g_low = 2.0f * g - g_peak;
    /* secondColour = median(r, g_low, b) */
    float m1 = r < g_low ? r : g_low;
    float m2 = r < b ? r : b;
    float m3 = g_low < b ? g_low : b;
    float second = m1 > m2 ? m1 : m2; if (m3 > second) second = m3;

    float amb = smoothstep_f(0.92f, 0.992f, second);
    float cval[3] = { r, g, b };
    float clipL[3] = { r, g_peak, b };
    float cw[3] = {
        smoothstep_f(0.985f, 0.998f, r),
        0.5f * (smoothstep_f(0.985f, 0.998f, g_peak) + smoothstep_f(0.985f, 0.998f, g_low)),
        smoothstep_f(0.985f, 0.998f, b)
    };
    float extra[3] = { 0.0f, 0.0f, 0.0f };

    /* Single-channel highlight reconstruction via local unsaturated color ratios */
    if (amb < 1.0f) {
        if (gx_f < 0.0f) gx_f = 0.0f; else if (gx_f > (float)(HI_GW - 1)) gx_f = (float)(HI_GW - 1);
        if (gy_f < 0.0f) gy_f = 0.0f; else if (gy_f > (float)(HI_GH - 1)) gy_f = (float)(HI_GH - 1);
        int x0 = (int)gx_f, y0 = (int)gy_f;
        int x1 = (x0 + 1 < HI_GW) ? x0 + 1 : x0;
        int y1 = (y0 + 1 < HI_GH) ? y0 + 1 : y0;
        float dx = gx_f - (float)x0, dy = gy_f - (float)y0;
        float bw[4] = { (1.0f-dy)*(1.0f-dx), (1.0f-dy)*dx, dy*(1.0f-dx), dy*dx };
        int idx00 = y0 * HI_GW + x0, idx01 = y0 * HI_GW + x1, idx10 = y1 * HI_GW + x0, idx11 = y1 * HI_GW + x1;

        for (int c = 0; c < 3; c++) {
            if (clipL[c] <= 0.985f) continue;
            float acc = 0.0f, wsum = 0.0f;
            for (int ref = 0; ref < 3; ref++) {
                if (ref == c) continue;
                float bv = cval[ref];
                float wt = bv * smoothstep_f(0.02f, 0.08f, bv) * (1.0f - smoothstep_f(0.965f, 0.998f, clipL[ref]));
                if (wt <= 0.0f) continue;
                const float *rat = g_hi_ratio[hi_pair_idx(c, ref)];
                float rv[4] = { rat[idx00], rat[idx01], rat[idx10], rat[idx11] };
                for (int k = 0; k < 4; k++) {
                    if (rv[k] > 0.0f) { acc += wt * bw[k] * rv[k] * bv; wsum += wt * bw[k]; }
                }
            }
            if (wsum > 0.0f) {
                float est = acc / wsum; if (est > 4.0f) est = 4.0f;
                float add = est - cval[c]; if (add < 0.0f) add = 0.0f;
                extra[c] = add * cw[c] * (1.0f - amb);
            }
        }
    }

    /* Multi-channel saturated highlights fade smoothly toward pure scene illuminant white! */
    if (amb > 0.0f) {
        float wr = cval[0] * g_wb[0], wg = cval[1] * g_wb[1], wb = cval[2] * g_wb[2];
        float white = wr > wg ? wr : wg; if (wb > white) white = wb;
        for (int c = 0; c < 3; c++) {
            float diff = white / g_wb[c] - cval[c];
            if (diff > 0.0f) cval[c] += amb * cw[c] * diff;
        }
    }
    *cr = cval[0] + extra[0];
    *cg = cval[1] + extra[1];
    *cb = cval[2] + extra[2];
}

/* ============================================================================
 * 3. Fast Cached-RAM Separable Gaussian & Box Blurs + Pass 1 Pyramids
 * ============================================================================ */
static inline void transpose4(float32x4_t a, float32x4_t b, float32x4_t c, float32x4_t d,
                              float32x4_t *out) {
    float32x4x2_t ab = vtrnq_f32(a, b), cd = vtrnq_f32(c, d);
    uint64x2_t a0 = vreinterpretq_u64_f32(ab.val[0]), b0 = vreinterpretq_u64_f32(cd.val[0]);
    uint64x2_t a1 = vreinterpretq_u64_f32(ab.val[1]), b1 = vreinterpretq_u64_f32(cd.val[1]);
    out[0] = vreinterpretq_f32_u64(vzip1q_u64(a0, b0));
    out[1] = vreinterpretq_f32_u64(vzip1q_u64(a1, b1));
    out[2] = vreinterpretq_f32_u64(vzip2q_u64(a0, b0));
    out[3] = vreinterpretq_f32_u64(vzip2q_u64(a1, b1));
}

#ifdef OPT_PASS1_2C
/* ---- OPT 1: 2-Core Parallel + NEON Separable Gaussian & Box Blurs ---- */
static void *g_p1_stack = NULL;

static void parallel_pass1(thr_fn_t fn, void *top, void *bottom) {
    volatile int32_t done = 0;
    int64_t tid = g_p1_stack ? a64_spawn(fn, bottom, (uint8_t *)g_p1_stack + 128 * 1024, &done) : -1;
    fn(top);
    if (tid > 0) a64_join(&done);
    else fn(bottom);
}

/* Compute both Gaussian lobes together. Horizontal scratch fits the two
 * existing float planes. Finish all horizontal reads before replacing
 * the source with its blurred skirt in the vertical pass. */
struct mtf4_arg {
    float *core, *skirt;
    float kc[7], ks[7];
    int c, y0, y1;
};
static void mtf4_kernel(float *ker, int radius, float sigma) {
    float sum = 1.0f;
    ker[0] = 1.0f;
    float inv = 1.0f / (2.0f * sigma * sigma);
    for (int i = 1; i <= radius; i++) {
        ker[i] = ll_expf(-(float)(i * i) * inv);
        sum += 2.0f * ker[i];
    }
    for (int i = 0; i <= radius; i++) ker[i] /= sum;
}

static inline __attribute__((always_inline)) void mtf4_horizontal(
        const float *row, float *core, float *skirt, const float *kc, const float *ks, int rc, int rs) {
    for (int x = 0; x < Q4_W; x += 4) {
        float32x4_t center = vld1q_f32(row + x);
        float32x4_t a = vmulq_n_f32(center, kc[0]), b = vmulq_n_f32(center, ks[0]);
        for (int k = 1; k <= rs; k++) {
            float32x4_t sum = vaddq_f32(vld1q_f32(row + x - k), vld1q_f32(row + x + k));
            if (k <= rc) a = vfmaq_n_f32(a, sum, kc[k]);
            b = vfmaq_n_f32(b, sum, ks[k]);
        }
        vst1q_f32(core + x, a);
        vst1q_f32(skirt + x, b);
    }
}

static HOT_O3 void mtf4_h_worker(void *arg) {
    const struct mtf4_arg *a = arg;
    float padded[Q4_W + 16] __attribute__((aligned(64)));
    float *row = padded + 8;
    for (int y = a->y0; y < a->y1; ++y) {
        int pos = y * Q4_W;
        unpack_f16_to_f32(g_mtf_skirt[a->c] + pos, row, Q4_W);
        for (int k = 1; k <= 6; ++k) {
            row[-k] = row[0];
            row[Q4_W - 1 + k] = row[Q4_W - 1];
        }
        float *core = a->core + pos, *skirt = a->skirt + pos;
        if (a->c == 0) mtf4_horizontal(row, core, skirt, a->kc, a->ks, 3, 6);
        else if (a->c == 1) mtf4_horizontal(row, core, skirt, a->kc, a->ks, 2, 4);
        else mtf4_horizontal(row, core, skirt, a->kc, a->ks, 1, 3);
    }
}

static inline __attribute__((always_inline)) float32x4x2_t mtf4_vertical_pair(
        const float *plane, const int *rows, int x, const float *kernel, int radius) {
    float32x4_t v[14];
    #pragma GCC unroll 14
    for (int k = -radius; k <= radius + 1; ++k)
        v[6 + k] = vld1q_f32(plane + rows[k] + x);
    float32x4_t a = vmulq_n_f32(v[6], kernel[0]), b = vmulq_n_f32(v[7], kernel[0]);
    #pragma GCC unroll 6
    for (int k = 1; k <= radius; ++k) {
        a = vfmaq_n_f32(a, vaddq_f32(v[6-k], v[6+k]), kernel[k]);
        b = vfmaq_n_f32(b, vaddq_f32(v[7-k], v[7+k]), kernel[k]);
    }
    return (float32x4x2_t){{a, b}};
}

enum { MTF4_TILE = 216 };
_Static_assert(Q4_W % MTF4_TILE == 0 && Q4_H % 4 == 0, "quarter MTF pairs");

static inline __attribute__((always_inline)) void mtf4_finish(
        const struct mtf4_arg *a, const int *rows, int rc, int rs, int start) {
    uint16_t *skirt = g_mtf_skirt[a->c] + rows[0], *post = g_adj_comb[a->c] + rows[0];
    for (int x = start; x < start + MTF4_TILE; x += 4) {
        float32x4x2_t core = mtf4_vertical_pair(a->core, rows, x, a->kc, rc);
        float32x4x2_t wide = mtf4_vertical_pair(a->skirt, rows, x, a->ks, rs);
        /* The old intermediate core frame was FP16. Round here too.
         * The 18% contribution uses the full-precision skirt. */
        #pragma GCC unroll 2
        for (int i = 0; i < 2; ++i) {
            float32x4_t c = vcvt_f32_f16(vcvt_f16_f32(core.val[i]));
            float32x4_t v = vfmaq_n_f32(vmulq_n_f32(c, 0.82f), wide.val[i], 0.18f);
            vst1_u16(skirt + i * Q4_W + x, vreinterpret_u16_f16(vcvt_f16_f32(wide.val[i])));
            vst1_u16(post + i * Q4_W + x, vreinterpret_u16_f16(vcvt_f16_f32(v)));
        }
    }
}
static HOT_O3 void mtf4_v_worker(void *arg) {
    const struct mtf4_arg *a = arg;
    int offsets[Q4_H + 12];
    for (int y = a->y0 - 6; y < a->y1 + 6; ++y)
        offsets[6 + y] = (y < 0 ? 0 : y >= Q4_H ? Q4_H - 1 : y) * Q4_W;
    for (int x = 0; x < Q4_W; x += MTF4_TILE) {
        for (int y = a->y0; y < a->y1; y += 2) {
            int *rows = offsets + 6 + y;
            if (a->c == 0) mtf4_finish(a, rows, 3, 6, x);
            else if (a->c == 1) mtf4_finish(a, rows, 2, 4, x);
            else mtf4_finish(a, rows, 1, 3, x);
        }
    }
}

struct bblur_arg { const float *src; float *dst; int w, h, r, s0, s1; float inv; };

/* Each vector lane follows a separate scanline. Keep the original order of
 * additions, including acc += (enter - leave), across all three box passes. */
static HOT_O3 void bblur_h_worker(void *arg) {
    struct bblur_arg *a = (struct bblur_arg *)arg;
    const int w = a->w, r = a->r;
    const float inv = a->inv;
    int y = a->s0;
    /* Only the 1296- and 648-wide Eberhard grids use this filter. */
    float32x4_t buf[Q4_W + 2 * 12 + 1];
    float32x4_t *col = buf + 12;
    for (; y + 4 <= a->s1 && r <= 12 && w <= Q4_W && !(w & 3); y += 4) {
        const float *s = a->src + y * w;
        float *d = a->dst + y * w;
        for (int x = 0; x < w; x += 4) {
            transpose4(vld1q_f32(s + x), vld1q_f32(s + w + x),
                       vld1q_f32(s + 2*w + x), vld1q_f32(s + 3*w + x), col + x);
        }
        float32x4_t sum = vmulq_n_f32(col[0], (float)(r + 1));
        for (int i = 1; i <= r; i++) {
            col[-i] = col[0];
            sum = vaddq_f32(sum, col[i]);
        }
        for (int i = 0; i <= r; i++) col[w + i] = col[w - 1];
        for (int x = 0; x < w; x += 4) {
            float32x4_t v[4], rows[4];
            for (int i = 0; i < 4; i++) {
                v[i] = vmulq_n_f32(sum, inv);
                sum = vaddq_f32(sum, vsubq_f32(col[x + i + r + 1], col[x + i - r]));
            }
            transpose4(v[0], v[1], v[2], v[3], rows);
            for (int i = 0; i < 4; i++) vst1q_f32(d + x + i*w, rows[i]);
        }
    }
    for (; y < a->s1; y++) {
        const float *sr = a->src + y * w;
        float *dr = a->dst + y * w;
        float first = sr[0], last = sr[w - 1];
        float acc = first * (float)(r + 1);
        for (int x = 1; x <= r; x++) acc += sr[x < w ? x : w - 1];
        for (int x = 0; x < w; x++) {
            dr[x] = acc * inv;
            int ax = x + r + 1, sx = x - r;
            acc += (ax < w ? sr[ax] : last) - (sx >= 0 ? sr[sx] : first);
        }
    }
}
static HOT_O3 void bblur_v_worker(void *arg) {
    struct bblur_arg *a = (struct bblur_arg *)arg;
    const int w = a->w, h = a->h, r = a->r, x0 = a->s0, x1 = a->s1;
    const int nx = x1 - x0;
    const float inv = a->inv;
    float acc_row[Q4_W];
    const float32x4_t vinv = vdupq_n_f32(inv);
    float fmul = (float)(r + 1);
    for (int i = 0; i < nx; i++) acc_row[i] = a->src[x0 + i] * fmul;
    for (int y = 1; y <= r; y++) {
        const float *sr = a->src + (y < h ? y : h - 1) * w + x0;
        int i = 0;
        for (; i + 4 <= nx; i += 4) vst1q_f32(acc_row + i, vaddq_f32(vld1q_f32(acc_row + i), vld1q_f32(sr + i)));
        for (; i < nx; i++) acc_row[i] += sr[i];
    }
    int last_row = (h - 1) * w;
    for (int y = 0; y < h; y++) {
        float *dr = a->dst + y * w + x0;
        int ay = y + r + 1, sy = y - r;
        const float *ar = a->src + (ay < h ? ay * w : last_row) + x0;
        const float *sr = a->src + (sy >= 0 ? sy * w : 0) + x0;
        int i = 0;
        for (; i + 4 <= nx; i += 4) {
            float32x4_t v = vld1q_f32(acc_row + i);
            vst1q_f32(dr + i, vmulq_f32(v, vinv));
            vst1q_f32(acc_row + i, vsubq_f32(vaddq_f32(v, vld1q_f32(ar + i)), vld1q_f32(sr + i)));
        }
        for (; i < nx; i++) {
            float v = acc_row[i];
            dr[i] = v * inv;
            acc_row[i] = v + ar[i] - sr[i];
        }
    }
}
static HOT_O3 void box_blur_1ch(const float *src, float *tmp, float *dst, int w, int h, int r) {
    if (r <= 0) { if (dst != src) memcpy(dst, src, (size_t)w * h * sizeof(float)); return; }
    float inv = 1.0f / (float)(2 * r + 1);
    int mid_y = h / 2;
    struct bblur_arg h0 = { src, tmp, w, h, r, 0, mid_y, inv };
    struct bblur_arg h1 = { src, tmp, w, h, r, mid_y, h, inv };
    parallel_pass1(bblur_h_worker, &h0, &h1);

    int mid_x = (w / 2) & ~3;
    struct bblur_arg v0 = { tmp, dst, w, h, r, 0, mid_x, inv };
    struct bblur_arg v1 = { tmp, dst, w, h, r, mid_x, w, inv };
    parallel_pass1(bblur_v_worker, &v0, &v1);
}
#else
static HOT_O3 void gauss_blur_1ch(const float *src, float *tmp, float *dst, int w, int h, float sigma) {
    if (sigma < 0.25f) { if (dst != src) memcpy(dst, src, (size_t)w * h * sizeof(float)); return; }
    int rad = (int)(sigma * 2.6f + 0.999f);
    if (rad < 1) rad = 1; else if (rad > 12) rad = 12;
    float ker[13]; float sum = 1.0f; ker[0] = 1.0f;
    float inv2s2 = 1.0f / (2.0f * sigma * sigma);
    for (int k = 1; k <= rad; k++) { float v = ll_expf(-(float)(k * k) * inv2s2); ker[k] = v; sum += 2.0f * v; }
    for (int k = 0; k <= rad; k++) ker[k] /= sum;

    for (int y = 0; y < h; y++) {
        const float *sr = src + y * w; float *dr = tmp + y * w;
        for (int x = 0; x < w; x++) {
            float acc = sr[x] * ker[0];
            if (x >= rad && x < w - rad) {
                for (int k = 1; k <= rad; k++) acc += (sr[x - k] + sr[x + k]) * ker[k];
            } else {
                for (int k = 1; k <= rad; k++) {
                    int xm = x - k < 0 ? 0 : x - k;
                    int xp = x + k >= w ? w - 1 : x + k;
                    acc += (sr[xm] + sr[xp]) * ker[k];
                }
            }
            dr[x] = acc;
        }
    }
    for (int y = 0; y < h; y++) {
        float *dr = dst + y * w;
        const float *r0 = tmp + y * w;
        for (int x = 0; x < w; x++) dr[x] = r0[x] * ker[0];
        for (int k = 1; k <= rad; k++) {
            int ym = y - k < 0 ? 0 : y - k;
            int yp = y + k >= h ? h - 1 : y + k;
            const float *rm = tmp + ym * w, *rp = tmp + yp * w;
            float wk = ker[k];
            int x = 0;
            float32x4_t vwk = vdupq_n_f32(wk);
            for (; x + 4 <= w; x += 4) {
                float32x4_t a = vld1q_f32(dr + x);
                a = vfmaq_f32(a, vwk, vaddq_f32(vld1q_f32(rm + x), vld1q_f32(rp + x)));
                vst1q_f32(dr + x, a);
            }
            for (; x < w; x++) dr[x] += (rm[x] + rp[x]) * wk;
        }
    }
}

static HOT_O3 void box_blur_1ch(const float *src, float *tmp, float *dst, int w, int h, int r) {
    if (r <= 0) { if (dst != src) memcpy(dst, src, (size_t)w * h * sizeof(float)); return; }
    float inv = 1.0f / (float)(2 * r + 1);
    for (int y = 0; y < h; y++) {
        const float *sr = src + y * w; float *dr = tmp + y * w;
        float first = sr[0], last = sr[w - 1];
        float acc = first * (float)(r + 1);
        for (int x = 1; x <= r; x++) acc += sr[x < w ? x : w - 1];
        for (int x = 0; x < w; x++) {
            dr[x] = acc * inv;
            int ax = x + r + 1, sx = x - r;
            acc += (ax < w ? sr[ax] : last) - (sx >= 0 ? sr[sx] : first);
        }
    }
    static float acc_row[Q4_W];
    for (int x = 0; x < w; x++) acc_row[x] = tmp[x] * (float)(r + 1);
    for (int y = 1; y <= r; y++) {
        const float *sr = tmp + (y < h ? y : h - 1) * w;
        for (int x = 0; x < w; x++) acc_row[x] += sr[x];
    }
    int last_row = (h - 1) * w;
    for (int y = 0; y < h; y++) {
        float *dr = dst + y * w;
        int ay = y + r + 1, sy = y - r;
        const float *ar = tmp + (ay < h ? ay * w : last_row);
        const float *sr = tmp + (sy >= 0 ? sy * w : 0);
        for (int x = 0; x < w; x++) {
            float v = acc_row[x];
            dr[x] = v * inv;
            acc_row[x] = v + ar[x] - sr[x];
        }
    }
}
#endif

static void blur_box3_inplace(float *buf, float *tmp, int w, int h, float sigma) {
    float w_ideal = ll_sqrtf(4.0f * sigma * sigma + 1.0f);
    int wl = (int)w_ideal; if ((wl & 1) == 0) wl--;
    if (wl < 1) wl = 1;
    int wu = wl + 2;
    float m_ideal = (12.0f * sigma * sigma - (float)(3 * wl * wl + 12 * wl + 9)) / (float)(-4 * wl - 4);
    int m = (int)(m_ideal + 0.5f); if (m < 0) m = 0; else if (m > 3) m = 3;
    int r0 = ((m > 0 ? wl : wu) - 1) >> 1;
    int r1 = ((m > 1 ? wl : wu) - 1) >> 1;
    int r2 = ((m > 2 ? wl : wu) - 1) >> 1;
    box_blur_1ch(buf, tmp, buf, w, h, r0);
    box_blur_1ch(buf, tmp, buf, w, h, r1);
    box_blur_1ch(buf, tmp, buf, w, h, r2);
}

static void shellsort_f32(float *a, int n) {
    for (int gap = n >> 1; gap > 0; gap >>= 1) {
        for (int i = gap; i < n; i++) {
            float v = a[i]; int j = i;
            while (j >= gap && a[j - gap] > v) { a[j] = a[j - gap]; j -= gap; }
            a[j] = v;
        }
    }
}

/* One bit per 20-pixel destination block. A zero bit means the entire
 * horizontal footprint is black, including the clamped left/right edges. */
#define HAL_PAD 20
#define HAL_PITCH (HAL_W + 2 * HAL_PAD)
_Static_assert(HAL_W % HAL_BLOCK == 0 && HAL_W / HAL_BLOCK <= 16, "halation mask");
struct hal_conv_arg {
    int y0, y1, rad, kw;
    const float *ker, *sR, *sG, *sB;
    const uint16_t *active;
};
static HOT_O3 void hal_conv_worker(void *arg) {
    const struct hal_conv_arg *a = arg;
    const int rad = a->rad, kw = a->kw;
    for (int y = a->y0; y < a->y1; y++) {
        unsigned live = 0;
        for (int ky = -rad; ky <= rad; ky++) {
            int yy = y + ky;
            if (yy >= 0 && yy < HAL_H) live |= a->active[yy];
        }
#ifdef OPT_ALG_C
        g_hal_live[y] = live;
#endif
        for (int x = 0; x < HAL_W; x += HAL_BLOCK) {
            unsigned bit = 1u << (x / HAL_BLOCK);
            float32x4_t r[5] = {0}, g[5] = {0}, b[5] = {0};
            for (int ky = -rad; (live & bit) && ky <= rad; ky++) {
                int yy = y + ky;
                if (yy < 0) yy = 0;
                if (yy >= HAL_H) yy = HAL_H - 1;
                if (!(a->active[yy] & bit)) continue;
                const float *kr = a->ker + (ky + rad) * kw;
                int base = yy * HAL_PITCH + HAL_PAD + x - rad;
                /* Accumulate each pixel in the same ky/kx order as the scalar PSF. */
                for (int k = 0; k < kw; k++) {
                    float32x4_t wk = vdupq_n_f32(kr[k]);
                    #pragma GCC unroll 5
                    for (int i = 0; i < 5; i++) {
                        int p = base + k + i * 4;
                        r[i] = vfmaq_f32(r[i], vld1q_f32(a->sR + p), wk);
                        g[i] = vfmaq_f32(g[i], vld1q_f32(a->sG + p), wk);
                        b[i] = vfmaq_f32(b[i], vld1q_f32(a->sB + p), wk);
                    }
                }
            }
            for (int i = 0; i < 5; i++) {
                int p = y * HAL_W + x + i * 4;
                vst1q_f32(g_hal_r + p, r[i]);
                vst1q_f32(g_hal_g + p, g[i]);
                vst1q_f32(g_hal_b + p, b[i]);
            }
        }
    }
}

static inline __attribute__((unused)) void read_bayer_cell(const uint8_t *row0, const uint8_t *row1, int bx,
                                   uint32_t *oR, uint32_t *oGr, uint32_t *oGb, uint32_t *oB) {
    int g = bx / 10;
    int rem = bx - g * 10;
    const uint8_t *p0 = row0 + g * 16 + (rem >> 1) * 3;
    const uint8_t *p1 = row1 + g * 16 + (rem >> 1) * 3;
    *oR  = (uint32_t)p0[0] | (((uint32_t)p0[1] & 0x0fu) << 8);
    *oGr = ((uint32_t)p0[1] >> 4) | ((uint32_t)p0[2] << 4);
    *oGb = (uint32_t)p1[0] | (((uint32_t)p1[1] & 0x0fu) << 8);
    *oB  = ((uint32_t)p1[1] >> 4) | ((uint32_t)p1[2] << 4);
}

#if defined(OPT_PASS1_2C) || defined(OPT_ALG_C)
/* Five R/Gr or Gb/B pairs per 16 bytes, with a pad byte at the end.
 * Eight consecutive pairs always fit in a 32-byte window in the RAM copy.
 * Only five shuffle patterns are needed. Never use unaligned loads on DDR. */
static uint16_t pair_offset[HALF_W / 8];
static uint8_t pair_index[5][16] __attribute__((aligned(16)));
_Static_assert(HALF_W % 8 == 0 && RAW_STRIDE >= (RAW_W / 10) * 16 + 32, "RAW tail");

static void init_bayer_offsets(void) {
    for (int i = 0; i < HALF_W / 8; ++i) {
        int pair = CROP_X0 / 2 + i * 8;
        pair_offset[i] = (pair / 5) * 16 + (pair % 5) * 3;
        if (i < 5) {
            for (int j = 0; j < 8; ++j) {
                int off = 3*j + ((pair % 5) + j) / 5;
                pair_index[i][2*j] = off;
                pair_index[i][2*j + 1] = off + 1;
            }
        }
    }
}

static inline uint16x8x2_t bayer_pairs(const uint8_t *src, uint8x16_t index) {
    uint8x16x2_t bytes = {{ vld1q_u8(src), vld1q_u8(src + 16) }};
    uint8x16_t next = vaddq_u8(index, vdupq_n_u8(1));
    uint16x8_t even = vreinterpretq_u16_u8(vqtbl2q_u8(bytes, index));
    uint16x8_t odd  = vreinterpretq_u16_u8(vqtbl2q_u8(bytes, next));
    return (uint16x8x2_t){{ vandq_u16(even, vdupq_n_u16(4095)), vshrq_n_u16(odd, 4) }};
}

static inline float32x4_t raw_normalize(uint16x4_t v, uint16_t black, float scale) {
    return vmulq_n_f32(vcvtq_f32_u32(vmovl_u16(vqsub_u16(v, vdup_n_u16(black)))), scale);
}
#endif

#ifdef OPT_PASS1_2C
struct p1_read_arg {
    const uint8_t *ddr_bayer;
    float *ig_base, *gpeak_q4;
    int qy0, qy1, ig_sz;
    uint64_t sumR, sumG, sumB, cntR, cntG, cntB;
    int any_clipped;
};
static HOT_O3 void p1_read_worker(void *arg) {
    struct p1_read_arg *a = (struct p1_read_arg *)arg;
    uint8_t row4_buf[4 * RAW_STRIDE] __attribute__((aligned(64)));
    float row_cam[3][Q4_W];
    const uint16_t bl0 = (uint16_t)g_bl[0] * 4, bl1 = (uint16_t)g_bl[1] * 4;
    const uint16_t bl2 = (uint16_t)g_bl[2] * 4, bl3 = (uint16_t)g_bl[3] * 4;
    const float ir0 = g_inv_rng[0] * 0.25f, ir1 = g_inv_rng[1] * 0.25f;
    const float ir2 = g_inv_rng[2] * 0.25f, ir3 = g_inv_rng[3] * 0.25f;
    uint64_t sumR = 0, sumG = 0, sumB = 0, cntR = 0, cntG = 0, cntB = 0;
    int any_c = 0;
    const int ig_sz = a->ig_sz;
    float *ig_base = a->ig_base;
    float *gpeak_q4 = a->gpeak_q4;

    for (int qy = a->qy0; qy < a->qy1; qy++) {
        if (a->qy0 == 0 && (qy & 31) == 0) set_prog(20u + (uint32_t)(qy * 10) / (uint32_t)a->qy1);
        int ry = CROP_Y0 + qy * 4;
        ddr_read_aligned(row4_buf, a->ddr_bayer + (size_t)ry * RAW_STRIDE, 4 * RAW_STRIDE);
        const uint8_t *r0 = row4_buf, *r1 = row4_buf + RAW_STRIDE;
        const uint8_t *r2 = row4_buf + 2 * RAW_STRIDE, *r3 = row4_buf + 3 * RAW_STRIDE;
        int gy_bin = (1 + (qy >> 3)) * HI_STR + 1;
        int do_wb_row = ((qy & 3) == 0 && qy >= 16 && qy < Q4_H - 16);

        if (do_wb_row) {
            for (int qx = 20; qx < Q4_W - 16; qx += 10) {
                uint32_t R0, Gr0, Gb0, B0;
                read_bayer_cell(r0, r1, CROP_X0 + qx * 4, &R0, &Gr0, &Gb0, &B0);
                if (R0  > 280 && R0  < 3700) { sumR += R0  - 255; cntR++; }
                if (Gr0 > 280 && Gr0 < 3700) { sumG += Gr0 - 255; cntG++; }
                if (Gb0 > 280 && Gb0 < 3700) { sumG += Gb0 - 255; cntG++; }
                if (B0  > 280 && B0  < 3700) { sumB += B0  - 255; cntB++; }
            }
        }

        uint16x8_t peak = vdupq_n_u16(0);
        for (int x = 0; x < Q4_W; x += 4) {
            int offset = pair_offset[x / 4];
            uint8x16_t index = vld1q_u8(pair_index[(x / 4) % 5]);
            uint16x8x2_t a0 = bayer_pairs(r0 + offset, index), a1 = bayer_pairs(r1 + offset, index);
            uint16x8x2_t a2 = bayer_pairs(r2 + offset, index), a3 = bayer_pairs(r3 + offset, index);
            uint16x8_t rg = vpaddq_u16(vaddq_u16(a0.val[0], a2.val[0]), vaddq_u16(a0.val[1], a2.val[1]));
            uint16x8_t gb = vpaddq_u16(vaddq_u16(a1.val[0], a3.val[0]), vaddq_u16(a1.val[1], a3.val[1]));
            float32x4_t r = raw_normalize(vget_low_u16(rg), bl0, ir0);
            float32x4_t gr = raw_normalize(vget_high_u16(rg), bl1, ir1);
            float32x4_t bg = raw_normalize(vget_low_u16(gb), bl2, ir2);
            float32x4_t b = raw_normalize(vget_high_u16(gb), bl3, ir3);
            float32x4_t g = vmulq_n_f32(vaddq_f32(gr, bg), 0.5f);
            float32x4_t gp4 = vmaxq_f32(gr, bg);
            if (!any_c) {
                uint16x8_t m0 = vmaxq_u16(vmaxq_u16(a0.val[0], a0.val[1]), vmaxq_u16(a1.val[0], a1.val[1]));
                uint16x8_t m1 = vmaxq_u16(vmaxq_u16(a2.val[0], a2.val[1]), vmaxq_u16(a3.val[0], a3.val[1]));
                peak = vmaxq_u16(peak, vmaxq_u16(m0, m1));
            }
            vst1q_f32(row_cam[0] + x, r);
            vst1q_f32(row_cam[1] + x, g);
            vst1q_f32(row_cam[2] + x, b);
            vst1q_f32(gpeak_q4 + qy * Q4_W + x, gp4);
            if (vmaxvq_f32(vmaxq_f32(r, vmaxq_f32(g, b))) < 0.5f) continue;
            for (int qx = x; qx < x + 4; qx++) {
                float r_v = row_cam[0][qx], g_v = row_cam[1][qx], b_v = row_cam[2][qx];
                float gp = gpeak_q4[qy * Q4_W + qx];
                float cv[3] = { r_v, g_v, b_v }, cl[3] = { r_v, gp, b_v };
                int bin = gy_bin + (qx >> 3);
                for (int c = 0; c < 3; c++) {
                    if (cv[c] < 0.5f || cl[c] > 0.965f) continue;
                    for (int ref = 0; ref < 3; ref++) {
                        if (ref == c || cv[ref] < 0.08f || cl[ref] > 0.965f) continue;
                        int pi = hi_pair_idx(c, ref);
                        ig_base[(pi * 3 + 0) * ig_sz + bin] += 1.0f;
                        ig_base[(pi * 3 + 1) * ig_sz + bin] += cv[c];
                        ig_base[(pi * 3 + 2) * ig_sz + bin] += cv[ref];
                    }
                }
            }
        }
        any_c |= vmaxvq_u16(peak) >= 4040;
        pack_f32_to_f16(row_cam[0], g_mtf_skirt[0] + qy * Q4_W, Q4_W);
        pack_f32_to_f16(row_cam[1], g_mtf_skirt[1] + qy * Q4_W, Q4_W);
        pack_f32_to_f16(row_cam[2], g_mtf_skirt[2] + qy * Q4_W, Q4_W);
    }
    a->sumR = sumR; a->sumG = sumG; a->sumB = sumB;
    a->cntR = cntR; a->cntG = cntG; a->cntB = cntB;
    a->any_clipped = any_c;
}
#endif

static inline float32x4_t load_half4(const uint16_t *p) {
    return vcvt_f32_f16(vreinterpret_f16_u16(vld1_u16(p)));
}
static inline void store_half4(uint16_t *p, float32x4_t v) {
    vst1_u16(p, vreinterpret_u16_f16(vcvt_f16_f32(v)));
}

struct film_rows { int y0, y1; };
static uint16_t hx_map[Q4_W];

static void run_film_rows(thr_fn_t fn) {
    struct film_rows top = {0, Q4_H / 2}, bottom = {Q4_H / 2, Q4_H};
#ifdef OPT_PASS1_2C
    parallel_pass1(fn, &top, &bottom);
#else
    fn(&top);
    fn(&bottom);
#endif
}

static HOT_O3 void exposure_worker(void *arg) {
    const struct film_rows *a = arg;
    float gain = g_auto_gain;
    const float32x4_t vwb0 = vdupq_n_f32(g_wb[0]), vwb1 = vdupq_n_f32(g_wb[1]), vwb2 = vdupq_n_f32(g_wb[2]);
    const float32x4_t vc00 = vdupq_n_f32( 1.453125f), vc01 = vdupq_n_f32(-0.34375f),  vc02 = vdupq_n_f32(-0.109375f);
    const float32x4_t vc10 = vdupq_n_f32(-0.1484375f), vc11 = vdupq_n_f32( 1.34375f),  vc12 = vdupq_n_f32(-0.1953125f);
    const float32x4_t vc20 = vdupq_n_f32( 0.0234375f), vc21 = vdupq_n_f32(-0.21875f),  vc22 = vdupq_n_f32( 1.1953125f);
    const float32x4_t vlm00 = vdupq_n_f32(g_pack.layer_mat[0] * gain), vlm01 = vdupq_n_f32(g_pack.layer_mat[1] * gain), vlm02 = vdupq_n_f32(g_pack.layer_mat[2] * gain);
    const float32x4_t vlm10 = vdupq_n_f32(g_pack.layer_mat[3] * gain), vlm11 = vdupq_n_f32(g_pack.layer_mat[4] * gain), vlm12 = vdupq_n_f32(g_pack.layer_mat[5] * gain);
    const float32x4_t vlm20 = vdupq_n_f32(g_pack.layer_mat[6] * gain), vlm21 = vdupq_n_f32(g_pack.layer_mat[7] * gain), vlm22 = vdupq_n_f32(g_pack.layer_mat[8] * gain);
    const float32x4_t vzero4 = vdupq_n_f32(0.0f), veps4 = vdupq_n_f32(1e-5f);
    for (int qy = a->y0; qy < a->y1; qy++) {
        for (int qx = 0; qx < Q4_W; qx += 4) {
            float32x4_t cr = vmulq_f32(load_half4(g_mtf_skirt[0] + qy * Q4_W + qx), vwb0);
            float32x4_t cg = vmulq_f32(load_half4(g_mtf_skirt[1] + qy * Q4_W + qx), vwb1);
            float32x4_t cb = vmulq_f32(load_half4(g_mtf_skirt[2] + qy * Q4_W + qx), vwb2);
            float32x4_t lr = vmaxq_f32(vzero4, vfmaq_f32(vfmaq_f32(vmulq_f32(vc00, cr), vc01, cg), vc02, cb));
            float32x4_t lg = vmaxq_f32(vzero4, vfmaq_f32(vfmaq_f32(vmulq_f32(vc10, cr), vc11, cg), vc12, cb));
            float32x4_t lb = vmaxq_f32(vzero4, vfmaq_f32(vfmaq_f32(vmulq_f32(vc20, cr), vc21, cg), vc22, cb));
            store_half4(g_mtf_skirt[0] + qy * Q4_W + qx, vmaxq_f32(veps4, vfmaq_f32(vfmaq_f32(vmulq_f32(vlm00, lr), vlm01, lg), vlm02, lb)));
            store_half4(g_mtf_skirt[1] + qy * Q4_W + qx, vmaxq_f32(veps4, vfmaq_f32(vfmaq_f32(vmulq_f32(vlm10, lr), vlm11, lg), vlm12, lb)));
            store_half4(g_mtf_skirt[2] + qy * Q4_W + qx, vmaxq_f32(veps4, vfmaq_f32(vfmaq_f32(vmulq_f32(vlm20, lr), vlm21, lg), vlm22, lb)));
        }
    }
}

/* A quarter-pixel bilinear offset is exact in Q13. Keep both 3:1
 * blends in registers and scale once by 2^-17. The maximum intermediate
 * (16 * 65535) fits exactly in both uint32_t and binary32. */
static inline uint32x4_t q13_vertical(const uint16_t *a, const uint16_t *b, int x, int wt) {
    return vmlal_n_u16(vmull_n_u16(vld1_u16(a + x), 4 - wt), vld1_u16(b + x), wt);
}
static HOT_O3 void upsample_q13(const uint16_t *src, float *dst, int w, int h, int y) {
    int left = (y + 1) / 2 - 1;
    int y0 = left < 0 ? 0 : left, y1 = left + 1 < h ? left + 1 : h - 1;
    const uint16_t *a = src + y0 * w, *b = src + y1 * w;
    int wt = (y & 1) ? 1 : 3;
    uint32x4_t v = q13_vertical(a, b, 0, wt);
    uint32x4_t prev = vdupq_laneq_u32(v, 0);
    for (int x = 0; x < w; x += 4) {
        uint32x4_t next = x + 4 < w ? q13_vertical(a, b, x + 4, wt) : vdupq_laneq_u32(v, 3);
        uint32x4_t mid = vmulq_n_u32(v, 3);
        uint32x4_t even = vaddq_u32(mid, vextq_u32(prev, v, 3));
        uint32x4_t odd  = vaddq_u32(mid, vextq_u32(v, next, 1));
        float32x4x2_t out = {{ vcvtq_n_f32_u32(even, 17), vcvtq_n_f32_u32(odd, 17) }};
        vst2q_f32(dst + 2*x, out);
        prev = v;
        v = next;
    }
}

/* Clamp the pseudo-float exposure code before gathering the four H-D
 * samples. NEON has no indexed vector load. Keep indices in registers. */
static inline __attribute__((always_inline)) uint32x4_t hd_index(float32x4_t e) {
    uint32x4_t q = vshrq_n_u32(vreinterpretq_u32_f32(e), 15);
    return vminq_u32(vqsubq_u32(q, vdupq_n_u32(29952)), vdupq_n_u32(4095));
}

static inline __attribute__((always_inline)) float32x4_t hd_lookup(float32x4_t e, int ch) {
    uint32x4_t k = hd_index(e);
    const float *lut = g_hd_lut[ch];
    return (float32x4_t){ lut[k[0]], lut[k[1]], lut[k[2]], lut[k[3]] };
}

static HOT_O3 void density_worker(void *arg) {
    const struct film_rows *a = arg;
    const float dir_k = (g_pack.kind == 1) ? (0.07f * g_pack.dir_scale) : (0.11f * g_pack.dir_scale);
    const float d00 = 1.0f + 2.0f * dir_k, dOff = -dir_k;
    const float mid0 = g_pack.neg_mid_dens[0], mid1 = g_pack.neg_mid_dens[1], mid2 = g_pack.neg_mid_dens[2];
    const float32x4_t vmid0_7 = vdupq_n_f32(mid0), vmid1_7 = vdupq_n_f32(mid1), vmid2_7 = vdupq_n_f32(mid2);
    const float32x4_t vd00_7 = vdupq_n_f32(d00), vdOff_7 = vdupq_n_f32(dOff);
    const float32x4_t v0_7 = vdupq_n_f32(0.0f), v799_7 = vdupq_n_f32(7.99f), v8192_7 = vdupq_n_f32(8192.0f), v05_7 = vdupq_n_f32(0.5f);
    for (int qy = a->y0; qy < a->y1; qy++) {
        int hy = (qy * HAL_H) / Q4_H; if (hy >= HAL_H) hy = HAL_H - 1;
        int hbase = hy * HAL_W;
        int qrow = qy * Q4_W;
        for (int qx = 0; qx < Q4_W; qx += 4) {
            float32x4_t ve0 = load_half4(g_adj_comb[0] + qy * Q4_W + qx);
            float32x4_t ve1 = load_half4(g_adj_comb[1] + qy * Q4_W + qx);
            float32x4_t ve2 = load_half4(g_adj_comb[2] + qy * Q4_W + qx);
            if (g_hal_active) {
                int i0 = hbase + hx_map[qx], i1 = hbase + hx_map[qx+1], i2 = hbase + hx_map[qx+2], i3 = hbase + hx_map[qx+3];
                float hr[4] = { g_hal_r[i0], g_hal_r[i1], g_hal_r[i2], g_hal_r[i3] };
                float hg[4] = { g_hal_g[i0], g_hal_g[i1], g_hal_g[i2], g_hal_g[i3] };
                float hb[4] = { g_hal_b[i0], g_hal_b[i1], g_hal_b[i2], g_hal_b[i3] };
                ve0 = vfmaq_f32(ve0, vld1q_f32(hr), vdupq_n_f32(g_hal_gr));
                ve1 = vfmaq_f32(ve1, vld1q_f32(hg), vdupq_n_f32(g_hal_gg));
                ve2 = vfmaq_f32(ve2, vld1q_f32(hb), vdupq_n_f32(g_hal_gb));
            }
#ifdef OPT_ALG_B
            float32x4_t vc0 = vcvtq_n_f32_u32(hd_index(ve0), 11);
            float32x4_t vc1 = vcvtq_n_f32_u32(hd_index(ve1), 11);
            float32x4_t vc2 = vcvtq_n_f32_u32(hd_index(ve2), 11);
#else
            float32x4_t vd0 = hd_lookup(ve0, 0), vd1 = hd_lookup(ve1, 1), vd2 = hd_lookup(ve2, 2);
            float32x4_t vc0 = vminq_f32(v799_7, vmaxq_f32(v0_7, vfmaq_f32(vfmaq_f32(vmid0_7, vd00_7, vd0), vdOff_7, vaddq_f32(vd1, vd2))));
            float32x4_t vc1 = vminq_f32(v799_7, vmaxq_f32(v0_7, vfmaq_f32(vfmaq_f32(vmid1_7, vd00_7, vd1), vdOff_7, vaddq_f32(vd0, vd2))));
            float32x4_t vc2 = vminq_f32(v799_7, vmaxq_f32(v0_7, vfmaq_f32(vfmaq_f32(vmid2_7, vd00_7, vd2), vdOff_7, vaddq_f32(vd0, vd1))));
#endif
            vst1_u16(g_adj_comb[0] + qrow + qx, vqmovn_u32(vcvtq_u32_f32(vfmaq_f32(v05_7, vc0, v8192_7))));
            vst1_u16(g_adj_comb[1] + qrow + qx, vqmovn_u32(vcvtq_u32_f32(vfmaq_f32(v05_7, vc1, v8192_7))));
            vst1_u16(g_adj_comb[2] + qrow + qx, vqmovn_u32(vcvtq_u32_f32(vfmaq_f32(v05_7, vc2, v8192_7))));
        }
    }
}

/* Pass 1: 100% CACHED RAM (Peak ~27.7 MB!) + Burst DDR reads + HOT_O3 NEON! */
static HOT_O3 void run_pass1_pyramids(const uint8_t *ddr_bayer, void *thr_stack,
                                      double wbR_in, double wbB_in,
                                      double *out_wbR, double *out_wbB, double *out_gain)
{
#ifdef OPT_PASS1_2C
    g_p1_stack = thr_stack;
#endif
#if defined(OPT_PASS1_2C) || defined(OPT_ALG_C)
    init_bayer_offsets();
#endif
    const size_t q4_u16_b = ((size_t)Q4_W * Q4_H * sizeof(uint16_t) + 4095ULL) & ~4095ULL;
    const size_t q4_f32_b = ((size_t)Q4_W * Q4_H * sizeof(float)    + 4095ULL) & ~4095ULL;

    for (int c = 0; c < 3; c++) {
        g_adj_comb[c]  = (uint16_t *)sys_mmap(NULL, q4_u16_b, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        g_mtf_skirt[c] = (uint16_t *)sys_mmap(NULL, q4_u16_b, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    }

    /* Allocate ONLY TWO cached 5.04 MB float frames (10.08 MB total) + 35 KB L1 row burst buffer! */
    float *q4_a   = (float *)sys_mmap(NULL, q4_f32_b, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    float *q4_tmp = (float *)sys_mmap(NULL, q4_f32_b, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    /* 1. Burst-read entire 3912-row BAYER12 ONCE into exact 4x4 box-averaged 1296x972 camRGB (FP16 in g_mtf_skirt)
     *    + simultaneously accumulate Auto-WB fallback + Highlight Recovery 8x8 integral images! */
    uint64_t sumR = 0, sumG = 0, sumB = 0, cntR = 0, cntG = 0, cntB = 0;
    /* Reuse q4_tmp (5.04 MB) as scratch for 6-pair integral images (6 * 3 * 163 * 123 * 4 = 1.44 MB!) */
    const int ig_sz = HI_STR * (HI_GH + 1);
    float *ig_base = q4_tmp;
    memset(ig_base, 0, (size_t)(6 * 3 * ig_sz) * sizeof(float));
    /* Store per-Q4-pixel greenPeak in q4_a (5.04 MB) */
    float *gpeak_q4 = q4_a;
    g_any_clipped = 0;

    float row_cam[3][Q4_W];
#ifdef OPT_PASS1_2C
    /* Split at qy = 488 (= 61 * 8, exact integral-bin boundary -> ZERO write contention!) */
    struct p1_read_arg r0a = { ddr_bayer, ig_base, gpeak_q4, 0, 488, ig_sz, 0,0,0,0,0,0, 0 };
    struct p1_read_arg r1a = { ddr_bayer, ig_base, gpeak_q4, 488, Q4_H, ig_sz, 0,0,0,0,0,0, 0 };
    parallel_pass1(p1_read_worker, &r0a, &r1a);
    sumR = r0a.sumR + r1a.sumR; sumG = r0a.sumG + r1a.sumG; sumB = r0a.sumB + r1a.sumB;
    cntR = r0a.cntR + r1a.cntR; cntG = r0a.cntG + r1a.cntG; cntB = r0a.cntB + r1a.cntB;
    g_any_clipped = r0a.any_clipped | r1a.any_clipped;
#else
    static uint8_t row4_buf[4 * RAW_STRIDE] __attribute__((aligned(64)));
    const float bl0 = g_bl[0], bl1 = g_bl[1], bl2 = g_bl[2], bl3 = g_bl[3];
    const float ir0 = g_inv_rng[0], ir1 = g_inv_rng[1], ir2 = g_inv_rng[2], ir3 = g_inv_rng[3];
    for (int qy = 0; qy < Q4_H; qy++) {
        if ((qy & 63) == 0) set_prog(20u + (uint32_t)(qy * 10) / (uint32_t)Q4_H);
        int ry = CROP_Y0 + qy * 4;
        ddr_read_aligned(row4_buf, ddr_bayer + (size_t)ry * RAW_STRIDE, 4 * RAW_STRIDE);
        const uint8_t *r0 = row4_buf;
        const uint8_t *r1 = row4_buf + RAW_STRIDE;
        const uint8_t *r2 = row4_buf + 2 * RAW_STRIDE;
        const uint8_t *r3 = row4_buf + 3 * RAW_STRIDE;
        int gy_bin = (1 + (qy >> 3)) * HI_STR + 1;
        int do_wb_row = ((qy & 3) == 0 && qy >= 16 && qy < Q4_H - 16);

        for (int qx = 0; qx < Q4_W; qx++) {
            int bx = CROP_X0 + qx * 4;
            uint32_t R0,Gr0,Gb0,B0, R1,Gr1,Gb1,B1, R2,Gr2,Gb2,B2, R3,Gr3,Gb3,B3;
            read_bayer_cell(r0, r1, bx,     &R0, &Gr0, &Gb0, &B0);
            read_bayer_cell(r0, r1, bx + 2, &R1, &Gr1, &Gb1, &B1);
            read_bayer_cell(r2, r3, bx,     &R2, &Gr2, &Gb2, &B2);
            read_bayer_cell(r2, r3, bx + 2, &R3, &Gr3, &Gb3, &B3);

            if (do_wb_row && (qx % 10 == 0) && qx >= 16 && qx < Q4_W - 16) {
                if (R0  > 280 && R0  < 3700) { sumR += (R0  - 255); cntR++; }
                if (Gr0 > 280 && Gr0 < 3700) { sumG += (Gr0 - 255); cntG++; }
                if (Gb0 > 280 && Gb0 < 3700) { sumG += (Gb0 - 255); cntG++; }
                if (B0  > 280 && B0  < 3700) { sumB += (B0  - 255); cntB++; }
            }

            /* Exact normalized [0..1] per-cell values (matching decodeOrf!) */
            float r_v = (((float)R0 - bl0) + ((float)R1 - bl0) + ((float)R2 - bl0) + ((float)R3 - bl0)) * (0.25f * ir0);
            float gr_v = (((float)Gr0 - bl1) + ((float)Gr1 - bl1) + ((float)Gr2 - bl1) + ((float)Gr3 - bl1)) * (0.25f * ir1);
            float gb_v = (((float)Gb0 - bl2) + ((float)Gb1 - bl2) + ((float)Gb2 - bl2) + ((float)Gb3 - bl2)) * (0.25f * ir2);
            float b_v = (((float)B0 - bl3) + ((float)B1 - bl3) + ((float)B2 - bl3) + ((float)B3 - bl3)) * (0.25f * ir3);
            if (r_v < 0.0f) r_v = 0.0f;
            if (gr_v < 0.0f) gr_v = 0.0f;
            if (gb_v < 0.0f) gb_v = 0.0f;
            if (b_v < 0.0f) b_v = 0.0f;
            float g_v = 0.5f * (gr_v + gb_v);
            float gp  = gr_v > gb_v ? gr_v : gb_v;
            /* Also detect if ANY individual sub-cell clipped! */
            uint32_t maxR = R0 > R1 ? R0 : R1;
            if (R2 > maxR) maxR = R2;
            if (R3 > maxR) maxR = R3;
            uint32_t maxG = Gr0 > Gb0 ? Gr0 : Gb0;
            if (Gr1 > maxG) maxG = Gr1;
            if (Gb1 > maxG) maxG = Gb1;
            if (Gr2 > maxG) maxG = Gr2;
            if (Gb2 > maxG) maxG = Gb2;
            if (Gr3 > maxG) maxG = Gr3;
            if (Gb3 > maxG) maxG = Gb3;
            uint32_t maxB = B0 > B1 ? B0 : B1;
            if (B2 > maxB) maxB = B2;
            if (B3 > maxB) maxB = B3;
            if (maxR >= 4040 || maxG >= 4040 || maxB >= 4040) g_any_clipped = 1;

            row_cam[0][qx] = r_v;
            row_cam[1][qx] = g_v;
            row_cam[2][qx] = b_v;
            gpeak_q4[qy * Q4_W + qx] = gp;

            /* Accumulate unsaturated local color ratios (exact raw-highlights.ts:47-51) */
            float cv[3] = { r_v, g_v, b_v };
            float cl[3] = { r_v, gp,  b_v };
            int bin = gy_bin + (qx >> 3);
            for (int c = 0; c < 3; c++) {
                if (cv[c] < 0.5f || cl[c] > 0.965f) continue;
                for (int ref = 0; ref < 3; ref++) {
                    if (ref == c || cv[ref] < 0.08f || cl[ref] > 0.965f) continue;
                    int pi = hi_pair_idx(c, ref);
                    float *p_cnt = ig_base + (pi * 3 + 0) * ig_sz;
                    float *p_tgt = ig_base + (pi * 3 + 1) * ig_sz;
                    float *p_gde = ig_base + (pi * 3 + 2) * ig_sz;
                    p_cnt[bin] += 1.0f;
                    p_tgt[bin] += cv[c];
                    p_gde[bin] += cv[ref];
                }
            }
        }
        pack_f32_to_f16(row_cam[0], g_mtf_skirt[0] + qy * Q4_W, Q4_W);
        pack_f32_to_f16(row_cam[1], g_mtf_skirt[1] + qy * Q4_W, Q4_W);
        pack_f32_to_f16(row_cam[2], g_mtf_skirt[2] + qy * Q4_W, Q4_W);
    }
#endif

    /* Finalize WB (use exact EXIF asShot WB if provided, else fallback Auto-WB) */
    double wbR = wbR_in, wbB = wbB_in;
    if (wbR <= 0.0 || wbB <= 0.0) {
        double mR = cntR ? ((double)sumR / (double)cntR) : 400.0;
        double mG = cntG ? ((double)sumG / (double)cntG) : 800.0;
        double mB = cntB ? ((double)sumB / (double)cntB) : 500.0;
        wbR = 0.65 * ((mR > 10.0) ? (mG / mR) : 2.1805) + 0.35 * 2.1805;
        wbB = 0.65 * ((mB > 10.0) ? (mG / mB) : 1.6022) + 0.35 * 1.6022;
        if (wbR < 1.30) wbR = 1.30; else if (wbR > 3.10) wbR = 3.10;
        if (wbB < 1.05) wbB = 1.05; else if (wbB > 2.80) wbB = 2.80;
    }
    g_wb[0] = (float)wbR; g_wb[1] = 1.0f; g_wb[2] = (float)wbB;
    *out_wbR = wbR; *out_wbB = wbB;

    /* 2. Build 2D prefix sums & multi-radius local ratio tables for recoverRawHighlights()! */
    if (g_any_clipped) {
        static const int radii[5] = { 0, 1, 2, 4, 8 };
        for (int pi = 0; pi < 6; pi++) {
            float *p_cnt = ig_base + (pi * 3 + 0) * ig_sz;
            float *p_tgt = ig_base + (pi * 3 + 1) * ig_sz;
            float *p_gde = ig_base + (pi * 3 + 2) * ig_sz;
            for (int y = 1; y <= HI_GH; y++) {
                int r = y * HI_STR, pr = (y - 1) * HI_STR;
                for (int x = 1; x <= HI_GW; x++) {
                    p_cnt[r + x] += p_cnt[r + x - 1] + p_cnt[pr + x] - p_cnt[pr + x - 1];
                    p_tgt[r + x] += p_tgt[r + x - 1] + p_tgt[pr + x] - p_tgt[pr + x - 1];
                    p_gde[r + x] += p_gde[r + x - 1] + p_gde[pr + x] - p_gde[pr + x - 1];
                }
            }
            float *rat = g_hi_ratio[pi];
            for (int y = 0; y < HI_GH; y++) {
                for (int x = 0; x < HI_GW; x++) {
                    float val = 0.0f;
                    for (int ri = 0; ri < 5; ri++) {
                        int rad = radii[ri];
                        int l = x - rad; if (l < 0) l = 0;
                        int r = x + rad + 1; if (r > HI_GW) r = HI_GW;
                        int t = y - rad; if (t < 0) t = 0;
                        int b = y + rad + 1; if (b > HI_GH) b = HI_GH;
                        t *= HI_STR; b *= HI_STR;
                        float ac = p_cnt[b + r] - p_cnt[t + r] - p_cnt[b + l] + p_cnt[t + l];
                        if (ac < 8.0f) continue;
                        float at = p_tgt[b + r] - p_tgt[t + r] - p_tgt[b + l] + p_tgt[t + l];
                        float ag = p_gde[b + r] - p_gde[t + r] - p_gde[b + l] + p_gde[t + l];
                        val = (ag > 1e-6f) ? (at / ag) : 0.0f;
                        break;
                    }
                    rat[y * HI_GW + x] = val;
                }
            }
        }
    }

    /* 3. Apply exact recoverRawHighlights() + exact LookLab computeScannerAutoGain on 1296x972! */
    static float luma_samps[20000];
    int ns = 0;
    const int auto_stride = (Q4_W * Q4_H) / 16000; /* 78 — exact LookLab stride! */
    int sample = 0;
    for (int qy = 0; qy < Q4_H; qy++) {
        int row = qy * Q4_W;
        for (int c = 0; c < 3; ++c)
            unpack_f16_to_f32(g_mtf_skirt[c] + row, row_cam[c], Q4_W);
        int modified = 0;
        if (g_any_clipped) {
            float gy_f = ((float)qy - 3.5f) * 0.125f;
            for (int x = 0; x < Q4_W; x += 4) {
                float32x4_t peak = vmaxq_f32(vld1q_f32(row_cam[0] + x), vld1q_f32(row_cam[2] + x));
                peak = vmaxq_f32(peak, vld1q_f32(gpeak_q4 + row + x));
                if (vmaxvq_f32(peak) <= 0.985f) continue;
                for (int qx = x; qx < x + 4; qx++)
                    recover_hl_pixel(row_cam[0] + qx, row_cam[1] + qx, row_cam[2] + qx,
                                     gpeak_q4[row + qx], ((float)qx - 3.5f) * 0.125f, gy_f);
                modified = 1;
            }
        }
        /* Sample recovered float values before the intermediate FP16 round. */
        for (; sample < row + Q4_W; sample += auto_stride) {
            int x = sample - row;
            float cr = row_cam[0][x] * g_wb[0], cg = row_cam[1][x] * g_wb[1], cb = row_cam[2][x] * g_wb[2];
            float lr =  1.453125f * cr - 0.34375f * cg - 0.109375f * cb; if (lr < 0.0f) lr = 0.0f;
            float lg = -0.1484375f * cr + 1.34375f * cg - 0.1953125f * cb; if (lg < 0.0f) lg = 0.0f;
            float lb =  0.0234375f * cr - 0.21875f * cg + 1.1953125f * cb; if (lb < 0.0f) lb = 0.0f;
            luma_samps[ns++] = 0.2126f * lr + 0.7152f * lg + 0.0722f * lb;
        }
        if (modified) {
            for (int c = 0; c < 3; ++c)
                pack_f32_to_f16(row_cam[c], g_mtf_skirt[c] + row, Q4_W);
        }
    }
    float gain = 1.0f;
    if ((g_pack.flags & 0x01u) && ns > 16) {
        /* Exact 1:1 port of LookLab camera-anchored, night-aware, category-differentiated smart metering! */
        static const struct {
            float targetMid, minP95, maxP98, maxP995, damping, nightPreserve, maxLiftEv, maxCutEv;
        } MPROF[4] = {
            /* 0: color_neg */ { 0.140f, 0.48f, 1.20f, 2.60f, 0.78f, 0.78f, 1.45f, -0.80f },
            /* 1: slide     */ { 0.125f, 0.34f, 0.95f, 1.60f, 0.34f, 1.00f, 0.55f, -0.85f },
            /* 2: cinema    */ { 0.130f, 0.44f, 1.10f, 2.10f, 0.68f, 0.94f, 1.25f, -0.75f },
            /* 3: instant   */ { 0.145f, 0.46f, 1.15f, 2.40f, 0.68f, 0.85f, 1.20f, -0.75f },
        };
        int cat = g_pack.category < 4 ? (int)g_pack.category : 0;
        shellsort_f32(luma_samps, ns);
        float p25  = luma_samps[(ns * 25) / 100];
        float p50  = luma_samps[(ns * 50) / 100];
        float p95  = luma_samps[(ns * 95) / 100];
        float p98  = luma_samps[(ns * 98) / 100];
        int i995 = (ns * 995) / 1000; if (i995 >= ns) i995 = ns - 1;
        float p995 = luma_samps[i995];

        #define SMSTEP(e0, e1, x) ({ float _t = ((x) - (e0)) / ((e1) - (e0)); if (_t < 0.0f) _t = 0.0f; else if (_t > 1.0f) _t = 1.0f; _t * _t * (3.0f - 2.0f * _t); })
        float darkMid = SMSTEP(0.055f, 0.018f, p50);
        float darkSh  = SMSTEP(0.020f, 0.006f, p25);
        float darkCue = darkMid * (0.45f + 0.55f * darkSh);
        float spike   = p995 / (p95 > 0.02f ? p95 : 0.02f);
        float ptCue   = SMSTEP(3.5f, 9.0f, spike) * SMSTEP(0.28f, 0.11f, p95) * SMSTEP(0.35f, 0.90f, p995);
        float nightW  = darkCue > ptCue ? darkCue : ptCue;
        #undef SMSTEP

        float gainMid = MPROF[cat].targetMid / (p50 > 0.015f ? p50 : 0.015f);
        float floorW  = 0.65f * (1.0f - nightW);
        if (floorW > 0.01f && p95 * gainMid < MPROF[cat].minP95 && p98 > 0.03f) {
            float gainFloor = MPROF[cat].minP95 / (p95 > 0.02f ? p95 : 0.02f);
            gainMid = (1.0f - floorW) * gainMid + floorW * gainFloor;
        }
        float gainHi98  = MPROF[cat].maxP98  / (p98  > 0.05f ? p98  : 0.05f);
        float gainHi995 = MPROF[cat].maxP995 / (p995 > 0.08f ? p995 : 0.08f);
        if (gainHi995 < 0.85f) gainHi995 = 0.85f;
        float hiGuard = gainHi98 < gainHi995 ? gainHi98 : gainHi995;
        float rawG = gainMid < hiGuard ? gainMid : hiGuard;
        if (rawG < 0.25f) rawG = 0.25f;
        float ev = ll_log10f(rawG) * 3.32192809f; /* log2(rawG) */
        if (ev > 0.0f) {
            ev = ev * MPROF[cat].damping * (1.0f - MPROF[cat].nightPreserve * nightW);
        } else {
            ev = ev * (cat == 1 ? 0.85f : 0.72f);
        }
        if (ev < MPROF[cat].maxCutEv) ev = MPROF[cat].maxCutEv;
        if (ev > MPROF[cat].maxLiftEv) ev = MPROF[cat].maxLiftEv;
        gain = ll_pow2f(ev);
    }
    gain *= g_pack.exposure_gain;
    g_auto_gain = gain;
    *out_gain = (double)gain;

    /* 4. Convert 1296x972 recovered camRGB -> relExp (in-place in g_mtf_skirt[0..2], NEON 4-wide!) */
    /* The quarter-size grids are only consumed by MTF, halation and
     * adjacency. Do not construct unused stages on custom PHF rolls. */
    g_hal_active = 0;
    if (!(g_pack.flags & (2u | 4u | 8u))) goto release_pyramids;
    run_film_rows(exposure_worker);

    /* 5. Exact LookLab Tri-pack MTF Skirt (kept in g_mtf_skirt[0..2] for Pass 2!) +
     *    Exact 1/4-res Post-MTF relExp (stored temporarily in FP16 g_adj_comb[0..2] for Halation & Eberhard!) */
    const float sCore4[3]  = { 0.787f, 0.509f, 0.324f }; /* sigCore / 4 at 1296px */
    const float sSkirt4[3] = { 2.199f, 1.447f, 0.968f }; /* variance-matched sqrt((sigSkirt^2-1.6)/16) */
#ifdef OPT_PASS1_2C
    /* ceil(2.6 * sigma) for the two sets of fixed radii above. */
    const int rc[3] = {3,2,1}, rs[3] = {6,4,3};
    for (int c = 0; c < 3; c++) {
        struct mtf4_arg upper = { .core = q4_a, .skirt = q4_tmp, .c = c, .y0 = 0, .y1 = Q4_H / 2 };
        mtf4_kernel(upper.kc, rc[c], sCore4[c]);
        mtf4_kernel(upper.ks, rs[c], sSkirt4[c]);
        struct mtf4_arg lower = upper;
        lower.y0 = upper.y1;
        lower.y1 = Q4_H;
        parallel_pass1(mtf4_h_worker, &upper, &lower);
        parallel_pass1(mtf4_v_worker, &upper, &lower);
    }
#else
    const float32x4_t v082 = vdupq_n_f32(0.82f), v018_5 = vdupq_n_f32(0.18f);
    for (int c = 0; c < 3; c++) {
        /* 5a. Compute 1/4-res core -> store temporarily in g_adj_comb[c] (FP16) */
        unpack_f16_to_f32(g_mtf_skirt[c], q4_a, Q4_W * Q4_H);
        gauss_blur_1ch(q4_a, q4_tmp, q4_a, Q4_W, Q4_H, sCore4[c]);
        pack_f32_to_f16(q4_a, g_adj_comb[c], Q4_W * Q4_H);
        /* 5b. Compute 1/4-res skirt -> overwrite g_mtf_skirt[c] (FP16, kept for Pass 2!) */
        unpack_f16_to_f32(g_mtf_skirt[c], q4_a, Q4_W * Q4_H);
        gauss_blur_1ch(q4_a, q4_tmp, q4_a, Q4_W, Q4_H, sSkirt4[c]);
        pack_f32_to_f16(q4_a, g_mtf_skirt[c], Q4_W * Q4_H);
        /* 5c. Combine post-MTF relExp = 0.82*core4 + 0.18*skirt4 -> g_adj_comb[c] (FP16, NEON 4-wide!) */
        unpack_f16_to_f32(g_adj_comb[c], q4_tmp, Q4_W * Q4_H);
        for (int i = 0; i < Q4_W * Q4_H; i += 4)
            vst1q_f32(q4_tmp + i, vfmaq_f32(vmulq_f32(v082, vld1q_f32(q4_tmp + i)), v018_5, vld1q_f32(q4_a + i)));
        pack_f32_to_f16(q4_tmp, g_adj_comb[c], Q4_W * Q4_H);
    }

#endif
    /* 6. Exact Post-MTF 260x195 LookLab Bounce + Fresnel TIR Ring Halation (2-core!) */
    static float smallR[HAL_PITCH * HAL_H], smallG[HAL_PITCH * HAL_H], smallB[HAL_PITCH * HAL_H];
    int nx[HAL_W] = {0}, ny[HAL_H] = {0};
    int want_hal = (g_pack.flags & 4u) && g_pack.hal_str > 0.0f;
    if (want_hal) {
        memset(smallR, 0, sizeof(smallR));
        memset(smallG, 0, sizeof(smallG));
        memset(smallB, 0, sizeof(smallB));
    }
    const float thresh = ll_pow2f(g_pack.hal_thev);
    const float tR = thresh * 0.85f, tG = thresh * 0.95f, tB = thresh * 1.05f;
    for (int qx = 0; qx < Q4_W; qx++) {
        int hx = (qx * HAL_W) / Q4_W;
        hx_map[qx] = (uint16_t)(hx >= HAL_W ? HAL_W - 1 : hx);
        nx[hx_map[qx]]++;
    }
    int any_hot = 0;
    for (int qy = 0; want_hal && qy < Q4_H; qy++) {
        int hy = (qy * HAL_H) / Q4_H;
        ny[hy]++;
        int hrow = hy * HAL_PITCH + HAL_PAD;
        for (int x = 0; x < Q4_W; x += 4) {
            int pos = qy * Q4_W + x;
            float32x4_t r = load_half4(g_adj_comb[0] + pos);
            float32x4_t g = load_half4(g_adj_comb[1] + pos);
            float32x4_t b = load_half4(g_adj_comb[2] + pos);
            uint32x4_t hot = vorrq_u32(vcgtq_f32(r, vdupq_n_f32(tR)), vcgtq_f32(g, vdupq_n_f32(tG)));
            hot = vorrq_u32(hot, vcgtq_f32(b, vdupq_n_f32(tB)));
            if (!vmaxvq_u32(hot)) continue;
            for (int j = 0; j < 4; ++j) {
                if (!hot[j]) continue;
                float e0 = r[j], e1 = g[j], e2 = b[j];
                int hi = hrow + hx_map[x + j];
                any_hot = 1;
                float luma = 0.26f * e0 + 0.62f * e1 + 0.12f * e2;
                float el = luma > thresh ? (luma - thresh) / (1.0f + 0.06f * (luma - thresh)) : 0.0f;
                float er = e0   > tR     ? (e0   - tR)     / (1.0f + 0.06f * (e0   - tR))     : 0.0f;
                float eg = e1   > tG     ? (e1   - tG)     / (1.0f + 0.06f * (e1   - tG))     : 0.0f;
                float eb = e2   > tB     ? (e2   - tB)     / (1.0f + 0.06f * (e2   - tB))     : 0.0f;
                smallR[hi] += 0.75f * er + 0.25f * el;
                smallG[hi] += 0.70f * eg + 0.30f * el;
                smallB[hi] += eb;
            }
        }
    }

    if (any_hot) {
        float d = g_pack.hal_rad * ((float)HAL_W / 1400.0f); if (d < 1.5f) d = 1.5f;
        int rad = (int)(d * 5.2f + 0.5f); if (rad < 6) rad = 6; else if (rad > 20) rad = 20;
        int kw = rad * 2 + 1;
        static float kB[41 * 41], kT[41 * 41], ker[41 * 41];
        float sumB = 0.0f, sumT = 0.0f, sumK = 0.0f;
        float rc = 1.8f * d;
        for (int y = -rad; y <= rad; y++) {
            for (int x = -rad; x <= rad; x++) {
                float r = ll_sqrtf((float)(x * x + y * y));
                float denom = r * r + (1.6f * d) * (1.6f * d);
                float kb = (d * d) / (denom * ll_sqrtf(denom));
                float t = (r - rc) / (0.45f * d);
                float kt = ll_expf(-0.5f * t * t) / (1.0f + 0.15f * (r / d));
                int ki = (y + rad) * kw + (x + rad);
                kB[ki] = kb; sumB += kb; kT[ki] = kt; sumT += kt;
            }
        }
        for (int i = 0; i < kw * kw; i++) { ker[i] = 0.72f * (kB[i] / sumB) + 0.28f * (kT[i] / sumT); sumK += ker[i]; }
        for (int i = 0; i < kw * kw; i++) ker[i] /= sumK;

        uint16_t active[HAL_H] = {0};
        for (int y = 0; y < HAL_H; y++) {
            int row = y * HAL_PITCH + HAL_PAD;
            for (int x = 0; x < HAL_W; x++) {
                int i = row + x;
                if (smallR[i] == 0 && smallG[i] == 0 && smallB[i] == 0) continue;
                float inv = 1.0f / (float)(nx[x] * ny[y]);
                smallR[i] *= inv;
                smallG[i] *= inv;
                smallB[i] *= inv;
                int first = x > rad ? (x - rad) / HAL_BLOCK : 0;
                int last = (x + rad) / HAL_BLOCK;
                for (int j = first; j <= last; j++) active[y] |= 1u << j;
            }
            float *planes[] = { smallR + row, smallG + row, smallB + row };
            for (int c = 0; c < 3; c++) {
                float *p = planes[c];
                for (int j = 1; j <= rad; j++) {
                    p[-j] = p[0];
                    p[HAL_W - 1 + j] = p[HAL_W - 1];
                }
            }
        }
        struct hal_conv_arg h0 = { 0, HAL_H / 2, rad, kw, ker, smallR, smallG, smallB, active };
        struct hal_conv_arg h1 = { HAL_H / 2, HAL_H, rad, kw, ker, smallR, smallG, smallB, active };
        volatile int32_t hdone = 0;
        int64_t htid = a64_spawn(hal_conv_worker, &h1, (uint8_t *)thr_stack + 128 * 1024, &hdone);
        hal_conv_worker(&h0);
        if (htid > 0) a64_join(&hdone);
        else hal_conv_worker(&h1);

        float hgain = g_pack.hal_str * 1.45f;
        g_hal_gr = g_pack.hal_tint[0] * hgain;
        g_hal_gg = g_pack.hal_tint[1] * hgain;
        g_hal_gb = (g_pack.hal_tint[2] > 0.04f ? g_pack.hal_tint[2] : 0.04f) * hgain;
        g_hal_active = 1;
    }

    /* 7. Convert post-MTF + Halation 1/4-res relExp -> Negative CMY Density dNeg (Q13 in g_adj_comb, NEON 4-wide!) */
    if (!(g_pack.flags & 8u)) goto release_pyramids;
    run_film_rows(density_worker);

    const float32x4_t v0_7 = vdupq_n_f32(0.0f), v799_7 = vdupq_n_f32(7.99f), v8192_7 = vdupq_n_f32(8192.0f), v05_7 = vdupq_n_f32(0.5f);
    /* 8. Blur 1/4-res + 1/8-res Eberhard Pyramid 100% IN CACHED RAM (NEON!) */
    float *dm8 = q4_tmp;                  /* 1.26 MB */
    float *t8  = q4_tmp + Q8_W * Q8_H;    /* 1.26 MB */
    const float32x4_t v025_8 = vdupq_n_f32(0.25f);
    const float32x4_t v024_8 = vdupq_n_f32(0.24f), v014_8 = vdupq_n_f32(0.14f);
    static float dm8_up_f[Q4_W]  __attribute__((aligned(64)));
    for (int c = 0; c < 3; c++) {
        uint16_t *q13 = g_adj_comb[c];
        for (int i = 0; i < Q4_W * Q4_H; i += 4)
            vst1q_f32(q4_a + i, vcvtq_n_f32_u32(vmovl_u16(vld1_u16(q13 + i)), 13));
        /* Downsample 1/4 -> 1/8 into dm8 (NEON 4x2 -> 4!) */
        for (int y = 0; y < Q8_H; y++) {
            const float *r0 = q4_a + (y * 2) * Q4_W, *r1 = q4_a + (y * 2 + 1) * Q4_W;
            float *d = dm8 + y * Q8_W;
            for (int x = 0; x < Q8_W; x += 4) {
                float32x4x2_t p0 = vld2q_f32(r0 + x * 2);
                float32x4x2_t p1 = vld2q_f32(r1 + x * 2);
                vst1q_f32(d + x, vmulq_f32(vaddq_f32(vaddq_f32(p0.val[0], p0.val[1]), vaddq_f32(p1.val[0], p1.val[1])), v025_8));
            }
        }
        blur_box3_inplace(dm8, t8, Q8_W, Q8_H, 11.66f);
        static uint16_t g_dm8_q13[Q8_W * Q8_H];
        for (int i = 0; i < Q8_W * Q8_H; i += 4) {
            float32x4_t v = vminq_f32(v799_7, vmaxq_f32(v0_7, vld1q_f32(dm8 + i)));
            vst1_u16(g_dm8_q13 + i, vqmovn_u32(vcvtq_u32_f32(vfmaq_f32(v05_7, v, v8192_7))));
        }
        blur_box3_inplace(q4_a, q4_tmp, Q4_W, Q4_H, 4.15f);
        /* Pre-combine comb4 = 0.24*de4 + 0.14*bilinear(dm8) back into Q13 g_adj_comb[c] (NEON!) */
        for (int y = 0; y < Q4_H; y++) {
            upsample_q13(g_dm8_q13, dm8_up_f, Q8_W, Q8_H, y);
            const float *er = q4_a + y * Q4_W;
            uint16_t *dr = q13 + y * Q4_W;
            for (int x = 0; x < Q4_W; x += 4) {
                float32x4_t v = vfmaq_f32(vmulq_f32(vld1q_f32(er + x), v024_8), vld1q_f32(dm8_up_f + x), v014_8);
                v = vminq_f32(v799_7, vmaxq_f32(v0_7, v));
                vst1_u16(dr + x, vqmovn_u32(vcvtq_u32_f32(vfmaq_f32(v05_7, v, v8192_7))));
            }
        }
    }
release_pyramids:
    sys_munmap(q4_a, q4_f32_b);
    sys_munmap(q4_tmp, q4_f32_b);
}

/* ============================================================================
 * 4. STAGE 0: Fast Burst-Buffered BAYER12 Unpack (Pre-WB [0..1]) + 5x5 MHC
 * ============================================================================ */
static HOT_O3 void unpack_bayer12_row(const uint8_t *restrict ddr_row, uint8_t *restrict l1_row,
                                      float *restrict dst, int is_odd_row)
{
    /* Burst-copy 8576 B from uncached /dev/mem into L1 cache FIRST -> 10x faster! */
    ddr_read_aligned(l1_row, ddr_row, RAW_STRIDE);

    const float bl_e = is_odd_row ? g_bl[2] : g_bl[0];
    const float bl_o = is_odd_row ? g_bl[3] : g_bl[1];
    const float ir_e = is_odd_row ? g_inv_rng[2] : g_inv_rng[0];
    const float ir_o = is_odd_row ? g_inv_rng[3] : g_inv_rng[1];
    float bla[4] = { bl_e, bl_o, bl_e, bl_o };
    float ira[4] = { ir_e, ir_o, ir_e, ir_o };
    const float32x4_t vbl = vld1q_f32(bla), vir = vld1q_f32(ira), vzero = vdupq_n_f32(0.0f);

    for (int g = 0; g < 520; g += 2) {
        const uint8_t *p = l1_row + g * 16, *q = p + 16;
        uint32_t u[20];
        u[0]  = (uint32_t)p[0] | (((uint32_t)p[1] & 0x0fu) << 8);
        u[1]  = ((uint32_t)p[1] >> 4) | ((uint32_t)p[2] << 4);
        u[2]  = (uint32_t)p[3] | (((uint32_t)p[4] & 0x0fu) << 8);
        u[3]  = ((uint32_t)p[4] >> 4) | ((uint32_t)p[5] << 4);
        u[4]  = (uint32_t)p[6] | (((uint32_t)p[7] & 0x0fu) << 8);
        u[5]  = ((uint32_t)p[7] >> 4) | ((uint32_t)p[8] << 4);
        u[6]  = (uint32_t)p[9] | (((uint32_t)p[10] & 0x0fu) << 8);
        u[7]  = ((uint32_t)p[10] >> 4) | ((uint32_t)p[11] << 4);
        u[8]  = (uint32_t)p[12] | (((uint32_t)p[13] & 0x0fu) << 8);
        u[9]  = ((uint32_t)p[13] >> 4) | ((uint32_t)p[14] << 4);
        u[10] = (uint32_t)q[0] | (((uint32_t)q[1] & 0x0fu) << 8);
        u[11] = ((uint32_t)q[1] >> 4) | ((uint32_t)q[2] << 4);
        u[12] = (uint32_t)q[3] | (((uint32_t)q[4] & 0x0fu) << 8);
        u[13] = ((uint32_t)q[4] >> 4) | ((uint32_t)q[5] << 4);
        u[14] = (uint32_t)q[6] | (((uint32_t)q[7] & 0x0fu) << 8);
        u[15] = ((uint32_t)q[7] >> 4) | ((uint32_t)q[8] << 4);
        u[16] = (uint32_t)q[9] | (((uint32_t)q[10] & 0x0fu) << 8);
        u[17] = ((uint32_t)q[10] >> 4) | ((uint32_t)q[11] << 4);
        u[18] = (uint32_t)q[12] | (((uint32_t)q[13] & 0x0fu) << 8);
        u[19] = ((uint32_t)q[13] >> 4) | ((uint32_t)q[14] << 4);
        float *d = dst + g * 10;
        vst1q_f32(d + 0,  vmulq_f32(vmaxq_f32(vsubq_f32(vcvtq_f32_u32(vld1q_u32(u + 0)),  vbl), vzero), vir));
        vst1q_f32(d + 4,  vmulq_f32(vmaxq_f32(vsubq_f32(vcvtq_f32_u32(vld1q_u32(u + 4)),  vbl), vzero), vir));
        vst1q_f32(d + 8,  vmulq_f32(vmaxq_f32(vsubq_f32(vcvtq_f32_u32(vld1q_u32(u + 8)),  vbl), vzero), vir));
        vst1q_f32(d + 12, vmulq_f32(vmaxq_f32(vsubq_f32(vcvtq_f32_u32(vld1q_u32(u + 12)), vbl), vzero), vir));
        vst1q_f32(d + 16, vmulq_f32(vmaxq_f32(vsubq_f32(vcvtq_f32_u32(vld1q_u32(u + 16)), vbl), vzero), vir));
    }
}

static HOT_O3 void demosaic_and_color_row(
    const float *restrict r_m2, const float *restrict r_m1, const float *restrict r_0,
    const float *restrict r_p1, const float *restrict r_p2,
    float *restrict outR, float *restrict outG, float *restrict outB, int is_odd_row, int out_y)
{
    const float32x4_t c0125 = vdupq_n_f32(0.125f), c4 = vdupq_n_f32(4.0f), c5 = vdupq_n_f32(5.0f);
    const float32x4_t c6 = vdupq_n_f32(6.0f), c2 = vdupq_n_f32(2.0f), c15 = vdupq_n_f32(1.5f);
    const float32x4_t c05 = vdupq_n_f32(0.5f), czero = vdupq_n_f32(0.0f);
    const float *p_m2 = r_m2 + CROP_X0, *p_m1 = r_m1 + CROP_X0, *p_0 = r_0 + CROP_X0;
    const float *p_p1 = r_p1 + CROP_X0, *p_p2 = r_p2 + CROP_X0;

    for (int x = 0; x < OUT_W; x += 8) {
        float32x4x2_t c0 = vld2q_f32(p_0 + x);
        float32x4x2_t cm1 = vld2q_f32(p_m1 + x), cp1 = vld2q_f32(p_p1 + x);
        float32x4x2_t cm2 = vld2q_f32(p_m2 + x), cp2 = vld2q_f32(p_p2 + x);
        float32x4x2_t c0_l1 = vld2q_f32(p_0 + x - 1), c0_r1 = vld2q_f32(p_0 + x + 1);
        float32x4x2_t c0_l2 = vld2q_f32(p_0 + x - 2), c0_r2 = vld2q_f32(p_0 + x + 2);
        float32x4x2_t cm1_l1 = vld2q_f32(p_m1 + x - 1), cm1_r1 = vld2q_f32(p_m1 + x + 1);
        float32x4x2_t cp1_l1 = vld2q_f32(p_p1 + x - 1), cp1_r1 = vld2q_f32(p_p1 + x + 1);

        if (!is_odd_row) {
            float32x4_t R_e = c0.val[0];
            float32x4_t nsew_e = vaddq_f32(vaddq_f32(cm1.val[0], cp1.val[0]), vaddq_f32(c0_l1.val[0], c0_r1.val[0]));
            float32x4_t nsew2_e = vaddq_f32(vaddq_f32(cm2.val[0], cp2.val[0]), vaddq_f32(c0_l2.val[0], c0_r2.val[0]));
            float32x4_t diag_e = vaddq_f32(vaddq_f32(cm1_l1.val[0], cm1_r1.val[0]), vaddq_f32(cp1_l1.val[0], cp1_r1.val[0]));
            float32x4_t G_e = vmulq_f32(vsubq_f32(vfmaq_f32(vmulq_f32(c4, R_e), c2, nsew_e), nsew2_e), c0125);
            float32x4_t B_e = vmulq_f32(vfmsq_f32(vfmaq_f32(vmulq_f32(c6, R_e), c2, diag_e), c15, nsew2_e), c0125);
            float32x4_t G_o = c0.val[1];
            float32x4_t we_o = vaddq_f32(c0_l1.val[1], c0_r1.val[1]), ns_o = vaddq_f32(cm1.val[1], cp1.val[1]);
            float32x4_t diag_o = vaddq_f32(vaddq_f32(cm1_l1.val[1], cm1_r1.val[1]), vaddq_f32(cp1_l1.val[1], cp1_r1.val[1]));
            float32x4_t ew2_o = vaddq_f32(c0_l2.val[1], c0_r2.val[1]), ns2_o = vaddq_f32(cm2.val[1], cp2.val[1]);
            float32x4_t base_o = vsubq_f32(vmulq_f32(c5, G_o), diag_o);
            float32x4_t R_o = vmulq_f32(vfmaq_f32(vsubq_f32(vfmaq_f32(base_o, c4, we_o), ew2_o), c05, ns2_o), c0125);
            float32x4_t B_o = vmulq_f32(vfmaq_f32(vsubq_f32(vfmaq_f32(base_o, c4, ns_o), ns2_o), c05, ew2_o), c0125);
            float32x4x2_t stR = {{ vmaxq_f32(R_e, czero), vmaxq_f32(R_o, czero) }};
            float32x4x2_t stG = {{ vmaxq_f32(G_e, czero), vmaxq_f32(G_o, czero) }};
            float32x4x2_t stB = {{ vmaxq_f32(B_e, czero), vmaxq_f32(B_o, czero) }};
            vst2q_f32(outR + x, stR); vst2q_f32(outG + x, stG); vst2q_f32(outB + x, stB);
        } else {
            float32x4_t G_e = c0.val[0];
            float32x4_t we_e = vaddq_f32(c0_l1.val[0], c0_r1.val[0]), ns_e = vaddq_f32(cm1.val[0], cp1.val[0]);
            float32x4_t diag_e = vaddq_f32(vaddq_f32(cm1_l1.val[0], cm1_r1.val[0]), vaddq_f32(cp1_l1.val[0], cp1_r1.val[0]));
            float32x4_t ew2_e = vaddq_f32(c0_l2.val[0], c0_r2.val[0]), ns2_e = vaddq_f32(cm2.val[0], cp2.val[0]);
            float32x4_t base_e = vsubq_f32(vmulq_f32(c5, G_e), diag_e);
            float32x4_t R_e = vmulq_f32(vfmaq_f32(vsubq_f32(vfmaq_f32(base_e, c4, ns_e), ns2_e), c05, ew2_e), c0125);
            float32x4_t B_e = vmulq_f32(vfmaq_f32(vsubq_f32(vfmaq_f32(base_e, c4, we_e), ew2_e), c05, ns2_e), c0125);
            float32x4_t B_o = c0.val[1];
            float32x4_t nsew_o = vaddq_f32(vaddq_f32(cm1.val[1], cp1.val[1]), vaddq_f32(c0_l1.val[1], c0_r1.val[1]));
            float32x4_t nsew2_o = vaddq_f32(vaddq_f32(cm2.val[1], cp2.val[1]), vaddq_f32(c0_l2.val[1], c0_r2.val[1]));
            float32x4_t diag_o = vaddq_f32(vaddq_f32(cm1_l1.val[1], cm1_r1.val[1]), vaddq_f32(cp1_l1.val[1], cp1_r1.val[1]));
            float32x4_t G_o = vmulq_f32(vsubq_f32(vfmaq_f32(vmulq_f32(c4, B_o), c2, nsew_o), nsew2_o), c0125);
            float32x4_t R_o = vmulq_f32(vfmsq_f32(vfmaq_f32(vmulq_f32(c6, B_o), c2, diag_o), c15, nsew2_o), c0125);
            float32x4x2_t stR = {{ vmaxq_f32(R_e, czero), vmaxq_f32(R_o, czero) }};
            float32x4x2_t stG = {{ vmaxq_f32(G_e, czero), vmaxq_f32(G_o, czero) }};
            float32x4x2_t stB = {{ vmaxq_f32(B_e, czero), vmaxq_f32(B_o, czero) }};
            vst2q_f32(outR + x, stR); vst2q_f32(outG + x, stG); vst2q_f32(outB + x, stB);
        }
    }

    /* Exact LookLab Highlight Recovery (fast-skipped on 99.9% of pixels where max <= 0.985!) */
    if (g_any_clipped) {
        float gy_f = ((float)out_y * 0.25f - 3.5f) * 0.125f;
        for (int x = 0; x < OUT_W; x++) {
            if (outR[x] > 0.985f || outG[x] > 0.985f || outB[x] > 0.985f) {
                recover_hl_pixel(outR + x, outG + x, outB + x, outG[x], ((float)x * 0.25f - 3.5f) * 0.125f, gy_f);
            }
        }
    }

    /* Apply exact asShot WB * OM-3 cmatrix * LookLab layerMat * autoGain -> relExp! */
    const float32x4_t c00 = vdupq_n_f32( 1.453125f * g_wb[0]), c01 = vdupq_n_f32(-0.34375f  * g_wb[1]), c02 = vdupq_n_f32(-0.109375f * g_wb[2]);
    const float32x4_t c10 = vdupq_n_f32(-0.1484375f* g_wb[0]), c11 = vdupq_n_f32( 1.34375f  * g_wb[1]), c12 = vdupq_n_f32(-0.1953125f* g_wb[2]);
    const float32x4_t c20 = vdupq_n_f32( 0.0234375f* g_wb[0]), c21 = vdupq_n_f32(-0.21875f  * g_wb[1]), c22 = vdupq_n_f32( 1.1953125f* g_wb[2]);
    const float g = g_auto_gain;
    const float32x4_t l00 = vdupq_n_f32(g_pack.layer_mat[0]*g), l01 = vdupq_n_f32(g_pack.layer_mat[1]*g), l02 = vdupq_n_f32(g_pack.layer_mat[2]*g);
    const float32x4_t l10 = vdupq_n_f32(g_pack.layer_mat[3]*g), l11 = vdupq_n_f32(g_pack.layer_mat[4]*g), l12 = vdupq_n_f32(g_pack.layer_mat[5]*g);
    const float32x4_t l20 = vdupq_n_f32(g_pack.layer_mat[6]*g), l21 = vdupq_n_f32(g_pack.layer_mat[7]*g), l22 = vdupq_n_f32(g_pack.layer_mat[8]*g);
    const float32x4_t vmin_e = vdupq_n_f32(1e-5f);

    for (int x = 0; x < OUT_W; x += 4) {
        float32x4_t r = vld1q_f32(outR + x), gg = vld1q_f32(outG + x), b = vld1q_f32(outB + x);
        float32x4_t lr = vmaxq_f32(vfmaq_f32(vfmaq_f32(vmulq_f32(c00, r), c01, gg), c02, b), czero);
        float32x4_t lg = vmaxq_f32(vfmaq_f32(vfmaq_f32(vmulq_f32(c10, r), c11, gg), c12, b), czero);
        float32x4_t lb = vmaxq_f32(vfmaq_f32(vfmaq_f32(vmulq_f32(c20, r), c21, gg), c22, b), czero);
        vst1q_f32(outR + x, vmaxq_f32(vfmaq_f32(vfmaq_f32(vmulq_f32(l00, lr), l01, lg), l02, lb), vmin_e));
        vst1q_f32(outG + x, vmaxq_f32(vfmaq_f32(vfmaq_f32(vmulq_f32(l10, lr), l11, lg), l12, lb), vmin_e));
        vst1q_f32(outB + x, vmaxq_f32(vfmaq_f32(vfmaq_f32(vmulq_f32(l20, lr), l21, lg), l22, lb), vmin_e));
    }
}

/* ============================================================================
 * 5. STAGE 1: Exact LookLab Dual-Gaussian Tri-pack Emulsion MTF
 *    0.82 * core(sig=[3.15, 2.04, 1.30]px) + 0.18 * skirt(sig=[8.89, 5.92, 4.07]px)
 *    Leaves sR/sG/sB[0..31] INTACT for 16-row sliding-window reuse!
 * ============================================================================ */
#ifdef OPT_S1_SLIDE
/* ---- OPT 2: Sliding Horizontal MTF (zero duplicate rows!) + 256px L1 X-Tiling + Fused NEON Skirt ---- */
static HOT_O3 void hblur_row_1ch(const float *restrict s, float *restrict d, int c) {
    const int rad = g_mtf_rad[c];
    const float *ker = g_mtf_ker[c];
    float32x4_t vker[9];
    for (int k = 0; k <= rad; k++) vker[k] = vdupq_n_f32(ker[k]);
    for (int x = 0; x < rad; x++) {
        float acc = s[x] * ker[0];
        for (int k = 1; k <= rad; k++) acc += (s[x - k < 0 ? 0 : x - k] + s[x + k]) * ker[k];
        d[x] = acc;
    }
    int x = rad;
    for (; x + 8 <= OUT_W - rad; x += 8) {
        float32x4_t a0 = vmulq_f32(vker[0], vld1q_f32(s + x));
        float32x4_t a1 = vmulq_f32(vker[0], vld1q_f32(s + x + 4));
        for (int k = 1; k <= rad; k++) {
            float32x4_t vk = vker[k];
            a0 = vfmaq_f32(a0, vk, vaddq_f32(vld1q_f32(s + x - k), vld1q_f32(s + x + k)));
            a1 = vfmaq_f32(a1, vk, vaddq_f32(vld1q_f32(s + x + 4 - k), vld1q_f32(s + x + 4 + k)));
        }
        vst1q_f32(d + x, a0);
        vst1q_f32(d + x + 4, a1);
    }
    for (; x + 4 <= OUT_W - rad; x += 4) {
        float32x4_t a = vmulq_f32(vker[0], vld1q_f32(s + x));
        for (int k = 1; k <= rad; k++)
            a = vfmaq_f32(a, vker[k], vaddq_f32(vld1q_f32(s + x - k), vld1q_f32(s + x + k)));
        vst1q_f32(d + x, a);
    }
    for (; x < OUT_W; x++) {
        float acc = s[x] * ker[0];
        for (int k = 1; k <= rad; k++) acc += (s[x - k] + s[x + k >= OUT_W ? OUT_W - 1 : x + k]) * ker[k];
        d[x] = acc;
    }
}

static HOT_O3 void stage1_dual_mtf_v_tiled(
    const float *restrict hR, const float *restrict hG, const float *restrict hB,
    float *restrict outR, float *restrict outG, float *restrict outB,
    float *restrict row_sk, float *restrict row_sk_full, int y_base)
{
    const float *srcs[3] = { hR, hG, hB };
    float *dsts[3] = { outR, outG, outB };
    const float32x4_t v082 = vdupq_n_f32(0.82f);
    static const float w4_arr[4] = { 0.125f, 0.375f, 0.625f, 0.875f };
    const float32x4_t vw4 = vld1q_f32(w4_arr);

    for (int c = 0; c < 3; c++) {
        const float *hbuf = srcs[c];
        float *dst = dsts[c];
        const int rad = g_mtf_rad[c];
        const float *ker = g_mtf_ker[c];
        float32x4_t vker[9];
        for (int k = 0; k <= rad; k++) vker[k] = vdupq_n_f32(ker[k]);
        const uint16_t *sk_base = g_mtf_skirt[c];

        for (int r = 0; r < STRIP_H; r++) {
            int y = r + MTF_PAD;
            const float *s0 = hbuf + y * OUT_W;
            const float *sm[9], *sp[9];
            for (int k = 1; k <= rad; k++) {
                sm[k] = hbuf + (y - k) * OUT_W;
                sp[k] = hbuf + (y + k) * OUT_W;
            }
            float *d = dst + r * OUT_W;

            /* 1. Pre-interpolate 1/4-res FP16 skirt row -> exact 5184-wide L1 buffer in NEON */
            int gy = y_base + r;
            float fy4 = ((float)gy + 0.5f) * 0.25f - 0.5f;
            if (fy4 < 0.0f) fy4 = 0.0f; else if (fy4 > (float)(Q4_H - 1)) fy4 = (float)(Q4_H - 1);
            int y40 = (int)fy4, y41 = (y40 + 1 < Q4_H) ? y40 + 1 : y40;
            float ty4 = fy4 - (float)y40;
            const float32x4_t vw0 = vdupq_n_f32((1.0f - ty4) * 0.18f), vw1 = vdupq_n_f32(ty4 * 0.18f);
            const uint16_t *sr0 = sk_base + y40 * Q4_W, *sr1 = sk_base + y41 * Q4_W;
            for (int qx = 0; qx < Q4_W; qx += 4) {
                float32x4_t f0 = vcvt_f32_f16(vreinterpret_f16_u16(vld1_u16(sr0 + qx)));
                float32x4_t f1 = vcvt_f32_f16(vreinterpret_f16_u16(vld1_u16(sr1 + qx)));
                vst1q_f32(row_sk + qx, vfmaq_f32(vmulq_f32(f0, vw0), f1, vw1));
            }
            row_sk_full[0] = row_sk[0]; row_sk_full[1] = row_sk[0];
            for (int qx = 0; qx < Q4_W - 1; qx++) {
                float a = row_sk[qx], diff = row_sk[qx + 1] - a;
                vst1q_f32(row_sk_full + (qx << 2) + 2, vfmaq_f32(vdupq_n_f32(a), vdupq_n_f32(diff), vw4));
            }
            row_sk_full[OUT_W - 2] = row_sk[Q4_W - 1];
            row_sk_full[OUT_W - 1] = row_sk[Q4_W - 1];

            /* 2. Fused Vertical Core MTF + 0.18*Skirt (2x4 NEON unrolled, single write!) */
            for (int x = 0; x < OUT_W; x += 8) {
                float32x4_t a0 = vmulq_f32(vker[0], vld1q_f32(s0 + x));
                float32x4_t a1 = vmulq_f32(vker[0], vld1q_f32(s0 + x + 4));
                for (int k = 1; k <= rad; k++) {
                    float32x4_t vk = vker[k];
                    a0 = vfmaq_f32(a0, vk, vaddq_f32(vld1q_f32(sm[k] + x), vld1q_f32(sp[k] + x)));
                    a1 = vfmaq_f32(a1, vk, vaddq_f32(vld1q_f32(sm[k] + x + 4), vld1q_f32(sp[k] + x + 4)));
                }
                vst1q_f32(d + x,     vfmaq_f32(vld1q_f32(row_sk_full + x),     v082, a0));
                vst1q_f32(d + x + 4, vfmaq_f32(vld1q_f32(row_sk_full + x + 4), v082, a1));
            }
        }
    }
}

#if defined(OPT_ALG_A) || defined(OPT_ALG_C)
static HOT_O3 void ds2x2_row_neon(const float *restrict r0, const float *restrict r1, float *restrict dst) {
    const float32x4_t v025 = vdupq_n_f32(0.25f);
    for (int x = 0; x < HALF_W; x += 4) {
        int sx = x << 1;
        float32x4_t a0 = vaddq_f32(vld1q_f32(r0 + sx),     vld1q_f32(r1 + sx));
        float32x4_t a1 = vaddq_f32(vld1q_f32(r0 + sx + 4), vld1q_f32(r1 + sx + 4));
        vst1q_f32(dst + x, vmulq_f32(vpaddq_f32(a0, a1), v025));
    }
}

static inline __attribute__((always_inline)) void hblur_half_radius(
        const float *restrict s, float *restrict d, int c, int rad) {
    const float *ker = g_mtf_ker_h[c];
    float32x4_t vker[6];
    for (int k = 0; k <= rad; k++) vker[k] = vdupq_n_f32(ker[k]);
    for (int x = 0; x < rad; x++) {
        float acc = s[x] * ker[0];
        for (int k = 1; k <= rad; k++) acc += (s[x - k < 0 ? 0 : x - k] + s[x + k]) * ker[k];
        d[x] = acc;
    }
    int x = rad;
    for (; x + 8 <= HALF_W - rad; x += 8) {
        float32x4_t a0 = vmulq_f32(vker[0], vld1q_f32(s + x));
        float32x4_t a1 = vmulq_f32(vker[0], vld1q_f32(s + x + 4));
        for (int k = 1; k <= rad; k++) {
            float32x4_t vk = vker[k];
            a0 = vfmaq_f32(a0, vk, vaddq_f32(vld1q_f32(s + x - k), vld1q_f32(s + x + k)));
            a1 = vfmaq_f32(a1, vk, vaddq_f32(vld1q_f32(s + x + 4 - k), vld1q_f32(s + x + 4 + k)));
        }
        vst1q_f32(d + x, a0);
        vst1q_f32(d + x + 4, a1);
    }
    for (; x + 4 <= HALF_W - rad; x += 4) {
        float32x4_t a = vmulq_f32(vker[0], vld1q_f32(s + x));
        for (int k = 1; k <= rad; k++)
            a = vfmaq_f32(a, vker[k], vaddq_f32(vld1q_f32(s + x - k), vld1q_f32(s + x + k)));
        vst1q_f32(d + x, a);
    }
    for (; x < HALF_W; x++) {
        float acc = s[x] * ker[0];
        for (int k = 1; k <= rad; k++) acc += (s[x - k] + s[x + k >= HALF_W ? HALF_W - 1 : x + k]) * ker[k];
        d[x] = acc;
    }
}
static HOT_O3 void hblur_half_1ch(const float *restrict s, float *restrict d, int c) {
    if (c == 0) hblur_half_radius(s, d, 0, 4);
    else if (c == 1) hblur_half_radius(s, d, 1, 3);
    else hblur_half_radius(s, d, 2, 2);
}
#endif

#ifdef OPT_ALG_A
/* ---- ALG A: Multi-Scale Nyquist MTF (R & G at 1/2-res 2592px -> NEON 2x upsample + 0.18*skirt; B exact full-res) ---- */
static HOT_O3 void stage1_nyquist_mtf(
    const float *restrict hR2, const float *restrict hG2, const float *restrict hB,
    float *restrict outR, float *restrict outG, float *restrict outB,
    float *restrict v_half, float *restrict ds_tmp,
    float *restrict row_sk, float *restrict row_sk_full, int y_base)
{
    const float *hsrcs[2] = { hR2, hG2 };
    float *hdsts[2] = { outR, outG };
    const float32x4_t v082 = vdupq_n_f32(0.82f);
    const float32x4_t v075 = vdupq_n_f32(0.75f), v025 = vdupq_n_f32(0.25f);
    static const float w4_arr[4] = { 0.125f, 0.375f, 0.625f, 0.875f };
    const float32x4_t vw4 = vld1q_f32(w4_arr);

    /* Channels 0 (R) & 1 (G): Half-res vertical blur (10 rows: hy=3..12) + center-aligned 2x bilinear upsample + 0.18*skirt */
    for (int c = 0; c < 2; c++) {
        const float *hbuf = hsrcs[c];
        float *dst = hdsts[c];
        const int rad = g_mtf_rad_h[c];
        const float *ker = g_mtf_ker_h[c];
        float32x4_t vker[6];
        for (int k = 0; k <= rad; k++) vker[k] = vdupq_n_f32(ker[k]);

        for (int hr = 0; hr < 10; hr++) {
            int hy = hr + 3; /* active half-res rows are 4..11; 3 and 12 give exact vertical neighbors! */
            const float *s0 = hbuf + hy * HALF_W;
            const float *sm[6], *sp[6];
            for (int k = 1; k <= rad; k++) {
                int ym = hy - k < 0 ? 0 : hy - k;
                int yp = hy + k > 15 ? 15 : hy + k;
                sm[k] = hbuf + ym * HALF_W;
                sp[k] = hbuf + yp * HALF_W;
            }
            float *dv = v_half + hr * HALF_W;
            for (int x = 0; x < HALF_W; x += 8) {
                float32x4_t a0 = vmulq_f32(vker[0], vld1q_f32(s0 + x));
                float32x4_t a1 = vmulq_f32(vker[0], vld1q_f32(s0 + x + 4));
                for (int k = 1; k <= rad; k++) {
                    float32x4_t vk = vker[k];
                    a0 = vfmaq_f32(a0, vk, vaddq_f32(vld1q_f32(sm[k] + x), vld1q_f32(sp[k] + x)));
                    a1 = vfmaq_f32(a1, vk, vaddq_f32(vld1q_f32(sm[k] + x + 4), vld1q_f32(sp[k] + x + 4)));
                }
                vst1q_f32(dv + x, a0);
                vst1q_f32(dv + x + 4, a1);
            }
        }

        const uint16_t *sk_base = g_mtf_skirt[c];
        for (int r = 0; r < STRIP_H; r++) {
            /* 1. Expand 1/4-res FP16 skirt */
            int gy = y_base + r;
            float fy4 = ((float)gy + 0.5f) * 0.25f - 0.5f;
            if (fy4 < 0.0f) fy4 = 0.0f; else if (fy4 > (float)(Q4_H - 1)) fy4 = (float)(Q4_H - 1);
            int y40 = (int)fy4, y41 = (y40 + 1 < Q4_H) ? y40 + 1 : y40;
            float ty4 = fy4 - (float)y40;
            const float32x4_t vw0 = vdupq_n_f32((1.0f - ty4) * 0.18f), vw1 = vdupq_n_f32(ty4 * 0.18f);
            const uint16_t *sr0 = sk_base + y40 * Q4_W, *sr1 = sk_base + y41 * Q4_W;
            for (int qx = 0; qx < Q4_W; qx += 4) {
                float32x4_t f0 = vcvt_f32_f16(vreinterpret_f16_u16(vld1_u16(sr0 + qx)));
                float32x4_t f1 = vcvt_f32_f16(vreinterpret_f16_u16(vld1_u16(sr1 + qx)));
                vst1q_f32(row_sk + qx, vfmaq_f32(vmulq_f32(f0, vw0), f1, vw1));
            }
            row_sk_full[0] = row_sk[0]; row_sk_full[1] = row_sk[0];
            for (int qx = 0; qx < Q4_W - 1; qx++) {
                float a = row_sk[qx], diff = row_sk[qx + 1] - a;
                vst1q_f32(row_sk_full + (qx << 2) + 2, vfmaq_f32(vdupq_n_f32(a), vdupq_n_f32(diff), vw4));
            }
            row_sk_full[OUT_W - 2] = row_sk[Q4_W - 1];
            row_sk_full[OUT_W - 1] = row_sk[Q4_W - 1];

            /* 2. Center-aligned vertical 2x blend -> ds_tmp[HALF_W] */
            int hr_c = 1 + (r >> 1);
            int hr_n = (r & 1) ? (hr_c + 1) : (hr_c - 1);
            const float *va = v_half + hr_c * HALF_W, *vb = v_half + hr_n * HALF_W;
            for (int hx = 0; hx < HALF_W; hx += 4)
                vst1q_f32(ds_tmp + hx, vfmaq_f32(vmulq_f32(vld1q_f32(va + hx), v075), vld1q_f32(vb + hx), v025));

            /* 3. Center-aligned horizontal 2x upsample fused with 0.82*core + 0.18*skirt -> dst */
            float *d = dst + r * OUT_W;
            d[0] = ds_tmp[0] * 0.82f + row_sk_full[0];
            d[1] = (0.75f * ds_tmp[0] + 0.25f * ds_tmp[1]) * 0.82f + row_sk_full[1];
            int hx = 1;
            for (; hx + 4 <= HALF_W - 1; hx += 4) {
                float32x4_t vc = vld1q_f32(ds_tmp + hx);
                float32x4_t vl = vld1q_f32(ds_tmp + hx - 1);
                float32x4_t vr = vld1q_f32(ds_tmp + hx + 1);
                float32x4_t vc75 = vmulq_f32(vc, v075);
                float32x4_t ve = vfmaq_f32(vc75, vl, v025);
                float32x4_t vo = vfmaq_f32(vc75, vr, v025);
                float32x4_t p0 = vzip1q_f32(ve, vo);
                float32x4_t p1 = vzip2q_f32(ve, vo);
                int ox = hx << 1;
                vst1q_f32(d + ox,     vfmaq_f32(vld1q_f32(row_sk_full + ox),     v082, p0));
                vst1q_f32(d + ox + 4, vfmaq_f32(vld1q_f32(row_sk_full + ox + 4), v082, p1));
            }
            for (; hx < HALF_W - 1; hx++) {
                int ox = hx << 1;
                d[ox]     = (0.75f * ds_tmp[hx] + 0.25f * ds_tmp[hx - 1]) * 0.82f + row_sk_full[ox];
                d[ox + 1] = (0.75f * ds_tmp[hx] + 0.25f * ds_tmp[hx + 1]) * 0.82f + row_sk_full[ox + 1];
            }
            d[OUT_W - 2] = (0.75f * ds_tmp[HALF_W - 1] + 0.25f * ds_tmp[HALF_W - 2]) * 0.82f + row_sk_full[OUT_W - 2];
            d[OUT_W - 1] = ds_tmp[HALF_W - 1] * 0.82f + row_sk_full[OUT_W - 1];
        }
    }

    /* Channel 2 (B): Exact Full-Res Vertical Core MTF (rad=3) + 0.18*Skirt */
    {
        const int c = 2;
        const int rad = g_mtf_rad[c];
        const float *ker = g_mtf_ker[c];
        float32x4_t vker[9];
        for (int k = 0; k <= rad; k++) vker[k] = vdupq_n_f32(ker[k]);
        const uint16_t *sk_base = g_mtf_skirt[c];
        for (int r = 0; r < STRIP_H; r++) {
            int y = r + MTF_PAD;
            const float *s0 = hB + y * OUT_W;
            const float *sm[9], *sp[9];
            for (int k = 1; k <= rad; k++) { sm[k] = hB + (y - k) * OUT_W; sp[k] = hB + (y + k) * OUT_W; }
            float *d = outB + r * OUT_W;
            int gy = y_base + r;
            float fy4 = ((float)gy + 0.5f) * 0.25f - 0.5f;
            if (fy4 < 0.0f) fy4 = 0.0f; else if (fy4 > (float)(Q4_H - 1)) fy4 = (float)(Q4_H - 1);
            int y40 = (int)fy4, y41 = (y40 + 1 < Q4_H) ? y40 + 1 : y40;
            float ty4 = fy4 - (float)y40;
            const float32x4_t vw0 = vdupq_n_f32((1.0f - ty4) * 0.18f), vw1 = vdupq_n_f32(ty4 * 0.18f);
            const uint16_t *sr0 = sk_base + y40 * Q4_W, *sr1 = sk_base + y41 * Q4_W;
            for (int qx = 0; qx < Q4_W; qx += 4) {
                float32x4_t f0 = vcvt_f32_f16(vreinterpret_f16_u16(vld1_u16(sr0 + qx)));
                float32x4_t f1 = vcvt_f32_f16(vreinterpret_f16_u16(vld1_u16(sr1 + qx)));
                vst1q_f32(row_sk + qx, vfmaq_f32(vmulq_f32(f0, vw0), f1, vw1));
            }
            row_sk_full[0] = row_sk[0]; row_sk_full[1] = row_sk[0];
            for (int qx = 0; qx < Q4_W - 1; qx++) {
                float a = row_sk[qx], diff = row_sk[qx + 1] - a;
                vst1q_f32(row_sk_full + (qx << 2) + 2, vfmaq_f32(vdupq_n_f32(a), vdupq_n_f32(diff), vw4));
            }
            row_sk_full[OUT_W - 2] = row_sk[Q4_W - 1];
            row_sk_full[OUT_W - 1] = row_sk[Q4_W - 1];
            for (int x = 0; x < OUT_W; x += 8) {
                float32x4_t a0 = vmulq_f32(vker[0], vld1q_f32(s0 + x));
                float32x4_t a1 = vmulq_f32(vker[0], vld1q_f32(s0 + x + 4));
                for (int k = 1; k <= rad; k++) {
                    float32x4_t vk = vker[k];
                    a0 = vfmaq_f32(a0, vk, vaddq_f32(vld1q_f32(sm[k] + x), vld1q_f32(sp[k] + x)));
                    a1 = vfmaq_f32(a1, vk, vaddq_f32(vld1q_f32(sm[k] + x + 4), vld1q_f32(sp[k] + x + 4)));
                }
                vst1q_f32(d + x,     vfmaq_f32(vld1q_f32(row_sk_full + x),     v082, a0));
                vst1q_f32(d + x + 4, vfmaq_f32(vld1q_f32(row_sk_full + x + 4), v082, a1));
            }
        }
    }
}
#endif

#ifdef OPT_ALG_C
/* ---- ALG C: 5MP Native-4:2:0 Full 81-Band Film Engine + 20MP Raw Luma Detail & Grain Fusion ---- */
/* A 16-row ring in Bayer-quad coordinates. Adjacent strips share eight
 * rows. The green samples have one real neighbour outside each crop edge. */
#define GREEN_PITCH (HALF_W + 8)
static HOT_O3 void bayer_quad_to_half_row(
    const uint8_t *restrict ddr, uint8_t *restrict scratch,
    float *restrict gr, float *restrict gb,
    float *restrict outR, float *restrict outG, float *restrict outB,
    float *restrict outL5, int hy_out)
{
    ddr_read_aligned(scratch, ddr, 2 * RAW_STRIDE);
    const uint8_t *p0 = scratch, *p1 = scratch + RAW_STRIDE;
    uint32_t r_edge, gr_edge, gb_edge, b_edge;
    read_bayer_cell(p0, p1, CROP_X0 - 2, &r_edge, &gr_edge, &gb_edge, &b_edge);
    gr[-1] = ((float)gr_edge > g_bl[1] ? (float)gr_edge - g_bl[1] : 0.0f) * g_inv_rng[1];
    read_bayer_cell(p0, p1, CROP_X0 + OUT_W, &r_edge, &gr_edge, &gb_edge, &b_edge);
    gb[HALF_W] = ((float)gb_edge > g_bl[2] ? (float)gb_edge - g_bl[2] : 0.0f) * g_inv_rng[2];

    const float32x4_t czero = vdupq_n_f32(0.0f);
    float32x4_t max_raw = czero;
    for (int hx = 0; hx < HALF_W; hx += 8) {
        int off = pair_offset[hx / 8];
        uint8x16_t idx = vld1q_u8(pair_index[(hx / 8) % 5]);
        uint16x8x2_t a = bayer_pairs(p0 + off, idx);
        uint16x8x2_t b = bayer_pairs(p1 + off, idx);
        #pragma GCC unroll 2
        for (int i = 0; i < 2; ++i) {
            int x = hx + i * 4;
            float32x4_t red = raw_normalize(i ? vget_high_u16(a.val[0]) : vget_low_u16(a.val[0]), (uint16_t)g_bl[0], g_inv_rng[0]);
            float32x4_t g0  = raw_normalize(i ? vget_high_u16(a.val[1]) : vget_low_u16(a.val[1]), (uint16_t)g_bl[1], g_inv_rng[1]);
            float32x4_t g1  = raw_normalize(i ? vget_high_u16(b.val[0]) : vget_low_u16(b.val[0]), (uint16_t)g_bl[2], g_inv_rng[2]);
            float32x4_t blu = raw_normalize(i ? vget_high_u16(b.val[1]) : vget_low_u16(b.val[1]), (uint16_t)g_bl[3], g_inv_rng[3]);
            float32x4_t g = vmulq_n_f32(vaddq_f32(g0, g1), 0.5f);
            vst1q_f32(gr + x, g0);
            vst1q_f32(gb + x, g1);
            vst1q_f32(outR + x, red);
            vst1q_f32(outG + x, g);
            vst1q_f32(outB + x, blu);
            vst1q_f32(outL5 + x, g);
            max_raw = vmaxq_f32(max_raw, vmaxq_f32(red, vmaxq_f32(g, blu)));
        }
    }
    if (g_any_clipped && vmaxvq_f32(max_raw) > 0.985f) {
        float gy_f = ((float)(hy_out << 1) * 0.25f - 3.5f) * 0.125f;
        for (int x = 0; x < HALF_W; x += 4) {
            float32x4_t peak = vmaxq_f32(vld1q_f32(outR + x), vmaxq_f32(vld1q_f32(outG + x), vld1q_f32(outB + x)));
            if (vmaxvq_f32(peak) <= 0.985f) continue;
            for (int hx = x; hx < x + 4; ++hx)
                recover_hl_pixel(outR + hx, outG + hx, outB + hx, outG[hx], ((float)(hx << 1) * 0.25f - 3.5f) * 0.125f, gy_f);
        }
    }
    const float32x4_t c00 = vdupq_n_f32( 1.453125f * g_wb[0]), c01 = vdupq_n_f32(-0.34375f  * g_wb[1]), c02 = vdupq_n_f32(-0.109375f * g_wb[2]);
    const float32x4_t c10 = vdupq_n_f32(-0.1484375f* g_wb[0]), c11 = vdupq_n_f32( 1.34375f  * g_wb[1]), c12 = vdupq_n_f32(-0.1953125f* g_wb[2]);
    const float32x4_t c20 = vdupq_n_f32( 0.0234375f* g_wb[0]), c21 = vdupq_n_f32(-0.21875f  * g_wb[1]), c22 = vdupq_n_f32( 1.1953125f* g_wb[2]);
    const float g = g_auto_gain;
    const float32x4_t l00 = vdupq_n_f32(g_pack.layer_mat[0]*g), l01 = vdupq_n_f32(g_pack.layer_mat[1]*g), l02 = vdupq_n_f32(g_pack.layer_mat[2]*g);
    const float32x4_t l10 = vdupq_n_f32(g_pack.layer_mat[3]*g), l11 = vdupq_n_f32(g_pack.layer_mat[4]*g), l12 = vdupq_n_f32(g_pack.layer_mat[5]*g);
    const float32x4_t l20 = vdupq_n_f32(g_pack.layer_mat[6]*g), l21 = vdupq_n_f32(g_pack.layer_mat[7]*g), l22 = vdupq_n_f32(g_pack.layer_mat[8]*g);
    const float32x4_t vmin_e = vdupq_n_f32(1e-5f);
    for (int hx = 0; hx < HALF_W; hx += 4) {
        float32x4_t r = vld1q_f32(outR + hx), gg = vld1q_f32(outG + hx), b = vld1q_f32(outB + hx);
        float32x4_t lr = vmaxq_f32(vfmaq_f32(vfmaq_f32(vmulq_f32(c00, r), c01, gg), c02, b), czero);
        float32x4_t lg = vmaxq_f32(vfmaq_f32(vfmaq_f32(vmulq_f32(c10, r), c11, gg), c12, b), czero);
        float32x4_t lb = vmaxq_f32(vfmaq_f32(vfmaq_f32(vmulq_f32(c20, r), c21, gg), c22, b), czero);
        vst1q_f32(outR + hx, vmaxq_f32(vfmaq_f32(vfmaq_f32(vmulq_f32(l00, lr), l01, lg), l02, lb), vmin_e));
        vst1q_f32(outG + hx, vmaxq_f32(vfmaq_f32(vfmaq_f32(vmulq_f32(l10, lr), l11, lg), l12, lb), vmin_e));
        vst1q_f32(outB + hx, vmaxq_f32(vfmaq_f32(vfmaq_f32(vmulq_f32(l20, lr), l21, lg), l22, lb), vmin_e));
    }
}

/* Interleave the measured and interpolated green samples directly
 * in the detail loop. Avoid writing and rereading a 20MP float plane. */
static inline float32x4x2_t green_detail(const float *prev, const float *row,
                                        const float *next, int x, int odd) {
    float32x4_t vert = vaddq_f32(vld1q_f32(prev + x), vld1q_f32(next + x));
    float32x4_t horz = vaddq_f32(vld1q_f32(row + x + odd - 1), vld1q_f32(row + x + odd));
    float32x4_t interp = vmulq_n_f32(vaddq_f32(vert, horz), 0.25f);
    float32x4_t actual = vld1q_f32(row + x);
    return odd ? vzipq_f32(actual, interp) : vzipq_f32(interp, actual);
}

/* Fuse the horizontal skirt interpolation with the vertical core.
 * The outer pixels use the end sample directly, without a second round. */
static inline __attribute__((always_inline)) void mtf_store8(
        float32x4_t a, float32x4_t b, const float *skirt, float *d, int x) {
    int q = x / 2;
    float32x4_t v = vmulq_n_f32(vld1q_f32(skirt + q), 0.75f);
    float32x4_t even = vfmaq_n_f32(v, vld1q_f32(skirt + q - 1), 0.25f);
    float32x4_t odd = vfmaq_n_f32(v, vld1q_f32(skirt + q + 1), 0.25f);
    /* The reference used scalar borders at q=0 and q=1293..1295.
     * There the 0.75 term was fused, unlike the vector interior. */
    if (x == 0) {
        even = vsetq_lane_f32(skirt[0], even, 0);
        odd = vsetq_lane_f32(__builtin_fmaf(skirt[0], 0.75f, skirt[1] * 0.25f), odd, 0);
    }
    if (x == HALF_W - 8) {
        float32x4_t center = vld1q_f32(skirt + q);
        float32x4_t e = vfmaq_n_f32(vmulq_n_f32(vld1q_f32(skirt + q - 1), 0.25f), center, 0.75f);
        float32x4_t o = vfmaq_n_f32(vmulq_n_f32(vld1q_f32(skirt + q + 1), 0.25f), center, 0.75f);
        even = vsetq_lane_f32(vgetq_lane_f32(even, 0), e, 0);
        odd = vsetq_lane_f32(vgetq_lane_f32(odd, 0), o, 0);
        odd = vsetq_lane_f32(skirt[Q4_W - 1], odd, 3);
    }
    vst1q_f32(d + x, vfmaq_n_f32(vzip1q_f32(even, odd), a, 0.82f));
    vst1q_f32(d + x + 4, vfmaq_n_f32(vzip2q_f32(even, odd), b, 0.82f));
}

/* Adjacent output rows share all but one of their input lines. The
 * two accumulators still visit radius 0, 1, ... in the original order. */
static inline __attribute__((always_inline)) void mtf_row_pair(
        const float *const *rows, const float *ker, int rad, const float *skirt,
        float *restrict d, int first, int last) {
    for (int x = first; x < last; x += 8) {
        float32x4_t a[2], b[2];
        #pragma GCC unroll 2
        for (int i = 0; i < 2; ++i) {
            float32x4_t v[10];
            #pragma GCC unroll 10
            for (int j = -rad; j <= rad + 1; ++j)
                v[4 + j] = vld1q_f32(rows[j] + x + 4*i);
            a[i] = vmulq_n_f32(v[4], ker[0]);
            b[i] = vmulq_n_f32(v[5], ker[0]);
            #pragma GCC unroll 4
            for (int k = 1; k <= rad; ++k) {
                a[i] = vfmaq_n_f32(a[i], vaddq_f32(v[4-k], v[4+k]), ker[k]);
                b[i] = vfmaq_n_f32(b[i], vaddq_f32(v[5-k], v[5+k]), ker[k]);
            }
        }
        mtf_store8(a[0], a[1], skirt, d, x);
        mtf_store8(b[0], b[1], skirt + Q4_W + 8, d + HALF_W, x);
    }
}

static HOT_O3 void stage1_half_mtf(
    const float *restrict hR2, const float *restrict hG2, const float *restrict hB2,
    float *restrict oR2, float *restrict oG2, float *restrict oB2,
    float *restrict skirts, int hy_base)
{
    const float *srcs[3] = { hR2, hG2, hB2 };
    float *dsts[3] = { oR2, oG2, oB2 };
    if (!(g_pack.flags & 0x02u)) {
        for (int c = 0; c < 3; c++) {
            for (int hr = 0; hr < 10; hr++)
                memcpy(dsts[c] + hr * HALF_W, srcs[c] + ((hy_base + hr + 3) & 15) * HALF_W, HALF_W * sizeof(float));
        }
        return;
    }
    for (int c = 0; c < 3; c++) {
        const float *hbuf = srcs[c];
        float *dst = dsts[c];
        const float *ker = g_mtf_ker_h[c];
        const uint16_t *sk_base = g_mtf_skirt[c];
        const float *lines[18];
        for (int i = 0; i < 16; ++i)
            lines[i + 1] = hbuf + ((hy_base + i) & 15) * HALF_W;
        /* The old red core clamped the two outer rows to the strip,
         * even at internal strip boundaries. */
        lines[0] = lines[1];
        lines[17] = lines[16];
        for (int hr = 0; hr < 10; hr++) {
            float *row_sk = skirts + hr * (Q4_W + 8) + 4;
            int ghy = hy_base + hr - 1;
            if (ghy < 0) ghy = 0; else if (ghy >= HALF_H) ghy = HALF_H - 1;
            float fy4 = ((float)ghy + 0.5f) * 0.5f - 0.5f;
            if (fy4 < 0.0f) fy4 = 0.0f; else if (fy4 > (float)(Q4_H - 1)) fy4 = (float)(Q4_H - 1);
            int y40 = (int)fy4, y41 = (y40 + 1 < Q4_H) ? y40 + 1 : y40;
            float ty4 = fy4 - (float)y40;
            const float32x4_t vw0 = vdupq_n_f32((1.0f - ty4) * 0.18f), vw1 = vdupq_n_f32(ty4 * 0.18f);
            const uint16_t *sr0 = sk_base + y40 * Q4_W, *sr1 = sk_base + y41 * Q4_W;
            for (int qx = 0; qx < Q4_W; qx += 4) {
                float32x4_t f0 = vcvt_f32_f16(vreinterpret_f16_u16(vld1_u16(sr0 + qx)));
                float32x4_t f1 = vcvt_f32_f16(vreinterpret_f16_u16(vld1_u16(sr1 + qx)));
                vst1q_f32(row_sk + qx, vfmaq_f32(vmulq_f32(f0, vw0), f1, vw1));
            }
            row_sk[-1] = row_sk[0];
            row_sk[Q4_W] = row_sk[Q4_W - 1];
        }
        /* Keep 16 input rows, 10 skirt rows and 10 outputs for this
         * tile together (~26 KiB), instead of scanning a 100 KiB
         * neighbourhood per output row. */
        enum { TILE = 216 };
        _Static_assert(HALF_W % TILE == 0 && TILE % 8 == 0, "MTF tile");
        for (int x = 0; x < HALF_W; x += TILE) {
            for (int hr = 0; hr < 10; hr += 2) {
                float *d = dst + hr * HALF_W;
                const float *row_sk = skirts + hr * (Q4_W + 8) + 4;
                const float **rows = lines + hr + 4;
                if (c == 0) mtf_row_pair(rows, ker, 4, row_sk, d, x, x + TILE);
                else if (c == 1) mtf_row_pair(rows, ker, 3, row_sk, d, x, x + TILE);
                else mtf_row_pair(rows, ker, 2, row_sk, d, x, x + TILE);
            }
        }
    }
}

static inline float32x4_t halo4(const float *s, uint8x16_t index, float32x4_t t) {
    uint8x16_t taps = vreinterpretq_u8_f32(vld1q_f32(s));
    float32x4_t a = vreinterpretq_f32_u8(vqtbl1q_u8(taps, index));
    float32x4_t b = vreinterpretq_f32_u8(vqtbl1q_u8(taps, vaddq_u8(index, vdupq_n_u8(4))));
    return vfmaq_f32(a, vsubq_f32(b, a), t);
}

static inline uint16x4_t print_tetra(const uint16_t *lut, int first, int second, int third,
                                     uint16x4_t w) {
    const int diagonal = LUT_N * LUT_N + LUT_N + 1;
    uint32x4_t v = vmull_lane_u16(vld1_u16(lut + (size_t)first * 4), w, 0);
    v = vmlal_lane_u16(v, vld1_u16(lut + (size_t)second * 4), w, 1);
    v = vmlal_lane_u16(v, vld1_u16(lut + (size_t)third * 4), w, 2);
    v = vmlal_lane_u16(v, vld1_u16(lut + (size_t)(first + diagonal) * 4), w, 3);
    return vrshrn_n_u32(v, 15);
}

/* Both half-width planes use the same 3:1 resampling grid. Keep three
 * consecutive groups in registers while moving along the output row. */
struct luma_group { uint32x4_t film; float32x4_t camera; };
static inline __attribute__((always_inline)) struct luma_group luma_vertical(
        const uint16_t *ya, const uint16_t *yb, const float *la, const float *lb, int x) {
    return (struct luma_group){
        vmlal_n_u16(vmovl_u16(vld1_u16(yb + x)), vld1_u16(ya + x), 3),
        vfmaq_n_f32(vmulq_n_f32(vld1q_f32(la + x), 0.75f), vld1q_f32(lb + x), 0.25f)
    };
}

static HOT_O3 void stage23_half_and_fuse20(
    const float *restrict oR2, const float *restrict oG2, const float *restrict oB2,
    const float *restrict luma5, const float green[32][GREEN_PITCH],
    float *restrict row_hal, float *restrict row_grn,
    float *restrict adj_half, uint16_t *restrict y_half,
    uint8_t *restrict pY, uint8_t *restrict pCb, uint8_t *restrict pCr,
    int y_base)
{
    const float dir_k = (g_pack.kind == 1) ? (0.07f * g_pack.dir_scale) : (0.11f * g_pack.dir_scale);
    const float d00 = 1.0f + 2.0f * dir_k, dOff = -dir_k;
    const float mid0 = g_pack.neg_mid_dens[0], mid1 = g_pack.neg_mid_dens[1], mid2 = g_pack.neg_mid_dens[2];
    const float scaleD = ((float)(LUT_N - 1) / g_pack.stage3_max_d) * 32768.0f;
    const int adj_on = (g_pack.flags & 0x08u) != 0;
    const float adj_str = (g_pack.kind == 1) ? 0.65f : 1.0f;
    const float adj_kself = 1.0f + 0.38f * adj_str;
    const int32_t qmax = ((LUT_N - 1) << 15) - 1;
    const uint16_t *restrict lut = g_lut33_q15;
    const int SX = LUT_N * LUT_N, SY = LUT_N, SZ = 1;
    const float hy_scale = (float)HAL_H / (float)HALF_H;
    const int hal_on = g_hal_active;
    float *rhR = row_hal, *rhG = row_hal + (HAL_W + 4), *rhB = row_hal + 2 * (HAL_W + 4);
    float *af0 = adj_half, *af1 = adj_half + HALF_W, *af2 = adj_half + 2 * HALF_W;
    const float32x4_t v075 = vdupq_n_f32(0.75f), v025 = vdupq_n_f32(0.25f);


    /* 1. Exact 81-band physical film print on 10 half-res rows (hr=0..9 -> active 1..8 = native 4:2:0 Cb/Cr!) */
    int hy_base = y_base >> 1;
    for (int hr = 0; hr < 10; hr++) {
        int ghy = hy_base + hr - 1;
        if (ghy < 0) ghy = 0; else if (ghy >= HALF_H) ghy = HALF_H - 1;
        if (adj_on) {
            for (int c = 0; c < 3; c++)
                upsample_q13(g_adj_comb[c], adj_half + c * HALF_W, Q4_W, Q4_H, ghy);
        }
        unsigned live = 0;
        if (hal_on) {
            float fhy = ((float)ghy + 0.5f) * hy_scale - 0.5f;
            if (fhy < 0.0f) fhy = 0.0f; else if (fhy > (float)(HAL_H - 1)) fhy = (float)(HAL_H - 1);
            int hy0 = (int)fhy, hy1 = (hy0 + 1 < HAL_H) ? hy0 + 1 : hy0;
            live = g_hal_live[hy0] | g_hal_live[hy1];
            float thy = fhy - (float)hy0;
            const float hw0r = (1.0f - thy) * g_hal_gr, hw1r = thy * g_hal_gr;
            const float hw0g = (1.0f - thy) * g_hal_gg, hw1g = thy * g_hal_gg;
            const float hw0b = (1.0f - thy) * g_hal_gb, hw1b = thy * g_hal_gb;
            int hr0 = hy0 * HAL_W, hr1 = hy1 * HAL_W;
            for (int hx = 0; hx < HAL_W; hx++) {
                rhR[hx] = g_hal_r[hr0 + hx] * hw0r + g_hal_r[hr1 + hx] * hw1r;
                rhG[hx] = g_hal_g[hr0 + hx] * hw0g + g_hal_g[hr1 + hx] * hw1g;
                rhB[hx] = g_hal_b[hr0 + hx] * hw0b + g_hal_b[hr1 + hx] * hw1b;
            }
            for (int k = 0; k < 4; ++k) {
                rhR[HAL_W + k] = rhR[HAL_W - 1];
                rhG[HAL_W + k] = rhG[HAL_W - 1];
                rhB[HAL_W + k] = rhB[HAL_W - 1];
            }
        }
        const float *rR = oR2 + hr * HALF_W, *rG = oG2 + hr * HALF_W, *rB = oB2 + hr * HALF_W;
        uint16_t *oYh = y_half + hr * HALF_W;
        int write_c = (hr >= 1 && hr <= 8);
        uint8_t *oCb = write_c ? (pCb + (hr - 1) * HALF_W) : NULL;
        uint8_t *oCr = write_c ? (pCr + (hr - 1) * HALF_W) : NULL;

        const float32x4_t vmid0 = vdupq_n_f32(mid0), vmid1 = vdupq_n_f32(mid1), vmid2 = vdupq_n_f32(mid2);
        const float32x4_t vd00 = vdupq_n_f32(d00), vdOff = vdupq_n_f32(dOff);
        const float32x4_t vzero = vdupq_n_f32(0.0f), vscaleD = vdupq_n_f32(scaleD);
        const float32x4_t vadjk = vdupq_n_f32(adj_kself), vadjs = vdupq_n_f32(-adj_str);
        const int32x4_t vqmax = vdupq_n_s32(qmax), vmask15 = vdupq_n_s32(0x7fff);
        const int32x4_t vSX = vdupq_n_s32(SX), vSY = vdupq_n_s32(SY);

        for (int hx = 0; hx < HALF_W; hx += 4) {
            float32x4_t ve0 = vld1q_f32(rR + hx);
            float32x4_t ve1 = vld1q_f32(rG + hx);
            float32x4_t ve2 = vld1q_f32(rB + hx);
            /* If neither row has any possible contribution to either
             * tap, the halo adds exactly zero to this positive exposure. */
            if (live & g_hal_blocks[hx / 4]) {
                int h = g_hx0[hx * 2];
                uint8x16_t idx = vld1q_u8(g_hal_indices[hx / 4]);
                float32x4_t t = vld1q_f32(g_hal_frac + hx);
                ve0 = vaddq_f32(ve0, halo4(rhR + h, idx, t));
                ve1 = vaddq_f32(ve1, halo4(rhG + h, idx, t));
                ve2 = vaddq_f32(ve2, halo4(rhB + h, idx, t));
            }
            float32x4_t vhd0 = hd_lookup(ve0, 0), vhd1 = hd_lookup(ve1, 1), vhd2 = hd_lookup(ve2, 2);
            float32x4_t vd0 = vmaxq_f32(vzero, vfmaq_f32(vfmaq_f32(vmid0, vd00, vhd0), vdOff, vaddq_f32(vhd1, vhd2)));
            float32x4_t vd1 = vmaxq_f32(vzero, vfmaq_f32(vfmaq_f32(vmid1, vd00, vhd1), vdOff, vaddq_f32(vhd0, vhd2)));
            float32x4_t vd2 = vmaxq_f32(vzero, vfmaq_f32(vfmaq_f32(vmid2, vd00, vhd2), vdOff, vaddq_f32(vhd0, vhd1)));
            if (adj_on) {
                vd0 = vmaxq_f32(vzero, vfmaq_f32(vmulq_f32(vd0, vadjk), vadjs, vld1q_f32(af0 + hx)));
                vd1 = vmaxq_f32(vzero, vfmaq_f32(vmulq_f32(vd1, vadjk), vadjs, vld1q_f32(af1 + hx)));
                vd2 = vmaxq_f32(vzero, vfmaq_f32(vmulq_f32(vd2, vadjk), vadjs, vld1q_f32(af2 + hx)));
            }
            int32x4_t vqx = vminq_s32(vqmax, vcvtq_s32_f32(vmulq_f32(vd0, vscaleD)));
            int32x4_t vqy = vminq_s32(vqmax, vcvtq_s32_f32(vmulq_f32(vd1, vscaleD)));
            int32x4_t vqz = vminq_s32(vqmax, vcvtq_s32_f32(vmulq_f32(vd2, vscaleD)));
            int32x4_t vfx = vandq_s32(vqx, vmask15), vfy = vandq_s32(vqy, vmask15), vfz = vandq_s32(vqz, vmask15);
            int32x4_t vhi = vmaxq_s32(vmaxq_s32(vfx, vfy), vfz);
            int32x4_t vlo = vminq_s32(vminq_s32(vfx, vfy), vfz);
            int32x4_t vmid = vsubq_s32(vsubq_s32(vaddq_s32(vaddq_s32(vfx, vfy), vfz), vhi), vlo);
            int32x4_t vboff = vaddq_s32(vaddq_s32(vmulq_s32(vshrq_n_s32(vqx, 15), vSX),
                                                  vmulq_s32(vshrq_n_s32(vqy, 15), vSY)),
                                        vshrq_n_s32(vqz, 15));
            /* Order equal fractions X before Y before Z, just like the
             * original tetrahedron tables. The middle corners are base
             * plus the largest axis, and the far corner minus the smallest. */
            uint32x4_t xy = vcgeq_s32(vfx, vfy), yz = vcgeq_s32(vfy, vfz), xz = vcgeq_s32(vfx, vfz);
            int32x4_t vSZ = vdupq_n_s32(SZ);
            int32x4_t largest = vbslq_s32(xy, vbslq_s32(xz, vSX, vSZ), vbslq_s32(yz, vSY, vSZ));
            int32x4_t smallest = vbslq_s32(xy, vbslq_s32(yz, vSZ, vSY), vbslq_s32(xz, vSZ, vSX));
            int32x4_t second = vaddq_s32(vboff, largest);
            int32x4_t third = vsubq_s32(vaddq_s32(vboff, vdupq_n_s32(SX + SY + SZ)), smallest);
            uint16x4x2_t w01 = vzip_u16(vmovn_u32(vreinterpretq_u32_s32(vsubq_s32(vdupq_n_s32(32768), vhi))),
                                        vmovn_u32(vreinterpretq_u32_s32(vsubq_s32(vhi, vmid))));
            uint16x4x2_t w23 = vzip_u16(vmovn_u32(vreinterpretq_u32_s32(vsubq_s32(vmid, vlo))),
                                        vmovn_u32(vreinterpretq_u32_s32(vlo)));
            uint16x4_t pixels[4];
            #pragma GCC unroll 2
            for (int k = 0; k < 2; k++) {
                uint32x2x2_t w = vzip_u32(vreinterpret_u32_u16(w01.val[k]), vreinterpret_u32_u16(w23.val[k]));
                #pragma GCC unroll 2
                for (int j = 0; j < 2; j++) {
                    int p = 2*k + j;
                    pixels[p] = print_tetra(lut, vboff[p], second[p], third[p], vreinterpret_u16_u32(w.val[j]));
                }
            }
            uint16x4x2_t ab = vzip_u16(pixels[0], pixels[1]);
            uint16x4x2_t cd = vzip_u16(pixels[2], pixels[3]);
            uint32x2x2_t ycb = vzip_u32(vreinterpret_u32_u16(ab.val[0]), vreinterpret_u32_u16(cd.val[0]));
            uint16x4_t y = vreinterpret_u16_u32(ycb.val[0]);
            vst1_u16(oYh + hx, y);
            if (write_c) {
                uint32x2_t cr = vzip1_u32(vreinterpret_u32_u16(ab.val[1]), vreinterpret_u32_u16(cd.val[1]));
                uint16x8_t chroma = vreinterpretq_u16_u32(vcombine_u32(ycb.val[1], cr));
                uint8x8_t uv = vqrshrn_n_u16(chroma, 7);
                uint32x2_t packed = vreinterpret_u32_u8(uv);
                vst1_lane_u32((uint32_t *)(oCb + hx), packed, 0);
                vst1_lane_u32((uint32_t *)(oCr + hx), packed, 1);
            }
        }
    }

    /* 2. Upsample 5MP film luma -> 20MP + fuse 20MP high-freq raw green detail + 20MP dye-cloud grain (pure-register 8px NEON!) */
    float *rgY = row_grn;
    const float gLumaScale = (g_pack.flags & 0x10u) ? (g_pack.grain_amt * 185.0f) : 0.0f;
    const float32x4_t v0028 = vdupq_n_f32(0.028f), vp075 = vdupq_n_f32(0.75f), vn075 = vdupq_n_f32(-0.75f);
    const float32x4_t vinv255 = vdupq_n_f32(1.0f / 255.0f), v1f = vdupq_n_f32(1.0f);
    const float32x4_t v018 = vdupq_n_f32(0.18f), v22 = vdupq_n_f32(2.2f);
    const float32x4_t v68 = vdupq_n_f32(68.0f), v20 = vdupq_n_f32(2.0f), v014 = vdupq_n_f32(0.14f), v05 = vdupq_n_f32(0.5f);
    float *noise = row_grn + GRAIN_N + 4;
    for (int r = 0; r < STRIP_H; r++) {
        int y = y_base + r;
        int hr_c = 1 + (r >> 1);
        int hr_n = (r & 1) ? (hr_c + 1) : (hr_c - 1);
        /* Printed Y is Q7. Two exact 3:1 blends take it to Q11,
         * then a single scaled conversion feeds the detail formula. */
        const uint16_t *ya = y_half + hr_c * HALF_W, *yb = y_half + hr_n * HALF_W;
        const float *la = luma5 + ((hy_base + 3 + hr_c) & 15) * HALF_W;
        const float *lb = luma5 + ((hy_base + 3 + hr_n) & 15) * HALF_W;
        /* Pre-interpolate 256-wide luma grain row vertically */
        int gy0 = (y >> 2) & GRAIN_MASK, gy1 = (gy0 + 1) & GRAIN_MASK;
        float tgy = (float)(y & 3) * 0.25f;
        const float32x4_t vgw0 = vdupq_n_f32((1.0f - tgy) * gLumaScale), vgw1 = vdupq_n_f32(tgy * gLumaScale);
        const uint16_t *gra = g_grain_f16[1] + gy0 * GRAIN_N, *grb = g_grain_f16[1] + gy1 * GRAIN_N;
        for (int gx = 0; gx < GRAIN_N; gx += 4)
            vst1q_f32(rgY + gx, vfmaq_f32(vmulq_f32(vcvt_f32_f16(vreinterpret_f16_u16(vld1_u16(gra+gx))), vgw0),
                                          vcvt_f32_f16(vreinterpret_f16_u16(vld1_u16(grb+gx))), vgw1));

        /* One horizontal period is reused five times per output row.
         * Preserve the old fused multiply-add at all four subpixel phases. */
        rgY[GRAIN_N] = rgY[0];
        for (int gx = 0; gx < GRAIN_N; gx += 4) {
            float32x4_t v = vld1q_f32(rgY + gx);
            float32x4_t delta = vsubq_f32(vld1q_f32(rgY + gx + 1), v);
            float32x4x4_t phases = {{ v, vfmaq_n_f32(v, delta, 0.25f),
                                     vfmaq_n_f32(v, delta, 0.5f), vfmaq_n_f32(v, delta, 0.75f) }};
            vst4q_f32(noise + gx * 4, phases);
        }
        int slot = y + MTF_PAD;
        const float *prev = green[(slot - 1) & 31] + 4;
        const float *row = green[slot & 31] + 4;
        const float *next = green[(slot + 1) & 31] + 4;
        float edge_luma[8];
        vst1q_f32(edge_luma, green_detail(prev, row, next, 0, r & 1).val[0]);
        vst1q_f32(edge_luma + 4, green_detail(prev, row, next, HALF_W - 4, r & 1).val[1]);
        uint8_t *oY = pY + r * OUT_W;
        /* The outside lanes are replaced by the scalar border below. */
        struct luma_group cur = luma_vertical(ya, yb, la, lb, 0), left = cur;
        for (int hx = 0; hx < HALF_W; hx += 4) {
            struct luma_group right = hx + 4 < HALF_W ? luma_vertical(ya, yb, la, lb, hx + 4) : cur;
            uint32x4_t y_c = vmulq_n_u32(cur.film, 3);
            uint32x4_t y_e = vaddq_u32(y_c, vextq_u32(left.film, cur.film, 3));
            uint32x4_t y_o = vaddq_u32(y_c, vextq_u32(cur.film, right.film, 1));
            float32x4_t vyb0 = vcvtq_n_f32_u32(vzip1q_u32(y_e, y_o), 11);
            float32x4_t vyb1 = vcvtq_n_f32_u32(vzip2q_u32(y_e, y_o), 11);

            float32x4_t l_c = vmulq_f32(cur.camera, v075);
            float32x4_t l_e = vfmaq_f32(l_c, vextq_f32(left.camera, cur.camera, 3), v025);
            float32x4_t l_o = vfmaq_f32(l_c, vextq_f32(cur.camera, right.camera, 1), v025);
            left = cur;
            cur = right;
            float32x4_t vlu0 = vzip1q_f32(l_e, l_o);
            float32x4_t vlu1 = vzip2q_f32(l_e, l_o);

            int x0 = hx << 1;
            float32x4x2_t lf = green_detail(prev, row, next, hx, r & 1);
            float32x4_t vlf0 = lf.val[0];
            float32x4_t vhf0 = vmaxq_f32(vn075, vminq_f32(vp075, vmulq_f32(vsubq_f32(vlf0, vlu0), vrcpq_exact_f32(vaddq_f32(vaddq_f32(vlf0, vlu0), v0028)))));
            float32x4_t vyn0 = vmulq_f32(vyb0, vinv255);
            float32x4_t vbl0 = vmulq_f32(vyn0, vsubq_f32(v1f, vyn0));
            float32x4_t vgr0 = vmulq_f32(vld1q_f32(noise + ((x0 + 0) & (GRAIN_N * 4 - 1))), vfmaq_f32(v018, v22, vbl0));
            float32x4_t vyv0 = vaddq_f32(vfmaq_f32(vyb0, vhf0, vmulq_f32(v68, vfmaq_f32(v014, v20, vbl0))), vaddq_f32(vgr0, v05));

            float32x4_t vlf1 = lf.val[1];
            float32x4_t vhf1 = vmaxq_f32(vn075, vminq_f32(vp075, vmulq_f32(vsubq_f32(vlf1, vlu1), vrcpq_exact_f32(vaddq_f32(vaddq_f32(vlf1, vlu1), v0028)))));
            float32x4_t vyn1 = vmulq_f32(vyb1, vinv255);
            float32x4_t vbl1 = vmulq_f32(vyn1, vsubq_f32(v1f, vyn1));
            float32x4_t vgr1 = vmulq_f32(vld1q_f32(noise + ((x0 + 4) & (GRAIN_N * 4 - 1))), vfmaq_f32(v018, v22, vbl1));
            float32x4_t vyv1 = vaddq_f32(vfmaq_f32(vyb1, vhf1, vmulq_f32(v68, vfmaq_f32(v014, v20, vbl1))), vaddq_f32(vgr1, v05));

            uint16x4_t u16_0 = vqmovun_s32(vcvtq_s32_f32(vyv0));
            uint16x4_t u16_1 = vqmovun_s32(vcvtq_s32_f32(vyv1));
            uint8x8_t  u8_8  = vqmovn_u16(vcombine_u16(u16_0, u16_1));
            vst1_u8(oY + x0, u8_8);
        }
        /* As in the reference, the first and last four pixels use
         * scalar division and the scalar order of detail + grain. */
        for (int side = 0; side < 2; ++side) {
            int start = side ? HALF_W - 4 : 0;
            struct luma_group v = luma_vertical(ya, yb, la, lb, start);
            for (int i = 0; i < 2; i++) {
                int h = side * 2 + i;
                int hl = h > 0 ? h - 1 : 0, hr = h < 3 ? h + 1 : 3;
                uint32_t yc = v.film[h] * 3;
                float lc = v.camera[h] * 0.75f;
                float y_up[2] = { (yc + v.film[hl]) / 2048.0f, (yc + v.film[hr]) / 2048.0f };
                float l_up[2] = { lc + v.camera[hl] * 0.25f, lc + v.camera[hr] * 0.25f };
                int x0 = (start + h) * 2;
                int gx0 = (x0 >> 2) & GRAIN_MASK, gx1 = (gx0 + 1) & GRAIN_MASK;
                float gbase = rgY[gx0], dg = (rgY[gx1] - gbase) * 0.25f;
                int gph = x0 & 3;
                for (int p = 0; p < 2; p++) {
                    float yb_v = y_up[p], lu = l_up[p], lf = edge_luma[4*side + 2*i + p];
                    float hf = (lf - lu) / (lf + lu + 0.028f);
                    if (hf > 0.75f) hf = 0.75f; else if (hf < -0.75f) hf = -0.75f;
                    float yn = yb_v * (1.0f / 255.0f), bell = yn * (1.0f - yn);
                    float grn = (gbase + dg * (float)(gph + p)) * (0.18f + 2.2f * bell);
                    float yv = yb_v + hf * (68.0f * (2.0f * bell + 0.14f)) + grn + 0.5f;
                    int yi = (int)yv; if (yi < 0) yi = 0; else if (yi > 255) yi = 255;
                    oY[x0 + p] = (uint8_t)yi;
                }
            }
        }
    }
}
#endif
#else
static HOT_O3 void stage1_dual_mtf(
    const float *restrict sR, const float *restrict sG, const float *restrict sB,
    float *restrict mTmp,
    float *restrict outR, float *restrict outG, float *restrict outB,
    float *restrict row_sk, int y_base)
{
    const float *srcs[3] = { sR, sG, sB };
    float *dsts[3] = { outR, outG, outB };

    for (int c = 0; c < 3; c++) {
        const float *p = srcs[c];
        float *dst = dsts[c];
        const int rad = g_mtf_rad[c];
        const float *ker = g_mtf_ker[c];
        const int y_lo = MTF_PAD - rad;
        const int y_hi = MTF_PAD + STRIP_H + rad;

        /* 1A. Separable horizontal Gaussian over needed rows [y_lo .. y_hi-1] -> mTmp */
        const float32x4_t vk0 = vdupq_n_f32(ker[0]);
        for (int y = y_lo; y < y_hi; y++) {
            const float *s = p + y * OUT_W; float *d = mTmp + y * OUT_W;
            for (int x = 0; x < rad; x++) {
                float acc = s[x] * ker[0];
                for (int k = 1; k <= rad; k++) acc += (s[x - k < 0 ? 0 : x - k] + s[x + k]) * ker[k];
                d[x] = acc;
            }
            int x = rad;
            for (; x + 4 <= OUT_W - rad; x += 4) {
                float32x4_t a = vmulq_f32(vk0, vld1q_f32(s + x));
                for (int k = 1; k <= rad; k++) {
                    a = vfmaq_f32(a, vdupq_n_f32(ker[k]), vaddq_f32(vld1q_f32(s + x - k), vld1q_f32(s + x + k)));
                }
                vst1q_f32(d + x, a);
            }
            for (; x < OUT_W; x++) {
                float acc = s[x] * ker[0];
                for (int k = 1; k <= rad; k++) acc += (s[x - k] + s[x + k >= OUT_W ? OUT_W - 1 : x + k]) * ker[k];
                d[x] = acc;
            }
        }

        /* 1B. Vertical Gaussian -> 0.82 * core + 0.18 * bilinear(g_mtf_skirt[c]) -> dst[0..STRIP_H-1] */
        const uint16_t *sk_base = g_mtf_skirt[c];
        const float32x4_t v082 = vdupq_n_f32(0.82f);
        for (int r = 0; r < STRIP_H; r++) {
            int y = r + MTF_PAD;
            const float *s0 = mTmp + y * OUT_W;
            float *d = dst + r * OUT_W;

            /* Pre-interpolate 1/4-res FP16 skirt row vertically ONCE per scanline into L1! */
            int gy = y_base + r;
            float fy4 = ((float)gy + 0.5f) * 0.25f - 0.5f;
            if (fy4 < 0.0f) fy4 = 0.0f; else if (fy4 > (float)(Q4_H - 1)) fy4 = (float)(Q4_H - 1);
            int y40 = (int)fy4, y41 = (y40 + 1 < Q4_H) ? y40 + 1 : y40;
            float ty4 = fy4 - (float)y40;
            const float32x4_t vw0 = vdupq_n_f32((1.0f - ty4) * 0.18f), vw1 = vdupq_n_f32(ty4 * 0.18f);
            const uint16_t *sr0 = sk_base + y40 * Q4_W, *sr1 = sk_base + y41 * Q4_W;
            for (int qx = 0; qx < Q4_W; qx += 4) {
                float32x4_t f0 = vcvt_f32_f16(vreinterpret_f16_u16(vld1_u16(sr0 + qx)));
                float32x4_t f1 = vcvt_f32_f16(vreinterpret_f16_u16(vld1_u16(sr1 + qx)));
                vst1q_f32(row_sk + qx, vfmaq_f32(vmulq_f32(f0, vw0), f1, vw1));
            }

            /* Vertical core convolution */
            for (int x = 0; x < OUT_W; x += 4) {
                float32x4_t a = vmulq_f32(vk0, vld1q_f32(s0 + x));
                for (int k = 1; k <= rad; k++) {
                    a = vfmaq_f32(a, vdupq_n_f32(ker[k]),
                                  vaddq_f32(vld1q_f32(mTmp + (y - k) * OUT_W + x),
                                            vld1q_f32(mTmp + (y + k) * OUT_W + x)));
                }
                vst1q_f32(d + x, vmulq_f32(a, v082));
            }
            /* Add 0.18*skirt from L1 row_sk */
            for (int x = 0; x < OUT_W; x++) {
                int a0 = g_x40[x], a1 = g_x41[x];
                d[x] += row_sk[a0] + (row_sk[a1] - row_sk[a0]) * g_tx4[x];
            }
        }
    }
}
#endif

/* ============================================================================
 * 6. STAGE 2 + 3 FUSED: Halation + 4096 H-D + DIR + Eberhard +
 *    4x Physical-Scale 256^2 Dye-Cloud Grain + Lossless Q15 33^3 Paper LUT!
 * ============================================================================ */
static HOT_O3 uint64_t stage23_fused_looklab(
    const float *restrict sR, const float *restrict sG, const float *restrict sB,
    float *restrict row_adj, float *restrict row_hal, float *restrict row_grn,
#if defined(OPT_S23_NEON) || defined(OPT_S23_LEAN) || defined(OPT_ALG_B)
    float *restrict adj_full, float *restrict hal_full,
#endif
    uint8_t *restrict pY, uint8_t *restrict pCb, uint8_t *restrict pCr,
    int y_base, int nrows)
{
    const float d00 = 1.0f + 0.22f * g_pack.dir_scale, dOff = -0.11f * g_pack.dir_scale;
    const float mid0 = g_pack.neg_mid_dens[0], mid1 = g_pack.neg_mid_dens[1], mid2 = g_pack.neg_mid_dens[2];
    const float gAmp = g_pack.grain_amt;
    const float scaleD = ((float)(LUT_N - 1) / g_pack.stage3_max_d) * 32768.0f;
    const uint16_t *restrict lut = g_lut33_q15;
    const int SX = LUT_N * LUT_N * 4, SY = LUT_N * 4, SZ = 4;

    const uint16_t *restrict adj0 = g_adj_comb[0];
    const uint16_t *restrict adj1 = g_adj_comb[1];
    const uint16_t *restrict adj2 = g_adj_comb[2];
    const float hy_scale = (float)HAL_H / (float)OUT_H;
    const int hal_on = g_hal_active;
    float *restrict ra0 = row_adj, *restrict ra1 = row_adj + Q4_W, *restrict ra2 = row_adj + 2 * Q4_W;
    float *restrict rhR = row_hal, *restrict rhG = row_hal + HAL_W, *restrict rhB = row_hal + 2 * HAL_W;
    float *restrict rg0 = row_grn, *restrict rg1 = row_grn + GRAIN_N, *restrict rg2 = row_grn + 2 * GRAIN_N;
    uint64_t chk = 0;

    for (int r = 0; r < nrows; r++) {
        int y = y_base + r;
        int odd_y = r & 1;
        const float *rR = sR + r * OUT_W, *rG = sG + r * OUT_W, *rB = sB + r * OUT_W;
        uint8_t *oY = pY + r * OUT_W;
        uint8_t *oCb = pCb + (r >> 1) * HALF_W;
        uint8_t *oCr = pCr + (r >> 1) * HALF_W;

        /* Pre-interpolate 1/4-res Eberhard row into L1 cache */
        float fy4 = ((float)y + 0.5f) * 0.25f - 0.5f;
        if (fy4 < 0.0f) fy4 = 0.0f; else if (fy4 > (float)(Q4_H - 1)) fy4 = (float)(Q4_H - 1);
        int y40 = (int)fy4, y41 = (y40 + 1 < Q4_H) ? y40 + 1 : y40;
        float ty4 = fy4 - (float)y40;
        const float aw0 = (1.0f - ty4) * G_Q13_TO_F, aw1 = ty4 * G_Q13_TO_F;
        const uint16_t *a0r0 = adj0 + y40 * Q4_W, *a0r1 = adj0 + y41 * Q4_W;
        const uint16_t *a1r0 = adj1 + y40 * Q4_W, *a1r1 = adj1 + y41 * Q4_W;
        const uint16_t *a2r0 = adj2 + y40 * Q4_W, *a2r1 = adj2 + y41 * Q4_W;
        for (int qx = 0; qx < Q4_W; qx++) {
            ra0[qx] = (float)a0r0[qx] * aw0 + (float)a0r1[qx] * aw1;
            ra1[qx] = (float)a1r0[qx] * aw0 + (float)a1r1[qx] * aw1;
            ra2[qx] = (float)a2r0[qx] * aw0 + (float)a2r1[qx] * aw1;
        }

        /* Pre-interpolate 260-wide Halation row into L1 cache */
        if (hal_on) {
            float fhy = ((float)y + 0.5f) * hy_scale - 0.5f;
            if (fhy < 0.0f) fhy = 0.0f; else if (fhy > (float)(HAL_H - 1)) fhy = (float)(HAL_H - 1);
            int hy0 = (int)fhy, hy1 = (hy0 + 1 < HAL_H) ? hy0 + 1 : hy0;
            float thy = fhy - (float)hy0;
            const float hw0r = (1.0f - thy) * g_hal_gr, hw1r = thy * g_hal_gr;
            const float hw0g = (1.0f - thy) * g_hal_gg, hw1g = thy * g_hal_gg;
            const float hw0b = (1.0f - thy) * g_hal_gb, hw1b = thy * g_hal_gb;
            int hr0 = hy0 * HAL_W, hr1 = hy1 * HAL_W;
            for (int hx = 0; hx < HAL_W; hx++) {
                rhR[hx] = g_hal_r[hr0 + hx] * hw0r + g_hal_r[hr1 + hx] * hw1r;
                rhG[hx] = g_hal_g[hr0 + hx] * hw0g + g_hal_g[hr1 + hx] * hw1g;
                rhB[hx] = g_hal_b[hr0 + hx] * hw0b + g_hal_b[hr1 + hx] * hw1b;
            }
        }

        /* Pre-interpolate 4x physical-scale 256-wide Grain row vertically into L1 cache (3 KB!) */
        int gy0 = (y >> 2) & GRAIN_MASK, gy1 = (gy0 + 1) & GRAIN_MASK;
        float tgy = (float)(y & 3) * 0.25f;
        const float32x4_t vgw0 = vdupq_n_f32((1.0f - tgy) * gAmp), vgw1 = vdupq_n_f32(tgy * gAmp);
        const uint16_t *gr0a = g_grain_f16[0] + gy0 * GRAIN_N, *gr0b = g_grain_f16[0] + gy1 * GRAIN_N;
        const uint16_t *gr1a = g_grain_f16[1] + gy0 * GRAIN_N, *gr1b = g_grain_f16[1] + gy1 * GRAIN_N;
        const uint16_t *gr2a = g_grain_f16[2] + gy0 * GRAIN_N, *gr2b = g_grain_f16[2] + gy1 * GRAIN_N;
        for (int gx = 0; gx < GRAIN_N; gx += 4) {
            vst1q_f32(rg0 + gx, vfmaq_f32(vmulq_f32(vcvt_f32_f16(vreinterpret_f16_u16(vld1_u16(gr0a+gx))), vgw0),
                                          vcvt_f32_f16(vreinterpret_f16_u16(vld1_u16(gr0b+gx))), vgw1));
            vst1q_f32(rg1 + gx, vfmaq_f32(vmulq_f32(vcvt_f32_f16(vreinterpret_f16_u16(vld1_u16(gr1a+gx))), vgw0),
                                          vcvt_f32_f16(vreinterpret_f16_u16(vld1_u16(gr1b+gx))), vgw1));
            vst1q_f32(rg2 + gx, vfmaq_f32(vmulq_f32(vcvt_f32_f16(vreinterpret_f16_u16(vld1_u16(gr2a+gx))), vgw0),
                                          vcvt_f32_f16(vreinterpret_f16_u16(vld1_u16(gr2b+gx))), vgw1));
        }

#ifdef OPT_S23_NEON
        /* ---- OPT 3: 4-Pixel NEON Stage 2+3 + Branchless 33^3 Tetrahedral LUT + NEON YCbCr ---- */
        static const float w4_adj[4] = { 0.125f, 0.375f, 0.625f, 0.875f };
        static const float w4_grn[4] = { 0.00f,  0.25f,  0.50f,  0.75f  };
        const float32x4_t vw4_adj = vld1q_f32(w4_adj);
        const float32x4_t vw4_grn = vld1q_f32(w4_grn);
        float *af0 = adj_full, *af1 = adj_full + OUT_W, *af2 = adj_full + 2 * OUT_W;
        float *hf0 = hal_full, *hf1 = hal_full + OUT_W, *hf2 = hal_full + 2 * OUT_W;
        for (int c = 0; c < 3; c++) {
            const float *ra = row_adj + c * Q4_W;
            float *af = adj_full + c * OUT_W;
            af[0] = ra[0]; af[1] = ra[0];
            for (int qx = 0; qx < Q4_W - 1; qx++) {
                float a = ra[qx], df = ra[qx + 1] - a;
                vst1q_f32(af + (qx << 2) + 2, vfmaq_f32(vdupq_n_f32(a), vdupq_n_f32(df), vw4_adj));
            }
            af[OUT_W - 2] = ra[Q4_W - 1]; af[OUT_W - 1] = ra[Q4_W - 1];
        }
        if (hal_on) {
            for (int x = 0; x < OUT_W; x++) {
                int h0 = g_hx0[x], h1 = g_hx1[x]; float th = g_thx[x];
                hf0[x] = rhR[h0] + (rhR[h1] - rhR[h0]) * th;
                hf1[x] = rhG[h0] + (rhG[h1] - rhG[h0]) * th;
                hf2[x] = rhB[h0] + (rhB[h1] - rhB[h0]) * th;
            }
        }
        const int32x4_t v29952 = vdupq_n_s32(29952), v0_i = vdupq_n_s32(0), v4095_i = vdupq_n_s32(4095);
        const int32x4_t v255_i = vdupq_n_s32(255), vqmax = vdupq_n_s32(((LUT_N - 1) << 15) - 1), v7fff = vdupq_n_s32(0x7fff);
        const float32x4_t vzero = vdupq_n_f32(0.0f), vd00 = vdupq_n_f32(d00), vdOff = vdupq_n_f32(dOff);
        const float32x4_t vmid0 = vdupq_n_f32(mid0), vmid1 = vdupq_n_f32(mid1), vmid2 = vdupq_n_f32(mid2);
        const float32x4_t vkself = vdupq_n_f32(G_ADJ_KSELF), v007 = vdupq_n_f32(0.07f);
        const float32x4_t v109 = vdupq_n_f32(109.44206f), vscaleD = vdupq_n_f32(scaleD);
        static const int16_t TET_O1[8] = { (int16_t)SZ, (int16_t)SZ, (int16_t)SY, (int16_t)SY,
                                           (int16_t)SZ, (int16_t)SX, (int16_t)SX, (int16_t)SX };
        static const int16_t TET_O2[8] = { (int16_t)(SY+SZ), (int16_t)(SY+SZ), (int16_t)(SY+SZ), (int16_t)(SX+SY),
                                           (int16_t)(SX+SZ), (int16_t)(SX+SZ), (int16_t)(SX+SY), (int16_t)(SX+SY) };

        for (int x = 0; x < OUT_W; x += 4) {
            float32x4_t ve0 = vld1q_f32(rR + x);
            float32x4_t ve1 = vld1q_f32(rG + x);
            float32x4_t ve2 = vld1q_f32(rB + x);
            if (hal_on) {
                ve0 = vaddq_f32(ve0, vld1q_f32(hf0 + x));
                ve1 = vaddq_f32(ve1, vld1q_f32(hf1 + x));
                ve2 = vaddq_f32(ve2, vld1q_f32(hf2 + x));
            }
            int32x4_t vk0 = vminq_s32(vmaxq_s32(vsubq_s32(vreinterpretq_s32_u32(vshrq_n_u32(vreinterpretq_u32_f32(ve0), 15)), v29952), v0_i), v4095_i);
            int32x4_t vk1 = vminq_s32(vmaxq_s32(vsubq_s32(vreinterpretq_s32_u32(vshrq_n_u32(vreinterpretq_u32_f32(ve1), 15)), v29952), v0_i), v4095_i);
            int32x4_t vk2 = vminq_s32(vmaxq_s32(vsubq_s32(vreinterpretq_s32_u32(vshrq_n_u32(vreinterpretq_u32_f32(ve2), 15)), v29952), v0_i), v4095_i);
            int32_t ik0[4], ik1[4], ik2[4];
            vst1q_s32(ik0, vk0); vst1q_s32(ik1, vk1); vst1q_s32(ik2, vk2);
            float fhd0[4] = { g_hd_lut[0][ik0[0]], g_hd_lut[0][ik0[1]], g_hd_lut[0][ik0[2]], g_hd_lut[0][ik0[3]] };
            float fhd1[4] = { g_hd_lut[1][ik1[0]], g_hd_lut[1][ik1[1]], g_hd_lut[1][ik1[2]], g_hd_lut[1][ik1[3]] };
            float fhd2[4] = { g_hd_lut[2][ik2[0]], g_hd_lut[2][ik2[1]], g_hd_lut[2][ik2[2]], g_hd_lut[2][ik2[3]] };
            float32x4_t vhd0 = vld1q_f32(fhd0), vhd1 = vld1q_f32(fhd1), vhd2 = vld1q_f32(fhd2);

            float32x4_t vd0 = vmaxq_f32(vfmaq_f32(vfmaq_f32(vmid0, vd00, vhd0), vdOff, vaddq_f32(vhd1, vhd2)), vzero);
            float32x4_t vd1 = vmaxq_f32(vfmaq_f32(vfmaq_f32(vmid1, vd00, vhd1), vdOff, vaddq_f32(vhd0, vhd2)), vzero);
            float32x4_t vd2 = vmaxq_f32(vfmaq_f32(vfmaq_f32(vmid2, vd00, vhd2), vdOff, vaddq_f32(vhd0, vhd1)), vzero);
            vd0 = vmaxq_f32(vsubq_f32(vmulq_f32(vd0, vkself), vld1q_f32(af0 + x)), vzero);
            vd1 = vmaxq_f32(vsubq_f32(vmulq_f32(vd1, vkself), vld1q_f32(af1 + x)), vzero);
            vd2 = vmaxq_f32(vsubq_f32(vmulq_f32(vd2, vkself), vld1q_f32(af2 + x)), vzero);

            int gx0 = (x >> 2) & GRAIN_MASK, gx1 = (gx0 + 1) & GRAIN_MASK;
            float32x4_t vg0 = vfmaq_f32(vdupq_n_f32(rg0[gx0]), vdupq_n_f32(rg0[gx1] - rg0[gx0]), vw4_grn);
            float32x4_t vg1 = vfmaq_f32(vdupq_n_f32(rg1[gx0]), vdupq_n_f32(rg1[gx1] - rg1[gx0]), vw4_grn);
            float32x4_t vg2 = vfmaq_f32(vdupq_n_f32(rg2[gx0]), vdupq_n_f32(rg2[gx1] - rg2[gx0]), vw4_grn);
            int32x4_t vei0 = vminq_s32(vmaxq_s32(vcvtq_s32_f32(vmulq_f32(vsubq_f32(vd0, v007), v109)), v0_i), v255_i);
            int32x4_t vei1 = vminq_s32(vmaxq_s32(vcvtq_s32_f32(vmulq_f32(vsubq_f32(vd1, v007), v109)), v0_i), v255_i);
            int32x4_t vei2 = vminq_s32(vmaxq_s32(vcvtq_s32_f32(vmulq_f32(vsubq_f32(vd2, v007), v109)), v0_i), v255_i);
            int32_t ie0[4], ie1[4], ie2[4];
            vst1q_s32(ie0, vei0); vst1q_s32(ie1, vei1); vst1q_s32(ie2, vei2);
            float fe0[4] = { g_grain_env[ie0[0]], g_grain_env[ie0[1]], g_grain_env[ie0[2]], g_grain_env[ie0[3]] };
            float fe1[4] = { g_grain_env[ie1[0]], g_grain_env[ie1[1]], g_grain_env[ie1[2]], g_grain_env[ie1[3]] };
            float fe2[4] = { g_grain_env[ie2[0]], g_grain_env[ie2[1]], g_grain_env[ie2[2]], g_grain_env[ie2[3]] };
            vd0 = vmaxq_f32(vfmaq_f32(vd0, vg0, vld1q_f32(fe0)), vzero);
            vd1 = vmaxq_f32(vfmaq_f32(vd1, vg1, vld1q_f32(fe1)), vzero);
            vd2 = vmaxq_f32(vfmaq_f32(vd2, vg2, vld1q_f32(fe2)), vzero);

            int32x4_t vqx = vminq_s32(vcvtq_s32_f32(vmulq_f32(vd0, vscaleD)), vqmax);
            int32x4_t vqy = vminq_s32(vcvtq_s32_f32(vmulq_f32(vd1, vscaleD)), vqmax);
            int32x4_t vqz = vminq_s32(vcvtq_s32_f32(vmulq_f32(vd2, vscaleD)), vqmax);
            int32x4_t voff = vaddq_s32(vaddq_s32(vmulq_n_s32(vshrq_n_s32(vqx, 15), SX),
                                                 vmulq_n_s32(vshrq_n_s32(vqy, 15), SY)),
                                       vshlq_n_s32(vshrq_n_s32(vqz, 15), 2));
            int32x4_t vfx = vandq_s32(vqx, v7fff), vfy = vandq_s32(vqy, v7fff), vfz = vandq_s32(vqz, v7fff);
            int32_t offs[4], fxs[4], fys[4], fzs[4];
            vst1q_s32(offs, voff); vst1q_s32(fxs, vfx); vst1q_s32(fys, vfy); vst1q_s32(fzs, vfz);

            uint16_t rgb16[4][4];
            for (int p = 0; p < 4; p++) {
                int32_t fx = fxs[p], fy = fys[p], fz = fzs[p];
                int32_t hi = fx > fy ? fx : fy; if (fz > hi) hi = fz;
                int32_t lo = fx < fy ? fx : fy; if (fz < lo) lo = fz;
                int32_t mid = fx + fy + fz - hi - lo;
                int idx = ((fx >= fy) << 2) | ((fy >= fz) << 1) | (fx >= fz);
                const uint16_t *base = lut + offs[p];
                uint32x4_t acc = vmull_n_u16(vld1_u16(base), (uint16_t)(32768 - hi));
                acc = vmlal_n_u16(acc, vld1_u16(base + TET_O1[idx]), (uint16_t)(hi - mid));
                acc = vmlal_n_u16(acc, vld1_u16(base + TET_O2[idx]), (uint16_t)(mid - lo));
                acc = vmlal_n_u16(acc, vld1_u16(base + SX + SY + SZ), (uint16_t)lo);
                vst1_u16(rgb16[p], vrshrn_n_u32(acc, 15));
            }

            uint32_t r4[4] = { rgb16[0][0], rgb16[1][0], rgb16[2][0], rgb16[3][0] };
            uint32_t g4[4] = { rgb16[0][1], rgb16[1][1], rgb16[2][1], rgb16[3][1] };
            uint32_t b4[4] = { rgb16[0][2], rgb16[1][2], rgb16[2][2], rgb16[3][2] };
            uint32x4_t vr = vld1q_u32(r4), vg = vld1q_u32(g4), vb = vld1q_u32(b4);
            uint32x4_t vy = vmlaq_n_u32(vmlaq_n_u32(vmulq_n_u32(vr, 19519u), vg, 38319u), vb, 7442u);
            vy = vminq_u32(vrshrq_n_u32(vy, 23), vdupq_n_u32(255u));
            uint32_t yy[4]; vst1q_u32(yy, vy);
            oY[x+0] = (uint8_t)yy[0]; oY[x+1] = (uint8_t)yy[1];
            oY[x+2] = (uint8_t)yy[2]; oY[x+3] = (uint8_t)yy[3];
            chk += (uint64_t)(yy[0] + yy[1] + yy[2] + yy[3]);

            for (int pair = 0; pair < 2; pair++) {
                int p0 = pair << 1, p1 = p0 + 1;
                int32_t rm = (int32_t)(r4[p0] + r4[p1]) >> 1;
                int32_t gm = (int32_t)(g4[p0] + g4[p1]) >> 1;
                int32_t bm = (int32_t)(b4[p0] + b4[p1]) >> 1;
                int32_t cb = ((128 << 22) - 5508 * rm - 10813 * gm + 16320 * bm + (1 << 21)) >> 22;
                int32_t cr = ((128 << 22) + 16320 * rm - 13666 * gm - 2654 * bm + (1 << 21)) >> 22;
                if (cb < 0) cb = 0; else if (cb > 255) cb = 255;
                if (cr < 0) cr = 0; else if (cr > 255) cr = 255;
                int hx = (x >> 1) + pair;
                if (!odd_y) { oCb[hx] = (uint8_t)cb; oCr[hx] = (uint8_t)cr; }
                else {
                    oCb[hx] = (uint8_t)(((int)oCb[hx] + cb + 1) >> 1);
                    oCr[hx] = (uint8_t)(((int)oCr[hx] + cr + 1) >> 1);
                }
                chk += (uint64_t)(cb + cr);
            }
        }
#elif defined(OPT_ALG_B)
        /* ---- ALG B: Single Pre-Baked Joint Log2-Exposure -> 81-Band Print 33^3 LUT (ZERO g_hd_lut / DIR / g_grain_env!) ---- */
        static const float w4_adj[4] = { 0.125f, 0.375f, 0.625f, 0.875f };
        const float32x4_t vw4_adj = vld1q_f32(w4_adj);
        float *af0 = adj_full, *af1 = adj_full + OUT_W, *af2 = adj_full + 2 * OUT_W;
        float *hf0 = hal_full, *hf1 = hal_full + OUT_W, *hf2 = hal_full + 2 * OUT_W;
        for (int c = 0; c < 3; c++) {
            const float *ra = row_adj + c * Q4_W;
            float *af = adj_full + c * OUT_W;
            af[0] = ra[0]; af[1] = ra[0];
            for (int qx = 0; qx < Q4_W - 1; qx++) {
                float a = ra[qx], df = ra[qx + 1] - a;
                vst1q_f32(af + (qx << 2) + 2, vfmaq_f32(vdupq_n_f32(a), vdupq_n_f32(df), vw4_adj));
            }
            af[OUT_W - 2] = ra[Q4_W - 1]; af[OUT_W - 1] = ra[Q4_W - 1];
        }
        if (hal_on) {
            for (int x = 0; x < OUT_W; x++) {
                int h0 = g_hx0[x], h1 = g_hx1[x]; float th = g_thx[x];
                hf0[x] = rhR[h0] + (rhR[h1] - rhR[h0]) * th;
                hf1[x] = rhG[h0] + (rhG[h1] - rhG[h0]) * th;
                hf2[x] = rhB[h0] + (rhB[h1] - rhB[h0]) * th;
            }
        }
        static const int16_t TET_O1[8] = { (int16_t)SZ, (int16_t)SZ, (int16_t)SY, (int16_t)SY,
                                           (int16_t)SZ, (int16_t)SX, (int16_t)SX, (int16_t)SX };
        static const int16_t TET_O2[8] = { (int16_t)(SY+SZ), (int16_t)(SY+SZ), (int16_t)(SY+SZ), (int16_t)(SX+SY),
                                           (int16_t)(SX+SZ), (int16_t)(SX+SZ), (int16_t)(SX+SY), (int16_t)(SX+SY) };
        const int32_t qmax = ((LUT_N - 1) << 15) - 1;
        const float scaleK = ((float)(LUT_N - 1) / 4095.0f) * 32768.0f;
        for (int x = 0; x < OUT_W; x += 4) {
            int gx0 = (x >> 2) & GRAIN_MASK, gx1 = (gx0 + 1) & GRAIN_MASK;
            float g0a = rg0[gx0], dg0 = (rg0[gx1] - g0a) * 0.25f;
            float g1a = rg1[gx0], dg1 = (rg1[gx1] - g1a) * 0.25f;
            float g2a = rg2[gx0], dg2 = (rg2[gx1] - g2a) * 0.25f;
            for (int pair = 0; pair < 2; pair++) {
                int32_t rpair[2], gpair[2], bpair[2];
                for (int p = 0; p < 2; p++) {
                    int xx = x + (pair << 1) + p;
                    float e0 = rR[xx], e1 = rG[xx], e2 = rB[xx];
                    if (hal_on) { e0 += hf0[xx]; e1 += hf1[xx]; e2 += hf2[xx]; }
                    union { float f; uint32_t u; } u0 = { e0 }, u1 = { e1 }, u2 = { e2 };
                    int k0 = (int)(u0.u >> 15) - 29952; k0 = k0 < 0 ? 0 : (k0 > 4095 ? 4095 : k0);
                    int k1 = (int)(u1.u >> 15) - 29952; k1 = k1 < 0 ? 0 : (k1 > 4095 ? 4095 : k1);
                    int k2 = (int)(u2.u >> 15) - 29952; k2 = k2 < 0 ? 0 : (k2 > 4095 ? 4095 : k2);
                    /* Log2-exposure Eberhard + Branchless Parabolic Grain Envelope */
                    float fk0 = (float)k0 * G_ADJ_KSELF - af0[xx] * 2048.0f;
                    float fk1 = (float)k1 * G_ADJ_KSELF - af1[xx] * 2048.0f;
                    float fk2 = (float)k2 * G_ADJ_KSELF - af2[xx] * 2048.0f;
                    float t0 = (fk0 - 1400.0f) * (1.0f / 2200.0f); t0 = t0 < 0.04f ? 0.04f : (t0 > 1.0f ? 1.0f : t0);
                    float t1 = (fk1 - 1400.0f) * (1.0f / 2200.0f); t1 = t1 < 0.04f ? 0.04f : (t1 > 1.0f ? 1.0f : t1);
                    float t2 = (fk2 - 1400.0f) * (1.0f / 2200.0f); t2 = t2 < 0.04f ? 0.04f : (t2 > 1.0f ? 1.0f : t2);
                    fk0 += g0a * (0.14f + 0.58f * t0 * (1.7f - 0.7f * t0)) * 1380.0f;
                    fk1 += g1a * (0.14f + 0.58f * t1 * (1.7f - 0.7f * t1)) * 1380.0f;
                    fk2 += g2a * (0.14f + 0.58f * t2 * (1.7f - 0.7f * t2)) * 1380.0f;
                    g0a += dg0; g1a += dg1; g2a += dg2;

                    int32_t qx = (int32_t)(fk0 * scaleK); qx = qx < 0 ? 0 : (qx > qmax ? qmax : qx);
                    int32_t qy = (int32_t)(fk1 * scaleK); qy = qy < 0 ? 0 : (qy > qmax ? qmax : qy);
                    int32_t qz = (int32_t)(fk2 * scaleK); qz = qz < 0 ? 0 : (qz > qmax ? qmax : qz);
                    int32_t fx = qx & 0x7fff, fy = qy & 0x7fff, fz = qz & 0x7fff;
                    int32_t hi = fx > fy ? fx : fy; if (fz > hi) hi = fz;
                    int32_t lo = fx < fy ? fx : fy; if (fz < lo) lo = fz;
                    int32_t mid = fx + fy + fz - hi - lo;
                    int tidx = ((fx >= fy) << 2) | ((fy >= fz) << 1) | (fx >= fz);
                    const uint16_t *base = lut + (qx >> 15) * SX + (qy >> 15) * SY + ((qz >> 15) << 2);
                    uint32x4_t acc = vmull_n_u16(vld1_u16(base), (uint16_t)(32768 - hi));
                    acc = vmlal_n_u16(acc, vld1_u16(base + TET_O1[tidx]), (uint16_t)(hi - mid));
                    acc = vmlal_n_u16(acc, vld1_u16(base + TET_O2[tidx]), (uint16_t)(mid - lo));
                    acc = vmlal_n_u16(acc, vld1_u16(base + SX + SY + SZ), (uint16_t)lo);
                    uint16x4_t vrgb = vrshrn_n_u32(acc, 15);
                    rpair[p] = vget_lane_u16(vrgb, 0);
                    gpair[p] = vget_lane_u16(vrgb, 1);
                    bpair[p] = vget_lane_u16(vrgb, 2);
                }
                int32_t y0 = (int32_t)(((uint32_t)rpair[0]*19519u + (uint32_t)gpair[0]*38319u + (uint32_t)bpair[0]*7442u + (1u<<22)) >> 23);
                int32_t y1 = (int32_t)(((uint32_t)rpair[1]*19519u + (uint32_t)gpair[1]*38319u + (uint32_t)bpair[1]*7442u + (1u<<22)) >> 23);
                if (y0 > 255) y0 = 255;
                if (y1 > 255) y1 = 255;
                int px = x + (pair << 1);
                oY[px] = (uint8_t)y0; oY[px + 1] = (uint8_t)y1;
                int64_t rm = (rpair[0] + rpair[1]) >> 1;
                int64_t gm = (gpair[0] + gpair[1]) >> 1;
                int64_t bm = (bpair[0] + bpair[1]) >> 1;
                int32_t cb = (int32_t)(((128LL << 23) - 11015LL * rm - 21625LL * gm + 32640LL * bm + (1 << 22)) >> 23);
                int32_t cr = (int32_t)(((128LL << 23) + 32640LL * rm - 27332LL * gm -  5308LL * bm + (1 << 22)) >> 23);
                if (cb < 0) cb = 0; else if (cb > 255) cb = 255;
                if (cr < 0) cr = 0; else if (cr > 255) cr = 255;
                int hx = (x >> 1) + pair;
                if (!odd_y) { oCb[hx] = (uint8_t)cb; oCr[hx] = (uint8_t)cr; }
                else {
                    oCb[hx] = (uint8_t)(((int)oCb[hx] + cb + 1) >> 1);
                    oCr[hx] = (uint8_t)(((int)oCr[hx] + cr + 1) >> 1);
                }
                chk += (uint64_t)(y0 + y1 + cb + cr);
            }
        }
#elif defined(OPT_S23_LEAN)
        /* ---- OPT 3B: Zero-Stack-Spill Stage 2+3 + Branchless Tetrahedral LUT + Pre-Expanded Adj/Hal + 32-bit YCbCr ---- */
        static const float w4_adj[4] = { 0.125f, 0.375f, 0.625f, 0.875f };
        const float32x4_t vw4_adj = vld1q_f32(w4_adj);
        float *af0 = adj_full, *af1 = adj_full + OUT_W, *af2 = adj_full + 2 * OUT_W;
        float *hf0 = hal_full, *hf1 = hal_full + OUT_W, *hf2 = hal_full + 2 * OUT_W;
        for (int c = 0; c < 3; c++) {
            const float *ra = row_adj + c * Q4_W;
            float *af = adj_full + c * OUT_W;
            af[0] = ra[0]; af[1] = ra[0];
            for (int qx = 0; qx < Q4_W - 1; qx++) {
                float a = ra[qx], df = ra[qx + 1] - a;
                vst1q_f32(af + (qx << 2) + 2, vfmaq_f32(vdupq_n_f32(a), vdupq_n_f32(df), vw4_adj));
            }
            af[OUT_W - 2] = ra[Q4_W - 1]; af[OUT_W - 1] = ra[Q4_W - 1];
        }
        if (hal_on) {
            for (int x = 0; x < OUT_W; x++) {
                int h0 = g_hx0[x], h1 = g_hx1[x]; float th = g_thx[x];
                hf0[x] = rhR[h0] + (rhR[h1] - rhR[h0]) * th;
                hf1[x] = rhG[h0] + (rhG[h1] - rhG[h0]) * th;
                hf2[x] = rhB[h0] + (rhB[h1] - rhB[h0]) * th;
            }
        }
        static const int16_t TET_O1[8] = { (int16_t)SZ, (int16_t)SZ, (int16_t)SY, (int16_t)SY,
                                           (int16_t)SZ, (int16_t)SX, (int16_t)SX, (int16_t)SX };
        static const int16_t TET_O2[8] = { (int16_t)(SY+SZ), (int16_t)(SY+SZ), (int16_t)(SY+SZ), (int16_t)(SX+SY),
                                           (int16_t)(SX+SZ), (int16_t)(SX+SZ), (int16_t)(SX+SY), (int16_t)(SX+SY) };
        const int32_t qmax = ((LUT_N - 1) << 15) - 1;
        for (int x = 0; x < OUT_W; x += 4) {
            int gx0 = (x >> 2) & GRAIN_MASK, gx1 = (gx0 + 1) & GRAIN_MASK;
            float g0a = rg0[gx0], dg0 = (rg0[gx1] - g0a) * 0.25f;
            float g1a = rg1[gx0], dg1 = (rg1[gx1] - g1a) * 0.25f;
            float g2a = rg2[gx0], dg2 = (rg2[gx1] - g2a) * 0.25f;
            for (int pair = 0; pair < 2; pair++) {
                int32_t rpair[2], gpair[2], bpair[2];
                for (int p = 0; p < 2; p++) {
                    int xx = x + (pair << 1) + p;
                    float e0 = rR[xx], e1 = rG[xx], e2 = rB[xx];
                    if (hal_on) { e0 += hf0[xx]; e1 += hf1[xx]; e2 += hf2[xx]; }
                    union { float f; uint32_t u; } u0 = { e0 }, u1 = { e1 }, u2 = { e2 };
                    int k0 = (int)(u0.u >> 15) - 29952; k0 = k0 < 0 ? 0 : (k0 > 4095 ? 4095 : k0);
                    int k1 = (int)(u1.u >> 15) - 29952; k1 = k1 < 0 ? 0 : (k1 > 4095 ? 4095 : k1);
                    int k2 = (int)(u2.u >> 15) - 29952; k2 = k2 < 0 ? 0 : (k2 > 4095 ? 4095 : k2);
                    float hd0 = g_hd_lut[0][k0], hd1 = g_hd_lut[1][k1], hd2 = g_hd_lut[2][k2];
                    float d0 = mid0 + d00 * hd0 + dOff * (hd1 + hd2); if (d0 < 0.0f) d0 = 0.0f;
                    float d1 = mid1 + d00 * hd1 + dOff * (hd0 + hd2); if (d1 < 0.0f) d1 = 0.0f;
                    float d2 = mid2 + d00 * hd2 + dOff * (hd0 + hd1); if (d2 < 0.0f) d2 = 0.0f;

                    d0 = d0 * G_ADJ_KSELF - af0[xx]; if (d0 < 0.0f) d0 = 0.0f;
                    d1 = d1 * G_ADJ_KSELF - af1[xx]; if (d1 < 0.0f) d1 = 0.0f;
                    d2 = d2 * G_ADJ_KSELF - af2[xx]; if (d2 < 0.0f) d2 = 0.0f;

                    int ei0 = d0 <= 0.07f ? 0 : (d0 >= 2.4f ? 255 : (int)((d0 - 0.07f) * 109.44206f));
                    int ei1 = d1 <= 0.07f ? 0 : (d1 >= 2.4f ? 255 : (int)((d1 - 0.07f) * 109.44206f));
                    int ei2 = d2 <= 0.07f ? 0 : (d2 >= 2.4f ? 255 : (int)((d2 - 0.07f) * 109.44206f));
                    d0 += g0a * g_grain_env[ei0]; if (d0 < 0.0f) d0 = 0.0f;
                    d1 += g1a * g_grain_env[ei1]; if (d1 < 0.0f) d1 = 0.0f;
                    d2 += g2a * g_grain_env[ei2]; if (d2 < 0.0f) d2 = 0.0f;
                    g0a += dg0; g1a += dg1; g2a += dg2;

                    int32_t qx = (int32_t)(d0 * scaleD); if (qx > qmax) qx = qmax;
                    int32_t qy = (int32_t)(d1 * scaleD); if (qy > qmax) qy = qmax;
                    int32_t qz = (int32_t)(d2 * scaleD); if (qz > qmax) qz = qmax;
                    int32_t fx = qx & 0x7fff, fy = qy & 0x7fff, fz = qz & 0x7fff;
                    int32_t hi = fx > fy ? fx : fy; if (fz > hi) hi = fz;
                    int32_t lo = fx < fy ? fx : fy; if (fz < lo) lo = fz;
                    int32_t mid = fx + fy + fz - hi - lo;
                    int tidx = ((fx >= fy) << 2) | ((fy >= fz) << 1) | (fx >= fz);
                    const uint16_t *base = lut + (qx >> 15) * SX + (qy >> 15) * SY + ((qz >> 15) << 2);
                    uint32x4_t acc = vmull_n_u16(vld1_u16(base), (uint16_t)(32768 - hi));
                    acc = vmlal_n_u16(acc, vld1_u16(base + TET_O1[tidx]), (uint16_t)(hi - mid));
                    acc = vmlal_n_u16(acc, vld1_u16(base + TET_O2[tidx]), (uint16_t)(mid - lo));
                    acc = vmlal_n_u16(acc, vld1_u16(base + SX + SY + SZ), (uint16_t)lo);
                    uint16x4_t vrgb = vrshrn_n_u32(acc, 15);
                    rpair[p] = vget_lane_u16(vrgb, 0);
                    gpair[p] = vget_lane_u16(vrgb, 1);
                    bpair[p] = vget_lane_u16(vrgb, 2);
                }
                int32_t y0 = (int32_t)(((uint32_t)rpair[0]*19519u + (uint32_t)gpair[0]*38319u + (uint32_t)bpair[0]*7442u + (1u<<22)) >> 23);
                int32_t y1 = (int32_t)(((uint32_t)rpair[1]*19519u + (uint32_t)gpair[1]*38319u + (uint32_t)bpair[1]*7442u + (1u<<22)) >> 23);
                if (y0 > 255) y0 = 255;
                if (y1 > 255) y1 = 255;
                int px = x + (pair << 1);
                oY[px] = (uint8_t)y0; oY[px + 1] = (uint8_t)y1;
                int64_t rm = (rpair[0] + rpair[1]) >> 1;
                int64_t gm = (gpair[0] + gpair[1]) >> 1;
                int64_t bm = (bpair[0] + bpair[1]) >> 1;
                int32_t cb = (int32_t)(((128LL << 23) - 11015LL * rm - 21625LL * gm + 32640LL * bm + (1 << 22)) >> 23);
                int32_t cr = (int32_t)(((128LL << 23) + 32640LL * rm - 27332LL * gm -  5308LL * bm + (1 << 22)) >> 23);
                if (cb < 0) cb = 0; else if (cb > 255) cb = 255;
                if (cr < 0) cr = 0; else if (cr > 255) cr = 255;
                int hx = (x >> 1) + pair;
                if (!odd_y) { oCb[hx] = (uint8_t)cb; oCr[hx] = (uint8_t)cr; }
                else {
                    oCb[hx] = (uint8_t)(((int)oCb[hx] + cb + 1) >> 1);
                    oCr[hx] = (uint8_t)(((int)oCr[hx] + cr + 1) >> 1);
                }
                chk += (uint64_t)(y0 + y1 + cb + cr);
            }
        }
#else
        for (int x = 0; x < OUT_W; x += 2) {
            uint16_t rgb16[2][4];
            for (int p = 0; p < 2; p++) {
                int xx = x + p;
                float e0 = rR[xx], e1 = rG[xx], e2 = rB[xx];

                if (hal_on) {
                    int h0 = g_hx0[xx], h1 = g_hx1[xx]; float th = g_thx[xx];
                    e0 += rhR[h0] + (rhR[h1] - rhR[h0]) * th;
                    e1 += rhG[h0] + (rhG[h1] - rhG[h0]) * th;
                    e2 += rhB[h0] + (rhB[h1] - rhB[h0]) * th;
                }

                union { float f; uint32_t u; } u0 = { e0 }, u1 = { e1 }, u2 = { e2 };
                int k0 = (int)(u0.u >> 15) - 29952; if (k0 < 0) k0 = 0; else if (k0 > 4095) k0 = 4095;
                int k1 = (int)(u1.u >> 15) - 29952; if (k1 < 0) k1 = 0; else if (k1 > 4095) k1 = 4095;
                int k2 = (int)(u2.u >> 15) - 29952; if (k2 < 0) k2 = 0; else if (k2 > 4095) k2 = 4095;
                float hd0 = g_hd_lut[0][k0], hd1 = g_hd_lut[1][k1], hd2 = g_hd_lut[2][k2];
                float d0 = mid0 + d00 * hd0 + dOff * (hd1 + hd2); if (d0 < 0.0f) d0 = 0.0f;
                float d1 = mid1 + d00 * hd1 + dOff * (hd0 + hd2); if (d1 < 0.0f) d1 = 0.0f;
                float d2 = mid2 + d00 * hd2 + dOff * (hd0 + hd1); if (d2 < 0.0f) d2 = 0.0f;

                int a0 = g_x40[xx], a1 = g_x41[xx]; float ta = g_tx4[xx];
                d0 = d0 * G_ADJ_KSELF - (ra0[a0] + (ra0[a1] - ra0[a0]) * ta); if (d0 < 0.0f) d0 = 0.0f;
                d1 = d1 * G_ADJ_KSELF - (ra1[a0] + (ra1[a1] - ra1[a0]) * ta); if (d1 < 0.0f) d1 = 0.0f;
                d2 = d2 * G_ADJ_KSELF - (ra2[a0] + (ra2[a1] - ra2[a0]) * ta); if (d2 < 0.0f) d2 = 0.0f;

                /* Stage 2C: Exact 4x physical-scale bilinear Dye-Cloud Grain * GRAIN_ENV_LUT */
                int gx0 = (xx >> 2) & GRAIN_MASK, gx1 = (gx0 + 1) & GRAIN_MASK;
                float tgx = (float)(xx & 3) * 0.25f;
                int ei0 = d0 <= 0.07f ? 0 : (d0 >= 2.4f ? 255 : (int)((d0 - 0.07f) * 109.44206f));
                int ei1 = d1 <= 0.07f ? 0 : (d1 >= 2.4f ? 255 : (int)((d1 - 0.07f) * 109.44206f));
                int ei2 = d2 <= 0.07f ? 0 : (d2 >= 2.4f ? 255 : (int)((d2 - 0.07f) * 109.44206f));
                d0 += (rg0[gx0] + (rg0[gx1] - rg0[gx0]) * tgx) * g_grain_env[ei0]; if (d0 < 0.0f) d0 = 0.0f;
                d1 += (rg1[gx0] + (rg1[gx1] - rg1[gx0]) * tgx) * g_grain_env[ei1]; if (d1 < 0.0f) d1 = 0.0f;
                d2 += (rg2[gx0] + (rg2[gx1] - rg2[gx0]) * tgx) * g_grain_env[ei2]; if (d2 < 0.0f) d2 = 0.0f;

                /* Stage 3: Lossless Q15 Tetrahedral 81-Band Optical Print LUT */
                const int32_t qmax_s = ((LUT_N - 1) << 15) - 1;
                int32_t qx = (int32_t)(d0 * scaleD); if (qx > qmax_s) qx = qmax_s;
                int32_t qy = (int32_t)(d1 * scaleD); if (qy > qmax_s) qy = qmax_s;
                int32_t qz = (int32_t)(d2 * scaleD); if (qz > qmax_s) qz = qmax_s;
                int32_t ix = qx >> 15, iy = qy >> 15, iz = qz >> 15;
                int32_t fx = qx & 0x7fff, fy = qy & 0x7fff, fz = qz & 0x7fff;
                const uint16_t *base = lut + ix * SX + iy * SY + iz * SZ;
                int32_t o1, o2, w0, w1, w2, w3;
                if (fx >= fy) {
                    if (fy >= fz)      { o1=SX; o2=SX+SY; w0=32768-fx; w1=fx-fy; w2=fy-fz; w3=fz; }
                    else if (fx >= fz) { o1=SX; o2=SX+SZ; w0=32768-fx; w1=fx-fz; w2=fz-fy; w3=fy; }
                    else               { o1=SZ; o2=SX+SZ; w0=32768-fz; w1=fz-fx; w2=fx-fy; w3=fy; }
                } else {
                    if (fz >= fy)      { o1=SZ; o2=SY+SZ; w0=32768-fz; w1=fz-fy; w2=fy-fx; w3=fx; }
                    else if (fz >= fx) { o1=SY; o2=SY+SZ; w0=32768-fy; w1=fy-fz; w2=fz-fx; w3=fx; }
                    else               { o1=SY; o2=SX+SY; w0=32768-fy; w1=fy-fx; w2=fx-fz; w3=fz; }
                }
                uint32x4_t acc = vmull_n_u16(vld1_u16(base), (uint16_t)w0);
                acc = vmlal_n_u16(acc, vld1_u16(base + o1), (uint16_t)w1);
                acc = vmlal_n_u16(acc, vld1_u16(base + o2), (uint16_t)w2);
                acc = vmlal_n_u16(acc, vld1_u16(base + SX + SY + SZ), (uint16_t)w3);
                vst1_u16(rgb16[p], vrshrn_n_u32(acc, 15));
            }
            int r0 = rgb16[0][0], g0 = rgb16[0][1], b0 = rgb16[0][2];
            int r1 = rgb16[1][0], g1 = rgb16[1][1], b1 = rgb16[1][2];
            int y0 = (int)(((int64_t)r0*19519 + (int64_t)g0*38319 + (int64_t)b0*7442 + (1<<22)) >> 23);
            int y1 = (int)(((int64_t)r1*19519 + (int64_t)g1*38319 + (int64_t)b1*7442 + (1<<22)) >> 23);
            if (y0 < 0) y0 = 0; else if (y0 > 255) y0 = 255;
            if (y1 < 0) y1 = 0; else if (y1 > 255) y1 = 255;
            oY[x] = (uint8_t)y0; oY[x + 1] = (uint8_t)y1;
            int64_t rm = (r0 + r1) >> 1, gm = (g0 + g1) >> 1, bm = (b0 + b1) >> 1;
            int cb = (int)(((128LL<<23) - 11015LL*rm - 21625LL*gm + 32640LL*bm + (1<<22)) >> 23);
            int cr = (int)(((128LL<<23) + 32640LL*rm - 27332LL*gm - 5308LL*bm + (1<<22)) >> 23);
            if (cb < 0) cb = 0; else if (cb > 255) cb = 255;
            if (cr < 0) cr = 0; else if (cr > 255) cr = 255;
            int hx = x >> 1;
            if (!odd_y) { oCb[hx] = (uint8_t)cb; oCr[hx] = (uint8_t)cr; }
            else {
                oCb[hx] = (uint8_t)(((int)oCb[hx] + cb + 1) >> 1);
                oCr[hx] = (uint8_t)(((int)oCr[hx] + cr + 1) >> 1);
            }
            chk += (uint64_t)(y0 + y1 + cb + cr);
        }
#endif
    }
    return chk;
}

/* ============================================================================
 * 7. Built-in Q92 Baseline YCbCr 4:2:0 JPEG Encoder (DRI=324, 2-Core Parallel!)
 * ============================================================================ */
static const uint8_t ZIGZAG[64] = {
     0,  1,  8, 16,  9,  2,  3, 10, 17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
};
static const uint8_t QY_NAT[64] = {
     3,  2,  2,  3,  4,  6,  8, 10,  2,  2,  2,  3,  4,  9, 10,  9,
     2,  2,  3,  4,  6,  9, 11,  9,  2,  3,  4,  5,  8, 14, 13, 10,
     3,  4,  6,  9, 11, 17, 16, 12,  4,  6,  9, 10, 13, 17, 18, 15,
     8, 10, 12, 14, 16, 19, 19, 16, 12, 15, 15, 16, 18, 16, 16, 16
};
static const uint8_t QC_NAT[64] = {
     3,  3,  4,  8, 16, 16, 16, 16,  3,  3,  4, 11, 16, 16, 16, 16,
     4,  4,  9, 16, 16, 16, 16, 16,  8, 11, 16, 16, 16, 16, 16, 16,
    16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16,
    16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16
};
static const uint8_t BITS_Y_DC[16]  = {0,1,5,1,1,1,1,1,1,0,0,0,0,0,0,0};
static const uint8_t VALS_Y_DC[12]  = {0,1,2,3,4,5,6,7,8,9,10,11};
static const uint8_t BITS_C_DC[16]  = {0,3,1,1,1,1,1,1,1,1,1,0,0,0,0,0};
static const uint8_t VALS_C_DC[12]  = {0,1,2,3,4,5,6,7,8,9,10,11};
static const uint8_t BITS_Y_AC[16]  = {0,2,1,3,3,2,4,3,5,5,4,4,0,0,1,125};
static const uint8_t VALS_Y_AC[162] = {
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
static const uint8_t BITS_C_AC[16]  = {0,2,1,2,4,4,3,4,7,5,4,4,0,1,2,119};
static const uint8_t VALS_C_AC[162] = {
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

struct huff_lut {
    uint16_t code[256];
    uint8_t len[256];
#ifdef OPT_JPG_NEON
    uint32_t small[16][32];
#endif
};
static struct huff_lut g_hy_dc, g_hc_dc, g_hy_ac, g_hc_ac;
static float g_qy_inv[64], g_qc_inv[64];

static void build_huff(const uint8_t bits[16], const uint8_t *vals, struct huff_lut *t) {
    memset(t, 0, sizeof(*t));
    uint32_t code = 0; int k = 0;
    for (int l = 1; l <= 16; l++) {
        for (int i = 0; i < bits[l - 1]; i++) {
            uint8_t sym = vals[k++]; t->code[sym] = (uint16_t)code; t->len[sym] = (uint8_t)l; code++;
        }
        code <<= 1;
    }
#ifdef OPT_JPG_NEON
    /* Cache the complete Huffman code and amplitude for common values.
     * Five amplitude bits plus at most sixteen code bits fit in 24 bits. */
    int runs = bits == BITS_Y_DC || bits == BITS_C_DC ? 1 : 16;
    for (int run = 0; run < runs; ++run) {
        for (int v = -16; v < 16; ++v) {
            unsigned a = v < 0 ? -v : v;
            unsigned cat = a ? 32 - __builtin_clz(a) : 0;
            unsigned sym = (run << 4) | cat;
            unsigned amp = (unsigned)(v - (v < 0)) & ((1u << cat) - 1);
            t->small[run][v + 16] = ((t->len[sym] + cat) << 24) |
                                    ((unsigned)t->code[sym] << cat) | amp;
        }
    }
#endif
}
static void init_jpeg_tables(void) {
    build_huff(BITS_Y_DC, VALS_Y_DC, &g_hy_dc); build_huff(BITS_C_DC, VALS_C_DC, &g_hc_dc);
    build_huff(BITS_Y_AC, VALS_Y_AC, &g_hy_ac); build_huff(BITS_C_AC, VALS_C_AC, &g_hc_ac);
    static const float aan[8] = { 1.0f, 1.387039845f, 1.306562965f, 1.175875602f, 1.0f, 0.785694958f, 0.541196100f, 0.275899379f };
    for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++) {
        float sc = 1.0f / (8.0f * aan[r] * aan[c]);
        g_qy_inv[r*8+c] = sc / (float)QY_NAT[r*8+c];
        g_qc_inv[r*8+c] = sc / (float)QC_NAT[r*8+c];
    }
}

/* Buffered JPEG bit-writer: accumulates 4 KB in L1 cache, flushes to /dev/mem in bursts + sums chk! */
struct jbit {
    uint8_t *buf; size_t pos, cap;
    uint64_t bits; int nbits;
    uint32_t chk;
    uint8_t  l1[4096]; size_t l1_pos;
};
static inline void j_flush_l1(struct jbit *jb) {
    if (jb->l1_pos > 0) {
        size_t n = jb->l1_pos;
        size_t i = 0;
        /* Use widening sums so even 4096 bytes of 0xff fit. */
        uint32x4_t total = vdupq_n_u32(0);
        for (; i + 16 <= n; i += 16) {
            uint16x8_t sum = vpaddlq_u8(vld1q_u8(jb->l1 + i));
            total = vpadalq_u16(total, sum);
        }
        jb->chk += vaddvq_u32(total);
        for (; i < n; i++) jb->chk += jb->l1[i];
        if (jb->pos + n > jb->cap) n = (jb->cap > jb->pos) ? (jb->cap - jb->pos) : 0;
        if (n > 0) ddr_write_aligned(jb->buf + jb->pos, jb->l1, n);
        jb->pos += n;
        jb->l1_pos = 0;
    }
}
static inline void j_put_byte(struct jbit *jb, uint8_t b) {
    jb->l1[jb->l1_pos++] = b;
    if (jb->l1_pos == sizeof(jb->l1)) j_flush_l1(jb);
}
static inline void j_put_bits(struct jbit *jb, uint32_t val, int len) {
    jb->bits = (jb->bits << len) | (uint64_t)(val & ((1u << len) - 1u));
    jb->nbits += len;
    while (jb->nbits >= 8) {
        jb->nbits -= 8;
        uint8_t b = (uint8_t)((jb->bits >> jb->nbits) & 0xffu);
        j_put_byte(jb, b);
        if (b == 0xff) j_put_byte(jb, 0x00);
    }
}
static inline void j_pad(struct jbit *jb) {
    int pad = (8 - (jb->nbits & 7)) & 7;
    if (jb->nbits) j_put_bits(jb, (1u << pad) - 1u, pad);
}
static inline void j_flush_rst(struct jbit *jb, int rst_idx) {
    j_pad(jb);
    j_put_byte(jb, 0xff); j_put_byte(jb, (uint8_t)(0xd0 + (rst_idx & 7)));
}

/* ---- 160x120 Embedded DCF Thumbnail + 320x240 Full-Screen Darkroom Developed Preview ---- */
#define TH_W 160
#define TH_H 120
#define PRV_W 320
#define PRV_H 240
static uint8_t  g_th_y[TH_W * TH_H];
static uint8_t  g_th_cb[(TH_W / 2) * (TH_H / 2)];
static uint8_t  g_th_cr[(TH_W / 2) * (TH_H / 2)];
static uint32_t g_prv_yc422[(PRV_W / 2) * PRV_H]; /* 153,600 B Y0|Cb|Y1|Cr */

static inline void put_le16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v & 0xffu); p[1] = (uint8_t)(v >> 8); }
static inline void put_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xffu); p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu); p[3] = (uint8_t)(v >> 24);
}
static inline void put_ifd(uint8_t *p, uint16_t tag, uint16_t typ, uint32_t cnt, uint32_t val) {
    put_le16(p + 0, tag); put_le16(p + 2, typ); put_le32(p + 4, cnt); put_le32(p + 8, val);
}

/* Optional request on the Pool-3 control page. Only the MN knows when it can
 * accept another physical-film exposure. Keep its update in a 512 B sector
 * containing no IFD, thumbnail or compressed image bytes. See a53_time.inc. */
#define S2_TIME_REQUEST 0x31543253u /* "S2T1" in ctrl[40], ctrl[41] is the shot cookie */
#define S2_TIME_READY   0x4b4f3253u /* "S2OK" replaces the request before "64OK" */
static int s2_time_requested;
static uint32_t s2_cookie;

/* Build 100% Olympus DCF 2.0 APP1 Exif (IFD0 + ExifIFD + IFD1 160x120 JPEG thumbnail)! */
static size_t write_exif_app1(uint8_t *out, int w, int h, const uint8_t *th, size_t th_len) {
    char s_desc[20];
    static const char s_make[21] = "OM Digital Solutions";
    static const char s_mod[5]   = "OM-3";
    char s_sw[16];
    memset(s_desc, 0, sizeof(s_desc));
    memset(s_sw, 0, sizeof(s_sw));
    memcpy(s_desc, "FILM ", 5);
    memcpy(s_sw, "OM3 ", 4);
    for (int i = 0; i < 14 && g_pack.stock_name[i]; i++) s_desc[5 + i] = g_pack.stock_name[i];
    for (int i = 0; i < 11 && g_pack.stock_name[i]; i++) s_sw[4 + i] = g_pack.stock_name[i];

    uint8_t *t = out + 10; /* TIFF header starts after FF E1 <len:2> "Exif\0\0" */
    /* TIFF header: II, 0x002A, IFD0 @ 8 */
    t[0] = 'I'; t[1] = 'I'; put_le16(t + 2, 42); put_le32(t + 4, 8);

    /* Offsets relative to TIFF (JPEG byte 12). The untimed layout is the
     * original byte stream. Timed JPEGs have one more ExifIFD entry and
     * reserve file bytes 512..1023 for the comment and one-shot cookie. */
    const uint32_t off_desc = 146;
    const uint32_t off_make = 166;
    const uint32_t off_mod  = 188;
    const uint32_t off_xres = 194;
    const uint32_t off_yres = 202;
    const uint32_t off_sw   = 210;
    const uint32_t off_dt   = 226;
    const uint32_t off_exif = 246;
    const uint32_t off_exp  = s2_time_requested ? 384 : 372;
    const uint32_t off_fn   = off_exp + 8;
    const uint32_t off_fl   = off_fn + 8;
    const uint32_t off_lens = off_fl + 8;
    const uint32_t off_time = 512 - 12;
    const uint32_t off_ifd1 = s2_time_requested ? 1024 - 12 : 428;
    const uint32_t off_th   = off_ifd1 + 78;

    memset(t + 8, 0, off_th - 8);
    /* IFD0 (11 entries, ascending tags) */
    put_le16(t + 8, 11);
    uint8_t *e = t + 10;
    put_ifd(e, 0x010e, 2, 20, off_desc); e += 12;
    put_ifd(e, 0x010f, 2, 21, off_make); e += 12;
    put_ifd(e, 0x0110, 2,  5, off_mod);  e += 12;
    put_ifd(e, 0x0112, 3,  1, (uint32_t)g_ori); e += 12; /* Live EXIF Orientation (1/3/6/8) */
    put_ifd(e, 0x011a, 5,  1, off_xres); e += 12;
    put_ifd(e, 0x011b, 5,  1, off_yres); e += 12;
    put_ifd(e, 0x0128, 3,  1, 2);        e += 12; /* inches */
    put_ifd(e, 0x0131, 2, 16, off_sw);   e += 12;
    put_ifd(e, 0x0132, 2, 20, off_dt);   e += 12;
    put_ifd(e, 0x0213, 3,  1, 2);        e += 12; /* YCbCrPositioning = Co-sited */
    put_ifd(e, 0x8769, 4,  1, off_exif); e += 12;
    put_le32(e, (th && th_len > 0) ? off_ifd1 : 0);

    /* Data0 */
    memcpy(t + off_desc, s_desc, 20);
    memcpy(t + off_make, s_make, 21);
    memcpy(t + off_mod,  s_mod,   5);
    put_le32(t + off_xres, 72); put_le32(t + off_xres + 4, 1);
    put_le32(t + off_yres, 72); put_le32(t + off_yres + 4, 1);
    memcpy(t + off_sw,   s_sw,   16);
    memcpy(t + off_dt,   g_dt,   20);

    /* ExifIFD, sorted by tag. */
    put_le16(t + off_exif, s2_time_requested ? 11 : 10);
    e = t + off_exif + 2;
    put_ifd(e, 0x829a, 5,  1, off_exp);    e += 12; /* ExposureTime */
    put_ifd(e, 0x829d, 5,  1, off_fn);     e += 12; /* FNumber */
    put_ifd(e, 0x8827, 3,  1, (uint32_t)(g_iso ? g_iso : 200u)); e += 12; /* ISOSpeedRatings */
    put_ifd(e, 0x9000, 7,  4, 0x32333230u); e += 12; /* "0232" LE */
    put_ifd(e, 0x9003, 2, 20, off_dt);     e += 12; /* DateTimeOriginal */
    put_ifd(e, 0x920a, 5,  1, off_fl);     e += 12; /* FocalLength */
    if (s2_time_requested) {
        static const char comment[] = "ASCII\0\0\0OM3 Film development (S2-ready) " "n/a";
        _Static_assert(sizeof comment == 44, "MN updates the value at JPEG offset 552");
        put_ifd(e, 0x9286, 7, 64, off_time); e += 12; /* UserComment, UNDEFINED */
        memcpy(t + off_time, comment, sizeof comment);
        put_le32(t + off_time + 64, S2_TIME_REQUEST);
        put_le32(t + off_time + 68, s2_cookie);
    }
    put_ifd(e, 0xa001, 3,  1, 1);          e += 12; /* sRGB */
    put_ifd(e, 0xa002, 4,  1, (uint32_t)w); e += 12;
    put_ifd(e, 0xa003, 4,  1, (uint32_t)h); e += 12;
    put_ifd(e, 0xa434, 2, 32, off_lens);   e += 12; /* LensModel */
    put_le32(e, 0);

    put_le32(t + off_exp, g_exp_d ? g_exp_n : 1u);   put_le32(t + off_exp + 4, g_exp_d ? g_exp_d : 60u);
    put_le32(t + off_fn,  g_fn_d  ? g_fn_n  : 28u);  put_le32(t + off_fn  + 4, g_fn_d  ? g_fn_d  : 10u);
    put_le32(t + off_fl,  g_fl_d  ? g_fl_n  : 25u);  put_le32(t + off_fl  + 4, g_fl_d  ? g_fl_d  : 1u);
    memcpy(t + off_lens, g_lens, 32);

    size_t tiff_len = off_ifd1;
    if (th && th_len > 0) {
        /* IFD1 (6 entries — exact match to stock OM-3 P2999105.JPG!) */
        put_le16(t + off_ifd1, 6);
        e = t + off_ifd1 + 2;
        put_ifd(e, 0x0103, 3, 1, 6);                e += 12; /* JPEG compression */
        put_ifd(e, 0x011a, 5, 1, off_xres);         e += 12;
        put_ifd(e, 0x011b, 5, 1, off_yres);         e += 12;
        put_ifd(e, 0x0128, 3, 1, 2);                e += 12;
        put_ifd(e, 0x0201, 4, 1, off_th);           e += 12;
        put_ifd(e, 0x0202, 4, 1, (uint32_t)th_len); e += 12;
        put_le32(e, 0);
        memcpy(t + off_th, th, th_len);
        tiff_len = off_th + th_len;
    }

    size_t app1_payload = 6 + tiff_len; /* "Exif\0\0" + TIFF */
    size_t app1_len_field = 2 + app1_payload;
    out[0] = 0xff; out[1] = 0xe1;
    out[2] = (uint8_t)(app1_len_field >> 8);
    out[3] = (uint8_t)(app1_len_field & 0xffu);
    out[4] = 'E'; out[5] = 'x'; out[6] = 'i'; out[7] = 'f'; out[8] = 0; out[9] = 0;
    return 2 + app1_len_field;
}

static size_t write_jpeg_header(uint8_t *out, int w, int h, int dri, const uint8_t *th, size_t th_len) {
    uint8_t *p = out;
    *p++ = 0xff; *p++ = 0xd8;
    if (dri > 0) {
        /* Main 20MP DCF image: Olympus APP1 Exif + optional 160x120 thumbnail */
        p += write_exif_app1(p, w, h, th, th_len);
    }
    *p++ = 0xff; *p++ = 0xdb; *p++ = 0x00; *p++ = 67; *p++ = 0;
    for (int i = 0; i < 64; i++) *p++ = QY_NAT[ZIGZAG[i]];
    *p++ = 0xff; *p++ = 0xdb; *p++ = 0x00; *p++ = 67; *p++ = 1;
    for (int i = 0; i < 64; i++) *p++ = QC_NAT[ZIGZAG[i]];
    *p++ = 0xff; *p++ = 0xc0; *p++ = 0x00; *p++ = 17; *p++ = 8;
    *p++ = (uint8_t)(h >> 8); *p++ = (uint8_t)(h & 0xff);
    *p++ = (uint8_t)(w >> 8); *p++ = (uint8_t)(w & 0xff);
    *p++ = 3; *p++ = 1; *p++ = 0x22; *p++ = 0; *p++ = 2; *p++ = 0x11; *p++ = 1; *p++ = 3; *p++ = 0x11; *p++ = 1;
    if (dri > 0) {
        *p++ = 0xff; *p++ = 0xdd; *p++ = 0x00; *p++ = 4; *p++ = (uint8_t)(dri >> 8); *p++ = (uint8_t)(dri & 0xff);
    }
    const uint8_t ids[4] = { 0x00, 0x10, 0x01, 0x11 };
    const uint8_t *bs[4] = { BITS_Y_DC, BITS_Y_AC, BITS_C_DC, BITS_C_AC };
    const uint8_t *vs[4] = { VALS_Y_DC, VALS_Y_AC, VALS_C_DC, VALS_C_AC };
    const int nvs[4] = { 12, 162, 12, 162 };
    for (int t = 0; t < 4; t++) {
        int len = 19 + nvs[t];
        *p++ = 0xff; *p++ = 0xc4; *p++ = (uint8_t)(len >> 8); *p++ = (uint8_t)(len & 0xff); *p++ = ids[t];
        memcpy(p, bs[t], 16); p += 16; memcpy(p, vs[t], (size_t)nvs[t]); p += nvs[t];
    }
    static const uint8_t sos[] = { 0xff,0xda,0x00,0x0c,0x03, 1,0x00, 2,0x11, 3,0x11, 0,63,0 };
    memcpy(p, sos, sizeof(sos)); p += sizeof(sos);
    return (size_t)(p - out);
}

#ifdef OPT_JPG_NEON
static inline int bit_cat(int v) {
    unsigned int a = (unsigned int)(v < 0 ? -v : v);
    return a ? (32 - __builtin_clz(a)) : 0;
}

/* JPEG blocks have at most 64 symbols of <= 27 bits plus ZRLs. Reserve
 * 512 bytes including byte stuffing once per block instead of checking
 * the buffer on each byte. DC/AC code and amplitude fit in one emission. */
struct jpeg_bits { uint64_t bits; int nbits; uint8_t *p; };
static inline __attribute__((always_inline)) void block_bits(struct jpeg_bits *out, unsigned val, int n) {
    out->bits = (out->bits << n) | val;
    out->nbits += n;
    /* At most 31 bits were pending. A complete code + amplitude adds
     * <= 27, so one 32-bit emission always suffices. */
    if (out->nbits >= 32) {
        out->nbits -= 32;
        uint32_t word = (uint32_t)(out->bits >> out->nbits);
        uint32_t inv = ~word;
        if (__builtin_expect(((inv - 0x01010101u) & word & 0x80808080u) == 0, 1)) {
            uint32_t be = __builtin_bswap32(word);
            __builtin_memcpy(out->p, &be, sizeof be);
            out->p += 4;
        } else {
            for (int i = 24; i >= 0; i -= 8) {
                uint8_t b = (uint8_t)(word >> i);
                *out->p++ = b;
                if (b == 255) *out->p++ = 0;
            }
        }
    }
}

static inline __attribute__((always_inline)) void block_value(struct jpeg_bits *out,
        const struct huff_lut *h, int run, int v) {
    if (__builtin_expect((unsigned)(v + 16) < 32, 1)) {
        unsigned entry = h->small[run][v + 16];
        block_bits(out, entry & 0xffffffu, entry >> 24);
        return;
    }
    int cat = bit_cat(v);
    unsigned sym = (run << 4) | cat;
    unsigned amp = (unsigned)(v - (v < 0)) & ((1u << cat) - 1);
    block_bits(out, ((unsigned)h->code[sym] << cat) | amp, h->len[sym] + cat);
}

/* Only the nonzero test is narrowed. Keep full signed coefficients for
 * entropy coding. Pairwise sums pack 64 flags into one zigzag-order mask. */
static inline uint64_t ac_mask(uint8x16x4_t nz) {
    static const uint8_t weight[16] = {1,2,4,8,16,32,64,128,1,2,4,8,16,32,64,128};
    uint8x16_t v[4];
    for (int i = 0; i < 4; ++i) {
        uint8x16_t q = vqtbl4q_u8(nz, vld1q_u8(ZIGZAG + i*16));
        v[i] = vbicq_u8(vld1q_u8(weight), vceqzq_u8(q));
    }
    uint8x16_t p = vpaddq_u8(vpaddq_u8(v[0], v[1]), vpaddq_u8(v[2], v[3]));
    uint8x8_t m = vpadd_u8(vget_low_u8(p), vget_high_u8(p));
    return vget_lane_u64(vreinterpret_u64_u8(m), 0) & ~1ULL;
}

static inline float32x4_t widen_dct(int16x8_t v, int hi) {
    return vcvtq_f32_s32(vmovl_s16(hi ? vget_high_s16(v) : vget_low_s16(v)));
}

/* Read an 8x8 block in bytes. All row butterflies before the first
 * irrational multiply are integral and bounded by 1024. Use signed
 * 16-bit lanes there, then preserve the original GCC A53 FMA order. */
static inline __attribute__((always_inline)) void jpeg_rows(
        const uint8_t *src, int stride, float *blk) {
    static const uint8_t col_pair[16] = {0,8,16,24,32,40,48,56,7,15,23,31,39,47,55,63};
    static const uint8_t shifts[16] = {1,1,1,1,1,1,1,1,255,255,255,255,255,255,255,255};
    uint8x16x4_t rows;
    for (int i = 0; i < 4; ++i)
        rows.val[i] = vcombine_u8(vld1_u8(src + (2*i)*stride), vld1_u8(src + (2*i+1)*stride));
    uint8x16_t order = vld1q_u8(col_pair);
    int16x8_t sum[4], diff[4];
    for (int j = 0; j < 4; ++j) {
        uint8x16_t pair = vqtbl4q_u8(rows, order);
        order = vaddq_u8(order, vld1q_u8(shifts));
        uint8x8_t a = vget_low_u8(pair), b = vget_high_u8(pair);
        sum[j] = vsubq_s16(vreinterpretq_s16_u16(vaddl_u8(a, b)), vdupq_n_s16(256));
        diff[j] = vreinterpretq_s16_u16(vsubl_u8(a, b));
    }
    int16x8_t e0 = vaddq_s16(sum[0], sum[3]), e1 = vaddq_s16(sum[1], sum[2]);
    int16x8_t e2 = vsubq_s16(sum[1], sum[2]), e3 = vsubq_s16(sum[0], sum[3]);
    int16x8_t o0 = vaddq_s16(diff[3], diff[2]), o1 = vaddq_s16(diff[2], diff[1]);
    int16x8_t o2 = vaddq_s16(diff[1], diff[0]);
    for (int hi = 0; hi < 2; ++hi) {
        float32x4_t dc = widen_dct(vaddq_s16(e0, e1), hi), d4 = widen_dct(vsubq_s16(e0, e1), hi);
        float32x4_t t13 = widen_dct(e3, hi), t23 = widen_dct(vaddq_s16(e2, e3), hi);
        float32x4_t d2 = vfmaq_n_f32(t13, t23, 0.707106781f);
        float32x4_t d6 = vfmsq_n_f32(t13, t23, 0.707106781f);
        float32x4_t dz = widen_dct(vsubq_s16(o0, o2), hi);
        float32x4_t z2 = vfmaq_n_f32(vmulq_n_f32(widen_dct(o0, hi), 0.541196100f), dz, 0.382683433f);
        float32x4_t z4 = vfmaq_n_f32(vmulq_n_f32(widen_dct(o2, hi), 1.306562965f), dz, 0.382683433f);
        float32x4_t t7 = widen_dct(diff[0], hi), t11 = widen_dct(o1, hi);
        float32x4_t z11 = vfmaq_n_f32(t7, t11, 0.707106781f);
        float32x4_t z13 = vfmsq_n_f32(t7, t11, 0.707106781f);
        float32x4_t left[4], right[4];
        transpose4(dc, vaddq_f32(z11, z4), d2, vsubq_f32(z13, z2), left);
        transpose4(d4, vaddq_f32(z13, z2), d6, vsubq_f32(z11, z4), right);
        for (int j = 0; j < 4; j++) {
            vst1q_f32(blk + 32*hi + 8*j, left[j]);
            vst1q_f32(blk + 32*hi + 8*j + 4, right[j]);
        }
    }
}

static HOT_O3 void encode_block_aan(
    const uint8_t *src, int stride, const float *restrict qinv,
    const struct huff_lut *hdc, const struct huff_lut *hac, int *prev_dc, struct jbit *jb)
{
    float blk[64];
    jpeg_rows(src, stride, blk);
    const float32x4_t c707 = vdupq_n_f32(0.707106781f);
    const float32x4_t c382 = vdupq_n_f32(0.382683433f);
    const float32x4_t c541 = vdupq_n_f32(0.541196100f);
    const float32x4_t c130 = vdupq_n_f32(1.306562965f);
    /* Column pass: 2 x 4-wide NEON passes cover all 8 columns! */
    for (int c = 0; c < 8; c += 4) {
        float32x4_t r0 = vld1q_f32(blk +  0 + c), r1 = vld1q_f32(blk +  8 + c);
        float32x4_t r2 = vld1q_f32(blk + 16 + c), r3 = vld1q_f32(blk + 24 + c);
        float32x4_t r4 = vld1q_f32(blk + 32 + c), r5 = vld1q_f32(blk + 40 + c);
        float32x4_t r6 = vld1q_f32(blk + 48 + c), r7 = vld1q_f32(blk + 56 + c);
        float32x4_t t0 = vaddq_f32(r0, r7), t7 = vsubq_f32(r0, r7);
        float32x4_t t1 = vaddq_f32(r1, r6), t6 = vsubq_f32(r1, r6);
        float32x4_t t2 = vaddq_f32(r2, r5), t5 = vsubq_f32(r2, r5);
        float32x4_t t3 = vaddq_f32(r3, r4), t4 = vsubq_f32(r3, r4);
        float32x4_t t10 = vaddq_f32(t0, t3), t13 = vsubq_f32(t0, t3);
        float32x4_t t11 = vaddq_f32(t1, t2), t12 = vsubq_f32(t1, t2);
        vst1q_f32(blk +  0 + c, vaddq_f32(t10, t11));
        vst1q_f32(blk + 32 + c, vsubq_f32(t10, t11));
        float32x4_t z1 = vmulq_f32(vaddq_f32(t12, t13), c707);
        vst1q_f32(blk + 16 + c, vaddq_f32(t13, z1));
        vst1q_f32(blk + 48 + c, vsubq_f32(t13, z1));
        t10 = vaddq_f32(t4, t5); t11 = vaddq_f32(t5, t6); t12 = vaddq_f32(t6, t7);
        float32x4_t z5 = vmulq_f32(vsubq_f32(t10, t12), c382);
        float32x4_t z2 = vfmaq_f32(z5, c541, t10), z4 = vfmaq_f32(z5, c130, t12);
        float32x4_t z3 = vmulq_f32(t11, c707);
        float32x4_t z11 = vaddq_f32(t7, z3), z13 = vsubq_f32(t7, z3);
        vst1q_f32(blk + 40 + c, vaddq_f32(z13, z2));
        vst1q_f32(blk + 24 + c, vsubq_f32(z13, z2));
        vst1q_f32(blk +  8 + c, vaddq_f32(z11, z4));
        vst1q_f32(blk + 56 + c, vsubq_f32(z11, z4));
    }
    int16_t qb[64];
    uint8x16x4_t nz;
    for (int i = 0; i < 4; ++i) {
        int16x8_t q[2];
        for (int j = 0; j < 2; j++) {
            int p = i * 16 + j * 8;
            int32x4_t lo = vcvtaq_s32_f32(vmulq_f32(vld1q_f32(blk + p), vld1q_f32(qinv + p)));
            int32x4_t hi = vcvtaq_s32_f32(vmulq_f32(vld1q_f32(blk + p + 4), vld1q_f32(qinv + p + 4)));
            q[j] = vmovn_high_s32(vmovn_s32(lo), hi);
            vst1q_s16(qb + p, q[j]);
        }
        nz.val[i] = vreinterpretq_u8_s8(vqmovn_high_s16(vqmovn_s16(q[0]), q[1]));
    }
    uint64_t mask = ac_mask(nz);
    if (jb->l1_pos > sizeof(jb->l1) - 512) j_flush_l1(jb);
    struct jpeg_bits out = { jb->bits, jb->nbits, jb->l1 + jb->l1_pos };
    block_value(&out, hdc, 0, qb[0] - *prev_dc);
    *prev_dc = qb[0];
    int last = 0;
    while (mask) {
        int i = __builtin_ctzll(mask);
        int run = i - last - 1;
        while (run >= 16) {
            block_bits(&out, hac->code[0xf0], hac->len[0xf0]);
            run -= 16;
        }
        block_value(&out, hac, run, qb[ZIGZAG[i]]);
        last = i;
        mask &= mask - 1;
    }
    if (last != 63) block_bits(&out, hac->code[0], hac->len[0]);
    jb->bits = out.bits;
    jb->nbits = out.nbits;
    jb->l1_pos = (size_t)(out.p - jb->l1);
}
#else
static inline int bit_cat(int v) { int a = v < 0 ? -v : v, c = 0; while (a) { a >>= 1; c++; } return c; }

static HOT_O3 void encode_block_aan(
    const uint8_t *src, int stride, const float *restrict qinv,
    const struct huff_lut *hdc, const struct huff_lut *hac, int *prev_dc, struct jbit *jb)
{
    float blk[64];
    for (int r = 0; r < 8; r++)
        for (int c = 0; c < 8; c++) blk[8*r+c] = (float)((int)src[r*stride+c] - 128);

    for (int r = 0; r < 8; r++) {
        float *d = blk + r * 8;
        float t0 = d[0]+d[7], t7 = d[0]-d[7], t1 = d[1]+d[6], t6 = d[1]-d[6];
        float t2 = d[2]+d[5], t5 = d[2]-d[5], t3 = d[3]+d[4], t4 = d[3]-d[4];
        float t10 = t0+t3, t13 = t0-t3, t11 = t1+t2, t12 = t1-t2;
        d[0] = t10+t11; d[4] = t10-t11;
        float z1 = (t12+t13)*0.707106781f; d[2] = t13+z1; d[6] = t13-z1;
        t10 = t4+t5; t11 = t5+t6; t12 = t6+t7;
        float z5 = (t10-t12)*0.382683433f, z2 = 0.541196100f*t10+z5, z4 = 1.306562965f*t12+z5;
        float z3 = t11*0.707106781f, z11 = t7+z3, z13 = t7-z3;
        d[5] = z13+z2; d[3] = z13-z2; d[1] = z11+z4; d[7] = z11-z4;
    }
    for (int c = 0; c < 8; c++) {
        float *d = blk + c;
        float t0 = d[0]+d[56], t7 = d[0]-d[56], t1 = d[8]+d[48], t6 = d[8]-d[48];
        float t2 = d[16]+d[40], t5 = d[16]-d[40], t3 = d[24]+d[32], t4 = d[24]-d[32];
        float t10 = t0+t3, t13 = t0-t3, t11 = t1+t2, t12 = t1-t2;
        d[0] = t10+t11; d[32] = t10-t11;
        float z1 = (t12+t13)*0.707106781f; d[16] = t13+z1; d[48] = t13-z1;
        t10 = t4+t5; t11 = t5+t6; t12 = t6+t7;
        float z5 = (t10-t12)*0.382683433f, z2 = 0.541196100f*t10+z5, z4 = 1.306562965f*t12+z5;
        float z3 = t11*0.707106781f, z11 = t7+z3, z13 = t7-z3;
        d[40] = z13+z2; d[24] = z13-z2; d[8] = z11+z4; d[56] = z11-z4;
    }
    int qz[64];
    for (int i = 0; i < 64; i++) {
        int zi = ZIGZAG[i]; float v = blk[zi] * qinv[zi];
        qz[i] = (int)(v >= 0.0f ? (v + 0.5f) : (v - 0.5f));
    }
    int diff = qz[0] - *prev_dc; *prev_dc = qz[0];
    int cat = bit_cat(diff);
    j_put_bits(jb, hdc->code[cat], hdc->len[cat]);
    if (cat) j_put_bits(jb, (uint32_t)(diff < 0 ? (diff - 1) : diff), cat);
    int last = 63; while (last > 0 && qz[last] == 0) last--;
    int run = 0;
    for (int i = 1; i <= last; i++) {
        int v = qz[i];
        if (v == 0) run++;
        else {
            while (run >= 16) { j_put_bits(jb, hac->code[0xf0], hac->len[0xf0]); run -= 16; }
            int c = bit_cat(v); uint8_t sym = (uint8_t)((run << 4) | c);
            j_put_bits(jb, hac->code[sym], hac->len[sym]);
            j_put_bits(jb, (uint32_t)(v < 0 ? (v - 1) : v), c);
            run = 0;
        }
    }
    if (last < 63) j_put_bits(jb, hac->code[0x00], hac->len[0x00]);
}
#endif

static HOT_O3 void encode_mcu_row_420(
    const uint8_t *restrict pY, const uint8_t *restrict pCb, const uint8_t *restrict pCr,
    struct jbit *jb, int emit_rst, int rst_idx)
{
    int dcY = 0, dcCb = 0, dcCr = 0;
    for (int mx = 0; mx < MCU_W; mx++) {
        const uint8_t *y = pY + mx * 16;
        for (int by = 0; by < 2; by++) {
            for (int bx = 0; bx < 2; bx++)
                encode_block_aan(y + by * 8 * OUT_W + 8 * bx, OUT_W, g_qy_inv, &g_hy_dc, &g_hy_ac, &dcY, jb);
        }
        encode_block_aan(pCb + mx * 8, HALF_W, g_qc_inv, &g_hc_dc, &g_hc_ac, &dcCb, jb);
        encode_block_aan(pCr + mx * 8, HALF_W, g_qc_inv, &g_hc_dc, &g_hc_ac, &dcCr, jb);
    }
    if (emit_rst) j_flush_rst(jb, rst_idx);
    else j_pad(jb);
}

/* Encode 160x120 Baseline 4:2:0 DCF IFD1 thumbnail in <0.3 ms using existing AAN DCT + Huffman! */
static size_t encode_thumb_160x120(uint8_t *out, size_t cap) {
    size_t hlen = write_jpeg_header(out, TH_W, TH_H, 0, NULL, 0);
    struct jbit jb;
    jb.buf = out + hlen; jb.pos = 0; jb.cap = (cap > hlen + 2) ? (cap - hlen - 2) : 0;
    jb.bits = 0; jb.nbits = 0; jb.chk = 0; jb.l1_pos = 0;
    int dcY = 0, dcCb = 0, dcCr = 0;
    uint8_t blk[64];
    for (int my = 0; my < (TH_H + 15) / 16; my++) {
        for (int mx = 0; mx < TH_W / 16; mx++) {
            for (int by = 0; by < 2; by++) {
                for (int bxx = 0; bxx < 2; bxx++) {
                    for (int r = 0; r < 8; r++) {
                        int yy = my * 16 + by * 8 + r; if (yy >= TH_H) yy = TH_H - 1;
                        const uint8_t *row = g_th_y + yy * TH_W + mx * 16 + bxx * 8;
                        for (int c = 0; c < 8; c++) blk[r * 8 + c] = row[c];
                    }
                    encode_block_aan(blk, 8, g_qy_inv, &g_hy_dc, &g_hy_ac, &dcY, &jb);
                }
            }
            for (int r = 0; r < 8; r++) {
                int yy = my * 8 + r; if (yy >= TH_H / 2) yy = TH_H / 2 - 1;
                const uint8_t *row = g_th_cb + yy * (TH_W / 2) + mx * 8;
                for (int c = 0; c < 8; c++) blk[r * 8 + c] = row[c];
            }
            encode_block_aan(blk, 8, g_qc_inv, &g_hc_dc, &g_hc_ac, &dcCb, &jb);
            for (int r = 0; r < 8; r++) {
                int yy = my * 8 + r; if (yy >= TH_H / 2) yy = TH_H / 2 - 1;
                const uint8_t *row = g_th_cr + yy * (TH_W / 2) + mx * 8;
                for (int c = 0; c < 8; c++) blk[r * 8 + c] = row[c];
            }
            encode_block_aan(blk, 8, g_qc_inv, &g_hc_dc, &g_hc_ac, &dcCr, &jb);
        }
    }
    j_pad(&jb);
    j_flush_l1(&jb);
    size_t tot = hlen + jb.pos;
    if (tot + 2 > cap) return 0;
    out[tot] = 0xff; out[tot + 1] = 0xd9;
    return tot + 2;
}

/* ============================================================================
 * 8. Per-thread sliding strip workspace (1,623,472 bytes with OPT_ALG_C)
 * ============================================================================ */
struct strip_ws {
#ifdef OPT_ALG_C
    uint8_t raw_line[2 * RAW_STRIDE];
    float green[32][GREEN_PITCH];
#else
    uint8_t raw_line[RAW_STRIDE];
    float bayer_ring[STRIP_PAD_H + 4][RAW_W];
#endif
#ifdef OPT_ALG_C
    float   hR2[16 * HALF_W];                   /* 166 KB half-res H-blurred window */
    float   hG2[16 * HALF_W];                   /* 166 KB */
    float   hB2[16 * HALF_W];                   /* 166 KB */
    float   luma5_win[16 * HALF_W];             /* 166 KB half-res raw G luma window */
    float   oR2[10 * HALF_W];                   /* 103 KB post-MTF 5MP (10 rows) */
    float   oG2[10 * HALF_W];                   /* 103 KB */
    float   oB2[10 * HALF_W];                   /* 103 KB */
    uint16_t y_half[10 * HALF_W];               /* printed Y, Q7 */
    float   tmpR2[HALF_W], tmpG2[HALF_W], tmpB2[HALF_W];
    float   adj_half[3 * HALF_W];
#elif defined(OPT_ALG_A)
    float   hR2[16 * HALF_W];                   /* 166 KB half-res R sliding window */
    float   hG2[16 * HALF_W];                   /* 166 KB half-res G sliding window */
    float   hB[STRIP_PAD_H * OUT_W];            /* 663 KB exact full-res B window */
    float   tmpR0[OUT_W], tmpR1[OUT_W];
    float   tmpG0[OUT_W], tmpG1[OUT_W];
    float   tmpB[OUT_W];
    float   ds_tmp[HALF_W];
    float   v_half[10 * HALF_W];
    float   row_sk_full[OUT_W];
#elif defined(OPT_S1_SLIDE)
    float   hR[STRIP_PAD_H * OUT_W];            /* 32 * 5184 * 4 = 663 KB (sliding H-blurred window!) */
    float   hG[STRIP_PAD_H * OUT_W];            /* 663 KB */
    float   hB[STRIP_PAD_H * OUT_W];            /* 663 KB */
    float   tmpR[OUT_W];                        /*  20 KB L1 demosaic row */
    float   tmpG[OUT_W];                        /*  20 KB */
    float   tmpB[OUT_W];                        /*  20 KB */
    float   row_sk_full[OUT_W];                 /*  20 KB L1 expanded skirt */
#else
    float   sR[STRIP_PAD_H * OUT_W];            /* 32 * 5184 * 4 = 663 KB (sliding window!) */
    float   sG[STRIP_PAD_H * OUT_W];            /* 663 KB */
    float   sB[STRIP_PAD_H * OUT_W];            /* 663 KB */
    float   mTmp[STRIP_PAD_H * OUT_W];          /* 663 KB */
#endif
#ifndef OPT_ALG_C
    float   outR[STRIP_H * OUT_W];              /* 331 KB (post-MTF active 16 rows) */
    float   outG[STRIP_H * OUT_W];              /* 331 KB */
    float   outB[STRIP_H * OUT_W];              /* 331 KB */
    float   row_adj[3 * Q4_W];
#if defined(OPT_S23_NEON) || defined(OPT_S23_LEAN) || defined(OPT_ALG_B)
    float   adj_full[3 * OUT_W];
    float   hal_full[3 * OUT_W];
#endif
#endif
#ifdef OPT_ALG_C
    float   row_sk[10 * (Q4_W + 8)];
#else
    float   row_sk[Q4_W];
#endif
    float   row_hal[3 * (HAL_W + 4)];
    float   row_grn[5 * GRAIN_N + 4];
    uint8_t pY[STRIP_H * OUT_W];                /*  83 KB */
    uint8_t pCb[HALF_SH * HALF_W];              /*  21 KB */
    uint8_t pCr[HALF_SH * HALF_W];              /*  21 KB */
};

struct worker_job {
    const uint8_t   *ddr_bayer;
    struct strip_ws *ws;
    uint8_t         *jpg_buf;
    size_t           jpg_cap, jpg_len;
    uint32_t         jpg_chk;
    int              mcu_y0, mcu_y1;
    int              mode; /* 0=PlanB_LookLab+JPEG, 1=DDR_RD */
    uint64_t         us_stg0, us_stg1, us_stg23, us_jpg, chk;
};

#ifdef A53_TEST_PIXELS
/* Host-only trace, one slot per MCU row so worker scheduling is irrelevant. */
static uint8_t test_frame[MCU_H][STRIP_H * OUT_W * 3 / 2];
#endif

static void run_worker(void *arg) {
    struct worker_job *j = (struct worker_job *)arg;
    if (j->mode == 1) {
        const uint8_t *p = j->ddr_bayer + (size_t)j->mcu_y0;
        size_t len = (size_t)(j->mcu_y1 - j->mcu_y0);
        size_t skip = (16u - ((uintptr_t)p & 15u)) & 15u;
        if (skip > len) skip = len;
        p += skip; len = (len - skip) & ~(size_t)63;
        uint64x2_t acc = vdupq_n_u64(0);
        for (size_t off = 0; off < len; off += 64) {
            uint64x2_t a = vreinterpretq_u64_u8(vld1q_u8(p + off + 0));
            uint64x2_t b = vreinterpretq_u64_u8(vld1q_u8(p + off + 16));
            uint64x2_t c = vreinterpretq_u64_u8(vld1q_u8(p + off + 32));
            uint64x2_t d = vreinterpretq_u64_u8(vld1q_u8(p + off + 48));
            acc = vaddq_u64(acc, vaddq_u64(vaddq_u64(a, b), vaddq_u64(c, d)));
        }
        j->chk = vgetq_lane_u64(acc, 0) + vgetq_lane_u64(acc, 1);
        return;
    }

    struct strip_ws *ws = j->ws;
    struct jbit jb;
    jb.buf = j->jpg_buf; jb.pos = 0; jb.cap = j->jpg_cap;
    jb.bits = 0; jb.nbits = 0; jb.chk = 0; jb.l1_pos = 0;
    uint64_t t0 = 0, t1 = 0, t23 = 0, tj = 0, chk = 0;
#ifndef OPT_ALG_C
    const size_t half_strip_bytes = (size_t)STRIP_H * OUT_W * sizeof(float);
#endif

    for (int my = j->mcu_y0; my < j->mcu_y1; my++) {
        int y = my * STRIP_H;
        uint64_t s;

        /* Stage 0 (+ optional fused L1 horizontal MTF slide): */
        s = now_us();
#ifdef OPT_ALG_C
        /* ---- ALG C: 5MP Bayer-Quad Color + 20MP Raw Green Luma + 5MP Film + 20MP Detail/Grain Fusion ---- */
        {
            int hy_base = y / 2;
            for (int i = my == j->mcu_y0 ? 0 : HALF_SH; i < 16; ++i) {
                int hy = hy_base + i - 4;
                int ry = CROP_Y0 + 2 * hy;
                int slot = (hy_base + i) & 15;
                int offset = slot * HALF_W;
                float *red = ws->hR2 + offset, *green = ws->hG2 + offset, *blue = ws->hB2 + offset;
                int mtf = g_pack.flags & 2;
                bayer_quad_to_half_row(j->ddr_bayer + (size_t)ry * RAW_STRIDE, ws->raw_line,
                                       ws->green[2*slot] + 4, ws->green[2*slot + 1] + 4,
                                       mtf ? ws->tmpR2 : red, mtf ? ws->tmpG2 : green, mtf ? ws->tmpB2 : blue,
                                       ws->luma5_win + offset, hy < 0 ? 0 : hy >= HALF_H ? HALF_H - 1 : hy);
                if (mtf) {
                    uint64_t t = now_us();
                    t0 += t - s;
                    hblur_half_1ch(ws->tmpR2, red, 0);
                    hblur_half_1ch(ws->tmpG2, green, 1);
                    hblur_half_1ch(ws->tmpB2, blue, 2);
                    s = now_us();
                    t1 += s - t;
                }
            }
            t0 += now_us() - s;

            s = now_us();
            stage1_half_mtf(ws->hR2, ws->hG2, ws->hB2, ws->oR2, ws->oG2, ws->oB2, ws->row_sk, y >> 1);
            t1 += now_us() - s;

            s = now_us();
            stage23_half_and_fuse20(ws->oR2, ws->oG2, ws->oB2,
                                           ws->luma5_win, ws->green,
                                           ws->row_hal, ws->row_grn,
                                           ws->adj_half, ws->y_half,
                                           ws->pY, ws->pCb, ws->pCr, y);
            t23 += now_us() - s;
        }
#elif defined(OPT_ALG_A)
        /* ---- ALG A: Multi-Scale Nyquist MTF (R/G 1/2-res 2592px, B full-res 5184px) ---- */
        {
            const size_t half_h_bytes = 8u * HALF_W * sizeof(float);
            if (my == j->mcu_y0) {
                uint64_t su0 = now_us();
                int raw_y0 = CROP_Y0 + y - MTF_PAD - 2;
                for (int r = 0; r < STRIP_PAD_H + 4; r++) {
                    int ry = raw_y0 + r;
                    if (ry < 0) ry = 0; else if (ry >= RAW_H) ry = RAW_H - 1;
                    unpack_bayer12_row(j->ddr_bayer + (size_t)ry * RAW_STRIDE, ws->raw_line, ws->bayer_ring[r], ry & 1);
                }
                t0 += now_us() - su0;
                for (int pair = 0; pair < 16; pair++) {
                    int r0 = pair << 1, r1 = r0 + 1;
                    int out_y0 = y - MTF_PAD + r0, out_y1 = out_y0 + 1;
                    uint64_t sd0 = now_us();
                    demosaic_and_color_row(ws->bayer_ring[r0], ws->bayer_ring[r0+1], ws->bayer_ring[r0+2],
                                           ws->bayer_ring[r0+3], ws->bayer_ring[r0+4],
                                           ws->tmpR0, ws->tmpG0, ws->tmpB,
                                           (CROP_Y0 + out_y0) & 1, out_y0 < 0 ? 0 : (out_y0 >= OUT_H ? OUT_H - 1 : out_y0));
                    uint64_t sd1 = now_us();
                    hblur_row_1ch(ws->tmpB, ws->hB + r0 * OUT_W, 2);
                    uint64_t sd2 = now_us();
                    demosaic_and_color_row(ws->bayer_ring[r1], ws->bayer_ring[r1+1], ws->bayer_ring[r1+2],
                                           ws->bayer_ring[r1+3], ws->bayer_ring[r1+4],
                                           ws->tmpR1, ws->tmpG1, ws->tmpB,
                                           (CROP_Y0 + out_y1) & 1, out_y1 < 0 ? 0 : (out_y1 >= OUT_H ? OUT_H - 1 : out_y1));
                    uint64_t sd3 = now_us();
                    hblur_row_1ch(ws->tmpB, ws->hB + r1 * OUT_W, 2);
                    ds2x2_row_neon(ws->tmpR0, ws->tmpR1, ws->ds_tmp);
                    hblur_half_1ch(ws->ds_tmp, ws->hR2 + pair * HALF_W, 0);
                    ds2x2_row_neon(ws->tmpG0, ws->tmpG1, ws->ds_tmp);
                    hblur_half_1ch(ws->ds_tmp, ws->hG2 + pair * HALF_W, 1);
                    t1 += (sd2 - sd1) + (now_us() - sd3);
                    t0 += (sd1 - sd0) + (sd3 - sd2);
                }
            } else {
                uint64_t sh0 = now_us();
                memcpy(ws->hR2, ws->hR2 + 8 * HALF_W, half_h_bytes);
                memcpy(ws->hG2, ws->hG2 + 8 * HALF_W, half_h_bytes);
                memcpy(ws->hB,  ws->hB  + STRIP_H * OUT_W, half_strip_bytes);
                t1 += now_us() - sh0;
                uint64_t su0 = now_us();
                memcpy(ws->bayer_ring[0], ws->bayer_ring[STRIP_PAD_H], 4 * RAW_W * sizeof(float));
                int raw_new0 = CROP_Y0 + y - MTF_PAD + STRIP_H + 2;
                for (int r = 0; r < STRIP_H; r++) {
                    int ry = raw_new0 + r;
                    if (ry < 0) ry = 0; else if (ry >= RAW_H) ry = RAW_H - 1;
                    unpack_bayer12_row(j->ddr_bayer + (size_t)ry * RAW_STRIDE, ws->raw_line, ws->bayer_ring[4 + r], ry & 1);
                }
                memcpy(ws->bayer_ring[STRIP_PAD_H], ws->bayer_ring[STRIP_H], 4 * RAW_W * sizeof(float));
                t0 += now_us() - su0;
                for (int pair = 0; pair < 8; pair++) {
                    int r0 = pair << 1, r1 = r0 + 1;
                    int dst_r0 = STRIP_H + r0, dst_r1 = STRIP_H + r1;
                    int out_y0 = y - MTF_PAD + dst_r0, out_y1 = out_y0 + 1;
                    uint64_t sd0 = now_us();
                    demosaic_and_color_row(ws->bayer_ring[r0], ws->bayer_ring[r0+1], ws->bayer_ring[r0+2],
                                           ws->bayer_ring[r0+3], ws->bayer_ring[r0+4],
                                           ws->tmpR0, ws->tmpG0, ws->tmpB,
                                           (CROP_Y0 + out_y0) & 1, out_y0 < 0 ? 0 : (out_y0 >= OUT_H ? OUT_H - 1 : out_y0));
                    uint64_t sd1 = now_us();
                    hblur_row_1ch(ws->tmpB, ws->hB + dst_r0 * OUT_W, 2);
                    uint64_t sd2 = now_us();
                    demosaic_and_color_row(ws->bayer_ring[r1], ws->bayer_ring[r1+1], ws->bayer_ring[r1+2],
                                           ws->bayer_ring[r1+3], ws->bayer_ring[r1+4],
                                           ws->tmpR1, ws->tmpG1, ws->tmpB,
                                           (CROP_Y0 + out_y1) & 1, out_y1 < 0 ? 0 : (out_y1 >= OUT_H ? OUT_H - 1 : out_y1));
                    uint64_t sd3 = now_us();
                    hblur_row_1ch(ws->tmpB, ws->hB + dst_r1 * OUT_W, 2);
                    ds2x2_row_neon(ws->tmpR0, ws->tmpR1, ws->ds_tmp);
                    hblur_half_1ch(ws->ds_tmp, ws->hR2 + (8 + pair) * HALF_W, 0);
                    ds2x2_row_neon(ws->tmpG0, ws->tmpG1, ws->ds_tmp);
                    hblur_half_1ch(ws->ds_tmp, ws->hG2 + (8 + pair) * HALF_W, 1);
                    t1 += (sd2 - sd1) + (now_us() - sd3);
                    t0 += (sd1 - sd0) + (sd3 - sd2);
                }
            }
            s = now_us();
            stage1_nyquist_mtf(ws->hR2, ws->hG2, ws->hB, ws->outR, ws->outG, ws->outB,
                               ws->v_half, ws->ds_tmp, ws->row_sk, ws->row_sk_full, y);
            t1 += now_us() - s;
        }
#elif defined(OPT_S1_SLIDE)
        if (my == j->mcu_y0) {
            uint64_t su0 = now_us();
            int raw_y0 = CROP_Y0 + y - MTF_PAD - 2;
            for (int r = 0; r < STRIP_PAD_H + 4; r++) {
                int ry = raw_y0 + r;
                if (ry < 0) ry = 0; else if (ry >= RAW_H) ry = RAW_H - 1;
                unpack_bayer12_row(j->ddr_bayer + (size_t)ry * RAW_STRIDE, ws->raw_line, ws->bayer_ring[r], ry & 1);
            }
            t0 += now_us() - su0;
            for (int r = 0; r < STRIP_PAD_H; r++) {
                int out_y = y - MTF_PAD + r;
                int ry = CROP_Y0 + out_y;
                uint64_t sd0 = now_us();
                demosaic_and_color_row(ws->bayer_ring[r], ws->bayer_ring[r+1], ws->bayer_ring[r+2],
                                       ws->bayer_ring[r+3], ws->bayer_ring[r+4],
                                       ws->tmpR, ws->tmpG, ws->tmpB,
                                       ry & 1, out_y < 0 ? 0 : (out_y >= OUT_H ? OUT_H - 1 : out_y));
                uint64_t sd1 = now_us();
                hblur_row_1ch(ws->tmpR, ws->hR + r * OUT_W, 0);
                hblur_row_1ch(ws->tmpG, ws->hG + r * OUT_W, 1);
                hblur_row_1ch(ws->tmpB, ws->hB + r * OUT_W, 2);
                t1 += now_us() - sd1;
                t0 += sd1 - sd0;
            }
        } else {
            /* Slide bottom 16 ALREADY H-blurred rows (16..31) -> top 16 (0..15)! */
            uint64_t sh0 = now_us();
            memcpy(ws->hR, ws->hR + STRIP_H * OUT_W, half_strip_bytes);
            memcpy(ws->hG, ws->hG + STRIP_H * OUT_W, half_strip_bytes);
            memcpy(ws->hB, ws->hB + STRIP_H * OUT_W, half_strip_bytes);
            t1 += now_us() - sh0;
            uint64_t su0 = now_us();
            memcpy(ws->bayer_ring[0], ws->bayer_ring[STRIP_PAD_H], 4 * RAW_W * sizeof(float));
            int raw_new0 = CROP_Y0 + y - MTF_PAD + STRIP_H + 2;
            for (int r = 0; r < STRIP_H; r++) {
                int ry = raw_new0 + r;
                if (ry < 0) ry = 0; else if (ry >= RAW_H) ry = RAW_H - 1;
                unpack_bayer12_row(j->ddr_bayer + (size_t)ry * RAW_STRIDE, ws->raw_line, ws->bayer_ring[4 + r], ry & 1);
            }
            memcpy(ws->bayer_ring[STRIP_PAD_H], ws->bayer_ring[STRIP_H], 4 * RAW_W * sizeof(float));
            t0 += now_us() - su0;
            for (int r = 0; r < STRIP_H; r++) {
                int dst_r = STRIP_H + r;
                int out_y = y - MTF_PAD + dst_r;
                int ry = CROP_Y0 + out_y;
                uint64_t sd0 = now_us();
                demosaic_and_color_row(ws->bayer_ring[r], ws->bayer_ring[r+1], ws->bayer_ring[r+2],
                                       ws->bayer_ring[r+3], ws->bayer_ring[r+4],
                                       ws->tmpR, ws->tmpG, ws->tmpB,
                                       ry & 1, out_y < 0 ? 0 : (out_y >= OUT_H ? OUT_H - 1 : out_y));
                uint64_t sd1 = now_us();
                hblur_row_1ch(ws->tmpR, ws->hR + dst_r * OUT_W, 0);
                hblur_row_1ch(ws->tmpG, ws->hG + dst_r * OUT_W, 1);
                hblur_row_1ch(ws->tmpB, ws->hB + dst_r * OUT_W, 2);
                t1 += now_us() - sd1;
                t0 += sd1 - sd0;
            }
        }
        /* Stage 1B: Vertical Core MTF + Fused NEON 0.18*Skirt */
        s = now_us();
        stage1_dual_mtf_v_tiled(ws->hR, ws->hG, ws->hB, ws->outR, ws->outG, ws->outB, ws->row_sk, ws->row_sk_full, y);
        t1 += now_us() - s;
#else
        if (my == j->mcu_y0) {
            int raw_y0 = CROP_Y0 + y - MTF_PAD - 2;
            for (int r = 0; r < STRIP_PAD_H + 4; r++) {
                int ry = raw_y0 + r;
                if (ry < 0) ry = 0; else if (ry >= RAW_H) ry = RAW_H - 1;
                unpack_bayer12_row(j->ddr_bayer + (size_t)ry * RAW_STRIDE, ws->raw_line, ws->bayer_ring[r], ry & 1);
            }
            for (int r = 0; r < STRIP_PAD_H; r++) {
                int out_y = y - MTF_PAD + r;
                int ry = CROP_Y0 + out_y;
                demosaic_and_color_row(ws->bayer_ring[r], ws->bayer_ring[r+1], ws->bayer_ring[r+2],
                                       ws->bayer_ring[r+3], ws->bayer_ring[r+4],
                                       ws->sR + r * OUT_W, ws->sG + r * OUT_W, ws->sB + r * OUT_W,
                                       ry & 1, out_y < 0 ? 0 : (out_y >= OUT_H ? OUT_H - 1 : out_y));
            }
        } else {
            /* Slide bottom 16 already-computed rows (16..31) -> top 16 rows (0..15)! */
            memcpy(ws->sR, ws->sR + STRIP_H * OUT_W, half_strip_bytes);
            memcpy(ws->sG, ws->sG + STRIP_H * OUT_W, half_strip_bytes);
            memcpy(ws->sB, ws->sB + STRIP_H * OUT_W, half_strip_bytes);
            /* Reuse bottom 4 bayer rows (32..35) -> top 4 (0..3) and burst-unpack ONLY 16 new rows! */
            memcpy(ws->bayer_ring[0], ws->bayer_ring[STRIP_PAD_H], 4 * RAW_W * sizeof(float));
            int raw_new0 = CROP_Y0 + y - MTF_PAD + STRIP_H + 2;
            for (int r = 0; r < STRIP_H; r++) {
                int ry = raw_new0 + r;
                if (ry < 0) ry = 0; else if (ry >= RAW_H) ry = RAW_H - 1;
                unpack_bayer12_row(j->ddr_bayer + (size_t)ry * RAW_STRIDE, ws->raw_line, ws->bayer_ring[4 + r], ry & 1);
            }
            /* Keep bottom 4 rows at [STRIP_PAD_H..STRIP_PAD_H+3] for next strip's slide! */
            memcpy(ws->bayer_ring[STRIP_PAD_H], ws->bayer_ring[STRIP_H], 4 * RAW_W * sizeof(float));
            for (int r = 0; r < STRIP_H; r++) {
                int dst_r = STRIP_H + r;
                int out_y = y - MTF_PAD + dst_r;
                int ry = CROP_Y0 + out_y;
                demosaic_and_color_row(ws->bayer_ring[r], ws->bayer_ring[r+1], ws->bayer_ring[r+2],
                                       ws->bayer_ring[r+3], ws->bayer_ring[r+4],
                                       ws->sR + dst_r * OUT_W, ws->sG + dst_r * OUT_W, ws->sB + dst_r * OUT_W,
                                       ry & 1, out_y < 0 ? 0 : (out_y >= OUT_H ? OUT_H - 1 : out_y));
            }
        }
        t0 += now_us() - s;

        /* Stage 1: Exact LookLab Dual-Gaussian Tri-pack Emulsion MTF (0.82*core + 0.18*skirt) */
        s = now_us();
        stage1_dual_mtf(ws->sR, ws->sG, ws->sB, ws->mTmp, ws->outR, ws->outG, ws->outB, ws->row_sk, y);
        t1 += now_us() - s;
#endif

        /* Stage 2 + 3 Fused: Halation + H-D + DIR + Eberhard + 4x Grain + Q15 33^3 Paper LUT */
#ifndef OPT_ALG_C
        s = now_us();
        chk += stage23_fused_looklab(ws->outR, ws->outG, ws->outB,
                                     ws->row_adj, ws->row_hal, ws->row_grn,
#if defined(OPT_S23_NEON) || defined(OPT_S23_LEAN) || defined(OPT_ALG_B)
                                     ws->adj_full, ws->hal_full,
#endif
                                     ws->pY, ws->pCb, ws->pCr, y, STRIP_H);
        t23 += now_us() - s;
#endif

        /* Expose the date once, before the thumbnail, darkroom preview and JPEG diverge. */
        if (g_date_back)
            date_back_strip(ws->pY, ws->pCb, ws->pCr, y, g_dt, g_ori);
#ifdef A53_TEST_PIXELS
        memcpy(test_frame[my], ws->pY, sizeof ws->pY);
        memcpy(test_frame[my] + sizeof ws->pY, ws->pCb, sizeof ws->pCb);
        memcpy(test_frame[my] + sizeof ws->pY + sizeof ws->pCb, ws->pCr, sizeof ws->pCr);
#endif
        if (panel_requested) {
            panel_strip(&rear_sums, rear_still[0], 800, 600, sizeof rear_still[0],
                        y, ws->pY, ws->pCb, ws->pCr);
            panel_strip(&evf_sums, evf_still[0], 1024, 768, sizeof evf_still[0],
                        y, ws->pY, ws->pCb, ws->pCr);
        }

        /* Subsample 160x120 thumbnail row if a thumbnail row falls inside [y .. y+15] (lock-free!) */
        int ty = (y * TH_H + OUT_H - 1) / OUT_H;
        if (ty < TH_H) {
            int sy = (ty * OUT_H) / TH_H;
            if (sy >= y && sy < y + STRIP_H) {
                const uint8_t *yr = ws->pY + (sy - y) * OUT_W;
                uint8_t *dy = g_th_y + ty * TH_W;
                for (int tx = 0; tx < TH_W; tx++) dy[tx] = yr[(tx * OUT_W) / TH_W];
                if ((ty & 1) == 0) {
                    int cy = (sy - y) >> 1;
                    const uint8_t *cbr = ws->pCb + cy * HALF_W;
                    const uint8_t *crr = ws->pCr + cy * HALF_W;
                    uint8_t *dcb = g_th_cb + (ty >> 1) * (TH_W / 2);
                    uint8_t *dcr = g_th_cr + (ty >> 1) * (TH_W / 2);
                    for (int tx = 0; tx < TH_W / 2; tx++) {
                        int sx = (tx * HALF_W) / (TH_W / 2);
                        dcb[tx] = cbr[sx]; dcr[tx] = crr[sx];
                    }
                }
            }
        }

        /* Anti-aliased 4x4 box-averaged 320x240 YC422 darkroom preview row (lock-free, 0 impact on 20MP JPG!) */
        int py = (y * PRV_H + OUT_H - 1) / OUT_H;
        if (py < PRV_H) {
            int psy = (py * OUT_H) / PRV_H;
            if (psy >= y && psy < y + STRIP_H) {
                int r0 = psy - y;
                int r_cnt = (r0 + 4 <= STRIP_H) ? 4 : (STRIP_H - r0);
                int c0 = r0 >> 1;
                int c_cnt = (c0 + 2 <= (STRIP_H >> 1)) ? 2 : ((STRIP_H >> 1) - c0);
                uint32_t *dp = g_prv_yc422 + py * (PRV_W / 2);
                for (int px = 0; px < PRV_W / 2; px++) {
                    int x0 = (px * 2 * OUT_W) / PRV_W;
                    int x1 = ((px * 2 + 1) * OUT_W) / PRV_W;
                    if (x0 + 4 > OUT_W) x0 = OUT_W - 4;
                    if (x1 + 4 > OUT_W) x1 = OUT_W - 4;
                    uint32_t sy0 = 0, sy1 = 0;
                    for (int dy = 0; dy < r_cnt; dy++) {
                        const uint8_t *yr = ws->pY + (r0 + dy) * OUT_W;
                        sy0 += (uint32_t)yr[x0] + yr[x0+1] + yr[x0+2] + yr[x0+3];
                        sy1 += (uint32_t)yr[x1] + yr[x1+1] + yr[x1+2] + yr[x1+3];
                    }
                    uint32_t y0v = (sy0 + (uint32_t)(r_cnt * 2)) / (uint32_t)(r_cnt * 4);
                    uint32_t y1v = (sy1 + (uint32_t)(r_cnt * 2)) / (uint32_t)(r_cnt * 4);
                    int cx = x0 >> 1;
                    if (cx + 4 > HALF_W) cx = HALF_W - 4;
                    uint32_t scb = 0, scr = 0;
                    for (int dy = 0; dy < c_cnt; dy++) {
                        const uint8_t *cbr = ws->pCb + (c0 + dy) * HALF_W;
                        const uint8_t *crr = ws->pCr + (c0 + dy) * HALF_W;
                        scb += (uint32_t)cbr[cx] + cbr[cx+1] + cbr[cx+2] + cbr[cx+3];
                        scr += (uint32_t)crr[cx] + crr[cx+1] + crr[cx+2] + crr[cx+3];
                    }
                    uint32_t cbv = (scb + (uint32_t)(c_cnt * 2)) / (uint32_t)(c_cnt * 4);
                    uint32_t crv = (scr + (uint32_t)(c_cnt * 2)) / (uint32_t)(c_cnt * 4);
                    dp[px] = y0v | (cbv << 8) | (y1v << 16) | (crv << 24);
                }
            }
        }

        /* Stage 4: Full-20MP Q92 Baseline JPEG encode (L1-buffered aligned burst writes!) */
        if (j->jpg_buf) {
            s = now_us();
            encode_mcu_row_420(ws->pY, ws->pCb, ws->pCr, &jb, (my < MCU_H - 1) ? 1 : 0, my & 7);
            tj += now_us() - s;
        }
        int wid = (j->mcu_y0 == 0) ? 0 : 1;
        g_p2_done[wid] = (uint32_t)(my - j->mcu_y0 + 1);
        if (wid == 0) {
            uint32_t done = g_p2_done[0] + g_p2_done[1];
            set_prog(40u + (done * 50u) / (uint32_t)MCU_H);
        }
    }
    if (j->jpg_buf) j_flush_l1(&jb);
    j->jpg_len = jb.pos;
    j->jpg_chk = jb.chk;
    j->us_stg0 = t0; j->us_stg1 = t1; j->us_stg23 = t23; j->us_jpg = tj; j->chk = chk;
}

/* The two panels occupy disjoint regions in every sweep pair. The
 * parent publishes the ready word only after both renders and CVAC. */
static void reveal_evf(void *ddr) {
    panel_reveal((uint8_t *)ddr + PANEL_EVF_OFF, (uint8_t *)evf_still,
                 1024, 768, sizeof evf_still[0]);
}

static uint64_t run_2core(struct worker_job *j0, struct worker_job *j1, void *thr_stack) {
    volatile int32_t done = 0;
    uint64_t t0 = now_us();
    int64_t tid = a64_spawn(run_worker, j1, (uint8_t *)thr_stack + 128 * 1024, &done);
    run_worker(j0);
    if (tid > 0) a64_join(&done);
    else run_worker(j1);
    return now_us() - t0;
}

/* ============================================================================
 * Main Entry
 *   Camera mode: a53raw64 <HEX_POOL3_ADDR> <HEX_SIZE>
 *   QEMU verify: a53raw64 rawfile <in_bayer12.bin> <out.jpg> [wbR_x10000] [wbB_x10000] [film.PHF] [s2time cookie]
 * ============================================================================ */
int c_main(int argc, char **argv) {
    init_default_stock_pack();
    void *thr_stack = sys_mmap(NULL, 128 * 1024, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    uint8_t *ddr_cached = NULL, *ddr_sync_ctrl = NULL;
    int fd_cached = -1, fd_sync = -1;
    int ddr_zero_copy_ok = 0;
    uint64_t phys_used = 0;
    const char *save_jpg_path = NULL;
    double wbR_ov = 0.0, wbB_ov = 0.0;
    const char *wb_src = "AUTO";
    uint32_t slot_idx = 0xffu;

    if (argc >= 4 && str_eq(argv[1], "rawfile")) {
        save_jpg_path = argv[3];
        /* QEMU can request the same unfilled slot as a real S2 capture. */
        if (argc >= 9 && str_eq(argv[argc - 2], "s2time")) {
            s2_time_requested = 1;
            s2_cookie = parse_dec(argv[argc - 1]);
            argc -= 2;
        }
#ifdef A53_TEST_PIXELS
        if (argc > 8) {
            g_ori = 8;
            g_date_back = panel_requested = 1;
            for (int k = 0; k < 4; ++k) {
                g_bl[k] = 252 + k;
                g_inv_rng[k] = 1.0f / (4095.0f - g_bl[k]);
            }
        }
#endif
        if (argc >= 6) {
            wbR_ov = (double)parse_dec(argv[4]) / 10000.0;
            wbB_ov = (double)parse_dec(argv[5]) / 10000.0;
            if (wbR_ov > 0.0 && wbB_ov > 0.0) wb_src = "CLI";
        }
        /* Optional 7th arg: path to LookLab Pxx.PHF (v2 226,304 B or legacy v1 10,240 B) multi-roll stock pack! */
        if (argc >= 7) {
            int pfd = (int)sys_openat(argv[6], O_RDONLY, 0);
            if (pfd >= 0) {
                static uint8_t cli_pack_buf[A53_PACK_V2_LEN] __attribute__((aligned(64)));
                size_t pgot = 0;
                while (pgot < sizeof(cli_pack_buf)) {
                    int64_t n = sys_read(pfd, cli_pack_buf + pgot, sizeof(cli_pack_buf) - pgot);
                    if (n <= 0) break;
                    pgot += (size_t)n;
                }
                sys_close(pfd);
                validate_and_accept_pack_buf(cli_pack_buf, pgot);
            }
        }
        ddr_cached = (uint8_t *)sys_mmap(NULL, 44 * 1024 * 1024, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        int rfd = (int)sys_openat(argv[2], O_RDONLY, 0);
        if (rfd >= 0) {
            size_t got = 0;
            while (got < RAW_FRAME_B) {
                int64_t n = sys_read(rfd, ddr_cached + got, RAW_FRAME_B - got);
                if (n <= 0) break;
                got += (size_t)n;
            }
            sys_close(rfd);
            r_str("RAWFILE_READ: "); r_u64(got); r_str("B\n");
        }
    } else {
        uint64_t mn_raw_addr = (argc >= 2) ? parse_hex(argv[1]) : 0;
        uint64_t buf_size    = (argc >= 3) ? parse_hex(argv[2]) : (44ULL * 1024ULL * 1024ULL);
        if (mn_raw_addr != 0) {
            uint64_t mn_uc = (mn_raw_addr < 0x80000000ULL) ? (mn_raw_addr + 0x40000000ULL) : mn_raw_addr;
            uint64_t cands[3] = {
                0x200000000ULL + mn_uc,
                0x200000000ULL + (mn_raw_addr & 0x3fffffffULL),
                0x200000000ULL + (mn_uc - 0x40000000ULL)
            };
            fd_sync = (int)sys_openat("/dev/mem", O_RDWR | O_SYNC, 0);
            fd_cached = (int)sys_openat("/dev/mem", O_RDWR, 0);
            if (fd_sync >= 0 && fd_cached >= 0) {
                for (int ci = 0; ci < 3; ci++) {
                    uint64_t ctrl_phys = cands[ci] + CTRL_OFF;
                    uint64_t pbase = ctrl_phys & ~0xfffULL, poff = ctrl_phys & 0xfffULL;
                    void *m0 = sys_mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd_sync, (int64_t)pbase);
                    if ((int64_t)m0 < 0 && (int64_t)m0 > -4096) continue;
                    volatile uint32_t *u0 = (volatile uint32_t *)((uint8_t *)m0 + poff);
                    if (u0[0] == 0x52415731u) {
                        ddr_sync_ctrl = (uint8_t *)m0 + poff;
                        g_prog_slot = (volatile uint32_t *)(ddr_sync_ctrl + 48);
                        set_prog(18u);
                        phys_used = cands[ci];
                        uint64_t mbase = cands[ci] & ~0xfffULL, moff = cands[ci] & 0xfffULL;
                        size_t mlen = (size_t)((buf_size + moff + 4095ULL) & ~4095ULL);
                        void *mc = sys_mmap(NULL, mlen, PROT_READ | PROT_WRITE, MAP_SHARED, fd_cached, (int64_t)mbase);
                        if (!((int64_t)mc < 0 && (int64_t)mc > -4096)) {
                            ddr_cached = (uint8_t *)mc + moff;
                            ddr_zero_copy_ok = 1;
                        }
                        /* Extract live camera WB_RBLevels (u0[4..5]) & BlackLevel2 (u0[6..7]) if passed by MN! */
                        uint32_t wb_rb = u0[4], wb_gg = u0[5];
                        uint32_t wr_q = wb_rb & 0xffffu, wb_q = wb_rb >> 16;
                        uint32_t wg1 = wb_gg & 0xffffu, wg2 = wb_gg >> 16;
                        if (wr_q >= 128 && wr_q <= 1536 && wb_q >= 128 && wb_q <= 1536 &&
                            wg1 >= 128 && wg1 <= 512 && wg2 >= 128 && wg2 <= 512) {
                            double gavg = 0.5 * ((double)wg1 + (double)wg2);
                            wbR_ov = (double)wr_q / gavg;
                            wbB_ov = (double)wb_q / gavg;
                            wb_src = "EXIF";
                        }
                        uint32_t bl_rg = u0[6], bl_gb = u0[7];
                        uint32_t blv[4] = { bl_rg & 0xffffu, bl_rg >> 16, bl_gb & 0xffffu, bl_gb >> 16 };
                        if (blv[0] >= 128 && blv[0] <= 512 && blv[1] >= 128 && blv[1] <= 512 &&
                            blv[2] >= 128 && blv[2] <= 512 && blv[3] >= 128 && blv[3] <= 512) {
                            for (int k = 0; k < 4; k++) {
                                g_bl[k] = (float)blv[k];
                                g_inv_rng[k] = 1.0f / (4095.0f - (float)blv[k]);
                            }
                        }
                        /* Load active roll's P{jj}.PHF stock pack staged by MN at Pool-3 +0x02b40000!
                         * Supports both v2 (226,304 B with pre-baked 33^3 LUT) and legacy v1 (10,240 B).
                         * Use uncached fd_sync (O_SYNC) so warm A53 L2 cache can NEVER return a stale
                         * previous-roll P{jj}.PHF when Pool-3 reuses the exact same physical address! */
                        if (ddr_zero_copy_ok && u0[14] == A53_PACK_MAGIC) {
                            static uint8_t card_pack_buf[A53_PACK_V2_LEN] __attribute__((aligned(64)));
                            uint64_t pk_phys = phys_used + A53_PACK_OFF;
                            uint64_t pk_base = pk_phys & ~0xfffULL, pk_off = pk_phys & 0xfffULL;
                            size_t pk_mlen = (size_t)((A53_PACK_V2_LEN + pk_off + 4095ULL) & ~4095ULL);
                            void *mpk = sys_mmap(NULL, pk_mlen, PROT_READ, MAP_SHARED, fd_sync, (int64_t)pk_base);
                            const uint8_t *pk_src = (!((int64_t)mpk < 0 && (int64_t)mpk > -4096))
                                ? ((const uint8_t *)mpk + pk_off)
                                : (ddr_cached + A53_PACK_OFF);
                            /* Read v1 header first to check version; only copy full 221 KiB when v2! */
                            ddr_read_aligned(card_pack_buf, pk_src, A53_PACK_LEN);
                            size_t pk_len = A53_PACK_LEN;
                            const struct a53_stock_pack *hdr_p = (const struct a53_stock_pack *)card_pack_buf;
                            if (hdr_p->magic == A53_PACK_MAGIC && hdr_p->version == A53_PACK_V2_VERSION) {
                                ddr_read_aligned(card_pack_buf + A53_PACK_LEN, pk_src + A53_PACK_LEN,
                                                 A53_PACK_V2_LEN - A53_PACK_LEN);
                                pk_len = A53_PACK_V2_LEN;
                            }
                            if (!((int64_t)mpk < 0 && (int64_t)mpk > -4096)) sys_munmap(mpk, pk_mlen);
                            validate_and_accept_pack_buf(card_pack_buf, pk_len);
                            slot_idx = u0[15];
                        }
                        s2_time_requested = u0[40] == S2_TIME_REQUEST;
                        if (s2_time_requested) s2_cookie = u0[41];
                        panel_requested = u0[37] == PANEL_REQUEST;
                        sweep_requested = panel_requested && u0[39] == SWEEP_REQUEST;
                        uint32_t orientation_word = u0[16];
                        uint32_t ori_v = orientation_word & 0xffffu;
                        if (ori_v == 1u || ori_v == 3u || ori_v == 6u || ori_v == 8u) {
                            g_ori = (uint16_t)ori_v;
                        }
                        if (u0[18] > 0 && u0[18] <= 1000000u) { g_exp_n = u0[17]; g_exp_d = u0[18]; }
                        if (u0[20] > 0 && u0[20] <= 10000u)   { g_fn_n  = u0[19]; g_fn_d  = u0[20]; }
                        if (u0[22] > 0 && u0[22] <= 10000u)   { g_fl_n  = u0[21]; g_fl_d  = u0[22]; }
                        uint32_t iso_v = u0[23] & 0xffffu;
                        if (iso_v >= 50u && iso_v <= 65535u) g_iso = (uint16_t)iso_v;
                        const volatile uint8_t *cb = (const volatile uint8_t *)u0;
                        if (cb[96] >= '2' && cb[96] <= '9' && cb[100] == ':') {
                            for (int k = 0; k < 19; k++) g_dt[k] = (char)cb[96 + k];
                            g_dt[19] = '\0';
                            /* Older firmware writes only Orientation. Never stamp the
                             * built-in test timestamp or a legacy benchmark frame. */
                            g_date_back = (orientation_word >> 16) == 0x4454u && slot_idx < 20u;
                        }
                        if (cb[116] >= 0x20 && cb[116] <= 0x7e) {
                            for (int k = 0; k < 31; k++) g_lens[k] = (char)cb[116 + k];
                            g_lens[31] = '\0';
                        }
                        r_str("POOL3_ZC_OK: phys=0x"); r_hex(phys_used, 9);
                        r_str(" fmt=0x"); r_hex(u0[2], 8); r_str(" wh=0x"); r_hex(u0[3], 8);
                        r_str(" bl="); r_u64((uint64_t)g_bl[0]);
                        r_str(" ori="); r_u64((uint64_t)g_ori); r_ch('\n');
                        break;
                    }
                    sys_munmap(m0, 4096);
                }
            }
        }
        if (!ddr_cached) {
            ddr_cached = (uint8_t *)sys_mmap(NULL, 44 * 1024 * 1024, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        }
    }

    r_str("=== OM-3 A53 64-BIT MULTI-ROLL ENGINE v5 (");
    r_str(g_pack.stock_name);
    r_str(g_lut33_prebaked ? " [PHF-v2 LUT]" : (g_pack_from_card ? " [PHF]" : " [BUILTIN]"));
    if (slot_idx < 20u) { r_str(" slot="); r_u64(slot_idx); }
    r_str(" cat="); r_u64(g_pack.category);
    r_str(") ===\n");

    uint64_t t_init0 = now_us();
    init_looklab_tables(thr_stack);
    init_jpeg_tables();
    uint64_t us_init = now_us() - t_init0;
    r_str("INIT_81BAND_33LUT: "); r_ms1(us_init); r_str("ms (2-core on-chip)\n");

    volatile uint32_t *cvac_slot = ddr_zero_copy_ok ? (volatile uint32_t *)(ddr_cached + CTRL_OFF + 44) : NULL;
    int cvac_ok = test_dc_cvac_safe(cvac_slot);
    r_str("DC_CVAC="); r_str(cvac_ok ? "OK\n" : "TRAP\n");

    /* ---- Pass 1: Burst-read 1/4-res + Highlight Recov + Auto-Gain + MTF Skirt + Halation + Eberhard ---- */
    set_prog(20u);
    double wbR = 0, wbB = 0, autoG = 0;
    uint64_t t_p1_0 = now_us();
    run_pass1_pyramids(ddr_cached, thr_stack, wbR_ov, wbB_ov, &wbR, &wbB, &autoG);
    set_prog(40u);
    uint64_t us_p1 = now_us() - t_p1_0;
    r_str("PASS1_PYRAMIDS: "); r_ms1(us_p1); r_str("ms wb("); r_str(wb_src);
    r_str(")="); r_f4(wbR); r_ch(','); r_f4(wbB);
    r_str(" gain="); r_f4(autoG);
    r_str(" hal="); r_u64((uint64_t)g_hal_active);
    r_str(" hrec="); r_u64((uint64_t)g_any_clipped); r_ch('\n');

    /* ---- Pass 2: Full 20MP (5184x3888) 2-Core LookLab 1:1 Direct RAW -> Q92 JPEG ---- */
    g_p2_done[0] = 0; g_p2_done[1] = 0;
    size_t ws_bytes = (sizeof(struct strip_ws) * 2 + 4095) & ~4095ULL;
    struct strip_ws *ws_pool = (struct strip_ws *)sys_mmap(NULL, ws_bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    const size_t HDR_RSV = 16384; /* 16 KB aligned reserve for DCF APP1 Exif + 160x120 thumbnail! */
    uint8_t *dst_jpg = ddr_cached + JPG_OFF;
    uint8_t *jpg_top = dst_jpg + HDR_RSV;
    uint8_t *jpg_bot = dst_jpg + 0x005c0000ULL;

    struct worker_job q0 = { ddr_cached, &ws_pool[0], jpg_top, 0x005c0000U - HDR_RSV, 0, 0, 0, MCU_SPLIT, 0, 0,0,0,0,0 };
    struct worker_job q1 = { ddr_cached, &ws_pool[1], jpg_bot, 0x005c0000U,           0, 0, MCU_SPLIT, MCU_H, 0, 0,0,0,0,0 };
    uint64_t us_p2 = run_2core(&q0, &q1, thr_stack);

    uint64_t t_pub = now_us();
    /* Only overwrite the disposable RAW copy after both readers have joined.
     * Older firmware still gets PRV2 and never needs the new layout. */
    if (ddr_zero_copy_ok && ddr_sync_ctrl) {
        volatile uint32_t *u0 = (volatile uint32_t *)ddr_sync_ctrl;
        if (panel_requested && cvac_ok) {
            panel_join(&rear_sums, rear_still[0], 800, 600, sizeof rear_still[0]);
            panel_join(&evf_sums, evf_still[0], 1024, 768, sizeof evf_still[0]);
            ddr_write_aligned(ddr_cached, rear_still, sizeof rear_still);
            ddr_write_aligned(ddr_cached + PANEL_EVF_OFF, evf_still, sizeof evf_still);
            if (sweep_requested) {
                ddr_read_aligned(latent, ddr_cached + LATENT_OFF, sizeof latent);
                negative_mask();
                volatile int32_t done = 0;
                int64_t tid = a64_spawn(reveal_evf, ddr_cached, (uint8_t *)thr_stack + 128 * 1024, &done);
                panel_reveal(ddr_cached, (uint8_t *)rear_still, 800, 600, sizeof rear_still[0]);
                if (tid > 0) a64_join(&done);
                else reveal_evf(ddr_cached);
            }
            dcache_clean_range_el0(ddr_cached, PANEL_PAIR * (sweep_requested ? 1 + SWEEP_STEPS : 1));
            __asm__ volatile("dsb sy" ::: "memory");
            u0[38] = sweep_requested ? SWEEP_READY : PANEL_READY;
        }
        uint8_t *dst_prv = ddr_cached + PREV_OFF;
        ddr_write_aligned(dst_prv, g_prv_yc422, sizeof(g_prv_yc422));
        if (cvac_ok) dcache_clean_range_el0(dst_prv, sizeof(g_prv_yc422));
        u0[13] = 0x50525632u; /* "PRV2" = true developed Kodak Gold 200 preview ready! */
        __asm__ volatile("dsb sy" ::: "memory");
    }

    uint64_t us_pub = now_us() - t_pub;

    /* Assemble final 20MP DCF 2.0 JPEG (APP1 Exif + 160x120 IFD1 Thumb + Q92 20MP) in Pool-3! */
    set_prog(92u);
    static uint8_t th_jpg[14336];
    static uint8_t jhdr[16384];
    size_t th_len = encode_thumb_160x120(th_jpg, sizeof(th_jpg));
    if (th_len > 14000) th_len = 0;
    size_t hdr_len = write_jpeg_header(jhdr, OUT_W, OUT_H, MCU_W, th_jpg, th_len);
    const size_t scan_len = q0.jpg_len + q1.jpg_len + 2;
    /* Optional metadata must never cost a photo or its original thumbnail.
     * On a nearly full buffer, keep the v4 header and report time in TXT. */
    if (s2_time_requested && (hdr_len > HDR_RSV || hdr_len + scan_len > JPG_MAX_B)) {
        s2_time_requested = 0;
        hdr_len = write_jpeg_header(jhdr, OUT_W, OUT_H, MCU_W, th_jpg, th_len);
    }
    if (hdr_len > HDR_RSV) { th_len = 0; hdr_len = write_jpeg_header(jhdr, OUT_W, OUT_H, MCU_W, NULL, 0); }

    size_t total_jpg = hdr_len + scan_len;
    if (total_jpg > JPG_MAX_B) total_jpg = 0;

    uint64_t t_fl0 = now_us();
    uint32_t jpg_chk = 0;
    if (total_jpg > 0) {
        static uint8_t mv_buf[65536] __attribute__((aligned(64)));
        ddr_write_aligned(dst_jpg, jhdr, hdr_len);
        for (size_t i = 0; i < hdr_len; i++) jpg_chk += jhdr[i];
        /* Forward-slide q0 (dst_jpg + hdr_len < jpg_top) -> safe non-overlapping forward copy! */
        uint8_t *top_dst = dst_jpg + hdr_len;
        if (top_dst != jpg_top) {
            size_t rem = q0.jpg_len, off = 0;
            while (rem > 0) {
                size_t ch = rem > sizeof(mv_buf) ? sizeof(mv_buf) : rem;
                ddr_read_aligned(mv_buf, jpg_top + off, ch);
                ddr_write_aligned(top_dst + off, mv_buf, ch);
                off += ch; rem -= ch;
            }
        }
        uint8_t *bot_dst = dst_jpg + hdr_len + q0.jpg_len;
        if (bot_dst != jpg_bot) {
            size_t rem = q1.jpg_len, off = 0;
            while (rem > 0) {
                size_t ch = rem > sizeof(mv_buf) ? sizeof(mv_buf) : rem;
                ddr_read_aligned(mv_buf, jpg_bot + off, ch);
                ddr_write_aligned(bot_dst + off, mv_buf, ch);
                off += ch; rem -= ch;
            }
        }
        dst_jpg[total_jpg - 2] = 0xff;
        dst_jpg[total_jpg - 1] = 0xd9;
        jpg_chk += q0.jpg_chk + q1.jpg_chk + 0xffu + 0xd9u;
        if (ddr_zero_copy_ok && cvac_ok) dcache_clean_range_el0(dst_jpg, total_jpg);
        if (save_jpg_path) {
            int jfd = (int)sys_openat(save_jpg_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (jfd >= 0) { sys_write(jfd, dst_jpg, total_jpg); sys_close(jfd); }
        }
    }
    set_prog(95u);
    uint64_t t_final = now_us();
    uint64_t us_flush = t_final - t_fl0;

    r_str("PASS2_20MP_2C: "); r_ms1(us_p2); r_str("ms [s0=");
    r_ms1((q0.us_stg0+q1.us_stg0)/2); r_str(" s1=");
    r_ms1((q0.us_stg1+q1.us_stg1)/2); r_str(" s23=");
    r_ms1((q0.us_stg23+q1.us_stg23)/2); r_str(" jpg=");
    r_ms1((q0.us_jpg+q1.us_jpg)/2); r_str("]\n");
    r_str("TOTAL_END2END: "); r_ms1(us_init + us_p1 + us_p2 + us_flush);
    r_str("ms JPG="); r_u64(total_jpg); r_str("B flush="); r_ms1(us_flush); r_str("ms");
    /* Keep the original sum comparable with v3. Wall also includes
     * CVAC probing, publishing the panels, and thumbnail/header work. */
    r_str(" pub="); r_ms1(us_pub);
    r_str("ms wall="); r_ms1(t_final - t_init0); r_str("ms\n");

    if (ddr_zero_copy_ok && ddr_sync_ctrl) {
        volatile uint32_t *u0 = (volatile uint32_t *)ddr_sync_ctrl;
        u0[9] = (uint32_t)total_jpg;
        u0[10] = jpg_chk;
        if (s2_time_requested && total_jpg) u0[40] = S2_TIME_READY;
        __asm__ volatile("dsb sy" ::: "memory");
        u0[8] = 0x36344f4bu; /* "64OK" */
        __asm__ volatile("dsb sy" ::: "memory");
    }

#ifdef A53_TEST_PIXELS
    if (save_jpg_path && argc > 7) {
        uint32_t actual = 0;
        for (size_t i = 0; i < total_jpg; ++i) actual += dst_jpg[i];
        if (!total_jpg || actual != jpg_chk) return 1;
        int fd = (int)sys_openat(argv[7], O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd < 0 || !write_exact(fd, test_frame, sizeof test_frame) ||
            !write_exact(fd, g_prv_yc422, sizeof g_prv_yc422)) return 1;
        if (panel_requested) {
            panel_join(&rear_sums, rear_still[0], 800, 600, sizeof rear_still[0]);
            panel_join(&evf_sums, evf_still[0], 1024, 768, sizeof evf_still[0]);
            if (!write_exact(fd, rear_still, sizeof rear_still) ||
                !write_exact(fd, evf_still, sizeof evf_still)) return 1;
        }
        sys_close(fd);
    }
#endif
    sys_write(1, g_rep, g_rep_len);
    return 0;
}

__asm__(
".section .text.startup,\"ax\",@progbits\n"
".global _start\n"
".type _start, %function\n"
"_start:\n"
"  ldr x0, [sp]\n"
"  add x1, sp, #8\n"
"  mov x2, sp\n"
"  and x2, x2, #-16\n"
"  mov sp, x2\n"
"  bl c_main\n"
"  mov x8, #94\n"
"  svc #0\n"
);
