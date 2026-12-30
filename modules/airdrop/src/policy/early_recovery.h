#ifndef AD_TRIAL33_H
#define AD_TRIAL33_H
/* The first partial epoch is skipped by D25. Include both windows and
 * off-window delivery, but only count poll() time in the announced windows. */
static void finish33(struct d25_log *d){
    if(d->mask!=0x100 && d->mask!=0x3b00)return;
    unsigned five=d->mask==0x3b00;
    struct trial33 *x=&d->t33;
    struct mode33 *m=&x->mode[five];
    if(x->stop || m->stop){m->fallback++;return;}
    unsigned b=active33(m);
    struct row33 *r=&m->arm[b];
    const struct d25_epoch *e=&d->live;
    unsigned ack=e->off_ack,newbytes=e->off_bytes,retry=e->off_repair,wait=0;
    for(unsigned j=0;j<=five;j++){
        const struct d25_win *w=&e->w[j];
        ack+=w->ack;newbytes+=w->fresh;retry+=w->repair;
        wait+=w->poll28[0]+w->poll28[1];
        r->byte+=w->s32.weight;r->partial+=w->reason[7];
    }
    r->ack+=ack;r->fresh+=newbytes;r->poll_us33+=wait;r->retx+=retry;
    r->opening+=e->w[0].open28;r->closing+=e->w[five].close28;
    r->n++;r->triggers+=e->hit33;r->affected+=!!e->hit33;
    if(!m->first){m->first=1;m->first_hit=e->hit33;m->ack=ack;m->retx=retry;m->poll_us33=wait;return;}
    unsigned test=b?ack:m->ack,ref=b?m->ack:ack;
    m->first=0;m->pairs++;
    m->win+=test>ref;m->less+=b?retry<m->retx:m->retx<retry;
    m->wbetter+=b?wait<m->poll_us33:m->poll_us33<wait;
    /* A quiet B period exercises the baseline only. Pair statistics still
     * include it, but it cannot decide whether to disable recovery. */
    unsigned acted = b ? e->hit33 : m->first_hit;
    unsigned severe = ref && 4ull*test < 3ull*ref;
    if(!acted){m->ignored_loss+=severe;return;}
    m->tested++;
    if(severe && ++m->loss>=2)m->stop=1;
}
static inline void break33(struct d25_log *d){
    if(d->mask==0x100 || d->mask==0x3b00){
        struct mode33 *m=&d->t33.mode[d->mask==0x3b00];
        m->drop+=m->first;m->first=0;
    }
}
struct hint33 {unsigned ready,seq,t;};
/* RFC 6675 byte evidence only, plus a fresh valid SACK and a complete
 * uncovered leading MSS. This does not change the cumulative ACK. */
static inline void hint33(struct d25_log *d,struct hint33 *h,unsigned ack,unsigned t,unsigned mss){
    const struct info32 *s=&d->sack;
    if(!s->new33 || s->ds33 || !s->echo || s->badsyn ||
       s->recent.bytes<=2*mss || !s->recent.n || s->recent.r[0].lo<mss)return;
    h->ready=1;h->seq=ack;h->t=t;d->t33.strong++;
}
static inline int decide33(struct d25_log *d,const struct hint33 *h,unsigned ack,
                           unsigned dup,unsigned blocked,unsigned mss){
    if(!h->ready)return 0;
    struct trial33 *x=&d->t33;
    const struct info32 *s=&d->sack;
    unsigned p=h->t-d->start;
    if(blocked || ack!=h->seq || s->base!=ack || dup>=3 || !s->recent.n ||
       s->recent.r[0].lo<mss || s->recent.bytes<=2*mss ||
       !s->echo || s->badsyn){
        x->cancel++;return 0;
    }
    if(!d->armed || !d->valid || (d->mask!=0x100 && d->mask!=0x3b00) ||
       p>=D25_PERIOD || h->t-d->last>D25_STALE || d25_kind(d->mask,p)>1 ||
       !d25_gate(d->mask,p) || recent33(x,ack,h->t)){
        x->blocked++;return 0;
    }
    struct mode33 *m=&x->mode[d->mask==0x3b00];
    if(m->stop || x->stop || (x->has_last && x->last_head==ack))return 0;
    unsigned b=active33(m);
    x->has_last=1;x->last_head=ack;
    x->have=1;x->head=ack;x->at=h->t;x->arm=b;x->repaired=0;
    x->candidates[b]++;d->live.hit33++;
    if(!b)return 0;
    if(!dup)x->dup0++;else if(dup==1)x->dup1++;else x->dup2++;
    x->attempt++;
    return 1;
}
#endif
