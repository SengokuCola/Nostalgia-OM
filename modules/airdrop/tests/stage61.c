/* Real camera photo callbacks. No card, phone, radio or real photo needed. */
#define AD_UI_TEST 1
static void test_ui_before_paint(void) {}
static void test_ui_after_paint(void) {}
#define main unused_camera_main
#include "airdrop_ui.c"
#undef main
#include <assert.h>

static struct cam_rt cam;
static struct airdrop_ctrl box;
static uint8_t pool[AD_FILE_MAX] __attribute__((aligned(8)));
static uint8_t data[32768];
static unsigned total_checked, switched, wraps, revision[64], sizes[64];
static volatile int reject_alloc;
static volatile uint64_t fake_us = 1000000;

/* Simulated monotonic time, including a fixed per-call interval. */
int __wrap_clock_gettime(clockid_t id, struct timespec *ts) {
    (void)id;
    uint64_t stamp = fake_us;
    fake_us += 4000;
    ts->tv_sec = stamp / 1000000;
    ts->tv_nsec = (stamp % 1000000) * 1000;
    return 0;
}

void *__real_realloc(void *, size_t);
void *__wrap_realloc(void *p, size_t len) {
    if (reject_alloc) { reject_alloc = 0; return NULL; }
    return __real_realloc(p, len);
}

static uint8_t pattern(unsigned idx, unsigned off) {
    return (uint8_t)(idx * 113u + revision[idx] * 11u + off * 23u + (off >> 8) + (off >> 16) * 67u);
}

static void sd_done(void) {
    assert(box.sd_cmd == AD_SD_READ_FULL && box.sd_idx < 64);
    unsigned idx = box.sd_idx;
    for (unsigned j = 0; j < sizes[idx]; j++) pool[j] = pattern(idx, j);
    box.sd_bytes = sizes[idx];
    box.sd_err = 0;
    __sync_synchronize();
    box.sd_cmd = AD_SD_IDLE;
}

int __wrap_usleep(useconds_t us) {
    /* A synchronous retry or late SD completion during rt_wait_bg_sd. */
    assert(us == 2500);
    assert(!g_ring60.next_size);
    if (cam.net.prefetch60) assert(cam.net.prefetch60(&cam) == 0);
    sd_done();
    return 0;
}

static void reset(const unsigned *s, unsigned count) {
    free(g_ram_file);
    g_ram_file = NULL;
    g_ram_file_cap = g_cur_file_sz = g_p3_file_sz = g_p3_copied = 0;
    g_bg_sd_idx = g_p3_photo_idx = g_ram_photo_idx = -1;
    memset(&box, 0, sizeof(box));
    memset(&cam, 0, sizeof(cam));
    memset(revision, 0, sizeof(revision));
    cam.ctrl = &box;
    cam.file_buf = pool;
    cam.ui.photos = g_photos_ram;
    cam.ui.photo_count = cam.ui.sel_count = count;
    for (unsigned i = 0; i < count; i++) {
        sizes[i] = g_photos_ram[i].file_size = s[i];
        cam.ui.sel_order[i] = i + 1;
    }
}

static int prefetch(void) {
    if (!cam.net.prefetch60) return 0;
    unsigned before = cam.net.stage60.copied;
    int rc = cam.net.prefetch60(cam.net.prefetch_arg60);
    unsigned delta = cam.net.stage60.copied - before;
    assert(delta <= STAGE60_BLOCK && (!!delta == (rc == 1)));
    return rc;
}

static void drain(void) {
    while (prefetch() == 1) {}
}

static void prepare(unsigned idx) {
    uint32_t sz = 0;
    assert(rt_prep_file_cb(idx, &sz, &cam) == 0 && sz == sizes[idx]);
    unsigned off = g_ring60.head;
    if (off && off + sz > g_ring60.cap) wraps++;
    if (idx != (unsigned)g_batch_items[0].photo_idx) switched++;
}

static void start(int oom) {
    assert(rt_photo_plan(&cam) == cam.ui.sel_count);
    cam.cancel_share = 0;
    memset(&cam.net.stage60, 0, sizeof(cam.net.stage60));
    rt_bind_stage60(&cam, 1);
    int status = 0;
    for (int tick = 0; tick < 100 && status != 2; tick++) {
        status = rt_prepare_tick(&cam);
        assert(status >= 0);
        if (box.sd_cmd != AD_SD_IDLE) sd_done();
    }
    assert(status == 2);
    unsigned first = g_batch_items[0].photo_idx;
    assert(g_ram_photo_idx == (int)first && g_cur_file_sz == sizes[first]);
    for (unsigned j = 0; j < sizes[first]; j++) assert(g_ram_file[j] == pattern(first, j));
    struct ad_progress prog = {0};
    const uint8_t *icon;
    size_t icon_len;
    reject_alloc = oom;
    assert(rt_finish_photos(&prog, &icon, &icon_len, &cam) == 0);
    assert(!reject_alloc);
    prepare(first);
}

