#ifndef AD_DIAG5_H
#define AD_DIAG5_H
#include "stats/rounds.h"
#include "stats/peer.h"
#include "stats/discovery.h"
#include <sys/time.h>
#include "stats/recovery.h"
#include "stats/timing.h"

/* All hot-path measurements are local counters. Only the final camera
 * status is packed. No packet data, addresses or photos leave the sender. */
struct ad_diag5 {
    unsigned finish_ms, picker_ms;
    unsigned close_bad, close_order, ack_age, wait_reply, pending_end;
    unsigned slot_class, slot_ms, first_five, below_five;
    uint64_t slot_base;
    struct {unsigned count, ms;uint64_t ack;} by_slots[4];
    unsigned elapsed_ms, idle_rto, awake_rto, dup_reset, timer_saved, wake_saved;
    unsigned cmd_n, cmd_max_us, cmd_slow, cmd_short;
    uint64_t cmd_us, pace_us, zip_us, ui_us, file_us, poll_us, wnd_us, gate_us;
    long loop_ms, last_wake;
    unsigned loop_max_ms, dup, bad, retry, reject, drops, zero;
    unsigned gaps[4], gap_ms[4], after_wake, gap_dup, gap_af;
    uint64_t wake_bytes[3];
    unsigned w37, half, full, wake_span, wake_max;
    unsigned ch6, ch149, ch0, seq_n, seq_changes, seq_bad, af, adopt, other;
    unsigned fast_retx, beacon_retx, new_segs, out_ms, peak, wake_all, tcp;
    unsigned silent_ms, silent_n, bad_peer;
    unsigned start_dup, start_af, start_tcp;
    struct ad7_tracker edge;
    struct ad8_tracker joint;
    struct ad9_detail detail;
    struct ad12_stats obs;
    struct ad14_stats time14;
    struct ad17_trial trial;
};

/* Charge elapsed time and ACK progress to the last observed slot class.
 * This is a sampling proxy. It is not measured radio dwell time. */
static void ad15_slots(struct ad_diag5 *d, unsigned ms, uint64_t ack, int end) {
    unsigned count=__builtin_popcount(d->ch6);
    unsigned k=end||!count?0:count==1?1:count<5?2:3;
    if (!end) {
        d->by_slots[k].count++;
        if (k==3 && !d->first_five) d->first_five=ms+1;
        if (k!=3 && d->first_five) d->below_five=1;
    }
    unsigned old=d->slot_class;
    if (old!=k || end) {
        d->by_slots[old].ms += ms-d->slot_ms;
        d->by_slots[old].ack += ack-d->slot_base;
        d->slot_class=k;d->slot_ms=ms;d->slot_base=ack;
    }
}

static unsigned ad5_drops(int fd) {
    struct tpacket_stats st = {0};
    socklen_t len = sizeof(st);
    if (getsockopt(fd, SOL_PACKET, PACKET_STATISTICS, &st, &len) != 0 ||
        len < sizeof(st)) return 65535;
    return st.tp_drops;
}

/* Use the selected peer's original management frames, before local edits. */
static void ad5_channel(struct ad_diag5 *d, const uint8_t *src, int len, const uint8_t *local) {
    const uint8_t *seq = NULL;
    d->af++;
    for (int pos = 40; pos + 3 <= len; ) {
        int t = src[pos], l = src[pos+1] | (src[pos+2] << 8);
        pos += 3;
        if (l > len - pos) break;
        if (t == 0x12 && l >= 38) seq = src + pos;
        else if (t == 4 && l >= 71 && !seq) seq = src + pos + 33;
        else if (t == 0x18 && l >= 40) {
            if (!memcmp(src + pos, local, 6)) d->adopt++;
            else d->other++;
        }
        pos += l;
    }
    if (!seq || seq[0] != 15 || seq[1] != 3) { d->seq_bad++; return; }
    unsigned ch6 = 0, ch149 = 0, ch0 = 0;
    for (int i = 0; i < 16; i++) {
        unsigned ch = seq[6 + i*2];
        if (ch == 6) ch6 |= 1u << i;
        else if (ch == 149) ch149 |= 1u << i;
        else if (ch == 0) ch0 |= 1u << i;
    }
    if (d->seq_n && (d->ch6 != ch6 || d->ch149 != ch149 || d->ch0 != ch0))
        d->seq_changes++;
    d->ch6 = ch6; d->ch149 = ch149; d->ch0 = ch0;
    if (d->seq_n && (d->edge.step != seq[3] || memcmp(d->edge.channels,seq+6,32)))
        d->edge.seq_change++;
    d->edge.step = seq[3];
    memcpy(d->edge.channels,seq+6,32);
    d->seq_n++;
}

static void ad5_wake(struct ad_diag5 *d, long now, int len) {
    d->wake_all++;
    if (len != 37) return;
    if (d->w37) {
        unsigned delta = (unsigned)(now - d->last_wake);
        d->wake_span += delta;
    }
    d->last_wake = now;
    d->w37++;
}


/* Each sample starts at the previous forward ACK or first outstanding send.
 * Count a quiet gap only if the advancing TCP packet was the sole one seen. */
static void ad5_progress(struct ad_diag5 *d, long now, long prev, uint32_t bytes) {
    unsigned delta = (unsigned)(now - prev);
    unsigned since = d->w37 ? (unsigned)(now - d->last_wake) : ~0u;
    ad7_ack(&d->edge,now,bytes);
    /* Only totals over 300 ms are reported in the D9 layout. */
    if (delta >= 300) {
        unsigned bin = 2 + (delta >= 700);
        d->gaps[bin]++; d->gap_ms[bin] += delta;
    }
    if (since < 250) d->wake_bytes[(since >= 50) + (since >= 120)] += bytes;
}
#endif
