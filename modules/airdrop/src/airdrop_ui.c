#define _GNU_SOURCE
#define _FILE_OFFSET_BITS 64
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/mman.h>
#ifndef HOST_SELFTEST
#include <pthread.h>
#include <signal.h>
#include <sys/mount.h>
#include <sys/syscall.h>
#endif

#include "airdrop_ipc.h"
#include "airdrop_gfx.h"
#include "tiny_jpeg.h"
/* Low-resolution FileIcon only. Original photos are streamed unchanged. */
#define AD_ICON_SAMPLES 5000
#include "tiny_jp2.h"
#include "airdrop_net.h"
#ifndef HOST_SELFTEST
#include "stats/report.h"
#endif

/* ==================== Thumbnail Cache (up to 96 decoded RGB thumbs in RAM) ==================== */
#define THUMB_CACHE_SZ 96
struct thumb_slot {
    int photo_idx;
    int w, h;
    int orient;
    uint8_t *rgb;
    uint8_t *raw_jpg;  /* kept for fallback */
    size_t   raw_len;
    int      failed;
};
static struct thumb_slot g_tcache[THUMB_CACHE_SZ];
static int g_tcache_rr = 0;

static struct thumb_slot *tcache_find(int photo_idx) {
    for (int i = 0; i < THUMB_CACHE_SZ; i++)
        if (g_tcache[i].photo_idx == photo_idx) return &g_tcache[i];
    return NULL;
}

static void tcache_init(void) {
    for (int i = 0; i < THUMB_CACHE_SZ; i++) g_tcache[i].photo_idx = -1;
}

static struct thumb_slot *tcache_alloc(int photo_idx) {
    struct thumb_slot *s = tcache_find(photo_idx);
    if (s) return s;
    s = &g_tcache[g_tcache_rr];
    g_tcache_rr = (g_tcache_rr + 1) % THUMB_CACHE_SZ;
    if (s->rgb) { free(s->rgb); s->rgb = NULL; }
    if (s->raw_jpg) { free(s->raw_jpg); s->raw_jpg = NULL; }
    s->photo_idx = photo_idx; s->w = 0; s->h = 0; s->orient = 1; s->raw_len = 0; s->failed = 0;
    return s;
}

/* Build genuine ISO/IEC 15444-1 JPEG 2000 (.jp2) FileIcon (with EXIF Orientation rotation!)
 * required by iOS / iPadOS / macOS sharingd to render the live photo preview in /Ask! */
static size_t build_photo_jp2_icon(int photo_idx, const uint8_t *ram_jpg, size_t ram_len,
                                   uint8_t *jp2_out, size_t jp2_cap) {
    const uint8_t *rgb = NULL;
    uint8_t *dec_rgb = NULL, *rot_rgb = NULL;
    int w = 0, h = 0, orient = 1;
    size_t scan_len = (ram_len < 65536u) ? ram_len : 65536u;

    if (ram_jpg && scan_len > 64) {
        orient = find_exif_orientation(ram_jpg, scan_len);
    }
    struct thumb_slot *ts = (photo_idx >= 0) ? tcache_find(photo_idx) : NULL;
    if (ts && ts->rgb && ts->w > 8 && ts->h > 8) {
        rgb = ts->rgb;
        w   = ts->w;
        h   = ts->h;
        if (!ram_jpg && ts->orient >= 1) orient = ts->orient;
    } else if (ram_jpg && scan_len > 64) {
        size_t tlen = 0;
        const uint8_t *tptr = find_exif_thumbnail(ram_jpg, scan_len, &tlen);
        if (tptr && tlen >= 64 && tj_decode_rgb(tptr, tlen, &w, &h, &dec_rgb) == 0) {
            rgb = dec_rgb;
        }
    }
    if (!rgb || w <= 8 || h <= 8) {
        if (dec_rgb) free(dec_rgb);
        return 0;
    }
    int rw = w, rh = h;
    rot_rgb = rgb_rotate_exif(rgb, w, h, orient, &rw, &rh);
    size_t jp2_len = jp2_encode_rgb_icon(rot_rgb ? rot_rgb : rgb, rw, rh, jp2_out, jp2_cap);
    if (rot_rgb) free(rot_rgb);
    if (dec_rgb) free(dec_rgb);
    return jp2_len;
}

/* ==================== App UI State (OM-3 Playback Multi-Zoom Grid) ====================
 * Zoom levels (Rear Dial zooms in/out, Front Dial & D-pad scroll — exact OM-3 Playback!):
 *   zoom = 0 : 1 x 1 (Single full-frame 4:3 preview)
 *   zoom = 1 : 3 x 2 (6 photos / page)
 *   zoom = 2 : 4 x 3 (12 photos / page — DEFAULT!)
 *   zoom = 3 : 5 x 4 (20 photos / page)
 * ===================================================================================== */
#define ZOOM_LEVELS  4
#define DEFAULT_ZOOM 2

struct zoom_spec { int cols, rows, cw, ch, gx, gy, x0, y0; const char *label; };
static const struct zoom_spec ZOOM_TAB[ZOOM_LEVELS] = {
    { 1, 1, 600, 450,  0,  0, 100,  75, "1×1" },
    { 3, 2, 244, 183, 16, 22,  18, 105, "3×2" },
    { 4, 3, 184, 138, 12, 13,  14,  80, "4×3" },
    { 5, 4, 144, 108, 10,  8,  17,  72, "5×4" },
};

struct ui_state {
    int photo_count;
    const struct airdrop_photo_entry *photos;
    int cursor;                          /* 0 .. photo_count-1 */
    int zoom;                            /* 0..3 (default 2 = 4x3) */
    int sel_order[AD_MAX_PHOTOS];        /* 0 = unselected, 1..N = selection rank */
    int sel_count;
    int modal_open;                      /* 0 = gallery, 1 = transfer overlay */
    struct ad_progress prog;
    int net_ready,exiting56;
};

static inline int ui_cols(const struct ui_state *st) { return ZOOM_TAB[st->zoom].cols; }
static inline int ui_per_page(const struct ui_state *st) { return ZOOM_TAB[st->zoom].cols * ZOOM_TAB[st->zoom].rows; }

static void ui_toggle_select(struct ui_state *st, int idx) {
    if (idx < 0 || idx >= st->photo_count) return;
    int old = st->sel_order[idx];
    if (old > 0) {
        st->sel_order[idx] = 0;
        for (int i = 0; i < st->photo_count; i++)
            if (st->sel_order[i] > old) st->sel_order[i]--;
        st->sel_count--;
    } else if (st->sel_count < 64) {
        st->sel_order[idx] = ++st->sel_count;
    }
}

static void ui_clear_or_select_page(struct ui_state *st) {
    if (st->sel_count > 0) {
        memset(st->sel_order, 0, sizeof(st->sel_order));
        st->sel_count = 0;
    } else {
        int pp = ui_per_page(st);
        int page0 = (st->cursor / pp) * pp;
        for (int i = page0; i < page0 + pp && i < st->photo_count; i++)
            ui_toggle_select(st, i);
    }
}

/* ==================== Minimalist OM-3 Native Camera UI Renderer (800x600) ====================
 * Pure OM SYSTEM OM-3 Playback / Menu minimalism:
 *   - Matte black (#080808), razor-thin 1px hairlines (#202020), OM Amber-Gold (#EDA000) accent
 *   - 100% pure 4:3 photo grid: NO icons, NO card chrome, NO empty checkboxes, NO per-card footers
 *   - Focused filename subtly shown in top bar; bottom bar uses 4 clean OM-3 hardware keycaps
 * ============================================================================================ */
#define OM_GOLD_R 237
#define OM_GOLD_G 160
#define OM_GOLD_B 0

/* Authentic OM-3 hardware keycap badge ([OK], [INFO], [DEL], [MENU]) + crisp 22px action word */
static int gfx_om_keycap(int x, int y, const char *key_txt, const char *act_txt, int highlight_gold) {
    int kw = gfx_text_width(key_txt, 0) + 16;
    uint8_t br = highlight_gold ? OM_GOLD_R : 218;
    uint8_t bg = highlight_gold ? OM_GOLD_G : 218;
    uint8_t bb = highlight_gold ? OM_GOLD_B : 218;
    gfx_fill_rrect(x, y + 2, kw, 25, 2, br, bg, bb);
    int tw = gfx_text_width(key_txt, 0);
    gfx_text(x + (kw - tw) / 2, y, key_txt, 0, 10, 10, 10);
    if (act_txt && act_txt[0]) {
        uint8_t tr = highlight_gold ? 244 : 196;
        uint8_t tg = highlight_gold ? 244 : 196;
        uint8_t tb = highlight_gold ? 244 : 196;
        gfx_text(x + kw + 9, y, act_txt, 0, tr, tg, tb);
        return kw + 9 + gfx_text_width(act_txt, 0);
    }
    return kw;
}

static const char speed_label[] = "提速建议";
static const char speed_tip[] = "关闭联网应用或在控制中心断开 Wi-Fi";

