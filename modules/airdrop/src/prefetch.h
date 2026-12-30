/* Only the upload thread touches this ring, the SD mailbox and file_buf.
 * The current JPEG starts at head. Start the next at the following aligned
 * boundary, reclaiming only whole blocks copied out by read_slice(). */
#define STAGE60_BLOCK 65536u
static struct {
    uint32_t cap, head, consumed, staged, next_size, revision;
    int next_idx;
} g_ring60;

static uint32_t align60(uint32_t len) {
    return (len + STAGE60_BLOCK - 1u) & ~(STAGE60_BLOCK - 1u);
}

/* Both head and offset are at most one arena length. */
static uint32_t at60(uint32_t head, uint32_t off) {
    uint32_t pos = head + off;
    return pos >= g_ring60.cap ? pos - g_ring60.cap : pos;
}

/* The mapped pool needs aligned volatile loads. Each destination block is
 * aligned too and reserves its final word, including any tail padding. */
static void rt_copy_block60(struct cam_rt *rt, uint32_t pos, uint32_t off, uint32_t len) {
    uint32_t *dst = (uint32_t *)(g_ram_file + pos);
    volatile uint32_t *src = (volatile uint32_t *)(rt->file_buf + off);
    for (uint32_t i = 0; i < (len + 3u) / 4u; i++) dst[i] = src[i];
}

/* Grow the original buffer once before /Ask. Allocation failure leaves its
 * contents intact and the usual one-JPEG-at-a-time path available. */
static void rt_reserve60(struct cam_rt *rt) {
    if (!rt->net.prefetch60 || g_batch_nitems < 2) return;
    uint32_t largest = 0;
    for (int i = 0; i < g_batch_nitems; i++) {
        uint32_t sz = g_batch_items[i].file_size;
        if (!sz || sz > AD_FILE_MAX) return;
        if (sz > largest) largest = sz;
    }
    uint32_t cap = align60(largest) + 8u * STAGE60_BLOCK;
    if (cap > AD_FILE_MAX) cap = AD_FILE_MAX;
    if (cap > g_ram_file_cap) {
        uint8_t *buf = realloc(g_ram_file, cap);
        if (!buf) { rt->net.stage60.errors++; return; }
        g_ram_file = buf;
        g_ram_file_cap = cap;
    }
    g_ring60.cap = cap;
}

static int rt_prefetch60(void *ud) {
    struct cam_rt *rt = ud;
    uint32_t off = g_ring60.staged;
    if (!g_ring60.cap || g_ring60.next_idx < 0 || off >= g_ring60.next_size) return 0;
    if (rt->cancel_share || rt->ctrl->sd_cmd != AD_SD_IDLE) return -1;
    rt_collect_bg_sd(rt);
    if (g_ring60.revision != g_p3_revision60 || g_p3_photo_idx != g_ring60.next_idx ||
        g_p3_file_sz != g_ring60.next_size || g_p3_file_sz > g_ring60.cap) {
        g_ring60.next_idx = -1;
        g_ring60.staged = 0;
        rt->net.stage60.errors++;
        return -1;
    }
    uint32_t span = align60(g_cur_file_sz);
    uint32_t freed = g_ring60.consumed & ~(STAGE60_BLOCK - 1u);
    if (off >= g_ring60.cap - span + freed) return -1;
    uint32_t len = g_p3_file_sz - off;
    if (len > STAGE60_BLOCK) len = STAGE60_BLOCK;
    g_ram_photo_idx = -1; /* A cancelled/retried share must not reuse a replaced prefix. */
    rt_copy_block60(rt, at60(at60(g_ring60.head, span), off), off, len);
    g_ring60.staged += len;
    rt->net.stage60.copied += len;
    return 1;
}

static void rt_bind_stage60(struct cam_rt *rt, int enable) {
    memset(&g_ring60, 0, sizeof(g_ring60));
    rt->net.prefetch60 = enable && g_batch_nitems > 1 ? rt_prefetch60 : NULL;
    rt->net.prefetch_arg60 = rt->net.prefetch60 ? rt : NULL;
}

/* Called with the callback disarmed. A replacement read, even for the same
 * photo and size, invalidates the old prefix. Foreground copy fills the tail. */
static void rt_switch60(struct cam_rt *rt, int idx, uint32_t sz, uint32_t expected) {
    uint32_t used = g_ring60.staged;
    if (used && (idx != g_ring60.next_idx || sz != expected ||
                 g_ring60.revision != g_p3_revision60)) {
        used = 0;
        rt->net.stage60.errors++;
    }
    if (sz > g_ring60.cap) g_ring60.cap = 0;
    g_ring60.head = used ? at60(g_ring60.head, align60(g_cur_file_sz)) : 0;
    g_ring60.consumed = 0;
    g_ring60.staged = 0;
    g_p3_copied = used;
    rt->net.stage60.used += used;
    if (!used) rt->net.stage60.misses++;
    else if (used < sz) rt->net.stage60.partial++;
    else rt->net.stage60.hits++;
}
