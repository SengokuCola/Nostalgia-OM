/* Host simulation of the actual progress callback with two in-memory TFT/EVF pairs.
 * gcc -O2 -ffunction-sections -fdata-sections -Wl,--gc-sections -pthread \
 *     test_upload_ui.c -lssl -lcrypto -lz -lm -o /tmp/ad_ui_test && /tmp/ad_ui_test */
#define AD_UI_TEST 1
static void test_ui_before_paint(void);
static void test_ui_after_paint(void);
#define main camera_main
#include "airdrop_ui.c"
#undef main
#include <assert.h>

static struct cam_rt rt;
static struct airdrop_ctrl ctrl;
static uint8_t fb[3][AD_FB_PAIR_SZ] __attribute__((aligned(8)));
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static int hold, started, painted;

static void test_ui_before_paint(void) {
    pthread_mutex_lock(&lock);
    ++started;
    pthread_cond_broadcast(&changed);
    while (hold) pthread_cond_wait(&changed, &lock);
    pthread_mutex_unlock(&lock);
}

static void test_ui_after_paint(void) {
    pthread_mutex_lock(&lock);
    ++painted;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&lock);
}

static void hold_worker(int block) {
    pthread_mutex_lock(&lock);
    hold = block;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&lock);
}

static void await_count(const int *count, int target) {
    pthread_mutex_lock(&lock);
    while (*count < target) pthread_cond_wait(&changed, &lock);
    assert(*count == target);
    pthread_mutex_unlock(&lock);
}

static void show(struct ad_progress *p, enum ad_stage stage, int percent) {
    p->stage = stage;
    p->bytes_sent = p->bytes_total * percent / 100;
    p->kbps = percent * 7;
    g_ui_last_draw_ms = 0;  /* force a fresh submission without sleeping */
    assert(rt_ui_progress_cb(p, &rt) == 0);
}

static void check_pixels(void) {
    /* No pending frame. Reuse the canvas for the reference, not the staging pair. */
    ui_render(&rt.ui);
    gfx_publish_band_to_pool3(fb[2], 0, UI_H);
    assert(ctrl.active_fb <= 1);
    assert(!memcmp(fb[ctrl.active_fb], fb[2], AD_FB_PAIR_SZ));
}

static void capture_hint(const char *name) {
    if (!getenv("AD_UI_PREVIEW")) return;
    FILE *out = fopen(name, "wb");
    assert(out);
    fprintf(out, "P6\n%d %d\n255\n", UI_W, UI_H);
    assert(fwrite(g_canvas, 1, sizeof g_canvas, out) == sizeof g_canvas);
    assert(!fclose(out));
}

static void expect_hint(struct ad_progress *p, unsigned ms, unsigned mask, int hint) {
    struct ad_net_ctx *n = &rt.net;
    struct ad_diag5 *d = &n->diag;
    d->ch6 = mask;
    ad15_slots(d, ms, n->upload_acked_bytes, 0);
    struct ad8_tracker *j = &d->joint;
    j->phase = AD8_UPLOAD;
    j->valid_up++;
    j->audit.usable = 1;
    j->audit.masks[0] = j->audit.masks[1] = mask;
    j->track.seen = ms;
    n->last_ack_ms = n->last_live_af_ms = ad_now_ms();
    n->upload_t0_ms = n->last_live_af_ms - ms;
    int next = painted + 1;
    g_ui_last_draw_ms = 0;
    assert(!rt_ui_progress_cb(p, &rt));
    await_count(&painted, next);
    assert(rt.ui.prog.slow_hint == hint);
    check_pixels();
}