static void ui_render_dialog(const struct ad_progress *prog,int exiting56) {
    int mw = 536, mh = 220;
    int mx = (UI_W - mw) / 2, my = (UI_H - mh) / 2;
    int hint = prog->stage == AD_ST_UPLOAD && prog->slow_hint && !exiting56;

    uint8_t ac_r = OM_GOLD_R, ac_g = OM_GOLD_G, ac_b = OM_GOLD_B;
    if (prog->stage == AD_ST_DONE) { ac_r = 76; ac_g = 182; ac_b = 96; }
    else if (prog->stage >= AD_ST_DECLINED) { ac_r = 210; ac_g = 72; ac_b = 72; }

    gfx_fill_rect(mx, my, mw, mh, 18, 18, 18);
    gfx_stroke_rect(mx, my, mw, mh, 1, 62, 62, 62);
    gfx_fill_rect(mx + 1, my + 1, mw - 2, 2, ac_r, ac_g, ac_b);

    const char *title = "无线传送";
    if (prog->stage == AD_ST_WAKE) title = "搜索设备";
    else if (prog->stage == AD_ST_CONNECT) title = "正在连接";
    else if (prog->stage == AD_ST_ASKING) title = "等待接受";
    else if (prog->stage == AD_ST_UPLOAD) title = "正在发送";
    else if (prog->stage == AD_ST_DONE) title = "发送完成";
    else if (prog->stage == AD_ST_DECLINED) title = "已拒绝";
    else if (prog->stage == AD_ST_ERR) title = "连接中断";

    gfx_text(mx + 24, my + 14, title, 1, 244, 244, 244);
    if (prog->peer_name[0]) {
        int title_w = gfx_text_width(title, 1);
        int max_pw = mw - 48 - title_w - 20;
        char pfit[128];
        int nw = gfx_fit_text(prog->peer_name, 0, max_pw, pfit, sizeof(pfit));
        if (nw > 0) gfx_text(mx + mw - nw - 24, my + 19, pfit, 0, 148, 148, 148);
    }

    gfx_text_clip(mx + 24, my + (hint ? 50 : 64), prog->detail, 0, mw - 48, 208, 208, 208);

    /* Razor-slim 7px linear progress bar */
    int bx = mx + 24, by = my + (hint ? 86 : 110), bw = mw - 48, bh = 7;
    gfx_fill_rect(bx, by, bw, bh, 8, 8, 8);
    gfx_stroke_rect(bx, by, bw, bh, 1, 56, 56, 56);
    int pct = 0;
    if (prog->stage == AD_ST_DONE) pct = 100;
    else if (prog->stage == AD_ST_UPLOAD && prog->bytes_total > 0)
        pct = (int)((prog->bytes_sent * 100ULL) / prog->bytes_total);
    else if (prog->stage == AD_ST_ASKING) pct = 18;
    else if (prog->stage == AD_ST_CONNECT) pct = 10;
    else if (prog->stage == AD_ST_WAKE) pct = 5;
    if (pct > 100) pct = 100;
    int fill_w = ((bw - 2) * pct) / 100;
    if (fill_w >= 2) gfx_fill_rect(bx + 1, by + 1, fill_w, bh - 2, ac_r, ac_g, ac_b);

    char lstat[64], rstat_s[32];
    rstat_s[0] = 0;
    if (prog->stage == AD_ST_UPLOAD) {
        snprintf(lstat, sizeof(lstat), "%.1f / %.1f MB",
                 (double)prog->bytes_sent / 1048576.0,
                 (double)prog->bytes_total / 1048576.0);
        snprintf(rstat_s, sizeof(rstat_s), "%u KB/s", (unsigned)prog->kbps);
    } else {
        snprintf(lstat, sizeof(lstat), "%d 张  ·  %.1f MB",
                 prog->total_files, (double)prog->bytes_total / 1048576.0);
        if (prog->stage == AD_ST_DONE) {
            if (prog->avg_kbps)
                snprintf(rstat_s, sizeof(rstat_s), "%u KB/s  ·  100%%", (unsigned)prog->avg_kbps);
            else strcpy(rstat_s, "100%");
        }
    }
    if (prog->stage==AD_ST_ERR && prog->error_summary[0])
        gfx_text_clip(bx, by + 15, prog->error_summary, 0, bw, 218, 218, 218);
    else gfx_text(bx, by + 15, lstat, 0, 148, 148, 148);
    if (rstat_s[0]) {
        int rsw = gfx_text_width(rstat_s, 0);
        gfx_text(bx + bw - rsw, by + 15, rstat_s, 0, 218, 218, 218);
    }

    if (hint) {
        int x = bx + gfx_text_width(speed_label, 0) + 16;
        gfx_text(bx, my + 133, speed_label, 0, 255, 183, 51);
        gfx_text(x, my + 133, speed_tip, 0, 235, 235, 235);
    }
    if (exiting56) {
        const char *text="正在退出...";
        gfx_text(mx+(mw-gfx_text_width(text,0))/2,my+170,text,0,218,218,218);
    } else if (prog->stage >= AD_ST_DONE) {
        int w1 = gfx_text_width("OK", 0)   + 16 + 9 + gfx_text_width("继续", 0);
        char timer[32];
        const char *exit_text="退出";
        if(prog->stage==AD_ST_DONE){
            snprintf(timer,sizeof timer,"%s (%us)",exit_text,prog->countdown46);
            exit_text=timer;
        }
        int w2 = gfx_text_width("MENU", 0) + 16 + 9 + gfx_text_width(exit_text, 0);
        int fx = mx + (mw - (w1 + 48 + w2)) / 2;
        fx += gfx_om_keycap(fx, my + 170, "OK", "继续", 1) + 48;
        (void)gfx_om_keycap(fx, my + 170, "MENU", exit_text, 0);
    } else {
        int w1 = gfx_text_width("MENU", 0) + 16 + 9 + gfx_text_width("取消", 0);
        (void)gfx_om_keycap(mx + (mw - w1) / 2, my + 170, "MENU", "取消", 0);
    }
}

static void ui_render(const struct ui_state *st) {
    /* Pure matte black background (#080808) */
    gfx_fill_rect(0, 0, UI_W, UI_H, 8, 8, 8);

    /* Slim Top Bar (h = 48, #0E0E0E + 2px #EDA000 OM Gold hairline) */
    gfx_fill_rect(0, 0, UI_W, 48, 14, 14, 14);
    gfx_fill_rect(0, 46, UI_W, 2, OM_GOLD_R, OM_GOLD_G, OM_GOLD_B);

    gfx_text(20, 10, "AirDrop", 0, OM_GOLD_R, OM_GOLD_G, OM_GOLD_B);
    if (st->photo_count > 0 && st->cursor >= 0 && st->cursor < st->photo_count) {
        gfx_text(184, 10, st->photos[st->cursor].name, 0, 136, 136, 136);
    }

    const struct zoom_spec *zs = &ZOOM_TAB[st->zoom];
    int pp = zs->cols * zs->rows;
    int total_pages = st->photo_count > 0 ? ((st->photo_count + pp - 1) / pp) : 1;
    int cur_page = st->photo_count > 0 ? (st->cursor / pp) + 1 : 1;
    char pstr[32];
    snprintf(pstr, sizeof(pstr), "%s   %d / %d", zs->label, cur_page, total_pages);
    int pw = gfx_text_width(pstr, 0);
    int rx = UI_W - 22 - pw;
    gfx_text(rx, 10, pstr, 0, 192, 192, 192);

    if (st->sel_count > 0) {
        char sstr[24];
        snprintf(sstr, sizeof(sstr), "已选 %d", st->sel_count);
        int sw = gfx_text_width(sstr, 0);
        gfx_text(rx - sw - 24, 10, sstr, 0, OM_GOLD_R, OM_GOLD_G, OM_GOLD_B);
    }

    /* Pure 4:3 Contact Sheet (adapts smoothly across 1x1 / 3x2 / 4x3 [default] / 5x4!) */
    if (st->photo_count == 0) {
        const char *msg = "无图像";
        int mw = gfx_text_width(msg, 1);
        gfx_text((UI_W - mw) / 2, 278, msg, 1, 140, 140, 140);
    } else {
        int page_start = (st->cursor / pp) * pp;
        const int cw = zs->cw, ch = zs->ch, gx = zs->gx, gy = zs->gy;
        const int x0 = zs->x0, y0 = zs->y0;

        for (int slot = 0; slot < pp; slot++) {
            int idx = page_start + slot;
            if (idx >= st->photo_count) break;
            int cx = x0 + (slot % zs->cols) * (cw + gx);
            int cy = y0 + (slot / zs->cols) * (ch + gy);
            int is_focus = (idx == st->cursor);
            int rank = st->sel_order[idx];

            gfx_fill_rect(cx, cy, cw, ch, 16, 16, 16);
            struct thumb_slot *ts = tcache_find(idx);
            if (ts && ts->rgb) {
                gfx_blit_thumb(cx, cy, cw, ch, ts->rgb, ts->w, ts->h);
            } else if (ts && ts->failed) {
                int lw = gfx_text_width("JPG", 0);
                gfx_text(cx + (cw - lw) / 2, cy + (ch - 26) / 2, "JPG", 0, 96, 96, 96);
            }

            /* Selected: crisp 26x26 gold order square in top-right ONLY */
            if (rank > 0) {
                if (!is_focus) gfx_stroke_rect(cx, cy, cw, ch, 1, 160, 108, 0);
                int bx = cx + cw - 30, by = cy + 4;
                gfx_fill_rect(bx - 1, by - 1, 28, 28, 8, 8, 8);
                gfx_fill_rect(bx, by, 26, 26, OM_GOLD_R, OM_GOLD_G, OM_GOLD_B);
                char nb[12];
                snprintf(nb, sizeof(nb), "%d", rank);
                int nw = gfx_text_width(nb, 0);
                gfx_text(bx + (26 - nw) / 2, by - 1, nb, 0, 10, 10, 10);
            } else if (!is_focus) {
                gfx_stroke_rect(cx, cy, cw, ch, 1, 32, 32, 32);
            }

            /* OM-3 Playback Focus Frame: crisp 3px OM Gold outer + 2px black inner separation */
            if (is_focus) {
                gfx_stroke_rect(cx - 4, cy - 4, cw + 8, ch + 8, 3, OM_GOLD_R, OM_GOLD_G, OM_GOLD_B);
                gfx_stroke_rect(cx - 1, cy - 1, cw + 2, ch + 2, 2, 8, 8, 8);
            }
        }
    }

    /* Roomy Bottom Keycap Bar (y = 552..600, h = 48) */
    gfx_fill_rect(0, 552, UI_W, 48, 14, 14, 14);
    gfx_fill_rect(0, 552, UI_W, 1, 36, 36, 36);
    {
        const char *act_del = st->sel_count > 0 ? "清空" : "全选";
        int w_ok   = gfx_text_width("OK", 0)   + 16 + 9 + gfx_text_width("选择", 0);
        int w_info = gfx_text_width("INFO", 0) + 16 + 9 + gfx_text_width("发送", 0);
        int w_del  = gfx_text_width("DEL", 0)  + 16 + 9 + gfx_text_width(act_del, 0);
        int w_menu = gfx_text_width("MENU", 0) + 16 + 9 + gfx_text_width("返回", 0);
        int gap = 46;
        int tot = w_ok + w_info + w_del + w_menu + 3 * gap;
        int kx = (UI_W - tot) / 2, ky = 562;
        kx += gfx_om_keycap(kx, ky, "OK",   "选择",  0) + gap;
        kx += gfx_om_keycap(kx, ky, "INFO", "发送",  1) + gap;
        kx += gfx_om_keycap(kx, ky, "DEL",  act_del, 0) + gap;
        (void)gfx_om_keycap(kx, ky, "MENU", "返回",  0);
    }

    /* Minimalist OM-3 System Dialog (adapts cleanly for Multi-Device Picker & Progress!) */
    if (st->modal_open) {
        gfx_fill_rect_alpha(0, 0, UI_W, UI_H, 0, 0, 0, 208);

        if (st->prog.stage == AD_ST_PICK && st->prog.peer_count > 0) {
            int nshow = st->prog.peer_count > AD_MAX_PEERS ? AD_MAX_PEERS : st->prog.peer_count;
            int mw = 536;
            int mh = 76 + nshow * 46;
            int mx = (UI_W - mw) / 2;
            int my = (UI_H - mh) / 2;

            gfx_fill_rect(mx, my, mw, mh, 18, 18, 18);
            gfx_stroke_rect(mx, my, mw, mh, 1, 62, 62, 62);
            gfx_fill_rect(mx + 1, my + 1, mw - 2, 2, OM_GOLD_R, OM_GOLD_G, OM_GOLD_B);

            int ry = my + 20;
            for (int i = 0; i < nshow; i++) {
                int sel = (i == st->prog.peer_sel);
                int rx0 = mx + 20, rw = mw - 40, rh = 40;
                if (sel) {
                    /* Authentic OM-3 Menu Gold Selection Bar! */
                    gfx_fill_rect(rx0, ry, rw, rh, OM_GOLD_R, OM_GOLD_G, OM_GOLD_B);
                } else {
                    gfx_fill_rect(rx0, ry, rw, rh, 26, 26, 26);
                    gfx_stroke_rect(rx0, ry, rw, rh, 1, 44, 44, 44);
                }
                uint8_t tr = sel ? 10 : 228;
                uint8_t tg = sel ? 10 : 228;
                uint8_t tb = sel ? 10 : 228;

                const char *tag = (st->prog.peers[i].devclass == 1) ? "Mac" : "iOS";
                int tw = gfx_text_width(tag, 0);
                int name_max_w = rw - 14 - tw - 36;
                gfx_text_clip(rx0 + 14, ry + 6, st->prog.peers[i].name, 0, name_max_w, tr, tg, tb);
                gfx_text(rx0 + rw - tw - 14, ry + 6, tag, 0,
                         sel ? 24 : 132, sel ? 24 : 132, sel ? 24 : 132);
                ry += 46;
            }

            int w1 = gfx_text_width("OK", 0)   + 16 + 9 + gfx_text_width("发送", 0);
            int w2 = gfx_text_width("MENU", 0) + 16 + 9 + gfx_text_width("返回", 0);
            int fx = mx + (mw - (w1 + 48 + w2)) / 2;
            int fy = my + mh - 40;
            fx += gfx_om_keycap(fx, fy, "OK",   "发送", 1) + 48;
            (void)gfx_om_keycap(fx, fy, "MENU", "返回", 0);
        } else {
            ui_render_dialog(&st->prog,st->exiting56);
        }
    }
}

