/* ============================================================================
 * OM-3 Cortex-A53 Native 64-bit (aarch64) v0.5.0 Shift Stitcher (s2shift64)
 * Pure -nostdlib -static ELF64 binary packed into C:\OM3MOD\S2SHIFT.DAT.
 *
 * Usage (invoked by MN10300 via Port 14):
 *   /tmp/s2shift64 <ctrl_mn_hex>
 *
 * Supports:
 *   - "S2V2" (v0.5.0 Zero-Pool-0 ORF Streaming):
 *       MN streams 4 (or 2 for XPan) .ORF files one by one through Pool-3
 *       canvas+4096; A53 parses IIRO TIFF header, copies each ~18.7MB lossless
 *       strip into A53 RAM, then runs 4-way lockstep ORF decoding + V21 Pro
 *       Wiener Bayer RAW merge directly into canvas+4096, cleans D-cache
 *       (DC CVAC + DSB SY), and writes "S2OK".
 *   - "S2V1" (legacy BAYER12 direct map) kept for backward compatibility.
 * ============================================================================ */
#include <stdint.h>
#include <stddef.h>
#include <arm_neon.h>
#include "s2_v21_core.h"
#include "s2_v21_stream.h"
#include "s2_jpg_a53.h"
#include "s2_dng_ljpeg.h"

#define SYS_openat        56
#define SYS_close         57
#define SYS_read          63
#define SYS_write         64
#define SYS_futex         98
#define SYS_nanosleep     101
#define SYS_clock_gettime 113
#define SYS_munmap        215
#define SYS_mmap          222
#define SYS_exit_group    94
#define FUTEX_WAIT        0

#define AT_FDCWD          (-100)
#define O_RDWR            2
#define O_SYNC            0x101000
#define PROT_READ         1
#define PROT_WRITE        2
#define MAP_SHARED        1
#define MAP_PRIVATE       2
#define MAP_ANONYMOUS     0x20
#define CLOCK_MONOTONIC   1

#define S2_ALLOC_BYTES    56760832ULL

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
static inline void sys_sleep_ms(int ms) {
    struct timespec_a64 ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (int64_t)(ms % 1000) * 1000000LL;
    sc2(SYS_nanosleep, (int64_t)&ts, 0);
}
static inline uint64_t now_us(void) {
    struct timespec_a64 ts;
    sc2(SYS_clock_gettime, CLOCK_MONOTONIC, (int64_t)&ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)(ts.tv_nsec / 1000);
}

void *memset(void *dst, int c, size_t n) {
    uint8_t *d = (uint8_t *)dst; uint8_t b = (uint8_t)c;
    while (n--) *d++ = b;
    return dst;
}
void *memcpy(void *dst, const void *src, size_t n) {
    /* Fast 8-byte aligned copy for 18.7MB ORF strips */
    uint8_t *d = (uint8_t *)dst; const uint8_t *s = (const uint8_t *)src;
    while (n >= 8 && (((uintptr_t)d | (uintptr_t)s) & 7u) == 0) {
        *(uint64_t *)d = *(const uint64_t *)s;
        d += 8; s += 8; n -= 8;
    }
    while (n--) *d++ = *s++;
    return dst;
}

static uint64_t parse_hex(const char *s) {
    uint64_t v = 0;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    for (; *s; s++) {
        uint64_t d;
        if (*s >= '0' && *s <= '9') d = (uint64_t)(*s - '0');
        else if (*s >= 'a' && *s <= 'f') d = (uint64_t)(*s - 'a' + 10);
        else if (*s >= 'A' && *s <= 'F') d = (uint64_t)(*s - 'A' + 10);
        else break;
        v = (v << 4) | d;
    }
    return v;
}

static uint64_t mn_to_phys(uint64_t mn, int mode) {
    uint64_t mn_uc = (mn < 0x80000000ULL) ? (mn + 0x40000000ULL) : mn;
    if (mode == 0) return 0x200000000ULL + mn_uc;
    if (mode == 1) return 0x200000000ULL + (mn & 0x3fffffffULL);
    return 0x200000000ULL + (mn_uc - 0x40000000ULL);
}

static void dcache_clean_range_el0(const void *addr, size_t len) {
    uintptr_t p = (uintptr_t)addr & ~63ULL;
    uintptr_t e = ((uintptr_t)addr + len + 63ULL) & ~63ULL;
    for (; p < e; p += 64) {
        __asm__ volatile("dc cvac, %0" :: "r"(p) : "memory");
    }
    __asm__ volatile("dsb sy" ::: "memory");
}