static void check_hints(void) {
    const char *strings[] = {speed_label, speed_tip};
    for (unsigned i = 0; i < 2; ++i) {
        const char *s = strings[i];
        while (*s) {
            unsigned cp = utf8_next(&s);
            const struct ad_glyph *g = font_find(FONT18_GLYPHS, FONT18_COUNT, cp);
            assert(g && (cp == ' ' || (g->w && g->h && g->bpp == 2 && g->yoff + g->h <= 32)));
        }
    }
    int width = gfx_text_width(speed_label, 0) + 16 + gfx_text_width(speed_tip, 0);
    assert(width <= 488);
    _Static_assert(offsetof(struct ad_progress, peer_count) == 104, "progress fields moved");
    rt_ui_reset_dirty();
    rt.ui.modal_open = 1;
    rt.cancel_share = 0;
    rt.terminal45 = rt.published45 = rt.painted_hints = 0;
    struct ad_net_ctx *n = &rt.net;
    memset(n, 0, sizeof *n);
    n->diag.joint.upload = 1;
    struct ad_progress p = {.stage=AD_ST_UPLOAD, .peer_name="iPhone 16 Pro Max",
        .cur_name="P3000734.JPG", .cur_file=2, .total_files=4, .kbps=72,
        .bytes_sent=10485760, .bytes_total=28032*1024, .detail="P3000734.JPG  2/4"};
    n->upload_acked_bytes = p.bytes_sent;
    expect_hint(&p, 50, 0x100, 0);
    expect_hint(&p, 600, 0x3b00, 0);  /* Normal startup. */
    expect_hint(&p, 3000, 0x100, 0);
    expect_hint(&p, 5300, 0x100, 0);
    n->diag.joint.track.seen = 5999;
    assert(!ui_slow_upload(n, &p, 5999) && ui_slow_upload(n, &p, 6000));
    /* A transition when only the hint (not the detail or percentage) changes. */
    expect_hint(&p, 6100, 0x100, 1);
    p.kbps = 86;
    n->upload_acked_bytes += 440 * 1024;
    p.bytes_sent = n->upload_acked_bytes;
    expect_hint(&p, 8500, 0x100, 1);
    assert(strstr(rt.ui.prog.detail, "剩余"));
    capture_hint("single.ppm");
    p.kbps = 83;
    expect_hint(&p, 8650, 0x100, 1);
    assert(!ui_slow_upload(n, &p, 8650 + AD19_FRESH));
    n->diag.joint.audit.masks[1] = 0x3b00;
    assert(!ui_slow_upload(n, &p, 8650));
    n->diag.joint.audit.usable = 0;
    assert(!ui_slow_upload(n, &p, 8650));
    p.kbps = 419;
    expect_hint(&p, 9000, 0x3b00, 0);
    capture_hint("normal.ppm");
    p.kbps = 116;
    expect_hint(&p, 10000, 0x300, 0);
    n->upload_acked_bytes += 580 * 1024;
    p.bytes_sent = n->upload_acked_bytes;
    expect_hint(&p, 15100, 0x300, 2);
    p.kbps = 150;
    expect_hint(&p, 15600, 0x300, 0);
    p.kbps = 105;
    n->upload_acked_bytes += 900 * 1024;
    expect_hint(&p, 16800, 0x300, 0);
    expect_hint(&p, 17200, 0x100, 0);
    expect_hint(&p, 20500, 0x100, 1);
    p.bytes_sent = p.bytes_total;
    assert(!ui_slow_upload(n, &p, 20500));
    n->diag.elapsed_ms = 20500;
    n->up_http_st = 200;
    p.stage = AD_ST_DONE;
    assert(!rt_ui_progress_cb(&p, &rt));
    assert(!rt.ui.prog.slow_hint && !g_upload_ui.started);
    assert(rt.ui.prog.shown_hints == 3);
    assert(rt.saved56[1] == 3);
    check_pixels();
    printf("D90_HINT_OK width=%d/488 glyphs, startup, single, ETA, 2-4, stale, mismatched, recovered, DONE, TFT + EVF\n", width);
}

