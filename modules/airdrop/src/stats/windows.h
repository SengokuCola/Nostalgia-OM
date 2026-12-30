#ifndef AD_DIAG28_H
#define AD_DIAG28_H
/* Observer only. Three independent populations, never overwrite earlier modes.
 * No time reads, IO, division or alloc in these upload hooks. */
static inline void d28_edges(struct d25_log *d,unsigned pos,unsigned before,unsigned after){
    if(pos>=D25_PERIOD)return;
    for(unsigned k=0;k<(d->mask==0x3b00?2u:1u);k++){
        struct d25_win *w=d->live.w+k;
        if(pos>=d25_close(d->mask,k))continue;
        if(pos<d25_open(k)){w->open28=w->close28=after;continue;}
        if(!w->qseen28)w->open28=before;
        w->close28=after;w->qseen28=1;
    }
}
/* Account just the blocking poll syscall. Its caller also does RX and repairs.
 * Both gates closed => FIFO, same precedence as ad_flush_ssl. */
static inline void d28_poll(struct d25_log *d,unsigned t,unsigned us,int pr){
    if(!d->poll28 || !d->valid || !d->armed || !us || us>=D25_PERIOD)return;
    unsigned p=t-d->start;
    if(p>=D25_PERIOD || t-d->last>D25_STALE)return;
    for(unsigned k=0;k<(d->mask==0x3b00?2u:1u);k++){
        struct d25_win *w=d->live.w+k;
        unsigned l=d25_open(k),r=d25_close(d->mask,k);
        if(l<p)l=p;
        if(r>p+us)r=p+us;
        if(l<r){
            w->poll28[d->poll28==2]+=r-l;
            poll31(d,w,p,l,r,d25_open(k),d25_close(d->mask,k));
            if(!pr && p+us<=r)w->timeout28++;
        }
    }
}
static inline void d28_lag(struct d25_log *d,unsigned t,uint64_t stamp,uint64_t real,unsigned adv31){
    if(!d->valid || !d->armed || t-d->last>D25_STALE)return;
    unsigned p=t-d->start;
    if(p>=D25_PERIOD)return;
    unsigned k=d25_kind(d->mask,p);
    if(k>1)return;
    struct d25_win *w=d->live.w+k;
    ack31(w,t,p,stamp,real,adv31);
    lag30(&w->g30,&w->m30,t,stamp,real,w->dup28,w->repair);
    if(!stamp || real<stamp || real-stamp>1000000u){w->bad28++;return;}
    unsigned lag=(unsigned)(real-stamp);
    w->lags28+=lag;w->nlag28++;
    if(w->maxlag28<lag)w->maxlag28=lag;
}
static void d28_complete(struct d25_log *d){
    if(d->mask!=0x100 && d->mask!=0x3b00)return;
    unsigned five=d->mask==0x3b00;
    for(unsigned k=0;k<=five;k++){
        const struct d25_win *w=d->live.w+k;
        struct d28_sum *a=d->groups28+five+k;
        add31(&a->b31,&w->b31);
        add32(&a->s32,&w->s32);
        a->cycles++;
        a->ack+=w->ack;
        a->fresh+=w->fresh;
        a->open+=w->open28;
        a->close+=w->close28;
    }
}
#endif
