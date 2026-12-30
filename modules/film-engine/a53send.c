/* Tiny 32-bit armhf ISC Port 47 sender (links stock /usr/lib/libisyscomm.so).
 * Reads argv[1] (up to 3960 B) and delivers it to MN CPU 1 with "A53R" header. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct { uint32_t w[6]; } isc_handle_t;
extern int   ISC_alloc_mem(isc_handle_t *h, uint32_t size);
extern int   ISC_free_mem(isc_handle_t *h);
extern void *ISC_attach_mem(isc_handle_t *h);
extern int   ISC_detach_mem(isc_handle_t *h);
extern int   ISC_send_timeout(int node, int port, void *buf, uint32_t size, uint32_t timeout);
extern int   ISC_dcache_clean_range(void *addr, uint32_t size);

int main(int argc, char **argv) {
    const char *path = (argc >= 2) ? argv[1] : "/tmp/rep64.txt";
    char buf[3960];
    size_t n = 0;
    FILE *f = fopen(path, "rb");
    if (f) {
        n = fread(buf, 1, sizeof(buf) - 1, f);
        fclose(f);
    }
    if (n == 0) {
        const char *err = "ERR: /tmp/rep64.txt empty or missing\n";
        n = strlen(err);
        memcpy(buf, err, n);
    }
    buf[n] = '\0';

    isc_handle_t h;
    memset(&h, 0, sizeof(h));
    if (ISC_alloc_mem(&h, 4096) < 0) return 1;
    uint8_t *p = (uint8_t *)ISC_attach_mem(&h);
    if (!p || ((intptr_t)p < 0 && (intptr_t)p >= -7)) { ISC_free_mem(&h); return 2; }

    *(uint32_t *)(p + 0)  = 0x52333541u; /* "A53R" */
    *(uint32_t *)(p + 4)  = (uint32_t)n;
    *(uint32_t *)(p + 8)  = 0;
    *(uint32_t *)(p + 12) = 0;
    memcpy(p + 16, buf, n);
    ISC_dcache_clean_range(p, 4096);
    ISC_detach_mem(&h);
    ISC_send_timeout(1, 47, &h, 24, 0); /* Node 1 = MN CPU 1! */
    return 0;
}
