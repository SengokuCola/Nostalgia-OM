#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "s2_v21_core.h"

static void prog_cb(uint32_t p) { (void)p; }

int main(int argc, char **argv) {
    if (argc < 5) { printf("usage: %s f0.orf f1.orf f2.orf f3.orf\n", argv[0]); return 1; }
    uint8_t *files[4] = {0};
    struct s2_orf_info info[4];
    for (int i = 0; i < 4; i++) {
        FILE *f = fopen(argv[i + 1], "rb");
        if (!f) { perror(argv[i + 1]); return 2; }
        fseek(f, 0, SEEK_END);
        size_t sz = (size_t)ftell(f);
        fseek(f, 0, SEEK_SET);
        files[i] = (uint8_t *)malloc(sz);
        if (fread(files[i], 1, sz, f) != sz) { fclose(f); return 3; }
        fclose(f);
        int rc = s2_orf_parse_hdr(files[i], sz, &info[i]);
        if (rc < 0) { printf("parse err %d on %s\n", rc, argv[i + 1]); return 4; }
    }

    size_t scratch_sz = 16 * 1024 * 1024;
    uint8_t *scratch = (uint8_t *)malloc(scratch_sz);
    uint16_t *out = (uint16_t *)malloc((size_t)S2_OUT_W * S2_OUT_H4 * 2);

    struct s2_v21_ctx ctx;
    memset(&ctx, 0, sizeof(ctx));
    for (int i = 0; i < 4; i++) {
        ctx.orf_strip[i] = files[i] + info[i].strip_off;
        ctx.orf_len[i]   = info[i].strip_len;
        ctx.slot_rows[i] = (int)info[i].height;
        ctx.slot_y0[i]   = 0;
    }
    ctx.raw_w = (int)info[0].width;
    ctx.raw_h = (int)info[0].height;
    ctx.mode  = 2;
    ctx.out_w = S2_OUT_W;
    ctx.out_h = S2_OUT_H4;
    ctx.bl    = 255.0f;
    ctx.out_u16 = out;
    ctx.scratch = scratch;
    ctx.scratch_sz = scratch_sz;
    ctx.set_prog = prog_cb;

    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    int rc = s2_v21_run(&ctx);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double ms = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;

    printf("ORF-Stream V21 rc=%d time=%.1f ms\n", rc, ms);
    printf("Align: F1=(%+d,%+d) F2=(%+d,%+d) F3=(%+d,%+d) bn=%u\n",
           ctx.align_xy[0], ctx.align_xy[1], ctx.align_xy[2], ctx.align_xy[3],
           ctx.align_xy[4], ctx.align_xy[5], ctx.base_noise);
    for (int i = 1; i < 4; i++) {
        printf("Gains F%d: R=%.4f Gr=%.4f Gb=%.4f B=%.4f\n", i,
               ctx.gains[i][0], ctx.gains[i][1], ctx.gains[i][2], ctx.gains[i][3]);
    }
    printf("Center 4px: %u %u %u %u\n",
           out[2340 * S2_OUT_W + 3024], out[2340 * S2_OUT_W + 3025],
           out[2341 * S2_OUT_W + 3024], out[2341 * S2_OUT_W + 3025]);

    free(out); free(scratch);
    for (int i = 0; i < 4; i++) free(files[i]);
    return rc;
}
