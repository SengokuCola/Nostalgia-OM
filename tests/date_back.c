/* Host test, no camera toolchain or RAW fixture needed.
 * cc -std=c11 -O2 -Wall -Wextra -Werror tests/date_back.c -o date_back_test
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OUT_W 5184
#define OUT_H 3888
#define STRIP_H 16
#include "../modules/film-engine/date_back.h"

enum { N = STRIP_H * OUT_W, PAD = 64 };
static uint8_t yy[N + 2*PAD], cb[N/4 + 2*PAD], cr[N/4 + 2*PAD];
static uint8_t reference[220][920];
static const char today[] = "2026:12:14 22:45:49";

/* Return the total added luminance. On a neutral background every exposed
 * chroma sample should shift towards amber, never towards blue or green. */
static unsigned render(int ori, int grey, const char *dt, int reverse) {
    int portrait = ori == 6 || ori == 8;
    int w = portrait ? OUT_H : OUT_W, h = portrait ? OUT_W : OUT_H;
    unsigned light = 0, amber = 0;
    for (int i = 0; i < OUT_H; i += STRIP_H) {
        int y = reverse ? OUT_H - STRIP_H - i : i;
        memset(yy, grey, sizeof yy);
        memset(cb, 128, sizeof cb);
        memset(cr, 128, sizeof cr);
        date_back_strip(yy+PAD, cb+PAD, cr+PAD, y, dt, ori);
        for (int k = 0; k < PAD; ++k) {
            assert(yy[k] == grey && yy[PAD+N+k] == grey);
            assert(cb[k] == 128 && cb[PAD+N/4+k] == 128);
            assert(cr[k] == 128 && cr[PAD+N/4+k] == 128);
        }
        for (int k = 0; k < N; ++k) {
            int x = k % OUT_W, row = k / OUT_W;
            int c = PAD + (row/2)*(OUT_W/2) + x/2;
            int delta = yy[PAD+k] - grey;
            assert(delta >= 0 && cb[c] <= 128 && cr[c] >= 128);
            light += delta;
            amber += cr[c] - cb[c];
            /* Map the sensor pixel into the upright photograph. */
            int u = ori == 3 || ori == 8 ? OUT_W - 1 - x : x;
            int v = ori == 3 || ori == 6 ? OUT_H - 1 - (y+row) : y+row;
            int a = (portrait ? v : u) - (w-1100);
            int b = (portrait ? u : v) - (h-360);
            if ((unsigned)a >= 920 || (unsigned)b >= 220) {
                assert(!delta && cb[c] == 128 && cr[c] == 128);
            } else if (grey == 32 && dt == today) {
                /* Reordering strips must be bit-exact. Rotating changes
                 * the location of sensor grain but preserves every bar. */
                if (ori == 1 && !reverse) reference[b][a] = delta;
                else assert(abs(reference[b][a] - delta) <= (ori == 1 ? 0 : 30));
            }
        }
    }
    assert(light ? amber > light/2 : amber == 0);
    return light;
}

int main(void) {
    assert(date_back_valid("2000:02:29") && date_back_valid("2024:02:29"));
    assert(!date_back_valid("2100:02:29") && !date_back_valid("2026:04:31"));
    assert(!date_back_valid("2026:13:01") && !date_back_valid("2026:00:01"));
    assert(!date_back_valid("2026:12:00") && !date_back_valid("0000:00:00"));
    assert(!date_back_valid("2026-12-14") && !date_back_valid("2026:0x:12"));
    assert(!date_back_valid("") && !date_back_valid("2026:12"));

    unsigned dark = render(1, 32, today, 0);
    /* '26 12 14. The opening 2 has a top bar and no upper left bar.
     * The final 4 has a middle bar and no top or bottom bar. */
    assert(reference[45][119] > 80);
    assert(reference[40][188] > 80 && reference[74][155] == 0);
    assert(reference[108][840] > 80 && !reference[40][840] && !reference[176][840]);
    assert(dark > 0 && render(1, 32, today, 1) == dark);
    assert(render(3, 32, today, 0) && render(6, 32, today, 0) && render(8, 32, today, 0));
    unsigned mid = render(1, 128, today, 0);
    assert(mid > 0 && mid < dark);
    assert(!render(1, 255, today, 0));
    assert(!render(6, 32, "2026:02:29", 0));
    puts("Date back checks passed.");
    return 0;
}
