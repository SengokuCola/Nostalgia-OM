/* OM-3 quartz date back, for the developed 5184x3888 full-range JPEG planes.
 * No frame buffer or shared mutable state. Each worker touches only its strip. */
#ifndef A53_DATE_BACK_H
#define A53_DATE_BACK_H

static int date_back_valid(const char *dt) {
    static const uint8_t days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    for (int i = 0; i < 10; ++i) {
        if (i == 4 || i == 7) {
            if (dt[i] != ':') return 0;
        } else if (dt[i] < '0' || dt[i] > '9') return 0;
    }
    int year = 1000*(dt[0]-'0') + 100*(dt[1]-'0') + 10*(dt[2]-'0') + dt[3]-'0';
    int m = 10*(dt[5]-'0') + dt[6]-'0', d = 10*(dt[8]-'0') + dt[9]-'0';
    int leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    return year && m >= 1 && m <= 12 && d >= 1 && d <= days[m-1] + (m == 2 && leap);
}

/* Quarter-pixel distance to a luminous segment. Approximate round end caps
 * with a slightly bevelled octagon, as in a segmented LCD aperture. */
static inline int date_back_dist(int x, int y) {
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    return x > y ? x + (3*y >> 3) : y + (3*x >> 3);
}

static inline int date_back_radius(int x, int y, unsigned mask) {
    /* A five-degree lean, with all apertures on the same baseline. */
    int u = 4*(x - 36) + (y - 68)/3, v = 4*(y - 68);
    int a = u < 0 ? -u : u, b = v < 0 ? -v : v;
    int d = 128;
    if (mask == 128) return date_back_dist(a, __builtin_abs(v + 224) - 48);
    /* The nearest of the three horizontal bars is the only one in range. */
    if (mask & (y < 34 ? 1 : y < 102 ? 64 : 8))
        d = date_back_dist(a - 4*25, b < 136 ? b : __builtin_abs(b - 4*68));
    int side = __builtin_abs(a - 4*36);
    if (mask & (u < 0 ? 32 : 2)) {
        int top = date_back_dist(side, __builtin_abs(v + 136) - 4*23);
        if (top < d) d = top;
    }
    if (mask & (u < 0 ? 16 : 4)) {
        int bottom = date_back_dist(side, __builtin_abs(v - 136) - 4*23);
        if (bottom < d) d = bottom;
    }
    return d;
}

static inline int date_back_clip(int v) {
    return v < 0 ? 0 : v > 255 ? 255 : v;
}

/* Apply one secondary exposure in the remaining headroom of each dye layer.
 * Red diffuses further through the film base than the hot amber core. */
