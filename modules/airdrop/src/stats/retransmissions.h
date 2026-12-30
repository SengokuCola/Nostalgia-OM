#ifndef AD_DIAG33_H
#define AD_DIAG33_H
/* Upload only. No payload copies, persisted sequence numbers or new clocks.
 * Compare sequence differences modulo 2^32 over the small active flight. */
enum { D33_N=192, D33_D=128, D33_T=4000000, D33_EARLY=8 };
struct tx33 { uint32_t seq,t,rt;uint16_t len;uint8_t why,clock; };
struct seen33 { uint32_t seq,t,ack;uint16_t len,mac; };
struct row33 {
    uint64_t ack,fresh,poll_us33,byte,retx,partial,opening,closing;
    unsigned n,triggers,affected;
};
struct mode33 {
    struct row33 arm[2];
    unsigned pairs,win,less,wbetter,first,ack,retx,poll_us33,loss,stop,drop;
    unsigned first_hit, tested, ignored_loss, fallback;
};
struct trial33 {
    unsigned checks, advances, cancelled, merged, fast_cancel;
    struct mode33 mode[2];
    struct tx33 sent[D33_N];
    struct seen33 ds[D33_D];
    unsigned count,seen,tx_over,ds_over,repeat,mac_copy,multi,partial,none,untimed;
    unsigned by[9],match[9],latest[9],near,short_ms,medium,long_ms,above,pre_rx;
    unsigned strong,cancel,blocked,attempt,early,fail,sending,early_partial;
    unsigned have,head,at,arm,repaired,candidates[2],progress[2],late[2],again[2];
    unsigned ahead_n,without,good[2],dup0,dup1,dup2,stop,has_last,last_head;

    uint64_t lag[2],ahead_us,advanced[2],loss_bytes;
};
static inline unsigned active33(const struct mode33 *m){
    /* AB AB BA BA within a mask. Independent of the ABBA timer trial. */
    return ((m->pairs>>1)&1u)^m->first;
}
/* One report per distinct byte interval in the recent history. A new report
 * for the same range does not prove a second duplicate arrival. */
static void ds33(struct trial33 *x,uint32_t lo,unsigned len,unsigned above,
                 unsigned ack,unsigned mac,unsigned retry,unsigned t,uint64_t stamp){
    x->above+=above;
    unsigned n=x->seen<D33_D?x->seen:D33_D;
    for(unsigned i=0;i<n;i++){
        const struct seen33 *r=&x->ds[i];
        if(t-r->t<=D33_T && r->seq==lo && r->len==len){
            x->repeat++;x->mac_copy+=retry && r->mac==mac && r->ack==ack;return;
        }
    }
    struct seen33 *z=&x->ds[x->seen%D33_D];
    if(x->seen>=D33_D && t-z->t<=D33_T)x->ds_over++;
    *z=(struct seen33){lo,t,ack,(uint16_t)len,(uint16_t)mac};x->seen++;
    unsigned hits=0,part=0,why=0,lat=0,uncertain=0,edge=0,last=0,delay=0xffffffffu;
    n=x->count<D33_N?x->count:D33_N;
    for(unsigned i=0;i<n;i++){
        const struct tx33 *r=&x->sent[i];
        unsigned dt=t-r->t;
        if(dt>D33_T && dt<0xfffffc18u)continue;
        int32_t off=(int32_t)(lo-r->seq);
        if(off>=(int)r->len || off<=-(int)len)continue;
        if(!r->clock || !stamp){uncertain++;continue;}
        int32_t dr=(int32_t)((uint32_t)stamp-r->rt);
        if(dr < -100){x->pre_rx++;continue;}
        if(dr<=100){edge++;continue;}
        if(dr>D33_T || (int64_t)dr>(int32_t)dt+2000){uncertain++;continue;}
        if((unsigned)dr<delay){delay=(unsigned)dr;last=r->why;}
        if(off>=0 && (unsigned)off+len<=r->len){hits++;why=r->why;lat=(unsigned)dr;}
        else part++;
    }
    if(uncertain)x->untimed++;
    else if(edge)x->near++;
    else if(hits>1 || (hits && part)){x->multi++;x->latest[last]++;}
    else if(hits){
        x->match[why]++;x->loss_bytes+=len;
        if(why==D33_EARLY && x->match[why]>=2 && 4*x->match[why]>=x->early)x->stop=1;
        if(lat<=4000)x->short_ms++;
        else if(lat<=20000)x->medium++;
        else x->long_ms++;
    }else if(part)x->partial++;
    else x->none++;
}
static void sent33(struct trial33 *x,uint32_t seq,unsigned len,unsigned why,
                   unsigned t,uint64_t rt){
    struct tx33 *v=&x->sent[x->count%D33_N];
    if(x->count>=D33_N && t-v->t<=D33_T)x->tx_over++;
    *v=(struct tx33){seq,t,(uint32_t)rt,(uint16_t)len,(uint8_t)why,!!rt};
    x->count++;x->by[why]++;
    if(why==D33_EARLY){x->early++;return;}
    if(why==7 && x->sending==2)x->early_partial++;
    if(x->have && seq==x->head && !x->repaired){
        x->repaired=1;x->again[x->arm]++;
        if(!x->arm && t-x->at<=1048576){
            x->ahead_n++;x->ahead_us+=t-x->at;
        }
    }
}
static inline void progress33(struct trial33 *x,unsigned ack,unsigned t){
    if(!x->have || (int32_t)(ack-x->head)<=0)return;
    unsigned arm=x->arm,dt=t-x->at;
    x->have=0;
    if(dt>1048576){x->late[arm]++;return;}
    x->progress[arm]++;x->lag[arm]+=dt;x->advanced[arm]+=ack-x->head;
    if(dt<=4000)x->good[arm]++;
    if(!arm && !x->repaired)x->without++;
}
/* Do not try to accelerate a segment just retransmitted on a wake. */
static inline int recent33(const struct trial33 *x,unsigned seq,unsigned t){
    for(unsigned i=0;i<16 && i<x->count;i++){
        const struct tx33 *r=&x->sent[(x->count-1-i)%D33_N];
        unsigned dt=t-r->t;
        if(dt>=8000 && dt<0xfffffc18u)break;
        if((uint32_t)(seq-r->seq)<r->len)return 1;
    }
    return 0;
}
#endif