#ifndef HOST_SELFTEST
/* ==================== Camera Runtime (OM-3 Cortex-A53) ==================== */
struct cam_rt {
    struct airdrop_ctrl *ctrl;
    uint8_t *fb0, *fb1;
    struct airdrop_photo_entry *photos;
    uint8_t *thumb_buf;
    uint8_t *file_buf;
    struct ui_state ui;
    struct ad_net_ctx net;
    int radio_up;
    int frame_ms, prepare_ms, preparing, cancel_share;
    long share_ms;
    unsigned done_at45, terminal45, published45, leave45;
    uint8_t saved56[252];
    unsigned saved_done,exit_state;
    unsigned painted_hints; /* Reader joins the display worker before the terminal report. */
};

static struct airdrop_photo_entry g_photos_ram[AD_MAX_PHOTOS];
static uint8_t g_fb_stage[AD_FB_PAIR_SZ] __attribute__((aligned(8)));
/* 25 TFT rows correspond to exactly 32 EVF rows. Keep the pending rows
 * for each physical display pair until that pair is actually published. */
#define RT_ALL_ROWS 0xffffffu
static unsigned g_dirty[2]={RT_ALL_ROWS,RT_ALL_ROWS};
static int g_unpainted_thumbs;

/* Background Radio Pre-Warm + Silent /Discover Worker synchronization */
static pthread_t       g_bg_tid;
static int             g_bg_started   = 0;
static pthread_mutex_t g_bg_mtx       = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_bg_cv        = PTHREAD_COND_INITIALIZER;
static volatile int    g_bg_pause_req = 0;
static volatile int    g_bg_paused    = 1; /* 1 = main thread exclusively owns rt->net */
static volatile int    g_bg_stop_req  = 0;
static volatile int    g_bg_radio_rc  = 1;

static unsigned rt_rows(int y0,int y1) {
    if(y0<0)y0=0;
    if(y1>UI_H)y1=UI_H;
    return y0<y1 ? (1u<<((y1+24)/25))-(1u<<(y0/25)) : 0;
}

static void rt_publish_rows(struct cam_rt *rt,unsigned rows) {
    uint32_t next_fb = rt->ctrl->active_fb ^ 1u;
    uint8_t *dst = next_fb ? rt->fb1 : rt->fb0;
    g_dirty[next_fb^1u]|=rows;
    unsigned copy=g_dirty[next_fb]|rows;
    g_dirty[next_fb]=0;
    /* A contiguous run can include cached rows dirtied by the previous flip.
     * Only regenerate the current frame's changed rows. */
    while(rows){
        unsigned start=__builtin_ctz(rows), end=__builtin_ctz(~(rows>>start))+start;
        gfx_publish_band_to_pool3(g_fb_stage,start*25,end*25);
        rows&=~((1u<<end)-1);
    }
    while(copy){
        unsigned start=__builtin_ctz(copy), end=__builtin_ctz(~(copy>>start))+start;
        copy&=~((1u<<end)-1);
        int dy0=start*25,dy1=end*25;
        /* Copy TFT rows [dy0..dy1) */
        uint32_t toff = (uint32_t)dy0 * 1664u;
        uint32_t twords = (uint32_t)(dy1 - dy0) * (1664u / 4u);
        volatile uint32_t *d32 = (volatile uint32_t *)(dst + toff);
        const uint32_t *s32 = (const uint32_t *)(g_fb_stage + toff);
        for (uint32_t i = 0; i < twords; i++) d32[i] = s32[i];

        /* Copy EVF rows corresponding to [dy0..dy1) */
        int ey0 = (dy0 * EVF_H) / UI_H;
        int ey1 = ((dy1 * EVF_H) + UI_H - 1) / UI_H;
        if (ey0 < 0) ey0 = 0;
        if (ey1 > EVF_H) ey1 = EVF_H;
        uint32_t eoff = AD_FB_EVF_OFF + (uint32_t)ey0 * 2048u;
        uint32_t ewords = (uint32_t)(ey1 - ey0) * (2048u / 4u);
        volatile uint32_t *ed32 = (volatile uint32_t *)(dst + eoff);
        const uint32_t *es32 = (const uint32_t *)(g_fb_stage + eoff);
        for (uint32_t i = 0; i < ewords; i++) ed32[i] = es32[i];
    }

    __sync_synchronize();
    rt->ctrl->active_fb = next_fb;
    rt->ctrl->fb_seq = rt->ctrl->fb_seq + 1u;
}

static void rt_publish_band(struct cam_rt *rt, int y0, int y1) {
    rt_publish_rows(rt,rt_rows(y0,y1));
}

static void rt_present_band(struct cam_rt *rt, int y0, int y1) {
    ui_render(&rt->ui);
    rt_publish_band(rt, y0, y1);
    rt->ctrl->a53_alive = rt->ctrl->a53_alive + 1u;
}

static void rt_present(struct cam_rt *rt) {
    rt_present_band(rt, 0, UI_H);
    g_unpainted_thumbs=0;
}

/* OK alone leaves the focus border unchanged. A deselection can renumber
 * badges in any row. Navigation, zoom and newly loaded thumbnails use a full frame. */
static void rt_present_selection(struct cam_rt *rt) {
    if (g_unpainted_thumbs) { rt_present(rt);return; }
    const struct zoom_spec *z=&ZOOM_TAB[rt->ui.zoom];
    unsigned rows=rt_rows(0,48)|rt_rows(552,600);
    for(int i=0;i<z->rows;i++) {
        int y=z->y0+i*(z->ch+z->gy);
        rows|=rt_rows(y,y+36);
    }
    ui_render(&rt->ui);
    rt_publish_rows(rt,rows);
    rt->ctrl->a53_alive++;
}

static int rt_pop_key(struct cam_rt *rt) {
    uint32_t tail = rt->ctrl->key_tail;
    uint32_t head = rt->ctrl->key_head;
    if (tail == head) return 0;
    uint32_t k = rt->ctrl->keys[tail & (AD_KEY_RING_SZ - 1)];
    rt->ctrl->key_tail = (tail + 1u) & (AD_KEY_RING_SZ - 1);
    return (int)k;
}

static int g_p3_photo_idx = -1;
static uint32_t g_p3_file_sz = 0, g_p3_copied;
static uint32_t g_p3_revision60;
static int rt_prepare_tick(struct cam_rt *rt);

static uint32_t rt_sd_rpc(struct cam_rt *rt, uint32_t cmd, int photo_idx) {
    if (rt->ctrl->sd_cmd != AD_SD_IDLE) return 0;
    /* Even a failed read or size query can overwrite a cached photo. */
    if (cmd == AD_SD_READ_FULL || cmd == AD_SD_STAT_SIZE) {
        g_p3_revision60++;
        g_p3_photo_idx = -1;
        g_p3_file_sz = g_p3_copied = 0;
    }
    rt->ctrl->sd_idx = (uint32_t)photo_idx;
    rt->ctrl->sd_bytes = 0;
    rt->ctrl->sd_err = 0;
    __sync_synchronize();
    rt->ctrl->sd_cmd = cmd;
    long t0 = ad_now_ms();
    while (rt->ctrl->sd_cmd != AD_SD_IDLE && ad_now_ms() - t0 < 15000) {
        /* Keep 110ms AWDL Master heartbeats + TCP ACKs alive when main thread owns rt->net! */
        if (rt->radio_up && g_bg_paused && (!g_bg_started || g_bg_pause_req)) ad_net_poll(&rt->net, 2, 1, NULL);
        else usleep(2500);
        rt->ctrl->a53_alive = rt->ctrl->a53_alive + 1u;
    }
    if (rt->ctrl->sd_cmd != AD_SD_IDLE || rt->ctrl->sd_err != 0) return 0;
    return rt->ctrl->sd_bytes;
}

static int rt_decode_one_thumb(struct cam_rt *rt, int idx) {
    struct thumb_slot *ts = tcache_alloc(idx);
    uint32_t n = rt_sd_rpc(rt, AD_SD_READ_THUMB, idx);
    if (n >= 64) {
        static uint8_t tmp64[AD_THUMB_MAX];
        uint32_t words = (n + 3u) >> 2;
        uint32_t *d32 = (uint32_t *)tmp64;
        volatile uint32_t *s32 = (volatile uint32_t *)rt->thumb_buf;
        for (uint32_t i = 0; i < words; i++) d32[i] = s32[i];

        ts->orient = find_exif_orientation(tmp64, n);
        size_t tlen = 0;
        const uint8_t *tptr = find_exif_thumbnail(tmp64, n, &tlen);
        if (tptr && tlen >= 64) {
            ts->raw_jpg = (uint8_t *)malloc(tlen);
            if (ts->raw_jpg) { memcpy(ts->raw_jpg, tptr, tlen); ts->raw_len = tlen; }
            int w = 0, h = 0;
            uint8_t *rgb = NULL;
            if (tj_decode_rgb(tptr, tlen, &w, &h, &rgb) == 0) {
                ts->w = w; ts->h = h; ts->rgb = rgb;
                return 1;
            }
        }
    }
    ts->failed = 1;
    return 1;
}

/* Batch-load up to 1 row (4 thumbnails) on the visible page with dirty-row repaint (10x faster!),
 * and silently prefetch adjacent pages into 96-slot RAM cache when idle so scrolling is 0ms instant! */
static int rt_ensure_page_thumbs(struct cam_rt *rt, int allow_prefetch) {
    if (rt->ctrl->key_head != rt->ctrl->key_tail) return 0;
    const struct zoom_spec *zs = &ZOOM_TAB[rt->ui.zoom];
    int pp = zs->cols * zs->rows;
    int page_start = (rt->ui.cursor / pp) * pp;
    int batch_max = zs->cols > 0 ? zs->cols : 4;
    int loaded = 0, min_y = UI_H, max_y = 0;

    for (int slot = 0; slot < pp && loaded < batch_max; slot++) {
        int idx = page_start + slot;
        if (idx >= rt->ui.photo_count) break;
        if (tcache_find(idx)) continue;
        if (rt->ctrl->key_head != rt->ctrl->key_tail) break;
        rt_decode_one_thumb(rt, idx);
        int cy = zs->y0 + (slot / zs->cols) * (zs->ch + zs->gy);
        if (cy - 6 < min_y) min_y = cy - 6;
        if (cy + zs->ch + 6 > max_y) max_y = cy + zs->ch + 6;
        loaded++;
    }
    if (loaded > 0) {
        if (rt->ctrl->key_head == rt->ctrl->key_tail) rt_present_band(rt, min_y, max_y);
        else g_unpainted_thumbs=1;
        return loaded; /* return >0 so caller skips usleep and loads next row immediately! */
    }
    if (!allow_prefetch) return 0;

    /* Current page is 100% visible: silently prefetch next 2 pages & prev page into RAM cache! */
    for (int d = 1; d <= 24; d++) {
        int fwd = page_start + pp - 1 + d;
        if (fwd < rt->ui.photo_count && !tcache_find(fwd)) {
            rt_decode_one_thumb(rt, fwd);
            return 0;
        }
        int bwd = page_start - d;
        if (bwd >= 0 && !tcache_find(bwd)) {
            rt_decode_one_thumb(rt, bwd);
            return 0;
        }
    }
    return 0;
}

static int g_radio_sdio_ok = 0, g_radio_wlan_ok = 0;
static uint32_t g_radio_ping = 0;
static volatile uint32_t *g_mn_rep_w32 = NULL;
static volatile uint32_t *g_mn_rep_len = NULL;
static int g_mn_rep_ok = -1;

