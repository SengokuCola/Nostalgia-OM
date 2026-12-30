#ifndef AD_UPLOAD_RECOVERY_H
#define AD_UPLOAD_RECOVERY_H

/* Called only between synchronous retries. Stop a speculative burst on
 * forward progress. Never apply an old byte offset to the shifted buffer.
 * A partial ACK in fast recovery can name a new, still unsent hole. */
static int ad_burst_progress(struct ad_net_ctx *n, unsigned sent_bytes, unsigned left) {
    struct ad_rx_batch next = {0};
    struct trial33 *stats = &n->diag.joint.audit.watch.t33;
    uint32_t head = n->peer_acked;
    unsigned remaining = ((unsigned)n->unack_len - sent_bytes + AD_TCP_MSS-1) / AD_TCP_MSS;
    if (left > remaining) left = remaining;

    stats->checks++;
    ad_receive_frames(n, 1, NULL, &next, 32);
    if (n->peer_closed) return 1;
    if (next.repair.reason && next.repair.reason != R12_PART) stats->merged++;
    if (n->peer_acked == head) return 0; /* burst already covers this head */

    n->ucast_wake_flag = 0;
    stats->advances++;
    stats->cancelled += left;
    if (next.repair.reason == R12_PART && n->in_recovery && n->unack_len &&
        n->peer_acked - head >= sent_bytes)
        ad_repair_partial(n);
    return 1;
}

/* Select one head repair after draining the batch. Recovery state has
 * already followed each ACK. Only the physical transmission is deferred. */
static void ad_finish_batch(struct ad_net_ctx *n, const struct ad_rx_batch *batch) {
    struct d25_log *d = &n->diag.joint.audit.watch;
    const struct ad_head_repair *r = &batch->repair;
    if (batch->wake && batch->wake_ack != n->peer_acked) n->diag.wake_saved++;
    if (n->unack_len <= 0) return;

    if (batch->wake && batch->wake_ack == n->peer_acked) {
        if (r->reason && r->reason != R12_PART) d->t33.merged++;
        n->immediate_wake_retx += ad_tcp_retx_burst(n, 3, R12_IMM);
        return;
    }
    if (n->in_recovery && r->reason) {
        if (r->reason == R12_PART) ad_repair_partial(n);
        else ad_request_fast(n, NULL, r->reason);
        return;
    }
    if (batch->sack.ready) {
        unsigned skip = n->in_recovery || n->ucast_wake_flag ||
            n->unack_len < AD_TCP_MSS || n->unack_base != n->peer_acked ||
            n->diag.joint.path.step != AD18_DATA || n->data_rspec != 0x30u;
        if (decide33(d, &batch->sack, n->peer_acked, n->dup_acks, skip, AD_TCP_MSS)) {
            n->in_recovery = 1;
            n->recover_seq = n->tcp_seq;
            n->clean_acks = 0;
            n->diag.fast_retx++;
            d->t33.sending = 1;
            ad_send_tcp_retx_tagged(n, 0, R12_FAST3);
            d->t33.sending = 2;
            return;
        }
    }
    ad_tcp_tick_retx(n);
}
#endif