static void stop(void) {
    rt_bind_stage60(&cam, 0);
    assert(!cam.net.prefetch60 && !cam.net.prefetch_arg60);
    assert(!g_ring60.cap && !g_ring60.staged && !g_ring60.head);
}

static void read_part(unsigned idx, unsigned offset, unsigned count) {
    assert(count <= sizeof(data));
    assert(rt_read_slice_cb(offset, data, count, &cam) == 0);
    for (unsigned i = 0; i < count; i++) assert(data[i] == pattern(idx, offset + i));
    total_checked += count;
}

static void read_all(unsigned idx, unsigned step, int fill) {
    for (unsigned off = 0; off < sizes[idx]; off += step) {
        if (fill) drain();
        unsigned len = sizes[idx] - off;
        read_part(idx, off, len < step ? len : step);
    }
    if (fill) drain();
    assert(rt_read_slice_cb(UINT32_MAX, data, 2, &cam) < 0);
    if (g_ring60.cap) assert(rt_read_slice_cb(0, data, 1, &cam) < 0);
}

enum mode { FULL, ONE, LATE, OOM };
static void batch(const unsigned *s, unsigned count, enum mode mode, unsigned step) {
    reset(s, count);
    start(mode == OOM);
    unsigned required = 0;
    for (unsigned i = 0; i < count; i++) {
        if (i) prepare(i);
        if (i + 1 < count) {
            assert(box.sd_cmd == AD_SD_READ_FULL);
            assert(prefetch() == (mode == OOM ? 0 : -1));
            if (mode != LATE) sd_done();
            if (mode == ONE) assert(prefetch() == 1);
            required += sizes[i + 1];
        } else assert(prefetch() == 0);
        read_all(i, step, mode == FULL);
    }
    struct stage60 d = cam.net.stage60;
    assert(d.copied == d.used && d.used <= required);
    assert(d.errors == (unsigned)(mode == OOM));
    assert(d.hits + d.partial + d.misses == count - 1);
    if (mode == FULL && g_ring60.cap < AD_FILE_MAX)
        assert(d.hits == count - 1 && d.used == required);
    if (mode == ONE) assert(d.partial == count - 1 && d.used == (count - 1) * STAGE60_BLOCK);
    if (mode == LATE || mode == OOM) assert(d.misses == count - 1 && !d.used);
    stop();
}

static void failures(void) {
    const unsigned s[] = { 1000001, 1000002, 65539 };
    for (int fault = 0; fault < 5; fault++) {
        reset(s, 3);
        start(0);
        sd_done();
        if (fault == 0) box.sd_err = 1;
        if (fault == 1) box.sd_idx = 2;
        if (fault == 2) box.sd_bytes = AD_FILE_MAX + 1u;
        if (fault == 3) box.sd_bytes = 0;
        if (fault == 4) box.sd_bytes--;
        assert(prefetch() < 0 && !cam.net.stage60.copied);
        assert(!prefetch() && cam.net.stage60.errors == 1);
        read_all(0, 32768, 0);
        if (fault == 4) {
            uint32_t actual;
            assert(rt_prep_file_cb(1, &actual, &cam) == 0 && actual != s[1]);
            /* ad_run_transfer rejects a size change before reading this JPEG. */
        } else {
            prepare(1);
            read_all(1, 32768, 0);
        }
        assert(cam.net.stage60.misses == 1 && !cam.net.stage60.used);
        stop();
        sd_done();
        rt_wait_bg_sd(&cam);
    }
    /* Complete the old prefix, then replace the pool twice, ending on the
     * same ID and size. Only the replacement may be used. */
    reset(s, 3);
    start(0);
    sd_done();
    read_all(0, 32768, 1);
    assert(cam.net.stage60.copied == s[1]);
    rt_start_bg_sd(&cam, 2); sd_done(); rt_wait_bg_sd(&cam);
    revision[1]++;
    rt_start_bg_sd(&cam, 1); sd_done();
    prepare(1);
    assert(cam.net.stage60.errors == 1 && !cam.net.stage60.used);
    read_all(1, 32768, 0);
    stop();
    sd_done();
    rt_wait_bg_sd(&cam);
}

static void menu(void) {
    struct ad_progress prog = { .stage = AD_ST_UPLOAD };
    box.keys[box.key_head] = AD_KEY_MENU;
    box.key_head = (box.key_head + 1u) & (AD_KEY_RING_SZ - 1);
    assert(rt_ui_progress_cb(&prog, &cam) == 1);
    assert(cam.cancel_share && box.key_tail == box.key_head);
}