/* Live-sync rich AirDrop protocol telemetry into MN103E A53_REP_UC using STRICTLY 4-byte aligned
 * volatile uint32_t loads/stores (100% immune to ARM64 O_SYNC /dev/mem MT_DEVICE_nGnRnE SIGBUS!) */
/* The a16 body writes the shared reply only on exit. Keep the last
 * completed transfer through gallery navigation and a cancelled picker. */
_Static_assert(__builtin_offsetof(struct airdrop_ctrl,log_len)==52 &&
               __builtin_offsetof(struct airdrop_ctrl,log_cap)==60 &&
               __builtin_offsetof(struct airdrop_ctrl,checkpoint)==192 &&
               sizeof(struct airdrop_ctrl)<=4096,"D61 IPC ABI");
static void checkpoint45(struct airdrop_ctrl *c,const uint32_t *words){
    if(!c || c->log_cap!=0x35474f4c || c->log_len)return;
    c->log_result=0;
    for(unsigned i=0;i<83;i++)c->checkpoint[i]=words[i];
    __sync_synchronize();
    c->log_len=332;
}
static int idle_exit45(struct cam_rt *rt,unsigned now){
    if(!rt->ui.modal_open || rt->ui.prog.stage!=AD_ST_DONE)return 0;
    unsigned elapsed=now-rt->done_at45;
    if(elapsed>=30000u)return 1;
    unsigned remaining=30-elapsed/1000;
    if(rt->ui.prog.countdown46!=remaining){
        rt->ui.prog.countdown46=remaining;
        rt_present_band(rt,100,500);
    }
    return 0;
}
static void restore45(struct cam_rt *rt){
    if(!rt->terminal45 || g_mn_rep_ok!=1 || !g_mn_rep_w32 || !g_mn_rep_len)return;
    uint32_t out[84]={0};
    if(ad7_print((char *)out,rt->saved_done?"DONE":"END",90,rt->saved56)!=332)return;
    for(unsigned i=0;i<84;i++)g_mn_rep_w32[i]=out[i];
    __sync_synchronize();
    *g_mn_rep_len=332;
}
static void rt_sync_diag(struct cam_rt *rt, const char *tag) {
    int terminal=tag && (!strcmp(tag,"DONE") || !strcmp(tag,"END"));
    struct ad_net_ctx *n = &rt->net;
    if(rt->terminal45 && (!terminal || !n->diag.joint.upload))return;
    if(terminal)rt->ui.prog.shown_hints=(uint8_t)rt->painted_hints;
    uint32_t wbuf[88]; /* 352 bytes in normal RAM, 4-byte aligned */
    memset(wbuf, 0, sizeof(wbuf));
    char *msg = (char *)wbuf;
    int mlen = -1;
    if (terminal && (rt->ui.prog.stage==AD_ST_ERR || n->diag.elapsed_ms || n->diag.joint.phase || n->diag.joint.count))
        mlen = ad12_pack(msg, tag, n, &rt->ui.prog, rt->saved56);
    if(terminal && mlen==332){
        rt->saved_done=!strcmp(tag,"DONE");
        checkpoint45(rt->ctrl,wbuf);
        rt->terminal45=rt->published45=1;
    }else if(rt->terminal45)return;
    if (mlen < 0) mlen = snprintf(msg,336,
        "ADLOG [%s] st=%d bg=%d c2=%d/%d ask=%d up=%d rc=%d prep=%d jp2=%u %s",
        tag?tag:"-",(int)rt->ui.prog.stage,n->bg_disc_ok,
        n->c2_syn_ok,n->c2_tls_ok,n->ask_http_st,n->up_http_st,n->last_rc,
        rt->prepare_ms,n->icon_bytes,rt->ui.prog.detail);
    if (mlen < 0) return;
    if (mlen > 332) { mlen = 332; msg[332] = 0; }
    /* The camera reads the aligned status below. Keep stderr as a fallback. */
    if (!g_mn_rep_w32 || terminal) fprintf(stderr,"%s\n",msg);

    if (g_mn_rep_w32 && g_mn_rep_len) {
        if (g_mn_rep_ok < 0 || (terminal && !g_mn_rep_ok)) {
            uint32_t cur_len = *g_mn_rep_len;
            uint32_t s32[2] = { g_mn_rep_w32[0], g_mn_rep_w32[1] };
            const char *sc = (const char *)s32;
            g_mn_rep_ok = (cur_len <= 480u &&
                           (sc[0] == 0 || memcmp(sc, "ADUI_SH ", 8) == 0 || memcmp(sc, "ADLOG ", 6) == 0)) ? 1 : 0;
        }
        if (g_mn_rep_ok == 1) {
            uint32_t nwords = ((uint32_t)mlen + 4u) >> 2;
            for (uint32_t i = 0; i < nwords; i++) g_mn_rep_w32[i] = wbuf[i];
            __sync_synchronize();
            *g_mn_rep_len = (uint32_t)mlen;
        }
    }
}

/* Some busybox steps return nonzero if a module is already loaded.
 * The device and handshake checks below determine readiness. */
static void radio_setup_command(const char *command) {
    if (system(command) == -1) perror("AirDrop radio setup");
}

static int rt_bringup_radio(struct cam_rt *rt) {
    if (rt->radio_up) return 0;
    g_radio_sdio_ok = 0; g_radio_wlan_ok = 0; g_radio_ping = 0;
    unsigned begin27=(unsigned)ad_now_ms();
    /* Always unmount any existing patched bind mount BEFORE patching so ad_patch_fw reads clean stock fw! */
    radio_setup_command("grep -q cyfmac43439-sdio.bin /proc/mounts && umount /lib/firmware/cypress/cyfmac43439-sdio.bin 2>/dev/null");
    int prc = ad_patch_fw();
    if (prc != 0) {
        fprintf(stderr, "ADUI: ad_patch_fw rc=%d\n", prc);
        return -10 + prc;
    }
    /* Fast ~0.9s C-polled radio bringup (OM-3 busybox lacks `usleep` & fractional `sleep`!) */
    radio_setup_command("lsmod | grep -q mn_sdmmc || modprobe mn_sdmmc 2>/dev/null");
    for (int i = 0; i < 120 && access("/sys/bus/sdio/devices/mmc0:0001:1", F_OK) != 0; i++) usleep(40000);
    radio_setup_command(
        "grep -q cyfmac43439-nex12.bin /proc/mounts || mount --bind /tmp/cyfmac43439-nex12.bin /lib/firmware/cypress/cyfmac43439-sdio.bin; "
        "if [ ! -f /tmp/nvram_xz.txt ]; then sed 's/^#ccode=ALL/ccode=XZ/' /lib/firmware/cypress/cyfmac43439-sdio.txt > /tmp/nvram_xz.txt; echo regrev=0 >> /tmp/nvram_xz.txt; fi; "
        "grep -q nvram_xz.txt /proc/mounts || mount --bind /tmp/nvram_xz.txt /lib/firmware/cypress/cyfmac43439-sdio.txt; "
        "insmod /lib/modules/4.14.222/extra/compat/compat.ko 2>/dev/null; "
        "insmod /lib/modules/4.14.222/extra/net/wireless/cfg80211.ko 2>/dev/null; "
        "insmod /lib/modules/4.14.222/extra/drivers/net/wireless/broadcom/brcm80211/brcmutil/brcmutil.ko 2>/dev/null; "
        "rmmod brcmfmac 2>/dev/null; "
        "insmod /lib/modules/4.14.222/extra/drivers/net/wireless/broadcom/brcm80211/brcmfmac/brcmfmac.ko 2>/dev/null"
    );
    for (int w = 0; w < 120 && access("/sys/class/net/wlan0", F_OK) != 0; w++) usleep(40000);
    radio_setup_command(
        "ifconfig wlan0 up 2>/dev/null; "
        "printf 'interface=wlan0\\ndriver=nl80211\\nssid=OM3AWDL\\nhw_mode=g\\nchannel=6\\nignore_broadcast_ssid=1\\n' > /tmp/ap.conf; "
        "[ -f /tmp/ap.pid ] && kill $(cat /tmp/ap.pid) 2>/dev/null; "
        "hostapd -B -P /tmp/ap.pid /tmp/ap.conf 2>/dev/null"
    );
    usleep(220000);
    int rc = system("/usr/bin/wl mpc 0; /usr/bin/wl PM 0; /usr/bin/wl allmulti 1; /usr/bin/wl monitor 1; /usr/bin/wl promisc 1");
    (void)rc;
    g_radio_sdio_ok = (access("/sys/bus/sdio/devices/mmc0:0001:1", F_OK) == 0) ? 1 : 0;
    g_radio_wlan_ok = (access("/sys/class/net/wlan0", F_OK) == 0) ? 1 : 0;

    struct ad_net_ctx *n = &rt->net;
    memset(n, 0, sizeof(*n));
    n->pfd = socket(AF_PACKET, SOCK_RAW, htons(0x0003));
    int rbuf = 262144;
    setsockopt(n->pfd, SOL_SOCKET, SO_RCVBUF, &rbuf, sizeof(rbuf));
    setsockopt(n->pfd, SOL_SOCKET, SO_SNDBUF, &rbuf, sizeof(rbuf));
    struct ifreq ifr; memset(&ifr, 0, sizeof(ifr)); strcpy(ifr.ifr_name, "wlan0");
    if (ioctl(n->pfd, SIOCGIFINDEX, &ifr) < 0) return -1;
    n->ifidx = ifr.ifr_ifindex;
    n->enabled37=1;
    ioctl(n->pfd, SIOCGIFHWADDR, &ifr);
    memcpy(n->my_mac, ifr.ifr_hwaddr.sa_data, 6);
    ad_mac_to_ip6(n->my_mac, n->my_ip6);

    struct sockaddr_ll sll; memset(&sll, 0, sizeof(sll));
    sll.sll_family = AF_PACKET; sll.sll_protocol = htons(0x0003); sll.sll_ifindex = n->ifidx;
    if(bind(n->pfd,(struct sockaddr *)&sll,sizeof(sll))<0)return -1;

    n->nl = socket(AF_NETLINK, SOCK_RAW, NETLINK_GENERIC);
    n->pid = (uint32_t)getpid();
    struct sockaddr_nl loc; memset(&loc, 0, sizeof(loc)); loc.nl_family = AF_NETLINK; loc.nl_pid = n->pid;
    bind(n->nl, (struct sockaddr *)&loc, sizeof(loc));
    struct timeval tv2 = { 2, 0 };
    setsockopt(n->nl, SOL_SOCKET, SO_RCVTIMEO, &tv2, sizeof(tv2));
    n->fam = ad_resolve_nl80211(n->nl, n->pid);

    uint32_t ping[3] = {0, 0, 0};
    ad_nex_dcmd(n, 407, 0, ping, 12);
    g_radio_ping = ping[0];
    if (ping[0] != 0x44524941u) return -2;


    n->ssl_ctx = SSL_CTX_new(TLS_client_method());
    if (!n->ssl_ctx || !ad_init_client_identity(n->ssl_ctx)) {
        SSL_CTX_free(n->ssl_ctx);
        n->ssl_ctx = NULL;
        close(n->nl);
        close(n->pfd);
        n->nl = n->pfd = -1;
        return -3;
    }
    n->cur_tier = 24;
    n->wl_mbps = 6;
    /* First BLE wake only after CH6 setup, RX bind and CMD 407 handshake.
     * The socket can queue replies while HCI reports completion. */
    n->boot27.base=(unsigned)ad_now_ms();
    n->boot27.ready_ms=n->boot27.base-begin27;
    n->boot27.flags=1u | ((rc!=0)<<2);
    ad_start_ble_wakeup(&n->boot27);
    __sync_synchronize();
    rt->radio_up = 1;
    return 0;
}

