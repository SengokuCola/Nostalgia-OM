#ifndef AD_DIAG7_H
#define AD_DIAG7_H
/* Uplink observations only. No sleep, I/O, timer decisions or packet changes.
 * A round starts on a selected-peer 37-byte event and closes BEFORE handling
 * the next one. The tail starts at the last cumulative ACK advance in it. */
struct ad7_tail {
    unsigned first, last, flags, at, pending, dup_at;
};
struct ad7_round {
    struct ad7_tail tail;
    unsigned first_tx, last_tx, first_ack, last_ack, acked, early_retx;
};
struct ad7_tracker {
    struct ad7_round r;
    unsigned base, ordinal, n, seq_change, step;
    uint8_t channels[32]; /* pairs of channel + operating class */
    unsigned counts[10], tx_n, ack_n, blocked_n;
    uint64_t sums[6];
    uint8_t sample[2][17];
};

static inline uint8_t ad7_byte(unsigned x) { return x < 255 ? (uint8_t)x : 255; }
static inline void ad7_word(uint8_t *p, uint64_t x) {
    if (x > 65535) x = 65535;
    p[0] = (uint8_t)x;
    p[1] = (uint8_t)(x >> 8);
}
/* RAM timestamps use elapsed milliseconds + 1, reserving zero for missing. */
static inline unsigned ad7_age(const struct ad7_tracker *a, long now) {
    return (unsigned)now - a->base + 1u;
}
static inline uint8_t ad7_stamp(unsigned t) {
    return !t ? 255 : t > 254 ? 254 : (uint8_t)(t-1);
}
static inline void ad7_tx(struct ad7_tracker *a, long now) {
    if (!a->ordinal) return;
    a->r.last_tx = ad7_age(a,now);
    if (!a->r.first_tx) a->r.first_tx = a->r.last_tx;
}
static inline void ad7_ack(struct ad7_tracker *a, long now, uint32_t bytes) {
    if (!a->ordinal) return;
    a->r.last_ack = ad7_age(a,now);
    if (!a->r.first_ack) a->r.first_ack = a->r.last_ack;
    a->r.acked += bytes;
}
static inline void ad7_close(struct ad7_tracker *a,long now,unsigned pending,int partial) {
    (void)now; (void)pending;
    if (!a->ordinal || partial) return;
    ++a->n;
    if (a->r.first_ack) {
        a->sums[2]+=a->r.first_ack-1;
        a->sums[3]+=a->r.last_ack-1;
        ++a->ack_n;
    }
}
static void ad7_begin(struct ad7_tracker *a, long now, unsigned pending) {
    ad7_close(a,now,pending,0);
    memset(&a->r,0,sizeof(a->r));
    a->ordinal++;
    a->base = (unsigned)now;
}
#endif
