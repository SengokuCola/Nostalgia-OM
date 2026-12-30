#ifndef AD_DIAG25_H
#define AD_DIAG25_H
/* Pure observer, monotonic upload-relative us modulo 2^32. A complete
 * epoch spans all 16 slots, not the interval between two wake markers. */
enum { D25_SLOT=65536, D25_PERIOD=1048576, D25_GUARD=3072, D25_STALE=1300000,
       D25_TOL=8192, D25_NEW=0,D25_RETRY,D25_PACE,D25_FIFO,D25_WND,D25_FILE,D25_ZIP };
#include "policy/slots.h"
#include "policy/phase.h"
#include "stats/ack_delay.h"
#include "stats/backlog.h"
#include "stats/sack.h"
#include "stats/retransmissions.h"
struct d28_sum {
    struct w32 s32;
    struct sums31 b31;
    struct gap30 g30;
    uint64_t ack,fresh,cmd,pace,repair,fifo,wnd,pause,io,head,tail,open,close,lag,offack;
    unsigned cycles,sends,retry,partial,timeouts,active,late,nlag,bad,maxlag,minack,maxack;
    unsigned slow,dup,nodemand,maxgap,noack,offnew,offretry;
};
struct d25_win {
    struct w32 s32;
    struct sums31 b31;
    struct mark31 m31;
    struct gap30 g30;
    struct mark30 m30;
    unsigned open28,close28,qseen28,poll28[2],timeout28,bad28,lags28,nlag28,maxlag28,dup28,late28;
    unsigned ack,fresh,sends,repair,reason[8],us[7],first,last,first_tx;
    unsigned pause,gaps,maxgap,slow,guard_ack,demand,guard_tx,seen,lag;
    unsigned zero,waiting,nonew,late,best,worst;
};
struct d25_epoch {
    unsigned hit33;
    struct d25_win w[2];
    unsigned off_ack,off_new,off_repair,off_recent,off_contact,off_bytes,guard_tx,off_gate;
};
struct d25_log {
    struct phase50 sync50;
    struct trace47 trace;
    struct grid47 grid;
    struct trial33 t33;
    struct info32 sack;
    struct gate31 gate31;
    struct d28_sum groups28[3];
    unsigned poll28,pending28;
    struct d25_epoch live;
    unsigned start,last,valid,armed,mask,role,chosen,n,skipped,unstable;
    unsigned jump,stale,changed,invalid,drift,maxerr,first_seen;
    unsigned cmd_at,cmd_dt,cmd_max,cmd_short,cmd_reject,cmd_retry;
    unsigned recent,heard,has_recent,has_heard,min_ack,max_ack,rt1;
};
static inline unsigned d25_us(uint64_t mono,unsigned t0){
    return (unsigned)mono-t0*1000u;
}
static inline int d25_gate(unsigned m,unsigned pos){
    unsigned k=(pos>>16)&15, in=pos&65535u;
    return (m>>k&1u) && (in>=D25_GUARD || (m>>((k+15)&15)&1u)) &&
           (in<=D25_SLOT-D25_GUARD || (m>>((k+1)&15)&1u));
}
static inline unsigned d25_open(unsigned w){return (w?11u:8u)*D25_SLOT;}
static inline unsigned d25_close(unsigned m,unsigned w){
    return (w?14u:m==0x100?9u:10u)*D25_SLOT;
}
static inline unsigned d25_kind(unsigned m,unsigned p){
    return (m>>(p>>16)&1u)?(p<11u*D25_SLOT?0u:1u):2u;
}
static inline int d25_hint(unsigned t,unsigned last,unsigned seen){
    return seen && t-last<16000u;
}
#include "policy/early_recovery.h"
#include "stats/observe.h"
#include "stats/windows.h"
static void d25_complete(struct d25_log *d){
    finish33(d);
    d28_complete(d);
}
static inline unsigned class47(const struct d25_log *d,unsigned t){
    return d->valid && t-d->last<=D25_STALE ? d->trace.nslots:0;
}
static void account47(struct d25_log *d,unsigned t){
    struct trace47 *s=&d->trace;
    unsigned dt=t-s->begin;
    if((int32_t)dt<0)return;
    if(d->valid){
        unsigned age=s->begin-d->last;
        if(age<D25_STALE){
            unsigned live=dt<D25_STALE-age?dt:D25_STALE-age;
            s->band[s->nslots].us+=live;dt-=live;
        }
    }
    s->band[0].us+=dt;s->begin=t;
}
static void d25_stop(struct d25_log *d){
    if(d->valid && d->armed){d->unstable++;break33(d);}
    d->armed=0;d->valid=0;
}
static unsigned d25_tick(struct d25_log *d,unsigned t){
    if(!d->valid)return D25_PERIOD;
    if((int32_t)(t-d->last)<0)return D25_PERIOD;
    /* ms ACK samples may trail a us command by <1 ms at epoch rollover.
     * A stale observation must never create 4095 apparent full epochs. */
    if((int32_t)(t-d->start)<0)return D25_PERIOD;
    unsigned pos=t-d->start;
    if(t-d->last>D25_STALE){account47(d,t);d->stale++;d25_stop(d);return D25_PERIOD;}
    /* Keep the historical two-window SACK observer on its native maps.
     * All other masks use the independent cyclic planner and D47 counters. */
    if(d->mask!=0x3b00 && d->mask!=0x100 && d->mask!=0x300){
        d->start+=pos&~(D25_PERIOD-1u);
        return D25_PERIOD;
    }
    while(pos>=D25_PERIOD){
        if(d->armed)d25_complete(d);
        d->armed=1;d->start+=D25_PERIOD;pos-=D25_PERIOD;
        memset(&d->live,0,sizeof d->live);
        d28_edges(d,0,d->pending28,d->pending28);
    }
    return d->armed?pos:D25_PERIOD;
}
static void d25_ad(struct d25_log *d,unsigned t,unsigned phase,unsigned m,unsigned ok,unsigned role){
    account47(d,t);
    d25_tick(d,t);
    d->heard=t;d->has_heard=1;
    if(!ok || (role!=1&&role!=2) || !m || m>65535u || phase>=1024){
        if(ok && (role!=1&&role!=2))d->trace.role_bad++;
        else if(ok && !m)d->trace.zero++;
        d->invalid++;d25_stop(d);return;
    }
    if(d->grid.mask!=m)build47(&d->grid,m);
    d->trace.nslots=__builtin_popcount(m);
    struct band47 *band=d->trace.band+d->trace.nslots;
    if(!band->ads)band->first=m;
    else if(band->last!=m)band->changes++;
    band->last=m;band->ads++;
    if(d->valid && (m!=d->mask || d->role!=role)){d->changed++;d25_stop(d);}
    unsigned p=phase*1024u;
    if(d->valid){
        unsigned err=(t-d->start-p)&(D25_PERIOD-1u);
        if(err>D25_PERIOD/2)err=D25_PERIOD-err;
        if(err>d->maxerr)d->maxerr=err;
        d->drift+=err>4096u;
        if(err>D25_TOL){d->jump++;d25_stop(d);}
    }
    /* Keep a fixed reference through an epoch. Never double count after a
     * correction. Skip the leading partial even if the first phase was 0. */
    if(!d->valid){
        d->valid=1;d->start=t-p;d->mask=m;d->role=role;d->armed=0;
        memset(&d->live,0,sizeof d->live);
    }
    d->last=t;
}
static inline void d25_contact(struct d25_log *d,unsigned t){
    d->recent=t;d->has_recent=1;d->heard=t;d->has_heard=1;
}
static void d25_ack(struct d25_log *d,unsigned t,unsigned bytes){
    if(bytes)d->sync50.progress=t; /* Only a real cumulative ACK advances this clock. */
    unsigned p=d25_tick(d,t);
    unsigned cls=class47(d,t),slot=((t-d->start)>>16)&15;
    d->trace.band[cls].ack+=bytes;
    if(cls==5)d->trace.ack_slot[slot]+=bytes;
    if(cls==9)d->trace.n9ack[slot]+=bytes;
    unsigned prev28=d->pending28;
    d->pending28=prev28>bytes?prev28-bytes:0;
    d28_edges(d,p,prev28,d->pending28);
    if(p>=D25_PERIOD)return;
    unsigned k=d25_kind(d->mask,p);
    if(k==2){d->live.off_ack+=bytes;return;}
    struct d25_win *w=&d->live.w[k];
    w->m30.pending=d->pending28;
    w->g30.large+=bytes>=4400u;
    if(!w->first)w->first=p;
    if(w->last && p>w->last){
        unsigned gap=p-w->last;
        if(gap>=8000){w->pause+=gap;w->gaps++;}
        if(w->maxgap<gap)w->maxgap=gap;
    }
    w->last=p;w->ack+=bytes;
    if(!d25_gate(d->mask,p))w->guard_ack+=bytes;
}
/* Charge time only where it intersects a merged window. Poll can include
 * retries, so wait and command times are never added together as a budget. */