static void *finish_radio56(void *arg);
static void *bg_radio_worker(void *arg) {
    struct cam_rt *rt = (struct cam_rt *)arg;
    pthread_mutex_lock(&g_bg_mtx);
    g_bg_paused = 0;
    pthread_mutex_unlock(&g_bg_mtx);

    g_bg_radio_rc = rt_bringup_radio(rt);

    for (;;) {
        pthread_mutex_lock(&g_bg_mtx);
        while (g_bg_pause_req && !g_bg_stop_req) {
            g_bg_paused = 1;
            pthread_cond_broadcast(&g_bg_cv);
            pthread_cond_wait(&g_bg_cv, &g_bg_mtx);
        }
        if (g_bg_stop_req) {
            g_bg_paused = 1;
            pthread_cond_broadcast(&g_bg_cv);
            pthread_mutex_unlock(&g_bg_mtx);
            break;
        }
        g_bg_paused = 0;
        pthread_mutex_unlock(&g_bg_mtx);

        if (rt->radio_up) {
            ad_bg_discover_tick(&rt->net, &g_bg_pause_req);
        } else {
            usleep(25000);
        }
    }
    return finish_radio56(rt);
}

static void bg_radio_start(struct cam_rt *rt) {
    if (g_bg_started) return;
    g_bg_pause_req = 0;
    g_bg_stop_req  = 0;
    g_bg_paused    = 0;
    g_bg_radio_rc  = 1;
    if (pthread_create(&g_bg_tid, NULL, bg_radio_worker, rt) == 0) {
        g_bg_started = 1;
    } else {
        g_bg_paused = 1;
    }
}

static void bg_radio_pause(struct cam_rt *rt) {
    if (!g_bg_started) { g_bg_paused = 1; return; }
    pthread_mutex_lock(&g_bg_mtx);
    g_bg_pause_req = 1;
    pthread_cond_broadcast(&g_bg_cv);
    while (!g_bg_paused) {
        pthread_mutex_unlock(&g_bg_mtx);
        rt->ctrl->a53_alive = rt->ctrl->a53_alive + 1u;
        usleep(10000);
        pthread_mutex_lock(&g_bg_mtx);
    }
    pthread_mutex_unlock(&g_bg_mtx);
}

static void bg_radio_resume(void) {
    if (!g_bg_started) return;
    pthread_mutex_lock(&g_bg_mtx);
    g_bg_pause_req = 0;
    pthread_cond_broadcast(&g_bg_cv);
    pthread_mutex_unlock(&g_bg_mtx);
}

/* Only the UI thread owns the shared display, report and control page.
 * The worker operates entirely on process-private data during shutdown. */
enum { X56_WORKER=1, X56_AP, X56_SOCKETS, X56_QUERY, X56_DOWN, X56_MOUNTS,
       X56_WIFI, X56_BUS, X56_DONE, X56_NO_WORKER, X56_TIMEOUT=128 };
static int step56(struct cam_rt *rt,unsigned stage,unsigned flags){
    unsigned expected=__atomic_load_n(&rt->exit_state,__ATOMIC_ACQUIRE);
    if(expected&X56_TIMEOUT)return 0;
    return __atomic_compare_exchange_n(&rt->exit_state,&expected,stage|flags,
                                        0,__ATOMIC_RELEASE,__ATOMIC_RELAXED);
}
static int unload56(const char *name){
    for(int i=0;i<18;i++){
        if(syscall(SYS_delete_module,name,O_NONBLOCK)==0 || errno==ENOENT)return 1;
        if(errno!=EBUSY && errno!=EAGAIN)break;
        usleep(10000);
    }
    return 0;
}
static void *finish_radio56(void *arg){
    struct cam_rt *rt=arg;
    unsigned flags=0;
    if(!step56(rt,X56_AP,flags))return NULL;
    FILE *pf = fopen("/tmp/ap.pid", "r");
    if (pf) {
        int ap_pid = 0;
        if (fscanf(pf, "%d", &ap_pid) == 1 && ap_pid > 1) kill((pid_t)ap_pid, SIGKILL);
        fclose(pf);
        unlink("/tmp/ap.pid");
    }
    if(!step56(rt,X56_SOCKETS,flags))return NULL;
    if (rt->net.ssl) { SSL_free(rt->net.ssl); rt->net.ssl = NULL; }
    if (rt->net.ssl_ctx) { SSL_CTX_free(rt->net.ssl_ctx); rt->net.ssl_ctx = NULL; }
    if (rt->net.pfd > 0) { close(rt->net.pfd); rt->net.pfd = -1; }
    if (rt->net.nl > 0) { close(rt->net.nl); rt->net.nl = -1; }


    /* Release the bound packet receiver and command socket before taking
     * the interface down. Use a separate control socket for flags only. */
    if(!step56(rt,X56_QUERY,flags))return NULL;
    int s=socket(AF_INET, SOCK_DGRAM, 0);
    if(s>=0){
        struct ifreq ifr={0};
        strcpy(ifr.ifr_name,"wlan0");
        if(ioctl(s,SIOCGIFFLAGS,&ifr)<0)flags|=16;
        else if(ifr.ifr_flags&IFF_UP){
            if(!step56(rt,X56_DOWN,flags)){close(s);return NULL;}
            ifr.ifr_flags&=(short)~IFF_UP;
            if(ioctl(s,SIOCSIFFLAGS,&ifr)<0)flags|=16;
        }
        close(s);
    }else flags|=16;
    if(!step56(rt,X56_MOUNTS,flags))return NULL;
    (void)umount2("/lib/firmware/cypress/cyfmac43439-sdio.bin", MNT_DETACH);
    (void)umount2("/lib/firmware/cypress/cyfmac43439-sdio.txt", MNT_DETACH);
    if(!step56(rt,X56_WIFI,flags))return NULL;
    if(!unload56("brcmfmac"))flags|=32;
    /* Leave the bus in place if the dependent module is still attached. */
    else {
        if(!step56(rt,X56_BUS,flags))return NULL;
        if(!unload56("mn_sdmmc"))flags|=64;
    }
    rt->radio_up=0;
    step56(rt,X56_DONE,flags);
    return NULL;
}

static unsigned exit56(struct cam_rt *rt,unsigned budget_ms){
    /* Preserve the final report even if teardown stalls. The old body
     * writes ADDIAG only after exit_flag. Never hand off live UI buffers. */
    restore45(rt);
    if(rt->ui.modal_open && rt->ui.prog.stage>=AD_ST_DONE){
        rt->ui.exiting56=1;
        rt_present_band(rt,100,500);
    }
    unsigned start=(unsigned)ad_now_ms();
    step56(rt,X56_WORKER,0);
    int notify=g_bg_started;
    if(!notify && pthread_create(&g_bg_tid,NULL,finish_radio56,rt)!=0){
        step56(rt,X56_NO_WORKER,0);
    }
    unsigned status,elapsed;
    for(;;){
        /* The prewarm worker is normally asleep after a send. A held
         * mutex must not prevent the UI deadline from being checked. */
        if(notify && !pthread_mutex_trylock(&g_bg_mtx)){
            g_bg_stop_req=g_bg_pause_req=1;
            pthread_cond_broadcast(&g_bg_cv);
            pthread_mutex_unlock(&g_bg_mtx);
            notify=0;
        }
        status=__atomic_load_n(&rt->exit_state,__ATOMIC_ACQUIRE);
        elapsed=(unsigned)ad_now_ms()-start;
        if((status&15)>=X56_DONE)break;
        if(elapsed>=budget_ms){
            /* Freeze the actual blocked stage. Don't overwrite a concurrent
             * completion and don't start another teardown stage on timeout. */
            if(__atomic_compare_exchange_n(&rt->exit_state,&status,status|X56_TIMEOUT,
                                            0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)){
                status|=X56_TIMEOUT;
                break;
            }
            continue;
        }
        rt->ctrl->a53_alive++;
        usleep(10000);
    }
    if(rt->terminal45){
        rt->saved56[0]=(uint8_t)status;
        rt->saved56[29]=(uint8_t)(elapsed/64>255?255:elapsed/64);
        restore45(rt);
    }
    __sync_synchronize();
    rt->ctrl->exit_flag=1; /* final shared-memory access */
    return status;
}

static int g_ui_last_stage = -1;
static int g_ui_last_pct   = -1;
static int g_ui_last_file  = -1;
static int g_ui_last_peers = -1;
static uint32_t g_ui_last_kbps = 0;
static int g_pick_cursor   = 0;
static int g_pick_confirmed = -1;
static long g_ui_last_draw_ms = 0;
static char g_ui_last_detail[96];

static void rt_ui_reset_dirty(void) {
    g_ui_last_stage = -1;
    g_ui_last_pct   = -1;
    g_ui_last_file  = -1;
    g_ui_last_peers = -1;
    g_ui_last_kbps  = 0;
    g_pick_cursor   = 0;
    g_pick_confirmed = -1;
    g_ui_last_draw_ms = 0;
    g_ui_last_detail[0] = 0;
}

/* ASKING has already painted the fixed backdrop. While UPLOAD is active,
 * only this worker owns the canvas, staging buffer and FB flip. It reads a
 * value snapshot, never the live TCP state, gallery, keys or heartbeat. */
static struct {
    pthread_t tid;
    pthread_mutex_t mutex;
    pthread_cond_t ready;
    int started, stop, pending;
    struct ad_progress latest;
} g_upload_ui = { .mutex = PTHREAD_MUTEX_INITIALIZER, .ready = PTHREAD_COND_INITIALIZER };

static void *rt_upload_ui_worker(void *arg) {
    struct cam_rt *rt = arg;
    struct ad_progress shown;
    int first = 1;
    pthread_mutex_lock(&g_upload_ui.mutex);
    for (;;) {
        while (!g_upload_ui.pending && !g_upload_ui.stop)
            pthread_cond_wait(&g_upload_ui.ready, &g_upload_ui.mutex);
        if (!g_upload_ui.pending) break;
        /* Compare against the last painted frame, even when updates coalesce. */
        int full = first || shown.slow_hint != g_upload_ui.latest.slow_hint ||
                   strcmp(shown.peer_name, g_upload_ui.latest.peer_name);
        int detail = full || strcmp(shown.detail, g_upload_ui.latest.detail);
        shown = g_upload_ui.latest;
        g_upload_ui.pending = 0;
        pthread_mutex_unlock(&g_upload_ui.mutex);
#ifdef AD_UI_TEST
        test_ui_before_paint();
#endif
        ui_render_dialog(&shown,0);
        int from = detail ? 248 : 300;
        if (shown.slow_hint) from = detail ? 240 : 276;
        rt_publish_band(rt, full ? 190 : from, full ? 410 : 350);
        rt->painted_hints |= shown.slow_hint;
#ifdef AD_UI_TEST
        test_ui_after_paint();
#endif
        first = 0;
        pthread_mutex_lock(&g_upload_ui.mutex);
    }
    pthread_mutex_unlock(&g_upload_ui.mutex);
    return NULL;
}

/* Single producer. Never wait on conversion or uncached framebuffer writes. */
static int rt_upload_ui_submit(struct cam_rt *rt) {
    if (!g_upload_ui.started) {
        g_upload_ui.stop = 0;
        if (pthread_create(&g_upload_ui.tid, NULL, rt_upload_ui_worker, rt) != 0)
            return 0; /* Preserve synchronous display if out of resources. */
        g_upload_ui.started = 1;
    }
    pthread_mutex_lock(&g_upload_ui.mutex);
    g_upload_ui.latest = rt->ui.prog;
    g_upload_ui.pending = 1;
    pthread_cond_broadcast(&g_upload_ui.ready);
    pthread_mutex_unlock(&g_upload_ui.mutex);
    return 1;
}

