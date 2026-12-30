#ifndef AD_OBSERVE31_H
#define AD_OBSERVE31_H
/* Poll intersections only. A reduced limit is causal only if full-size
 * headroom existed and the packet-count condition permitted another send. */
static inline void poll31(struct d25_log *d,struct d25_win *w,unsigned at,
                          unsigned l,unsigned r,unsigned lo,unsigned hi){
    const struct gate31 *g=&d->gate31;
    if(!g->mss || !g->limit || !g->high)return;
    struct mark31 *m=&w->m31;
    uint64_t *v=w->b31.v;
    unsigned dt=r-l;
    m->all+=dt;
    if(g->bytes<g->limit){v[B31_GATE]+=dt;return;}
    struct w32 *z=&w->s32;
    unsigned active=d->sack.recent.bytes;
    z->weight+=dt;z->den+=(uint64_t)dt*g->bytes;
    z->known+=(uint64_t)dt*active;
    z->historical+=(uint64_t)dt*d->sack.history.bytes;
    if(active)z->any+=dt;
    if(z->peak<active)z->peak=active;
    unsigned both=d->poll28==1;
    v[both?B31_BOTH:B31_BYTES]+=dt;
    if(!m->wait){
        m->at=at;m->started=g->real;m->queue=g->bytes;m->retry=w->repair;
        /* An episode that straddles the predicted opening has no reliable
         * in-window start stamp. Count its time, skip its RX attribution. */
        if(at!=l)m->started=0;
    }
    m->wait+=dt;
    if(g->limit>=g->high || g->bytes>=g->high)return;
    if(both){v[B31_CUTBOTH]+=dt;return;}
    v[B31_CUT]+=dt;
    v[g->limit==10*g->mss?B31_R10:g->limit==4*g->mss?B31_R4:B31_R3]+=dt;
    unsigned a=l>lo+8000?l:lo+8000,b=r<hi-8000?r:hi-8000;
    if(a<b){v[B31_MID]+=b-a;m->cut+=b-a;}
}
/* Called before lag30 changes its last-ACK mark. Classify a whole APP gap,
 * not just the part before RX. COMMIT and poll times are disjoint. */
static inline void ack31(struct d25_win *w,unsigned t,unsigned p,uint64_t rx,
                         uint64_t real,unsigned advance){
    struct mark31 *m=&w->m31;
    const struct mark30 *o=&w->m30;
    uint64_t *v=w->b31.v;
    unsigned tx=w->us[D25_NEW]+w->us[D25_PACE];
    int good=rx && real>=rx && real-rx<=1000000u;
    int recovery=m->dup0!=w->dup28 || m->retry0!=w->repair;
    if(good && o->real && real>=o->real && rx>=o->stamp && o->pending && !recovery){
        uint64_t gap=real-o->real;
        unsigned dt=t-o->at;
        if(gap>=8000 && gap<=200000 && dt<=200000 &&
           gap<=dt+2000u && dt<=gap+2000u){
            v[B31_QUIET]+=gap;v[B31_QUIET_N]++;
            v[B31_TX]+=tx-m->tx0;v[B31_POLL]+=m->all;
            v[B31_FRESH]+=w->fresh-m->fresh0;v[B31_QUIET_BYTES]+=m->wait;
        }
    }
    if(m->wait){
        v[B31_MATCH]+=m->wait;v[B31_CLOSED]++;
        if(!w->last)v[B31_FIRST]+=m->wait;
        if(recovery)v[B31_RECOVERY]+=m->wait;
        unsigned covered=advance<m->queue?advance:m->queue;
        v[B31_COVER]+=covered;v[B31_OCC]+=m->queue;
        if(w->repair==m->retry && covered>=4400)v[B31_JUMP]+=covered;
        /* Match only the first advancing ACK. Monotonic samples are ms
         * bins. Use realtime at both ends and reject drift or RX reversal. */
        unsigned dt=p-m->at;
        if(good && m->started && real>=m->started && real-m->started<=200000u &&
           (dt<=200000u || dt>=0xfffffc18u) && (!o->real || rx>=o->stamp)){
            int64_t delta=(int64_t)(real-m->started)-(int32_t)dt;
            if(delta>=-2000 && delta<=2000){
                v[B31_TIMED]++;v[B31_TIMED_BYTES]+=covered;
                if(rx+100u<m->started){v[B31_PRE]+=covered;v[B31_PRE_N]++;}
                else if(rx<=m->started+100u)v[B31_NEAR]++;
                else if(rx<=m->started+4000u && w->repair==m->retry)
                    v[B31_QUICK]+=m->cut;
            }
        }
    }
    m->wait=m->all=m->cut=0;
    m->dup0=w->dup28;m->retry0=w->repair;m->tx0=tx;m->fresh0=w->fresh;
}
#endif
