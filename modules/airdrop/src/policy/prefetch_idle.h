#ifndef AD_GAP60_H
#define AD_GAP60_H
/* Only spend otherwise blocked time, after the ACK poll. Use the *raw*
 * peer table for silence so even unoffered peer slots are left alone.
 * The cyclic scan also handles the gap spanning #16 and #1. */
static inline unsigned slack60(unsigned mask,unsigned phase){
    unsigned k=(phase>>16)&15;
    if(!mask || bit47(mask,k))return 0;
    unsigned ahead=1,behind=0;
    while(!bit47(mask,k+ahead))ahead++;
    while(!bit47(mask,k+15-behind))behind++;
    if(ahead+behind<3)return 0;
    return ahead*D25_SLOT-(phase&(D25_SLOT-1u));
}
static void gap_copy60(struct ad_net_ctx *n){
    const struct ad23_obs *o=&n->diag.joint.audit;
    const struct d25_log *d=&o->watch;
    struct stage60 *s=&n->stage60;
    if(!n->upload_t0_ms || !n->radio.started || !n->upload_ack_seen ||
       n->peer_closed || n->ucast_wake_flag || !n->unack_len ||
       n->diag.joint.path.step!=AD18_DATA || !d->valid)return;
    uint64_t begin=ad_now_us();
    unsigned ms=(unsigned)(begin/1000u),us=d25_us(begin,(unsigned)n->upload_t0_ms);
    if(us-d->last>D25_STALE || us-s->checked_at<s->backoff ||
       ms-(unsigned)n->peer_awake_ms<45 || ms-(unsigned)n->last_ack_ms<45 ||
       (d->has_heard && us-d->heard<12000u))return;
    unsigned left=slack60(o->masks[1],us-d->start);
    if(left<=16384u+s->max_us)return;
    /* One RAM slice, no SD request or waiting here. The next invocation
     * requires another pass through the receiver, timers and UI. */
    int progress=n->prefetch60(n->prefetch_arg60);
    unsigned cost=(unsigned)(ad_now_us()-begin);
    s->calls++;s->spent_us+=cost;s->checked_at=us;
    s->backoff=progress>0?0:progress<0?8000u:24000u;
    if(cost>s->max_us)s->max_us=cost;
    if(cost>=left)s->overruns++;
}
#endif