static void cancels(void) {
    const unsigned s[] = { 1048579, 1048580, 1048581 };
    reset(s, 3);
    start(0);
    menu();
    assert(prefetch() < 0);
    stop();
    assert(g_bg_sd_idx == 1 && !rt_sd_harvest(&cam));
    sd_done();
    assert(rt_sd_harvest(&cam) && g_p3_photo_idx == 1);
    start(0);
    assert(box.sd_cmd == AD_SD_IDLE && prefetch() == 1);
    read_part(0, 0, 32768);
    read_part(0, 32768, 32768);
    drain();
    assert(g_ring60.staged > g_ring60.cap - align60(s[0]));
    menu();
    assert(prefetch() < 0 && g_ram_photo_idx == -1);
    stop();
    /* Same first photo. Its old prefix was overwritten. */
    start(0);
    sd_done();
    read_all(0, 32768, 1);
    prepare(1);
    assert(g_ring60.head && g_ram_photo_idx == -1);
    read_part(1, 0, 32768);
    menu();
    stop();
    sd_done();
    assert(rt_sd_harvest(&cam));
    /* Reselect wrapped photo as first. JP2 needs a fresh linear copy. */
    cam.ui.sel_order[0] = 2; cam.ui.sel_order[1] = 1;
    start(0);
    sd_done();
    read_all(1, 32768, 1);
    prepare(0);
    sd_done();
    read_all(0, 32768, 1);
    prepare(2);
    read_all(2, 32768, 0);
    assert(cam.net.stage60.hits == 2);
    stop();
}

/* Drive the real gap gate and the real camera callbacks together. The clock
 * is a fixture, not a measurement of the radio or of /dev/mem throughput. */
static void run_gaps(const unsigned *s, int cancel) {
    reset(s, 4);
    start(0);
    struct ad_net_ctx *n = &cam.net;
    struct d25_log *d = &n->diag.joint.audit.watch;
    n->upload_t0_ms = 1000;
    n->radio.started = n->upload_ack_seen = 1;
    n->unack_len = 4096;
    n->diag.joint.path.step = AD18_DATA;
    n->diag.joint.audit.masks[1] = 0x3b00;
    d->valid = 1;
    d->start = 2 * D25_PERIOD;
    unsigned blocks = 0;
    for (unsigned i = 0; i < 4; i++) {
        if (i) prepare(i);
        for (unsigned off = 0; off < sizes[i];) {
            /* Advance the current JPEG by up to 416 KiB. */
            for (int j = 0; j < 13 && off < sizes[i]; j++) {
                unsigned len = sizes[i] - off;
                if (len > sizeof(data)) len = sizeof(data);
                read_part(i, off, len);
                off += len;
            }
            d->last = d->start + 13u * D25_SLOT;
            n->peer_awake_ms = n->last_ack_ms = n->upload_t0_ms + (d->last - 50000u) / 1000u;
            unsigned prior = n->stage60.calls;
            fake_us = n->upload_t0_ms * 1000u + d->last;
            gap_copy60(n);
            assert(n->stage60.calls == prior); /* Never overwrite inside CH6. */
            for (unsigned t = 50000; t < 10u * D25_SLOT; t += 10000) {
                fake_us = n->upload_t0_ms * 1000u + d->start + 14u * D25_SLOT + t;
                unsigned copied = n->stage60.copied;
                gap_copy60(n);
                unsigned delta = n->stage60.copied - copied;
                assert(delta <= STAGE60_BLOCK);
                if (box.sd_cmd != AD_SD_IDLE) {
                    assert(!delta);
                    sd_done(); /* First gap poll sees a busy SD mailbox. */
                }
                if (delta) blocks++;
                if (cancel && blocks == 10) {
                    menu();
                    fake_us += 10000;
                    gap_copy60(n);
                    assert(n->stage60.copied == copied + delta && !n->stage60.used);
                    stop();
                    start(0);
                    read_all(0, 32768, 0);
                    stop();
                    if (box.sd_cmd != AD_SD_IDLE) sd_done();
                    rt_wait_bg_sd(&cam);
                    return;
                }
            }
            d->start += D25_PERIOD;
        }
    }
    struct stage60 *g = &n->stage60;
    assert(!cancel && g->calls >= blocks && g->max_us == 4000 && g->spent_us == g->calls * 4000u);
    assert(!g->errors && !g->overruns && g->hits == 3 && !g->partial && !g->misses);
    assert(g->used == s[1] + s[2] + s[3] && g->copied == g->used);
    printf("GAP60_UI_OK synthetic blocks=%u used=%u hits=%u\n", blocks, g->used, g->hits);
    stop();
}

int main(void) {
    const unsigned sample[] = { 2223724, 11140396, 2325289, 13015761 };
    const unsigned small[] = { 1, 2, 32767, 32768, 32769, 65535, 65536, 65537, 1 };
    const unsigned huge[] = { AD_FILE_MAX, AD_FILE_MAX, 1, AD_FILE_MAX - 1u };
    unsigned many[64];
    for (int i = 0; i < 64; i++) many[i] = 65537 + i;
    batch(sample, 4, FULL, 32768);
    batch(sample, 4, ONE, 17903);
    batch(sample, 4, OOM, 32768);
    batch(sample, 4, LATE, 32768);
    batch(small, 9, FULL, 32768);
    batch(small, 1, FULL, 32768);
    batch(many, 64, FULL, 17903);
    batch(huge, 4, FULL, 32768);
    failures();
    cancels();
    run_gaps(sample, 0);
    run_gaps(sample, 1);
    free(g_ram_file);
    printf("STAGE60_OK bytes=%u switches=%u wrapped=%u\n", total_checked, switched, wraps);
    return 0;
}
