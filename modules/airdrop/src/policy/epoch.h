#ifndef AD_TRIAL41_H
#define AD_TRIAL41_H
/* The epoch origin is chosen once per stable cyclic channel map. */
static inline int current41(const struct ad_net_ctx *n,unsigned us){
    const struct radio37 *x=&n->radio;
    const struct d25_log *d=&n->diag.joint.audit.watch;
    if(!x->valid || !x->started || !n->upload_t0_ms ||
       n->data_rspec!=0x30u || n->diag.joint.path.step!=AD18_DATA ||
       !d->valid || d->mask!=x->grid.mask || !x->grid.n || x->prev.stamp!=epoch37(d) ||
       us-d->last>D25_STALE)return 0;
    return 1;
}
static inline unsigned position41(const struct ad_net_ctx *n,unsigned us){
    unsigned pos=us-n->radio.edge;
    return pos<D25_PERIOD && current41(n,us)?pos:D25_PERIOD;
}
/* C. Keep the first idle retry. Yield subsequent silent-gap retries until
 * the next window, without updating any TCP state or the last-send time.
 * Wake, beacon, recovery and real stalls remain on the normal path. */
static int defer41(struct ad_net_ctx *n,long now){
    struct radio37 *x=&n->radio;
    if(n->in_recovery ||
       n->ucast_wake_flag || !n->upload_ack_seen ||
       (unsigned)now-(unsigned)n->last_ack_ms>=1000u)return 0;
    unsigned us=((unsigned)now-(unsigned)n->upload_t0_ms)*1000u;
    unsigned pos=position41(n,us);
    if(pos>=D25_PERIOD)return 0;
    if(x->grid.mask==0x3b00){
        if(!x->p39.work.idle || pos>=9u*D25_SLOT)return 0;
    }else{
        unsigned i=run47(&x->grid,pos);
        if(i==x->grid.n || pos>=x->grid.lo[i] || x->grid.lo[i]-pos<=8192u)return 0;
        unsigned key=x->edge+x->grid.lo[i];
        if(!x->quiet47 || x->gap_key!=key){
            x->gap_key=key;x->quiet47=1;return 0;
        }
    }
    x->p39.work.deferred=1; /* affected epoch, not one new repair per poll */
    return 1;
}
/* B. Only limit new segments. Never remove the final one-segment credit,
 * block a repair, or truncate a TCP segment at the experimental cap.
 * All arms retain the ordinary eight-packet limit. */
static inline void admit41(struct ad_net_ctx *n,int *limit,int *fifo_ok){
    struct radio37 *x=&n->radio;
    if(!x->valid || n->unack_len>=*limit)return;
    unsigned us=d25_us(ad_now_us(),(unsigned)n->upload_t0_ms),t=position41(n,us);
    if(t>=D25_PERIOD)return;
    const struct grid47 *g=&x->grid;
    if(g->mask==65535)return;
    unsigned i=run47(g,t),left=0;
    if(i<g->n && t>=g->lo[i])left=g->hi[i]-t;
    else if(g->mask==0x3b00 && !i)return; /* preserve the D46 long-gap policy */
    if(left>8192u)return;
    int cap=(left>3072u?6:1)*AD_TCP_MSS;
    if(n->unack_len>=cap){
        if(*fifo_ok)x->p39.work.actions++;
        *limit=cap;
    }
}
#endif
