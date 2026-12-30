#ifndef AD_RADIO37_H
#define AD_RADIO37_H
#include <sys/wait.h>
static unsigned epoch37(const struct d25_log *d){
    return d->changed+d->jump+d->invalid+d->stale;
}
static void snapshot37(struct ad_net_ctx *n,struct snap37 *s){
    struct ad_diag5 *d=&n->diag;
    memset(s,0,sizeof(*s));
    s->when=(unsigned)ad_now_us();
    s->bytes=n->upload_acked_bytes;s->fresh=d->new_segs;s->tries=n->retx_cnt;
    s->dup=d->dup;s->pending=n->unack_len;
    s->cmd=d->cmd_us;s->poll=d->poll_us;s->pace=d->pace_us;
    s->full=n->radio.hold;
    s->shorts=d->cmd_short;s->rejects=d->joint.audit.watch.cmd_reject;
    s->stamp=epoch37(&d->joint.audit.watch);
    s->measure=n->radio.ms;
    s->cut=n->radio.n36;s->next_seq=n->tcp_seq;
}
static int qpair37(const struct fifo37 *a,const struct fifo37 *b){
    if(a->magic!=F37_MAGIC || b->magic!=F37_MAGIC || b->frames-a->frames>10000)return 0;
    unsigned total=b->bad-a->bad;
    for(unsigned j=0;j<6;j++){
        unsigned count=b->hist[j]-a->hist[j];
        if(count>10000)return 0;
        total+=count;
    }
    return total==b->frames-a->frames;
}
static unsigned mac37(const struct snap37 *a,const struct snap37 *b){
    unsigned fields=a->fields&b->fields;
    for(unsigned i=0;i<R_N;i++)
        if((fields>>i&1u) && b->mac[i]-a->mac[i]>100000)return 0;
    return fields;
}
#include "stats/airtime.h"
static void add37(struct arm37 *r,const struct snap37 *a,const struct snap37 *b){
    r->cycles++;
    r->acks+=b->bytes-a->bytes;r->elapsed+=(b->when-a->when+500)/1000;
    r->pending+=a->pending;
#define DIFFERENCE37(key) r->key+=b->key-a->key
    DIFFERENCE37(fresh);DIFFERENCE37(tries);DIFFERENCE37(dup);
    DIFFERENCE37(cmd);DIFFERENCE37(poll);DIFFERENCE37(full);DIFFERENCE37(pace);
    DIFFERENCE37(shorts);DIFFERENCE37(rejects);DIFFERENCE37(measure);
#undef DIFFERENCE37
    unsigned fields=mac37(a,b);
    /* Identify fields consistently available over the sampled intervals. */
    if(fields){
        r->fields=r->mac_n?r->fields&fields:fields;
        r->mac_n++;
        for(unsigned i=0;i<R_N;i++)if(fields>>i&1u)r->mac[i]+=b->mac[i]-a->mac[i];
    }
    const struct fifo37 *u=&a->q,*v=&b->q;
    if(qpair37(u,v)){
        r->q_n++;
        r->queued+=!!(u->now||v->now);
        r->qtotal+=v->frames-u->frames;
        r->uni+=v->unicast-u->unicast;
        r->qsum+=v->sum-u->sum;
        for(unsigned j=0;j<6;j++)r->hist[j]+=v->hist[j]-u->hist[j];
        r->flat+=v->flat-u->flat;r->bad+=v->bad-u->bad;
        r->alloc+=v->alloc_fail-u->alloc_fail;
        r->new48+=v->new48-u->new48;r->new36+=v->new36-u->new36;
        if((fields&15)==15){
            r->qmac_n++;
            if(v->unicast-u->unicast!=b->mac[R_ACK]-a->mac[R_ACK]+b->mac[R_FAIL]-a->mac[R_FAIL])
                r->unmatched++;
        }
    }
}
/* Intersect a measured span with the actual cyclic CH6 runs. */
static inline unsigned overlap53(const struct radio37 *x,unsigned t,unsigned us){
    if(!us || us>D25_PERIOD)return 0;
    unsigned l=t-x->edge;
    if(l>=D25_PERIOD)return 0;
    unsigned r=l+us,total=0;
    for(unsigned i=0;i<x->grid.n;i++){
        unsigned lo=x->grid.lo[i],hi=x->grid.hi[i];
        unsigned a=l>lo?l:lo,b=r<hi?r:hi;
        if(a<b)total+=b-a;
    }
    return total;
}
static inline unsigned inside38(const struct radio37 *x,unsigned t,unsigned us){
    return x->valid?overlap53(x,t,us):0;
}
#include "policy/segment_size.h"

