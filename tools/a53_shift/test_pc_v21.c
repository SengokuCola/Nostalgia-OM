#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "s2_v21_core.h"

static uint64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000ULL);
}

int main(int argc, char **argv) {
    if (argc < 4) {
        fprintf(stderr, "Usage: %s <raw4_dir> <w> <h> <out_raw16>\n", argv[0]);
        return 1;
    }
    const char *dir = argv[1];
    int W = atoi(argv[2]), H = atoi(argv[3]);
    const char *out_path = argv[4];

    uint16_t *frames[4];
    for (int i = 0; i < 4; i++) {
        char path[256];
        snprintf(path, sizeof(path), "%s/f%d.raw16", dir, i);
        FILE *fp = fopen(path, "rb");
        if (!fp) { perror(path); return 2; }
        frames[i] = (uint16_t *)malloc((size_t)W * H * 2);
        if (fread(frames[i], 2, (size_t)W * H, fp) != (size_t)W * H) {
            fprintf(stderr, "short read %s\n", path); return 3;
        }
        fclose(fp);
    }

    uint16_t *out = (uint16_t *)calloc((size_t)S2_OUT_W * S2_OUT_H4, 2);
    size_t scratch_sz = 32 * 1024 * 1024;
    uint8_t *scratch = (uint8_t *)malloc(scratch_sz);

    struct s2_v21_ctx ctx;
    memset(&ctx, 0, sizeof(ctx));
    for (int i = 0; i < 4; i++) {
        ctx.raw16[i] = frames[i];
        ctx.slot_rows[i] = H;
        ctx.slot_y0[i] = 0;
    }
    ctx.raw_w = W; ctx.raw_h = H;
    ctx.mode = 2;
    ctx.out_w = S2_OUT_W; ctx.out_h = S2_OUT_H4;
    ctx.bl = 255.0f;
    ctx.out_u16 = out;
    ctx.scratch = scratch;
    ctx.scratch_sz = scratch_sz;

    uint64_t t0 = now_ms();
    int rc = s2_v21_run(&ctx);
    uint64_t dt = now_ms() - t0;

    printf("s2_v21_run rc=%d time=%llums align=F1(%+d,%+d) F2(%+d,%+d) F3(%+d,%+d) base_noise=%u\n",
           rc, (unsigned long long)dt,
           ctx.align_xy[0], ctx.align_xy[1],
           ctx.align_xy[2], ctx.align_xy[3],
           ctx.align_xy[4], ctx.align_xy[5],
           ctx.base_noise);
    printf("gains F1=(%.4f,%.4f,%.4f,%.4f) F2=(%.4f,%.4f,%.4f,%.4f) F3=(%.4f,%.4f,%.4f,%.4f)\n",
           ctx.gains[1][0], ctx.gains[1][1], ctx.gains[1][2], ctx.gains[1][3],
           ctx.gains[2][0], ctx.gains[2][1], ctx.gains[2][2], ctx.gains[2][3],
           ctx.gains[3][0], ctx.gains[3][1], ctx.gains[3][2], ctx.gains[3][3]);

    FILE *ofp = fopen(out_path, "wb");
    fwrite(out, 2, (size_t)S2_OUT_W * S2_OUT_H4, ofp);
    fclose(ofp);
    return rc;
}