static void rt_upload_ui_stop(int discard) {
    if (!g_upload_ui.started) return;
    pthread_mutex_lock(&g_upload_ui.mutex);
    if (discard) g_upload_ui.pending = 0;
    g_upload_ui.stop = 1;
    pthread_cond_broadcast(&g_upload_ui.ready);
    pthread_mutex_unlock(&g_upload_ui.mutex);
    pthread_join(g_upload_ui.tid, NULL);
    g_upload_ui.started = 0;
}

/* At paint cadence, use the selected phone's paired channel lists. The
 * local intersection can be smaller and a single burst can look slow. */
static int ui_slow_upload(const struct ad_net_ctx *n, const struct ad_progress *p, unsigned up_ms) {
    const struct ad_diag5 *d = &n->diag;
    const struct ad8_tracker *j = &d->joint;
    if (p->stage != AD_ST_UPLOAD || p->bytes_sent >= p->bytes_total ||
        !n->upload_t0_ms || j->phase != AD8_UPLOAD || !j->valid_up ||
        up_ms - j->track.seen >= AD19_FRESH || !j->audit.usable ||
        j->audit.masks[0] != d->ch6 || j->audit.masks[1] != d->ch6)
        return 0;
    unsigned span = up_ms - d->slot_ms;
    if (d->slot_class == 1) return span >= 3000;
    /* At 2–4 slots require both a slow five-second-or-longer interval
     * and a low current rate. Never suggest changing Wi-Fi on a short dip. */
    if (d->slot_class != 2 || span < 5000 || !p->kbps || p->kbps >= 150) return 0;
    uint64_t moved = n->upload_acked_bytes - d->slot_base;
    return moved && moved * 1000 < 150ULL * 1024 * span ? 2 : 0;
}

static int rt_ui_progress_cb(const struct ad_progress *prog, void *ud) {
    struct cam_rt *rt = (struct cam_rt *)ud;
    if (prog->stage != AD_ST_UPLOAD) rt_upload_ui_stop(1);
    int k;
    int pick_dirty = 0;
    while ((k = rt_pop_key(rt)) != 0) {
        if (k == AD_KEY_MENU) {
            if(prog->stage==AD_ST_DONE){rt->leave45=1;continue;}
            if (prog->stage<=AD_ST_UPLOAD)
                rt->cancel_share=1;
            return 1;
        }
        if (prog->stage == AD_ST_PICK && prog->peer_count > 0) {
            if (k == AD_KEY_UP || k == AD_KEY_LEFT || k == AD_KEY_FDIAL_PREV || k == AD_KEY_RDIAL_PREV) {
                if (g_pick_cursor > 0) { g_pick_cursor--; pick_dirty = 1; }
            } else if (k == AD_KEY_DOWN || k == AD_KEY_RIGHT || k == AD_KEY_FDIAL_NEXT || k == AD_KEY_RDIAL_NEXT) {
                if (g_pick_cursor + 1 < prog->peer_count) { g_pick_cursor++; pick_dirty = 1; }
            } else if (k == AD_KEY_OK || k == AD_KEY_INFO || k == AD_KEY_PLAY || k == AD_KEY_S2) {
                g_pick_confirmed = g_pick_cursor;
            }
        }
    }
    if (prog->peer_count > 0 && g_pick_cursor >= prog->peer_count)
        g_pick_cursor = prog->peer_count - 1;

    rt->ui.prog = *prog;
    rt->ui.prog.peer_sel = g_pick_cursor;
    if (rt->share_ms && prog->stage==AD_ST_PICK && !rt->net.diag.picker_ms)
        rt->net.diag.picker_ms=(unsigned)ad_now_ms()-(unsigned)rt->share_ms+1;
    if (rt->preparing && !rt->cancel_share && prog->stage<=AD_ST_CONNECT)
        rt_prepare_tick(rt);

    if (prog->stage == AD_ST_PICK && g_pick_confirmed >= 0 && g_pick_confirmed < prog->peer_count) {
        int chosen = g_pick_confirmed;
        g_pick_confirmed = -1;
        return 100 + chosen;
    }

    long now = ad_now_ms();
    int pct = 0;
    if (prog->stage == AD_ST_UPLOAD && prog->bytes_total > 0)
        pct = (int)((prog->bytes_sent * 100ULL) / prog->bytes_total);
    int stage_changed = ((int)prog->stage != g_ui_last_stage) || (prog->peer_count != g_ui_last_peers);
    int need_draw = stage_changed || pick_dirty ||
                    (prog->cur_file != g_ui_last_file) ||
                    (strcmp(prog->detail, g_ui_last_detail) != 0) ||
                    (prog->stage == AD_ST_UPLOAD && g_ui_last_kbps == 0 && prog->kbps > 0) ||
                    (prog->stage == AD_ST_UPLOAD && (now - g_ui_last_draw_ms >= 350) &&
                     (pct != g_ui_last_pct || now - g_ui_last_draw_ms >= 700 || g_ui_last_draw_ms == 0));
    if (need_draw) {
        int first_modal = g_ui_last_stage < 0;
        g_ui_last_stage = (int)prog->stage;
        g_ui_last_pct   = pct;
        g_ui_last_file  = prog->cur_file;
        g_ui_last_peers = prog->peer_count;
        g_ui_last_kbps  = prog->kbps;
        g_ui_last_draw_ms = now;
        strncpy(g_ui_last_detail, prog->detail, sizeof(g_ui_last_detail) - 1);
        g_ui_last_detail[sizeof(g_ui_last_detail) - 1] = 0;
        /* Use the continuous one-slot interval, not a short burst rate.
         * Update only at the existing paint cadence. */
        struct ad_net_ctx *n=&rt->net;
        unsigned up_ms=(unsigned)now-(unsigned)n->upload_t0_ms;
        rt->ui.prog.slow_hint = ui_slow_upload(n, prog, up_ms);
        if (prog->stage==AD_ST_UPLOAD && n->upload_t0_ms && n->diag.slot_class==1 &&
            now-n->last_live_af_ms<1500 && prog->bytes_sent<prog->bytes_total) {
            long span=now-n->upload_t0_ms-n->diag.slot_ms;
            uint64_t moved=n->upload_acked_bytes-n->diag.slot_base;
            if (span>=5000 && moved>=1024 && now-n->last_ack_ms<2500) {
                unsigned eta=(unsigned)(((prog->bytes_total-prog->bytes_sent)*span/moved+999)/1000);
                snprintf(rt->ui.prog.detail,sizeof(rt->ui.prog.detail),"%s %d/%d  剩余 %u:%02u",
                         prog->cur_name,prog->cur_file,prog->total_files,eta/60,eta%60);
            }
        }
        int done=prog->stage==AD_ST_DONE;
        int terminal=done || (prog->stage==AD_ST_ERR && n->diag.joint.upload);
        if(terminal)rt_sync_diag(rt,done?"DONE":"END");
        if(done){
            rt->ui.prog.countdown46=30;
            snprintf(rt->ui.prog.detail,sizeof rt->ui.prog.detail,"照片已发送");
        }
        /* D5 ui_us measures time spent by the network thread on the display. */
        uint64_t paint = rt->net.upload_t0_ms ? ad_now_us() : 0;
        if (prog->stage == AD_ST_UPLOAD && rt_upload_ui_submit(rt)) {
            rt->ctrl->a53_alive = rt->ctrl->a53_alive + 1u;
        } else {
            if (first_modal) rt_present(rt);
            else if (stage_changed) rt_present_band(rt, 100, 500);
            else rt_present_band(rt, 110, 490);
            rt->painted_hints |= rt->ui.prog.slow_hint;
        }
        if(done)rt->done_at45=(unsigned)ad_now_ms();
        if(!terminal)rt_sync_diag(rt, stage_changed ? "STAGE" : "LIVE");
        if (paint) rt->net.diag.ui_us += ad_now_us() - paint;
    } else {
        rt->ctrl->a53_alive = rt->ctrl->a53_alive + 1u;
    }
    return 0;
}

/* ==================== Zero-Stall Cached A53 RAM Buffer + Async MN103E SD Double-Buffering ==================== */
static uint8_t *g_ram_file      = NULL;
static uint32_t g_ram_file_cap  = 0;
static uint32_t g_cur_file_sz   = 0;
static int      g_ram_photo_idx = -1;
static int      g_bg_sd_idx     = -1;
static struct ad_send_item g_batch_items[64];
static int g_prepare_error;
static long g_sd_started;
static int      g_batch_nitems  = 0;

static void rt_collect_bg_sd(struct cam_rt *rt) {
    if (g_bg_sd_idx < 0 || rt->ctrl->sd_cmd != AD_SD_IDLE) return;
    __sync_synchronize();
    if (rt->ctrl->sd_idx == (uint32_t)g_bg_sd_idx && rt->ctrl->sd_err == 0 &&
        rt->ctrl->sd_bytes > 0 && rt->ctrl->sd_bytes<=AD_FILE_MAX) {
        g_p3_photo_idx = g_bg_sd_idx;
        g_p3_file_sz   = rt->ctrl->sd_bytes;
        g_photos_ram[g_bg_sd_idx].file_size = g_p3_file_sz;
    } else {
        g_p3_photo_idx = -1;
        g_p3_file_sz   = 0;
    }
    g_bg_sd_idx = -1;
}

static void rt_wait_bg_sd(struct cam_rt *rt) {
    if (g_bg_sd_idx < 0) return;
    long t0 = ad_now_ms();
    while (rt->ctrl->sd_cmd != AD_SD_IDLE && ad_now_ms() - t0 < 15000) {
        if (rt->radio_up && g_bg_paused && (!g_bg_started || g_bg_pause_req)) ad_net_poll(&rt->net, 2, 1, NULL);
        else usleep(2500);
        rt->ctrl->a53_alive = rt->ctrl->a53_alive + 1u;
    }
    rt_collect_bg_sd(rt); /* Leave a timed-out mailbox owned until completion. */
}

static void rt_start_bg_sd(struct cam_rt *rt, int photo_idx) {
    rt_wait_bg_sd(rt);
    if (rt->ctrl->sd_cmd!=AD_SD_IDLE || photo_idx < 0 || g_ram_photo_idx == photo_idx || g_p3_photo_idx == photo_idx) return;
    g_sd_started=ad_now_ms();
    g_p3_revision60++;
    g_p3_copied=0;
    g_p3_photo_idx = -1;
    g_p3_file_sz   = 0;
    rt->ctrl->sd_idx   = (uint32_t)photo_idx;
    rt->ctrl->sd_bytes = 0;
    rt->ctrl->sd_err   = 0;
    __sync_synchronize();
    rt->ctrl->sd_cmd   = AD_SD_READ_FULL;
    g_bg_sd_idx        = photo_idx;
}

#include "prefetch.h"

static int rt_copy_p3_to_ram(struct cam_rt *rt, int photo_idx, uint32_t sz, int incremental) {
    if (sz == 0 || sz > AD_FILE_MAX) return -1;
    uint32_t need = g_ring60.cap ? align60(sz) : (sz + 16u) & ~15u;
    if (need > g_ram_file_cap) {
        uint8_t *nb = (uint8_t *)realloc(g_ram_file, need);
        if (!nb) return -1;
        g_ram_file = nb;
        g_ram_file_cap = need;
    }
    /* Copy in 64 KiB slices while polling Wi-Fi so zero packets are dropped! */
    /* Publish the RAM identity only after the last byte. Changing the
     * shared buffer resets g_p3_copied, including after a cancelled pick. */
    g_ram_photo_idx=-1;
    g_cur_file_sz=0;
    uint32_t off = g_p3_copied;
    while (off < sz) {
        uint32_t chunk = sz - off;
        if (chunk > STAGE60_BLOCK) chunk = STAGE60_BLOCK;
        rt_copy_block60(rt, at60(g_ring60.head, off), off, chunk);
        off += chunk;
        if (incremental && off<sz && off-g_p3_copied>=524288u) {
            g_p3_copied=off;
            return 1;
        }
        if (!incremental && rt->radio_up && g_bg_paused) ad_net_poll(&rt->net, 0, 1, NULL);
        rt->ctrl->a53_alive = rt->ctrl->a53_alive + 1u;
    }
    g_p3_copied = 0;
    g_ram_photo_idx = g_ring60.head ? -1 : photo_idx;
    g_cur_file_sz   = sz;
    return 0;
}