static void date_back_strip(uint8_t *yy, uint8_t *cb, uint8_t *cr, int y,
                            const char *dt, unsigned ori) {
    static const uint8_t light[][3] = {
        {252,159,49}, {252,157,48}, {251,152,45}, {249,143,41},
        {245,130,35}, {236,111,28}, {218,89,21},  {191,66,15},
        {155,46,10},  {116,31,7},   {84,20,5},    {61,13,3},
        {46,9,2},     {36,6,1},     {29,4,1},     {24,3,1},
        {20,2,0},     {17,2,0},     {14,1,0},     {12,1,0},
        {10,1,0},     {8,1,0},      {7,0,0},      {6,0,0},
        {5,0,0},      {4,0,0},      {3,0,0},      {2,0,0},
        {2,0,0},      {1,0,0},      {1,0,0},      {0,0,0}
    };
    static const uint8_t digits[] = {63,6,91,79,102,109,125,7,127,111};
    static const uint8_t chars[] = {0,2,3,5,6,8,9};
    /* EXIF 6/8 swap the displayed axes. Clip *before* evaluating the glyphs. */
    int portrait = ori == 6 || ori == 8;
    int flip_x = ori == 3 || ori == 8, flip_y = ori == 3 || ori == 6;
    int w = portrait ? OUT_H : OUT_W, h = portrait ? OUT_W : OUT_H;
    int start = flip_y ? OUT_H - y - STRIP_H : y;
    int left = portrait ? start : 0, right = portrait ? start + STRIP_H : w;
    int top = portrait ? 0 : start, bottom = portrait ? h : start + STRIP_H;
    if (w < 1100 || h < 400 || right <= w - 1100 || left >= w - 180 ||
        bottom <= h - 360 || top >= h - 140 || !date_back_valid(dt)) return;

    for (int i = 0; i < 7; ++i) {
        /* 'YY MM DD. Extra pitch between pairs and a narrow year mark. */
        int ox = w - 296 - 108*(6-i) - 56*((6-i)/2), oy = h - 320;
        if (i == 0) ox += 90;
        unsigned mask = i ? digits[dt[chars[i]] - '0'] : 128;
        int u0 = ox - 42 > left ? ox - 42 : left;
        int u1 = ox + 114 < right ? ox + 114 : right;
        int v0 = oy - 32 > top ? oy - 32 : top;
        int v1 = oy + 168 < bottom ? oy + 168 : bottom;
        for (int v = v0; v < v1; v += 2) for (int u = u0; u < u1; u += 2) {
            int sx = portrait ? v : u, sy = portrait ? u : v;
            if (flip_x) sx = OUT_W - 2 - sx;
            if (flip_y) sy = OUT_H - 2 - sy;
            int ci = ((sy - y)/2)*(OUT_W/2) + sx/2;
            int b = cb[ci] - 128, r = cr[ci] - 128;
            int db = 0, dr = 0;
            for (int k = 0; k < 4; ++k) {
                int dx = (k & 1) ^ flip_x, dy = (k >> 1) ^ flip_y;
                int x0 = u - ox + (portrait ? dy : dx);
                int y0 = v - oy + (portrait ? dx : dy);
                int d = date_back_radius(x0, y0, mask);
                if (d >= 124) continue;
                /* Deterministic exposure grain. Interpolate the optical
                 * falloff so the sloping bars have no staircase edges. */
                uint32_t hash = (uint32_t)(sx + (k & 1)) * 0x9e3779b9u +
                                (uint32_t)(sy + (k >> 1)) * 0x85ebca6bu;
                hash = (hash ^ (hash >> 16)) * 0x7feb352du;
                int gain = 230 + (int)(hash >> 27) + (int)((hash >> 15) & 15);
                uint8_t *p = yy + (sy - y + (k >> 1))*OUT_W + sx + (k & 1);
                int room[3] = {255 - *p - ((359*r + 128) >> 8),
                               255 - *p + ((88*b + 183*r + 128) >> 8),
                               255 - *p - ((454*b + 128) >> 8)};
                /* The weaker green and blue components roll off sooner on
                 * lighter prints. A blank white highlight still stays white. */
                room[1] = (room[1] * (256 - *p/2) + 128) >> 8;
                room[2] = (room[2] * (256 - 3*(*p)/4) + 128) >> 8;
                for (int c = 0; c < 3; ++c) {
                    int e = (4 - (d & 3))*light[d >> 2][c] + (d & 3)*light[(d >> 2)+1][c];
                    room[c] = (date_back_clip(room[c])*date_back_clip((e*gain+512)>>10)+128)>>8;
                }
                int luma = 77*room[0] + 150*room[1] + 29*room[2];
                *p = (uint8_t)date_back_clip(*p + ((luma + 128)>>8));
                db += 128*room[2] - 43*room[0] - 85*room[1];
                dr += 128*room[0] - 107*room[1] - 21*room[2];
            }
            cb[ci] = (uint8_t)date_back_clip(cb[ci] + ((db+512)>>10));
            cr[ci] = (uint8_t)date_back_clip(cr[ci] + ((dr+512)>>10));
        }
    }
}
#endif
