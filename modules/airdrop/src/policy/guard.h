#ifndef AD_GUARD48_H
#define AD_GUARD48_H
/* Credit only the current full-size synchronous command. Do not accelerate
 * probes, control, repairs, short writes, first wake, stale or edge traffic.
 * A short command always retains the previous 120 us guard. */
static unsigned guard48(struct ad_net_ctx *n,unsigned now,int native){
    struct pace48 *p=&n->radio.pace48;
    const struct d25_log *d=&n->diag.joint.audit.watch;
    (void)native;
    if(!p->eligible || p->stop || now-d->cmd_at>3000u || p->cost>3000u)return 120;
    if(d->sync50.boosted){
        if(!inner50(d,d->cmd_at) || !inner50(d,now))return 120;
    }else if(!p->active || !interior47(&n->radio.grid,position41(n,d->cmd_at)) ||
             !interior47(&n->radio.grid,position41(n,now)))return 120;
    p->cur.eligible++;
    if(p->cost<=500u)return 120;
    unsigned rest=p->cost>=620u?0u:620u-p->cost;
    p->cur.shortened++;p->cur.nominal_saved+=120u-rest;p->cur.skipped_sleep+=!rest;
    return rest;
}
#endif