static int rt_prep_file_cb(int photo_idx, uint32_t *out_size, void *ud) {
    struct cam_rt *rt = (struct cam_rt *)ud;
    uint32_t expected = g_ring60.next_size;
    g_ring60.next_size = 0; /* SD wait and foreground copy may poll the network. */
    /* Instant 0.000ms cache hit when preloaded in A53 cached RAM! */
    if (g_ram_photo_idx == photo_idx && g_cur_file_sz > 0) {
        *out_size = g_cur_file_sz;
    } else {
        rt_wait_bg_sd(rt);
        uint32_t sz = 0;
        if (g_p3_photo_idx == photo_idx && g_p3_file_sz > 0) {
            sz = g_p3_file_sz;
        } else {
            sz = rt_sd_rpc(rt, AD_SD_READ_FULL, photo_idx);
            if (sz > 0) { g_p3_photo_idx = photo_idx; g_p3_file_sz = sz; }
        }
        if (expected) rt_switch60(rt, photo_idx, sz, expected);
        if (sz == 0 || rt_copy_p3_to_ram(rt, photo_idx, sz, 0) != 0) {
            g_cur_file_sz = 0; g_ram_photo_idx = -1; return -1;
        }
        *out_size = sz;
    }
    /* Pipeline next photo in batch on MN103E in parallel while A53 streams current photo over Wi-Fi! */
    if (g_batch_nitems > 1) {
        for (int k = 0; k + 1 < g_batch_nitems; k++) {
            if (g_batch_items[k].photo_idx == photo_idx) {
                int next_idx = g_batch_items[k + 1].photo_idx;
                if (g_bg_sd_idx < 0 && next_idx != g_ram_photo_idx && next_idx != g_p3_photo_idx)
                    rt_start_bg_sd(rt, next_idx);
                g_ring60.next_idx = next_idx;
                g_ring60.next_size = g_batch_items[k + 1].file_size;
                g_ring60.revision = g_p3_revision60;
                break;
            }
        }
    }
    return 0;
}

static int rt_read_slice_cb(uint32_t offset, uint8_t *dst, uint32_t len, void *ud) {
    (void)ud;
    if (!g_ram_file || offset > g_cur_file_sz || len > g_cur_file_sz - offset) return -1;
    if (g_ring60.cap && offset != g_ring60.consumed) return -1;
    uint32_t pos = at60(g_ring60.head, offset);
    uint32_t take = g_ring60.cap ? g_ring60.cap - pos : len;
    if (take > len) take = len;
    memcpy(dst, g_ram_file + pos, take);
    if (take < len) memcpy(dst + take, g_ram_file, len - take);
    g_ring60.consumed = offset + len;
    return 0;
}

/* The foreground thread is the only owner of the SD mailbox. Do not send
 * another request until the previous full read, even a cancelled one, has
 * completed. Gallery redraws can still use the in-RAM thumbnail cache. */
static int rt_photo_plan(struct cam_rt *rt) {
    int count=rt->ui.sel_count;
    if (!count && rt->ui.photo_count>0) count=1;
    if (count>64) count=64;
    g_batch_nitems=count;
    g_prepare_error=0;
    for (int i=0;i<rt->ui.photo_count;i++) {
        int rank=rt->ui.sel_count ? rt->ui.sel_order[i] : (i==rt->ui.cursor);
        if (rank<1 || rank>count) continue;
        struct ad_send_item *it=&g_batch_items[rank-1];
        it->photo_idx=i;
        memcpy(it->filename,rt->ui.photos[i].name,sizeof(rt->ui.photos[i].name));
        it->filename[sizeof(rt->ui.photos[i].name)-1]=0;
        it->file_size=rt->ui.photos[i].file_size;
    }
    return count;
}

static int rt_sd_harvest(struct cam_rt *rt) {
    if (g_bg_sd_idx<0) return rt->ctrl->sd_cmd==AD_SD_IDLE;
    int i=g_bg_sd_idx;
    if (rt->ctrl->sd_cmd!=AD_SD_IDLE) {
        if (ad_now_ms()-g_sd_started>15000) g_prepare_error=1;
        return 0;
    }
    __sync_synchronize();
    rt_wait_bg_sd(rt);
    if (g_p3_photo_idx!=i) {
        for(int k=0;k<g_batch_nitems;k++)
            if(g_batch_items[k].photo_idx==i)g_prepare_error=1;
    }
    return 1;
}

/* 0 = SD busy, 1 = RAM copy in progress, 2 = exact sizes ready, -1 = failure.
 * Read the first photo only once and retain it in RAM. The MN stat command
 * scans an entire JPEG too, so use a full read and retain #2 when possible. */
static int rt_prepare_tick(struct cam_rt *rt) {
    if (!rt_sd_harvest(rt)) return g_prepare_error?-1:0;
    if (g_prepare_error || g_batch_nitems<1) return -1;
    int idx=g_batch_items[0].photo_idx;
    if (g_ram_photo_idx!=idx || !g_cur_file_sz) {
        if (g_p3_photo_idx!=idx) {
            rt_start_bg_sd(rt,idx);
            return 0;
        }
        int rc=rt_copy_p3_to_ram(rt,idx,g_p3_file_sz,1);
        if (rc<0)g_prepare_error=1;
        if (rc)return rc;
    }
    g_batch_items[0].file_size=g_cur_file_sz;
    for (int k=g_batch_nitems-1;k>=1;k--) {
        int i=g_batch_items[k].photo_idx;
        uint32_t sz=g_photos_ram[i].file_size;
        if (!sz) {
            rt_start_bg_sd(rt,i);
            return 0;
        }
        if (sz>AD_FILE_MAX) return -1;
        g_batch_items[k].file_size=sz;
    }
    return 2;
}

/* Called once after TLS and before constructing /Ask. Never send speculative
 * file sizes. The final wait still services ACKs, heartbeats and MENU. */
static int rt_finish_photos(struct ad_progress *prog, const uint8_t **icon,
                            size_t *icon_len, void *ud) {
    struct cam_rt *rt=ud;
    static uint8_t jp2[57344];
    long start=ad_now_ms();
    int rc;
    rt->preparing=0;
    while ((rc=rt_prepare_tick(rt))<2) {
        if (rc<0 || rt->net.peer_closed || ad_now_ms()-start>30000) return -1;
        int known=0;
        for(int k=0;k<g_batch_nitems;k++)known+=!!g_photos_ram[g_batch_items[k].photo_idx].file_size;
        snprintf(prog->detail,sizeof(prog->detail),"正在准备所选照片... %d / %d",known,g_batch_nitems);
        if (rt_ui_progress_cb(prog,ud)==1) return -2;
        ad_net_poll(&rt->net,rc?0:2,1,NULL);
    }
    rt->net.diag.finish_ms=(unsigned)(ad_now_ms()-start)+1;
    int first=g_batch_items[0].photo_idx;
    *icon_len=build_photo_jp2_icon(first,g_ram_file,g_cur_file_sz,jp2,sizeof(jp2));
    *icon=*icon_len>64?jp2:NULL;
    if(g_batch_nitems>=2)rt_start_bg_sd(rt,g_batch_items[1].photo_idx);
    rt_reserve60(rt);
    return 0;
}

/* The MN full-file read is non-preemptible. In gallery mode only collect
 * a cancelled request and decode thumbnails. INFO owns full-file reads. */
static int rt_gallery_idle(struct cam_rt *rt,int prefetch) {
    if(rt->ui.modal_open || !rt_sd_harvest(rt)) return 0;
    return rt_ensure_page_thumbs(rt,prefetch);
}

static void rt_back_to_gallery(struct cam_rt *rt) {
    /* Resume candidate observations after MENU even during connect/Ask. */
    rt->net.diag.joint.phase=0;
    rt->net.boot27.pick=0;
    rt->preparing=0;
    rt->cancel_share=0;
    rt->ui.modal_open=0;
    /* Do not let a queued repeat of the same press fall through to gallery exit. */
    while(rt->ctrl->key_tail!=rt->ctrl->key_head &&
          rt->ctrl->keys[rt->ctrl->key_tail & (AD_KEY_RING_SZ-1)]==AD_KEY_MENU)
        (void)rt_pop_key(rt);
    rt_ui_reset_dirty();
    g_batch_nitems=0;
    g_prepare_error=0;
    rt_present(rt);
    bg_radio_resume();
}

static void rt_do_send(struct cam_rt *rt) {
    if (rt->ui.photo_count<=0) return;
    rt->published45=0;
    rt->painted_hints=0;
    long prepare_start=rt->share_ms=ad_now_ms();
    int nitems=rt_photo_plan(rt);
    if (!nitems) return;
    rt->ui.modal_open=1;
    rt->cancel_share=0;
    memset(&rt->ui.prog,0,sizeof(rt->ui.prog));
    rt->ui.prog.stage=AD_ST_WAKE;
    rt->ui.prog.total_files=nitems;
    /* Submit the first outstanding read without waiting for all photos. */
    rt_prepare_tick(rt);
    if (!rt->radio_up) {
        snprintf(rt->ui.prog.detail,sizeof(rt->ui.prog.detail),"正在初始化 Wi-Fi/BLE 射频...");
        rt_present(rt);
    }
    bg_radio_pause(rt);
    int rrc=rt->radio_up?0:rt_bringup_radio(rt);
    if (rrc != 0) {
        rt->ui.prog.stage=AD_ST_ERR;
        snprintf(rt->ui.prog.detail,sizeof(rt->ui.prog.detail),
                 "射频失败 rc=%d sdio=%d w0=%d p=%04x",
                 rrc,g_radio_sdio_ok,g_radio_wlan_ok,(unsigned)(g_radio_ping & 0xffffu));
        rt_sync_diag(rt,"RADIO_ERR");
        rt_present(rt);
        return;
    }
    rt->prepare_ms=(int)(ad_now_ms()-prepare_start);
    rt->preparing=1;
    rt_ui_reset_dirty();
    rt->net.share_start20=(unsigned)rt->share_ms;
    rt_bind_stage60(rt, 1);
    int xrc=ad_run_transfer(&rt->net,g_batch_items,nitems,rt_finish_photos,
            rt_prep_file_cb,rt_read_slice_cb,rt_ui_progress_cb,rt);
    rt_bind_stage60(rt, 0);
    rt_upload_ui_stop(1);
    rt->preparing=0;
    if (rt->cancel_share) {
        if (rt->net.diag.joint.upload) rt_sync_diag(rt,"END");
        rt_back_to_gallery(rt);
        return;
    }
    if(!rt->published45)rt_sync_diag(rt,(xrc==0)?"DONE":"END");
    rt->net.diag.joint.phase=0;
    rt_wait_bg_sd(rt);
    if(rt->ui.prog.stage==AD_ST_DONE)rt->done_at45=(unsigned)ad_now_ms();
}

