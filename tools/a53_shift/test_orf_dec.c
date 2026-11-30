#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "s2_orf_decode.h"

int main(int argc, char **argv) {
    if (argc < 3) return 1;
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror("open"); return 2; }
    fseek(f, 0, SEEK_END);
    size_t sz = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = (uint8_t *)malloc(sz);
    if (!buf || fread(buf, 1, sz, f) != sz) { fclose(f); return 2; }
    fclose(f);

    struct s2_orf_info info;
    int rc = s2_orf_parse_hdr(buf, sz, &info);
    if (rc < 0) { printf("hdr err %d\n", rc); return 3; }
    printf("ORF %ux%u strip_off=0x%x strip_len=%u\n", info.width, info.height, info.strip_off, info.strip_len);

    struct s2_orf_dec dec;
    s2_orf_init(&dec, buf + info.strip_off, info.strip_len, (int)info.width, (int)info.height);
    uint16_t *out = (uint16_t *)malloc((size_t)info.width * info.height * 2);

    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (uint32_t r = 0; r < info.height; r++) {
        s2_orf_decode_row(&dec, out + (size_t)r * info.width);
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double ms = (t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    printf("Decoded %ux%u in %.1f ms, row0[:8]=%u %u %u %u %u %u %u %u\n",
        info.width, info.height, ms,
        out[0], out[1], out[2], out[3], out[4], out[5], out[6], out[7]);

    FILE *fo = fopen(argv[2], "wb");
    fwrite(out, 2, (size_t)info.width * info.height, fo);
    fclose(fo);
    free(out); free(buf);
    return 0;
}
