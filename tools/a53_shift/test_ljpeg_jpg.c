#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "s2_jpg_a53.h"
#include "s2_dng_ljpeg.h"

static void sim_rd(void *d, const void *s, size_t n) { memcpy(d, s, n); }
static void sim_wr(void *d, const void *s, size_t n) { memcpy(d, s, n); }

int main(int argc, char **argv) {
    if (argc < 4) return 1;
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror("open"); return 2; }
    fseek(f, 0, SEEK_END);
    size_t sz = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = (uint8_t *)malloc(sz);
    if (fread(buf, 1, sz, f) != sz) { fclose(f); return 3; }
    fclose(f);

    uint8_t *work = (uint8_t *)malloc(9 * 1024 * 1024);
    uint8_t *ycbcr = (uint8_t *)malloc(16 * 1024 * 1024);
    uint8_t *jpg  = (uint8_t *)malloc(S2_A53_JPG_MAX);

    uint16_t ori = (argc >= 5) ? (uint16_t)atoi(argv[4]) : 1;
    uint16_t wbr = (argc >= 6) ? (uint16_t)atoi(argv[5]) : 488;
    uint16_t wbb = (argc >= 7) ? (uint16_t)atoi(argv[6]) : 568;
    int ow = 0, oh = 0;

    struct timespec t0, t1, t2;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    /* Preview JPEG from DefaultCrop (2,2,6040x4672) */
    size_t jlen = s2_encode_preview_jpg(
        (const uint16_t *)(buf + 4096), 6048, 4680,
        2, 2, 6040, 4672, 2, ori, 255.0f, wbr, wbb, 0, 0,
        ycbcr, jpg, S2_A53_JPG_MAX, &ow, &oh, sim_rd, NULL, NULL);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    FILE *fj = fopen(argv[2], "wb");
    fwrite(jpg, 1, jlen, fj);
    fclose(fj);

    /* In-place 12-bit Lossless JPEG DNG compression */
    size_t clen = s2_dng_compress_ljpeg_inplace(buf + 4096, 6048, 4680, work, sim_rd, sim_wr);
    clock_gettime(CLOCK_MONOTONIC, &t2);
    if (clen == 0) { printf("LJPEG aborted!\n"); return 4; }
    s2_dng_patch_ljpeg_hdr(buf, (uint32_t)clen);

    FILE *fd = fopen(argv[3], "wb");
    fwrite(buf, 1, 4096 + clen, fd);
    fclose(fd);

    double jms = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    double lms = (t2.tv_sec - t1.tv_sec) * 1000.0 + (t2.tv_nsec - t1.tv_nsec) / 1e6;
    printf("Preview JPG: %zu B (%.1f KB) %dx%d ori=%u in %.1f ms\n", jlen, jlen / 1024.0, ow, oh, ori, jms);
    printf("LJPEG DNG:   %zu B (%.2f MB, %.2fx ratio) in %.1f ms\n",
           4096 + clen, (4096 + clen) / 1e6, 56613376.0 / (4096 + clen), lms);

    free(jpg); free(work); free(buf);
    return 0;
}