int main(void) {
    alarm(30);  /* also bound deadlocks if paint accidentally holds the submission lock */
    tcache_init();
    rt_ui_reset_dirty();
    rt.ctrl = &ctrl;
    rt.fb0 = fb[0];
    rt.fb1 = fb[1];
    rt.ui.photos = g_photos_ram;
    rt.ui.photo_count = 2;
    rt.ui.zoom = DEFAULT_ZOOM;
    rt.ui.modal_open = 1;
    strcpy(g_photos_ram[0].name, "P4120001.JPG");
    struct ad_progress p = { .peer_name = "iPhone", .total_files = 2,
        .cur_file = 1, .bytes_total = 4194304, .detail = "P4120001.JPG (1 / 2)" };
    rt.ui.prog = p;
    rt.ui.prog.stage = AD_ST_ASKING;
    rt_present(&rt);  /* seed all rows as in rt_do_send */
    show(&p, AD_ST_ASKING, 0);
    check_pixels();

    /* A stuck first redraw must not delay the sender, heartbeat or MENU. */
    hold_worker(1);
    uint32_t seq = ctrl.fb_seq, alive = ctrl.a53_alive;
    show(&p, AD_ST_UPLOAD, 1);
    await_count(&started, 1);
    show(&p, AD_ST_UPLOAD, 5);
    show(&p, AD_ST_UPLOAD, 20);
    show(&p, AD_ST_UPLOAD, 35);
    assert(ctrl.fb_seq == seq && ctrl.a53_alive > alive);
    hold_worker(0);
    rt_upload_ui_stop(0);
    assert(painted == 2 && ctrl.fb_seq == seq + 2);
    check_pixels();

    /* Alternate the physical buffer twice after moving to the second photo. */
    for (int i = 0; i < 7; ++i) {
        if (i == 3) {
            p.cur_file = 2;
            strcpy(p.detail, "P4120002.JPG (2 / 2)");
        }
        show(&p, AD_ST_UPLOAD, 39 + 9 * i);
        await_count(&painted, i + 3);
        check_pixels();
    }
    show(&p, AD_ST_UPLOAD, 99);
    show(&p, AD_ST_DONE, 100);  /* terminal state must own the display again */
    check_pixels();

    hold_worker(1);
    int next = started + 1;
    show(&p, AD_ST_UPLOAD, 7);
    await_count(&started, next);
    ctrl.keys[0] = AD_KEY_MENU;
    ctrl.key_head = 1;
    assert(rt_ui_progress_cb(&p, &rt) == 1 && ctrl.key_tail == 1);
    hold_worker(0);
    rt_upload_ui_stop(1);  /* direct return from cancelled transfer */
    show(&p, AD_ST_ERR, 7);
    check_pixels();
    /* End-to-end status publication into a mock of the camera's aligned reply.
     * Include an early END and leave a canary immediately after word 83. */
    uint32_t reply[85]={0}, msg_len=0;
    reply[84]=0x5555aaaa;
    g_mn_rep_w32=reply;g_mn_rep_len=&msg_len;g_mn_rep_ok=-1;
    rt.net.diag.joint.upload=1;rt.net.diag.joint.path.step=AD18_HTTP;
    rt.net.diag.joint.path.closing[0]=AD18_DATA;
    rt.net.diag.elapsed_ms=620450;rt.net.diag.pending_end=32021;
    rt.net.diag.joint.valid_up=10;rt.net.diag.joint.min_slots=rt.net.diag.joint.max_slots=1;
    ad18_error_summary(&p,&rt.net.diag);
    assert(!strcmp(p.error_summary,"发送照片中断，已用时 620 秒"));
    assert(gfx_text_width("等待确认中断，已用时 1234 秒",0)<=488);
    snprintf(p.detail,sizeof(p.detail),"FIN  4/4  26406 KB  HTTP 0  rc=-3");
    show(&p,AD_ST_ERR,94);check_pixels();
    assert(msg_len==332 && !memcmp(reply,"ADLOG [END]\nD90=",16) && reply[84]==0x5555aaaa);
    puts("D90_SCREEN_OK terminal report before redraw, phase, seconds, pending, slots, TFT EVF");
    memset(&rt.net.diag,0,sizeof(rt.net.diag));
    rt.net.diag.joint.phase=AD8_ASK;
    rt_sync_diag(&rt,"END");
    assert(msg_len==332 && !memcmp(reply,"ADLOG [END]\nD90=",16));
    assert(reply[83]==0 && reply[84]==0x5555aaaa);
    rt.net.diag.joint.phase=0;rt.net.diag.elapsed_ms=12345;
    assert(ctrl.log_len==0 && ctrl.checkpoint[0]==0);
    ctrl.log_cap=0x35474f4c;
    rt.ui.modal_open=1;
    rt.net.diag.joint.upload=1;
    assert(gfx_text_width("照片已发送",0)<=488);
    rt.net.retx_cnt=93;rt.net.pre_upload_retx=2;
    rt.net.diag.joint.valid_up=30;rt.net.diag.joint.min_slots=1;rt.net.diag.joint.max_slots=9;
    show(&p,AD_ST_DONE,100);check_pixels();
    assert(!strcmp(rt.ui.prog.detail,"照片已发送"));
    assert(rt.ui.prog.countdown46==30);
    rt.done_at45=0xfffffff0u;
    for(unsigned sec=0;sec<30;sec++){
        assert(!idle_exit45(&rt,rt.done_at45+sec*1000+999));
        assert(rt.ui.prog.countdown46==30-sec);
        if(sec==1 || sec==29)check_pixels();
    }
    assert(idle_exit45(&rt,rt.done_at45+30000));
    rt.ui.modal_open=0;assert(!idle_exit45(&rt,rt.done_at45+31000));
    rt_sync_diag(&rt,"STAGE");rt_sync_diag(&rt,"LIVE");
    assert(!memcmp(reply,"ADLOG [DONE]\nD90=",17));
    assert(ctrl.log_len==332 && !memcmp((void*)ctrl.checkpoint,reply,332));
    memset(reply,0,336);msg_len=0;
    checkpoint45(&ctrl,reply);
    assert(!memcmp((void*)ctrl.checkpoint,"ADLOG [DONE]\nD90=",17));
    restore45(&rt);
    assert(!memcmp((void*)ctrl.checkpoint,reply,332));
    assert(msg_len==332 && !memcmp(reply,"ADLOG [DONE]\nD90=",17));
    assert(reply[83]==0 && reply[84]==0x5555aaaa);
    check_hints();
    g_mn_rep_w32=NULL;g_mn_rep_len=NULL;
    puts("UPLOAD_UI_OK coalescing heartbeat TFT EVF file-change DONE MENU D90 END + DONE aligned status");

    return 0;
}
