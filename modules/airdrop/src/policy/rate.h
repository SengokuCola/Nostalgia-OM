#ifndef AD_FAST50_H
#define AD_FAST50_H
/* Only offer new payload between the existing edge guards. The sampler's
 * validity, completion and probe state are not prerequisites here. */
static inline int inner50(const struct d25_log *d,unsigned us){
    const struct phase50 *s=&d->sync50;
    unsigned pos=(us-s->anchor-d->grid.cut*D25_SLOT)&(D25_PERIOD-1u);
    return d->grid.mask==0x3b00 && d->grid.n==2 && interior47(&d->grid,pos);
}
static int offer50(const struct ad_net_ctx *n,unsigned us){
    const struct d25_log *d=&n->diag.joint.audit.watch;
    const struct phase50 *s=&d->sync50;
    return !s->stop && n->radio.started && !n->radio.stop &&
           n->data_rspec==0x30 && n->radio.peer_mss>=MAX43 &&
           n->upload_t0_ms && n->diag.joint.path.step==AD18_DATA &&
           !n->in_recovery && !n->ucast_wake_flag && n->upload_ack_seen &&
           us-s->progress<=32000u && d->valid && d->mask==0x3b00 &&
           s->confirm>=2 && d->role==s->role && d->last==s->last &&
           us-s->last<=320000u && inner50(d,us);
}
/* Elapsed exposure at the polling cadence, only in the two CH6 runs.
 * Exclude long unsampled spans instead of guessing the intervening state. */
static void sample50(struct ad_net_ctx *n,unsigned us){
    struct d25_log *d=&n->diag.joint.audit.watch;
    struct phase50 *s=&d->sync50;
    unsigned dt=us-s->tick;
    if(s->sampled && dt<=20000u){
        if(s->state==BASE50){
            s->base_us+=dt;s->base_run+=dt;
            if(s->base_run>s->peak)s->peak=s->base_run;
        }else if(s->state==EXTRA50)s->extra_us+=dt;
    }else if(s->sampled){s->unknown_us+=dt;s->base_run=0;}
    unsigned mode=OTHER50;
    if(d->valid && d->mask==0x3b00 && us-d->last<=D25_STALE &&
       n->diag.joint.path.step==AD18_DATA && bit47(d->mask,(us-d->start)>>16)){
        mode=position41(n,us)<D25_PERIOD?NORMAL50:offer50(n,us)?EXTRA50:BASE50;
    }
    if(mode==BASE50 && s->state!=BASE50)s->entries++;
    if(mode!=BASE50)s->base_run=0;
    s->sampled=1;s->tick=us;s->state=mode;
}
static unsigned path50(struct ad_net_ctx *n,unsigned rate,unsigned len,unsigned cost,int failed){
    struct d25_log *d=&n->diag.joint.audit.watch;
    struct phase50 *s=&d->sync50;
    unsigned path=OTHER50;
    if(d->valid && d->mask==0x3b00 && d->cmd_at-d->last<=D25_STALE &&
       n->diag.joint.path.step==AD18_DATA){
        path=rate==0x48?(s->boosted?EXTRA50:NORMAL50):BASE50;
        if(path==BASE50){
            unsigned cause=s->cause;
            if(n->data_rspec!=0x30)cause=RATE50;
            else if(n->radio.missed_cut!=s->used)cause=OBS50;
            else if(n->radio.broken && !cause)cause=LOST50;
            s->reason[cause]+=len;
        }
        if(n->radio.valid && path==NORMAL50){s->cause=INIT50;s->used=n->radio.missed_cut;}
    }
    struct lane50 *l=&s->lane[path];
    l->frames++;l->full+=len==MAX43;l->bytes+=len;l->cmd+=cost;
    if(failed && path==EXTRA50)s->stop=1;
    return path;
}
#endif