static void d25_span(struct d25_log *d,unsigned t,unsigned dt,unsigned type){
    if(!dt || dt>=D25_PERIOD || !d->valid)return;
    unsigned p=d25_tick(d,t+dt);
    if(p>=D25_PERIOD)return;
    unsigned a=p>dt?p-dt:0;
    for(unsigned k=0;k<(d->mask==0x3b00?2u:1u);k++){
        unsigned lo=d25_open(k),hi=d25_close(d->mask,k);
        unsigned l=a>lo?a:lo,r=p<hi?p:hi;
        if(l<r){
            struct d25_win *v=&d->live.w[k];
            v->us[type]+=r-l;
            if(type<=D25_WND)v->demand=1;
        }
    }
}
static void d25_send(struct d25_log *d,unsigned len,unsigned retry,unsigned why,unsigned cost){
    unsigned t=d->cmd_at,p=d25_tick(d,t);
    unsigned prev28=d->pending28;
    if(!retry)d->pending28+=len;
    d28_edges(d,p,prev28,d->pending28);
    if(p>=D25_PERIOD)return;
    unsigned k=d25_kind(d->mask,p);
    if(k==2){
        if(retry)d->live.off_repair++;
        else{
            d->live.off_new++;d->live.off_bytes+=len;
            d->live.off_recent+=d25_hint(t,d->heard,d->has_heard);
            d->live.off_contact+=d25_hint(t,d->recent,d->has_recent);
        }
        return;
    }
    struct d25_win *v=&d->live.w[k];v->demand=1;
    if(retry && v->m30.real && v->repair==v->m30.repair)
        v->m30.first=v->dup28!=v->m30.dup?1:2;
    if(retry){v->repair++;if(why<8)v->reason[why]++;}
    else{
        if(!v->first_tx)v->first_tx=p;
        v->late28+=d25_close(d->mask,k)-p<=D25_GUARD;
        v->sends++;v->fresh+=len;v->slow+=cost>=2000;
        if(!d25_gate(d->mask,p)){v->guard_tx++;d->live.guard_tx++;}
        if(d25_hint(t,d->recent,d->has_recent))v->seen=1;
    }
    d25_span(d,t,cost,retry?D25_RETRY:D25_NEW);
}
#endif
