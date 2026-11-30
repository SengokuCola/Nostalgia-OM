#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "s2_v21_stream.h"

static void sim_ddr_rd(void *dst, const void *src, size_t len) { memcpy(dst, src, len); }
static void sim_ddr_wr(void *dst, const void *src, size_t len) { memcpy(dst, src, len); }
static void sim_prog(uint32_t p) { (void)p; }

int main(int argc, char **argv) {
    if (argc < 5) return 1;
    uint8_t *ddr = (uint8_t *)calloc(1, (size_t)S2_OUT_W * S2_OUT_H4 * 2u);
    uint16_t *top_ram = (uint16_t *)malloc((size_t)S2S_SPLIT_Y4 * S2_OUT_W * 2u);
    uint8_t *work = (uint8_t *)malloc(9 * 1024 * 1024);

    struct s2_stream_ctx st;
    int inited = 0;

    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);

    for (int k = 0; k < 4; k++) {
        /* Simulate MN fread() overwriting canvas+4096..+olen! */
        FILE *f = fopen(argv[k + 1], "rb");
        if (!f) { perror(argv[k + 1]); return 2; }
        fseek(f, 0, SEEK_END);
        size_t sz = (size_t)ftell(f);
        fseek(f, 0, SEEK_SET);
        if (sz > (size_t)S2S_SPLIT_Y4 * S2_OUT_W * 2u) { printf("ORF too big %zu\n", sz); return 3; }
        if (fread(ddr, 1, sz, f) != sz) { fclose(f); return 4; }
        fclose(f);

        struct s2_orf_info oi;
        if (s2_orf_parse_hdr(ddr, 4096, &oi) < 0) return 5;
        if (!inited) {
            s2s_init(&st, 2, (int)oi.width, (int)oi.height, 255.0f,
                     (uint16_t *)ddr, top_ram, work, sim_ddr_rd, sim_ddr_wr, sim_prog);
            inited = 1;
        }
        s2s_process_frame(&st, k, ddr + oi.strip_off, oi.strip_len);
    }
    s2s_finalize(&st);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double ms = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;

    uint16_t *out = (uint16_t *)ddr;
    /* Verify zero top-4-bit weight leaks anywhere in all 28.3M pixels! */
    int bad_hi = 0;
    for (size_t i = 0; i < (size_t)S2_OUT_W * S2_OUT_H4; i++) {
        if (out[i] > 4095) bad_hi++;
    }
    printf("LowRAM-Stream rc=0 time=%.1f ms bad_hi=%d\n", ms, bad_hi);
    printf("Align: F1=(%+d,%+d) F2=(%+d,%+d) F3=(%+d,%+d) bn=%.1f\n",
           st.align_xy[0], st.align_xy[1], st.align_xy[2], st.align_xy[3],
           st.align_xy[4], st.align_xy[5], st.base_noise);
    printf("Center 4px: %u %u %u %u\n",
           out[2340 * S2_OUT_W + 3024], out[2340 * S2_OUT_W + 3025],
           out[2341 * S2_OUT_W + 3024], out[2341 * S2_OUT_W + 3025]);

    free(work); free(top_ram); free(ddr);
    return bad_hi ? 9 : 0;
}