/* 100% ARMv8 Device-Memory (/dev/mem) alignment-safe 64-byte NEON burst transfers!
 * On ARM64 MT_DEVICE_nGnRnE (/dev/mem), ANY unaligned load/store raises SIGBUS.
 * Always byte-align the /dev/mem side to 16 bytes first; Normal RAM allows unaligned NEON. */
static void ddr_read_aligned(void *restrict ram_dst, const void *restrict ddr_src, size_t len) {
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

static void ddr_write_aligned(void *restrict ddr_dst, const void *restrict ram_src, size_t len) {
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

static void a53_write_u16_row(uint16_t *dst_ddr, const uint16_t *src_ram, int count) {
    ddr_write_aligned(dst_ddr, src_ram, (size_t)count * 2u);
}

/* ---- AArch64 clone() + futex() 2-core launcher (verbatim from a53raw64.c) ---- */
int64_t a64_spawn(s2s_thr_fn_t fn, void *arg, void *stack_top, volatile int32_t *done);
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

static uint8_t *g_thr_stack = NULL;
static int64_t s2_spawn_c1(s2s_thr_fn_t fn, void *arg, volatile int32_t *done) {
    if (!g_thr_stack) return -1;
    return a64_spawn(fn, arg, g_thr_stack + 128 * 1024, done);
}
static void s2_join_c1(volatile int32_t *done) {
    while (__atomic_load_n(done, __ATOMIC_ACQUIRE) == 0)
        sc6(SYS_futex, (int64_t)done, FUTEX_WAIT, 0, 0, 0, 0);
}

static volatile uint32_t *g_prog_ptr = NULL;
static void a53_set_prog(uint32_t pct) {
    if (g_prog_ptr) {
        *g_prog_ptr = pct;
        __asm__ volatile("dsb sy" ::: "memory");
    }
}

static char g_out[256];
static size_t g_out_len = 0;
static void o_str(const char *s) { while (*s && g_out_len < sizeof(g_out) - 1) g_out[g_out_len++] = *s++; }
static void o_i32(int32_t v) {
    if (v < 0) { o_str("-"); v = -v; }
    char b[16]; int n = 0;
    uint32_t u = (uint32_t)v;
    if (u == 0) b[n++] = '0';
    while (u > 0) { b[n++] = (char)('0' + (u % 10)); u /= 10; }
    while (n > 0 && g_out_len < sizeof(g_out) - 1) g_out[g_out_len++] = b[--n];
}

static void o_memfree(void) {
    int fd = (int)sys_openat("/proc/meminfo", 0, 0);
    if (fd < 0) return;
    char buf[512];
    int64_t n = sys_read(fd, buf, sizeof(buf) - 1);
    sys_close(fd);
    if (n <= 0) return;
    buf[n] = 0;
    /* Extract MemFree kB */
    for (int i = 0; i + 10 < n; i++) {
        if (buf[i]=='M' && buf[i+1]=='e' && buf[i+2]=='m' && buf[i+3]=='F' && buf[i+4]=='r') {
            int j = i + 8;
            while (j < n && (buf[j] == ' ' || buf[j] == ':')) j++;
            o_str(" mf=");
            while (j < n && buf[j] >= '0' && buf[j] <= '9') {
                if (g_out_len < sizeof(g_out) - 1) g_out[g_out_len++] = buf[j];
                j++;
            }
            break;
        }
    }
}

int c_main(int argc, char **argv) {
    uint64_t t0 = now_us();
    uint64_t ctrl_mn = (argc >= 2) ? parse_hex(argv[1]) : 0;
    if (!ctrl_mn) { o_str("S2ERR:NOARG\n"); sys_write(1, g_out, g_out_len); return 1; }

    int fd_sync = (int)sys_openat("/dev/mem", O_RDWR | O_SYNC, 0);
    int fd_cached = (int)sys_openat("/dev/mem", O_RDWR, 0);
    if (fd_sync < 0 || fd_cached < 0) { o_str("S2ERR:MEM\n"); sys_write(1, g_out, g_out_len); return 2; }

    volatile struct s2_v21_ctrl *ctrl = NULL;
    int pmode = -1;
    uint32_t magic_seen = 0;
    for (int ci = 0; ci < 3; ci++) {
        uint64_t cphys = mn_to_phys(ctrl_mn, ci);
        uint64_t pb = cphys & ~0xfffULL, po = cphys & 0xfffULL;
        void *m0 = sys_mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd_sync, (int64_t)pb);
        if ((int64_t)m0 < 0 && (int64_t)m0 > -4096) continue;
        volatile struct s2_v21_ctrl *c = (volatile struct s2_v21_ctrl *)((uint8_t *)m0 + po);
        uint32_t mg = c->magic;
        if (mg == S2_V21_MAGIC_V2 || mg == S2_V21_MAGIC) {
            ctrl = c;
            pmode = ci;
            magic_seen = mg;
            break;
        }
        sys_munmap(m0, 4096);
    }
    if (!ctrl) { o_str("S2ERR:MAGIC\n"); sys_write(1, g_out, g_out_len); return 3; }

    g_prog_ptr = &ctrl->prog;
    a53_set_prog(16);

    /* Map 56.76 MB canvas (cached) */
    uint64_t canv_phys = mn_to_phys((uint64_t)ctrl->canvas_mn, pmode);
    uint64_t cb = canv_phys & ~0xfffULL, co = canv_phys & 0xfffULL;
    size_t clen = (size_t)((S2_ALLOC_BYTES + co + 4095ULL) & ~4095ULL);
    void *cm = sys_mmap(NULL, clen, PROT_READ | PROT_WRITE, MAP_SHARED, fd_cached, (int64_t)cb);
    if ((int64_t)cm < 0 && (int64_t)cm > -4096) {
        ctrl->status = 0x45525232u;
        o_str("S2ERR:CANV\n"); sys_write(1, g_out, g_out_len); return 4;
    }
    uint8_t *canvas = (uint8_t *)cm + co;
    int rc = 0;

    if (magic_seen == S2_V21_MAGIC_V2) {
        /* ================================================================
         * S2V2 Low-RAM Streaming 1-ORF-at-a-Time Engine (~33.6 MiB total!)
         * Fits comfortably inside OM-3 A53's 64 MB Linux RAM (~46 MB free).
         * ================================================================ */
        int mode = (int)ctrl->mode;
        int n_orfs = (ctrl->orf_cnt == 2) ? 2 : 4;
        int split_y = (mode == 1) ? S2_OUT_HX : S2S_SPLIT_Y4;
        size_t top_sz  = ((size_t)split_y * S2_OUT_W * 2u + 4095u) & ~4095u;
        size_t work_sz = 9 * 1024 * 1024 + 128 * 1024; /* 9 MiB work + 128 KiB Core-1 stack */

        uint16_t *top_ram = (uint16_t *)sys_mmap(NULL, top_sz, PROT_READ | PROT_WRITE,
                                                 MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        uint8_t  *work    = (uint8_t *)sys_mmap(NULL, work_sz, PROT_READ | PROT_WRITE,
                                                MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (((int64_t)top_ram < 0 && (int64_t)top_ram > -4096) ||
            ((int64_t)work < 0 && (int64_t)work > -4096)) {
            ctrl->status = 0x45525234u;
            o_str("S2ERR:OOM_INIT"); o_memfree(); o_str("\n");
            sys_write(1, g_out, g_out_len);
            if (!((int64_t)top_ram < 0 && (int64_t)top_ram > -4096)) sys_munmap(top_ram, top_sz);
            if (!((int64_t)work < 0 && (int64_t)work > -4096)) sys_munmap(work, work_sz);
            rc = -15;
            goto cleanup;
        }
        g_thr_stack = work + 9 * 1024 * 1024;

        struct s2_stream_ctx st;
        struct s2_orf_info exif0;
        memset(&exif0, 0, sizeof(exif0));
        int st_inited = 0;
        int k_err = -1;
        uint16_t ori = 1;
        uint16_t orf_wb_r_q8 = 0, orf_wb_b_q8 = 0;
        float bl = (ctrl->black_level >= 64 && ctrl->black_level <= 512) ? (float)ctrl->black_level : 255.0f;
        uint64_t us_rd = 0, us_fuse = 0;

        for (int k = 0; k < n_orfs; k++) {
            k_err = k;
            uint64_t tw0 = now_us();
            uint32_t want = (uint32_t)(k + 1);
            int waited_ms = 0;
            while (ctrl->orf_req != want) {
                if (ctrl->orf_req == 0xFFu) { rc = -10; break; }
                if (waited_ms >= 30000)     { rc = -11; break; }
                sys_sleep_ms(5);
                waited_ms += 5;
            }
            us_rd += (now_us() - tw0);
            if (rc != 0) break;

            uint32_t olen = ctrl->orf_len & 0x7fffffffu;
            if (olen < 16384u || olen > (uint32_t)(S2_ALLOC_BYTES - S2_DNG_HDR)) {
                rc = -12; break;
            }
            uint8_t *stage = canvas + S2_DNG_HDR;
            uint8_t hdr_ram[16384];
            ddr_read_aligned(hdr_ram, stage, sizeof(hdr_ram));

            struct s2_orf_info oi;
            if (s2_orf_parse_hdr(hdr_ram, sizeof(hdr_ram), &oi) < 0 ||
                oi.strip_off >= 8388608u || oi.strip_len < 65536u ||
                oi.strip_off + oi.strip_len > (uint32_t)(S2_ALLOC_BYTES - S2_DNG_HDR) ||
                oi.width < 5000 || oi.width > 5376 ||
                oi.height < 3800 || oi.height > 4000) {
                rc = -13; break;
            }
            if (!st_inited) {
                exif0 = oi;
                ori = oi.orientation;
                orf_wb_r_q8 = oi.wb_r_q8;
                orf_wb_b_q8 = oi.wb_b_q8;
                s2s_init(&st, mode, (int)oi.width, (int)oi.height, bl,
                         (uint16_t *)(canvas + S2_DNG_HDR), top_ram, work,
                         ddr_read_aligned, ddr_write_aligned, a53_set_prog);
                st.spawn_core1 = s2_spawn_c1;
                st.join_core1  = s2_join_c1;
                st.orf_stage   = stage;
                st.orf_len_vol = &ctrl->orf_len;
                st.sleep_ms    = sys_sleep_ms;
                st_inited = 1;
            }

            /* Stream-decode & incrementally Wiener-fuse ORF[k] overlapped with MN fread! */
            uint64_t tf0 = now_us();
            s2s_process_frame(&st, k, stage + oi.strip_off, oi.strip_len);
            us_fuse += (now_us() - tf0);

            /* Ensure MN finished closing ORF[k] (EOF bit 31 set) before acking! */
            int eof_w = 0;
            while ((ctrl->orf_len & 0x80000000u) == 0 && eof_w < 15000) {
                if (ctrl->orf_req == 0xFFu) { rc = -14; break; }
                sys_sleep_ms(1);
                eof_w++;
            }
            if (rc != 0) break;

            __asm__ volatile("dsb sy" ::: "memory");
            ctrl->orf_ack = want;
            __asm__ volatile("dsb sy" ::: "memory");
        }

        if (rc != 0) {
            ctrl->status = 0x45525233u;
            __asm__ volatile("dsb sy" ::: "memory");
            o_str("S2ERR:ORF="); o_i32(rc); o_str(" k="); o_i32(k_err); o_memfree(); o_str("\n");
            sys_write(1, g_out, g_out_len);
            sys_munmap(work, work_sz);
            sys_munmap(top_ram, top_sz);
            goto cleanup;
        }

        /* All ORFs fused! Run 2-core final corner NR + Bayer edge fill + flush */
        uint64_t t_fin0 = now_us();
        s2s_finalize(&st);
        uint32_t ms_fin = (uint32_t)((now_us() - t_fin0) / 1000ULL);

        /* Step A: Encode FULL-RES (up to 28.3 MP!) 2-core streaming stock-color JPEG
         * BEFORE in-place LJPEG! Uses work (~330 KB scratch) + recycled top_ram (16 MiB out)! */
        uint64_t t_jpg0 = now_us();
        uint8_t *jpg_ram = (uint8_t *)top_ram;
        int jpg_w = 0, jpg_h = 0;
        size_t jlen = s2_encode_preview_jpg(
            (const uint16_t *)(canvas + S2_DNG_HDR), st.out_w, st.out_h,
            st.crop_x0, st.crop_y0, st.crop_w, st.crop_h,
            mode, ori, bl, orf_wb_r_q8, orf_wb_b_q8, ctrl->wb_rg_q7, ctrl->wb_bg_q7,
            work, jpg_ram, S2_A53_JPG_MAX, &jpg_w, &jpg_h,
            ddr_read_aligned, s2_spawn_c1, s2_join_c1, &exif0);
        uint32_t ms_jpg = (uint32_t)((now_us() - t_jpg0) / 1000ULL);

        /* Step B: Patch 4 KB DNG header with DefaultCrop + Orientation, then compress 12-bit LJPEG! */
        uint64_t t_lj0 = now_us();
        uint8_t dng_hdr[4096];
        ddr_read_aligned(dng_hdr, canvas, sizeof(dng_hdr));
        s2s_patch_dng_crop_hdr(dng_hdr, st.crop_x0, st.crop_y0, st.crop_w, st.crop_h, ori);

        size_t comp_len = s2_dng_compress_ljpeg_inplace(
            canvas + S2_DNG_HDR, st.out_w, st.out_h, work, ddr_read_aligned, ddr_write_aligned);
        size_t dng_bytes;
        if (comp_len >= 65536u) {
            s2_dng_patch_ljpeg_hdr(dng_hdr, (uint32_t)comp_len);
            dng_bytes = S2_DNG_HDR + comp_len;
        } else {
            dng_bytes = S2_DNG_HDR + (size_t)st.out_w * (size_t)st.out_h * 2u;
        }
        ddr_write_aligned(canvas, dng_hdr, sizeof(dng_hdr));
        dcache_clean_range_el0(canvas, dng_bytes);
        uint32_t ms_lj = (uint32_t)((now_us() - t_lj0) / 1000ULL);

        /* Step C: Dynamically stage full-res JPEG right below S2_CTRL_OFF (56,756,224, 4 KB aligned)! */
        const size_t ctrl_top = 56756224u;
        size_t j_aligned = (jlen + 4095u) & ~4095u;
        uint32_t jpg_off = S2_STRIP_OFF;
        if (jlen > 0 && j_aligned < ctrl_top && dng_bytes <= (ctrl_top - j_aligned)) {
            jpg_off = (uint32_t)(ctrl_top - j_aligned);
            ddr_write_aligned(canvas + jpg_off, jpg_ram, jlen);
            dcache_clean_range_el0(canvas + jpg_off, jlen);
        } else if (jlen > 0 && jlen <= 139264u) {
            jpg_off = S2_STRIP_OFF;
            ddr_write_aligned(canvas + jpg_off, jpg_ram, jlen);
            dcache_clean_range_el0(canvas + jpg_off, jlen);
        } else {
            jlen = 0;
        }

        uint32_t ms = (uint32_t)((now_us() - t0) / 1000ULL);
        for (int i = 0; i < 6; i++) ctrl->align_xy[i] = st.align_xy[i];
        ctrl->base_noise = (uint32_t)(st.base_noise + 0.5f);
        ctrl->a53_ms = ms;
        ctrl->jpg_len = (uint32_t)jlen;
        ctrl->dng_len = (uint32_t)dng_bytes;
        ctrl->jpg_off = jpg_off;
        ctrl->jpg_wh  = ((uint32_t)(jpg_h & 0xffff) << 16) | (uint32_t)(jpg_w & 0xffff);
        __asm__ volatile("dsb sy" ::: "memory");
        ctrl->status = S2_V21_OK;
        __asm__ volatile("dsb sy" ::: "memory");

        o_str("S2OK ms="); o_i32((int32_t)ms);
        o_str(" rd="); o_i32((int32_t)(us_rd / 1000ULL));
        o_str(" f="); o_i32((int32_t)(us_fuse / 1000ULL));
        o_str(" fin="); o_i32((int32_t)ms_fin);
        o_str(" jpg="); o_i32((int32_t)ms_jpg);
        o_str(" lj="); o_i32((int32_t)ms_lj);
        o_str(" dng="); o_i32((int32_t)(dng_bytes / 1024u)); o_str("K");
        o_str(" jsz="); o_i32((int32_t)(jlen / 1024u)); o_str("K ");
        o_i32(jpg_w); o_str("x"); o_i32(jpg_h);
        o_str(" ori="); o_i32((int32_t)ori);
        o_memfree(); o_str("\n");
        sys_write(1, g_out, g_out_len);

        sys_munmap(work, work_sz);
        sys_munmap(top_ram, top_sz);
        goto cleanup;
    }

cleanup:
    sys_munmap(cm, clen);
    sys_close(fd_cached);
    sys_close(fd_sync);
    return rc;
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