int main(int argc, char **argv) {
    long start_ms = ad_now_ms();
    if (argc < 2) { fprintf(stderr, "ADUI: missing pool_bus arg\n"); return 1; }
    /* True UNIX double-fork daemonization when launched from Port 14 `:cc` so tcmd_svc
     * returns in <10ms with ZERO open pipe FDs, ZERO SIGHUP, and ZERO deadlock! */
    if (argc >= 3 && strcmp(argv[2], "--daemon") == 0) {
        pid_t p = fork();
        if (p < 0) return 10;
        if (p > 0) _exit(0);
        setsid();
        p = fork();
        if (p < 0) _exit(11);
        if (p > 0) _exit(0);
        int fd_null = open("/dev/null", O_RDONLY);
        if (fd_null >= 0) { dup2(fd_null, 0); if (fd_null > 2) close(fd_null); }
        int fd_log = open("/tmp/airdrop_ui.log", O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd_log >= 0) { dup2(fd_log, 1); dup2(fd_log, 2); if (fd_log > 2) close(fd_log); }
        for (int fd = 3; fd < 64; fd++) close(fd);
    }
    uint64_t pool_bus = (uint64_t)strtoul(argv[1], NULL, 16);
    uint64_t mn_uc = (pool_bus < 0x80000000ULL) ? (pool_bus + 0x40000000ULL) : pool_bus;
    int fd_sync = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd_sync < 0) { fprintf(stderr, "ADUI: open /dev/mem failed\n"); return 2; }

    /* Exact OM-3 Cortex-A53 Pool-3 physical DDR candidates (verified in a53raw64.c!) */
    uint64_t cands[4] = {
        0x200000000ULL + mn_uc,
        0x200000000ULL + (pool_bus & 0x3fffffffULL),
        0x200000000ULL + (mn_uc - 0x40000000ULL),
        (pool_bus & 0x3fffffffULL) + 0x40000000ULL,
    };
    uint64_t phys_base = 0;
    void *ctrl_map = MAP_FAILED;
    for (int i = 0; i < 4; i++) {
        uint64_t ctrl_phys = cands[i] + AD_CTRL_OFF;
        off_t pbase = (off_t)(ctrl_phys & ~0xfffULL);
        size_t poff = (size_t)(ctrl_phys & 0xfffULL);
        void *m = mmap(NULL, 8192, PROT_READ | PROT_WRITE, MAP_SHARED, fd_sync, pbase);
        if (m != MAP_FAILED) {
            struct airdrop_ctrl *cand_c = (struct airdrop_ctrl *)((uint8_t *)m + poff);
            if (cand_c->magic == AD_CTRL_MAGIC) {
                phys_base = cands[i];
                ctrl_map = (void *)cand_c;
                break;
            }
            munmap(m, 8192);
        }
    }
    if (ctrl_map == MAP_FAILED) {
        fprintf(stderr, "ADUI: failed to find ADUI magic for pool_bus=0x%llx\n", (unsigned long long)pool_bus);
        close(fd_sync);
        return 3;
    }

    static struct cam_rt rt;
    memset(&rt, 0, sizeof(rt));
    rt.ctrl = (struct airdrop_ctrl *)ctrl_map;
    rt.ctrl->a53_alive = 1; /* signal MN103E watchdog immediately! */
    __sync_synchronize();

    /* Map Pool-3 regions with page-aligned off_t (handles any non-4K-aligned Pool-3 base!) */
    #define MAP_P3(off_bytes, len_bytes) ({ \
        uint64_t _pa = phys_base + (uint64_t)(off_bytes); \
        off_t _pb = (off_t)(_pa & ~0xfffULL); \
        size_t _po = (size_t)(_pa & 0xfffULL); \
        void *_mm = mmap(NULL, (size_t)(len_bytes) + _po + 4096u, PROT_READ | PROT_WRITE, MAP_SHARED, fd_sync, _pb); \
        (_mm == MAP_FAILED) ? (uint8_t *)MAP_FAILED : ((uint8_t *)_mm + _po); \
    })
    rt.fb0       = MAP_P3(0, AD_FB_PAIR_SZ * 2);
    rt.fb1       = (rt.fb0 == (uint8_t *)MAP_FAILED) ? rt.fb0 : (rt.fb0 + AD_FB_PAIR_SZ);
    rt.photos    = (struct airdrop_photo_entry *)MAP_P3(AD_LIST_OFF, 0x10000);
    rt.thumb_buf = MAP_P3(AD_THUMB_OFF, AD_THUMB_MAX);
    rt.file_buf  = MAP_P3(AD_FILE_OFF, AD_FILE_MAX);
    #undef MAP_P3

    /* Map MN103E v0.8.0-a16 A53_REP_UC (0xa0356980) & AD_REP_LEN_UC (0xa103a4bc) for live SD ADDIAG.TXT! */
    if (phys_base >= 0x280000000ULL) {
        void *mr1 = mmap(NULL, 8192, PROT_READ | PROT_WRITE, MAP_SHARED, fd_sync, (off_t)0x2a0356000ULL);
        void *mr2 = mmap(NULL, 8192, PROT_READ | PROT_WRITE, MAP_SHARED, fd_sync, (off_t)0x2a103a000ULL);
        if (mr1 != MAP_FAILED && mr2 != MAP_FAILED) {
            g_mn_rep_w32 = (volatile uint32_t *)((uint8_t *)mr1 + 0x980);
            g_mn_rep_len = (volatile uint32_t *)((uint8_t *)mr2 + 0x4bc);
            g_mn_rep_ok  = -1;
        }
    }
    if (rt.fb0 == (uint8_t *)MAP_FAILED || (void *)rt.photos == MAP_FAILED ||
        rt.thumb_buf == (uint8_t *)MAP_FAILED || rt.file_buf == (uint8_t *)MAP_FAILED) {
        fprintf(stderr, "ADUI: region mmap failed\n");
        rt.ctrl->exit_flag = 1;
        return 4;
    }

    tcache_init();
    rt.ui.photo_count = (int)rt.ctrl->photo_count;
    if (rt.ui.photo_count > AD_MAX_PHOTOS) rt.ui.photo_count = AD_MAX_PHOTOS;
    /* Copy photo directory entries from /dev/mem into normal RAM via 32-bit aligned reads! */
    if (rt.ui.photo_count > 0) {
        uint32_t nwords = ((uint32_t)rt.ui.photo_count * sizeof(struct airdrop_photo_entry)) / 4u;
        uint32_t *d32 = (uint32_t *)g_photos_ram;
        volatile uint32_t *s32 = (volatile uint32_t *)rt.photos;
        for (uint32_t i = 0; i < nwords; i++) d32[i] = s32[i];
    }
    rt.ui.photos = g_photos_ram;
    rt.ui.cursor = 0;
    rt.ui.zoom   = DEFAULT_ZOOM; /* Default 4x3 (12 photos / page) */
    rt_present(&rt);
    rt.frame_ms = (int)(ad_now_ms() - start_ms);

    /* Discover peers while browsing. Sending always requires INFO. */
    bg_radio_start(&rt);
    rt_ensure_page_thumbs(&rt, 0);

    int running = 1;
    long last_key_ms = ad_now_ms();
    while (running && !rt.leave45) {
        rt.ctrl->a53_alive = rt.ctrl->a53_alive + 1u;
        int k = rt_pop_key(&rt);
        if (k == 0) {
            if(idle_exit45(&rt,(unsigned)ad_now_ms()))break;
            int allow_pf = (ad_now_ms() - last_key_ms >= 150);
            int more=rt_gallery_idle(&rt,allow_pf);
            if (!more) usleep(8000);
            continue;
        }
        last_key_ms = ad_now_ms();
        if (rt.ui.modal_open) {
            if (k == AD_KEY_OK) {
                if (rt.ui.prog.stage == AD_ST_DONE && rt.ui.sel_count > 0) {
                    memset(rt.ui.sel_order, 0, sizeof(rt.ui.sel_order));
                    rt.ui.sel_count = 0;
                }
                rt_back_to_gallery(&rt);
            } else if (k == AD_KEY_MENU) {
                if (rt.ui.prog.stage==AD_ST_PICK || rt.ui.prog.stage==AD_ST_WAKE)
                    rt_back_to_gallery(&rt);
                else running = 0;
            }
            continue;
        }
        /* Coalesce queued navigation/zoom steps into ONE single crisp repaint (zero drift/lag!) */
        int dirty = 0, trig_send = 0, only_ok=1;
        do {
            if(k!=AD_KEY_OK)only_ok=0;
            int cols = ui_cols(&rt.ui);
            switch (k) {
                case AD_KEY_RIGHT:
                case AD_KEY_FDIAL_NEXT:
                    if (rt.ui.cursor + 1 < rt.ui.photo_count) { rt.ui.cursor++; dirty = 1; }
                    break;
                case AD_KEY_LEFT:
                case AD_KEY_FDIAL_PREV:
                    if (rt.ui.cursor > 0) { rt.ui.cursor--; dirty = 1; }
                    break;
                case AD_KEY_DOWN:
                    if (cols == 1) {
                        if (rt.ui.cursor + 1 < rt.ui.photo_count) { rt.ui.cursor++; dirty = 1; }
                    } else if (rt.ui.cursor + cols < rt.ui.photo_count) {
                        rt.ui.cursor += cols; dirty = 1;
                    } else if (rt.ui.photo_count > 0 && rt.ui.cursor != rt.ui.photo_count - 1) {
                        rt.ui.cursor = rt.ui.photo_count - 1; dirty = 1;
                    }
                    break;
                case AD_KEY_UP:
                    if (cols == 1) {
                        if (rt.ui.cursor > 0) { rt.ui.cursor--; dirty = 1; }
                    } else if (rt.ui.cursor - cols >= 0) {
                        rt.ui.cursor -= cols; dirty = 1;
                    } else if (rt.ui.cursor != 0) {
                        rt.ui.cursor = 0; dirty = 1;
                    }
                    break;
                case AD_KEY_RDIAL_NEXT: /* Rear Dial CW -> Zoom In (5x4 -> 4x3 -> 3x2 -> 1x1) */
                    if (rt.ui.zoom > 0) { rt.ui.zoom--; dirty = 1; }
                    break;
                case AD_KEY_RDIAL_PREV: /* Rear Dial CCW -> Zoom Out (1x1 -> 3x2 -> 4x3 -> 5x4) */
                    if (rt.ui.zoom + 1 < ZOOM_LEVELS) { rt.ui.zoom++; dirty = 1; }
                    break;
                case AD_KEY_OK:
                    ui_toggle_select(&rt.ui, rt.ui.cursor);
                    dirty = 1;
                    break;
                case AD_KEY_DELETE:
                    ui_clear_or_select_page(&rt.ui);
                    dirty = 1;
                    break;
                case AD_KEY_INFO:
                case AD_KEY_PLAY:
                case AD_KEY_S2:
                    trig_send = 1;
                    break;
                case AD_KEY_MENU:
                    running = 0;
                    break;
            }
            if (!running || trig_send) break;
        } while ((k = rt_pop_key(&rt)) != 0);

        if (running && trig_send) {
            rt_do_send(&rt);
        } else if (running && dirty) {
            if(only_ok) rt_present_selection(&rt);
            else rt_present(&rt);
        }
    }

    unsigned status=exit56(&rt,rt.terminal45?1500:15000);
    /* Skip stdio locks if the radio worker is still inside a driver. */
    if(status&X56_TIMEOUT)_exit(0);
    return 0;
}

#ifndef AD_UI_TEST
/* Custom _start for OM-3 glibc 2.25 compatibility (no GLIBC_2.34 __libc_start_main!) */
void _start_c(int argc, char **argv) {
    int rc = main(argc, argv);
    fflush(NULL);
    _exit(rc);
}
__asm__(
    ".global _start\n"
    "_start:\n"
    "  ldr r0, [sp]\n"
    "  add r1, sp, #4\n"
    "  bic sp, sp, #7\n"
    "  bl _start_c\n"
);

#endif
#endif