static void boundary37(struct radio37 *x,const struct snap37 *b,unsigned edge,int five){
    struct snap37 *a=&x->prev;

    if(x->seen){
        unsigned elapsed=b->when-a->when,t=x->arm,k=b->fresh-a->fresh;
        int complete=x->valid && five && edge-x->edge==D25_PERIOD && b->stamp==a->stamp &&
            elapsed>=950000 && elapsed<=1150000 && k &&
            b->cut-a->cut==k;
        if(complete){
            struct arm37 *r=x->a+t;
            add37(r,a,b);
            if(x->grid.mask==0x3b00)tally39(x,a,b);
            for(unsigned i=0;i<N38;i++)r->inside[i]+=x->live[i];
        }else x->skip++;

    }
    rotate39(&x->p39);
    memset(x->live,0,sizeof(x->live));
    x->seen=1;x->prev=*b;x->edge=edge;
    memset(&x->sizes,0,sizeof x->sizes);
    /* tick37 already requires five shared slots. guard48 checks both
     * timestamps against the merged run, including wrapped windows. */
    x->pace48.active=five && !x->stop && x->grid.n && __builtin_popcount(x->grid.mask)>=5 &&
                     x->peer_mss>=MAX43;
    x->valid=five && !x->stop;
    x->broken=0;
}
static void tick37(struct ad_net_ctx *n,unsigned ms){
    struct radio37 *x=&n->radio;
    if(!x->started || x->stop)return;
    const struct d25_log *d=&n->diag.joint.audit.watch;
    unsigned now=(ms-(unsigned)n->upload_t0_ms)*1000u;
    if(!d->valid || now-d->last>D25_STALE)return;
    unsigned stamp=epoch37(d);
    if(x->grid.mask!=d->mask || x->map_epoch!=stamp){
        x->grid=d->grid;x->map_epoch=stamp;
        if(x->seen)x->skip++;
        x->pace48.active=0;
        x->seen=x->valid=x->group=0;
        x->seq=(x->seq+1u)&~1u;
        x->quiet47=0;
        memset(&x->p39.work,0,sizeof x->p39.work);
    }
    if(d->trace.nslots<5 || !x->grid.n)return;
    unsigned phase=(now-d->start-x->grid.cut*D25_SLOT)&(D25_PERIOD-1u);
    if(phase>60000u){
        if(x->seen && now-x->edge>D25_PERIOD+60000u && x->valid){
            x->valid=0;x->missed_cut++;
        }
        return;
    }
    unsigned edge=now-phase;
    if(x->seen && (int32_t)(edge-x->edge)<D25_PERIOD/2)return;
    struct snap37 b;snapshot37(n,&b);
    if(d->trace.nslots==5 && x->seen && edge-x->edge==D25_PERIOD &&
       x->prev.stamp==b.stamp && b.when-x->prev.when>=950000u && b.when-x->prev.when<=1150000u){
        struct trace47 *z=&n->diag.joint.audit.watch.trace;
        z->cycles5++;
        if((mac37(&x->prev,&b)&6)==6){
            z->hw_epochs++;
            z->hw_retry+=b.mac[R_RETRY]-x->prev.mac[R_RETRY];
            z->hw_fail+=b.mac[R_FAIL]-x->prev.mac[R_FAIL];
            z->mac_new+=b.fresh-x->prev.fresh;z->mac_rep+=b.tries-x->prev.tries;
        }
    }
    boundary37(x,&b,edge,n->data_rspec==0x30);
}
static uint8_t rate37(struct ad_net_ctx *n,uint8_t rate){
    struct radio37 *x=&n->radio;
    if(!x->started || !x->valid)return rate;
    const struct d25_log *d=&n->diag.joint.audit.watch;
    unsigned now=((unsigned)ad_now_ms()-(unsigned)n->upload_t0_ms)*1000u;
    if(!d->valid || d->mask!=x->grid.mask || !x->grid.n || x->prev.stamp!=epoch37(d) ||
        now-d->last>D25_STALE || now-x->edge>=D25_PERIOD || rate!=0x30){
        x->valid=0;x->broken=1;
        return rate;
    }
    x->n36++;return 0x48;
}
#endif
