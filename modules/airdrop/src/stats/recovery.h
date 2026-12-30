#ifndef AD_DIAG12_H
#define AD_DIAG12_H
/* Passive upload-only observations. No socket reads other than the one D11 would
 * have done. Never export frames, addresses, sequence numbers or real times. */
enum { R12_IMM, R12_QUEUE, R12_BEACON, R12_ACTIVE, R12_IDLE,
       R12_FAST3, R12_FAST8, R12_PART, R12_N };
enum { A12_CMP, A12_PRE, A12_POLL, A12_DURING, A12_NEAR, A12_FAIL,
       A12_PREPART, A12_PREFAST, A12_N };
enum { D12_MAC, D12_WINDOW, D12_MIXED, D12_SUSPECT, D12_N };
enum { AD12_WAIT=128, AD12_GUARD=100 };
struct ad12_counts {unsigned by[R12_N], cover[A12_N], dup[D12_N];};
struct ad12_row {
    struct ad12_counts early;
    unsigned opening,closing,ack,last_ms,span,dup,retired,total;
};
struct ad12_pending {
    uint64_t real,mono,stop;
    uint32_t end,begin,batch;
    unsigned row,reason,fully32,early33,five48;
};
struct ad12_stats {
    struct ad12_counts all;
    struct ad12_pending list[AD12_WAIT];
    uint64_t rx_stamp,new_us,retry_us;
    unsigned used,overflow,bad_clock,no_stamp,stamped,early,batch,mode,enabled;
    unsigned overlap32,pre33,compare5,pre5,both5;
    unsigned retired,rebased; /* D13 fully ACKed candidates vs shorter advances */
    unsigned last_win,have_win,odd,seen;
    struct {uint32_t ack;unsigned key;} recent[8];
};
static uint64_t ad12_us(struct timespec t){
    return (uint64_t)t.tv_sec*1000000u+(unsigned)t.tv_nsec/1000u;
}
static uint64_t ad12_clock(int id){
    struct timespec t;
    return clock_gettime(id,&t)==0?ad12_us(t):0;
}
static void ad12_begin(struct ad12_stats *x,int fd){
    int one=1;
    if(!setsockopt(fd,SOL_SOCKET,SO_TIMESTAMPNS,&one,sizeof(one))) x->mode=1;
    else if(!setsockopt(fd,SOL_SOCKET,SO_TIMESTAMP,&one,sizeof(one))) x->mode=2;
    x->enabled=x->mode;
}
static void ad12_disable(struct ad12_stats *x,int fd){
    if(!x->enabled)return;
    int zero=0;
    setsockopt(fd,SOL_SOCKET,x->enabled==1?SO_TIMESTAMPNS:SO_TIMESTAMP,&zero,sizeof(zero));
    x->enabled=0;
}
static uint64_t ad12_stamp(struct msghdr *msg){
    if(msg->msg_flags&MSG_CTRUNC)return 0;
    for(struct cmsghdr *c=CMSG_FIRSTHDR(msg);c;c=CMSG_NXTHDR(msg,c)){
        if(c->cmsg_level!=SOL_SOCKET)continue;
        if(c->cmsg_type==SO_TIMESTAMPNS && c->cmsg_len>=CMSG_LEN(sizeof(struct timespec))){
            struct timespec t;memcpy(&t,CMSG_DATA(c),sizeof(t));
            if(t.tv_sec>0 && (unsigned)t.tv_nsec<1000000000u)return ad12_us(t);
        } else if(c->cmsg_type==SO_TIMESTAMP && c->cmsg_len>=CMSG_LEN(sizeof(struct timeval))){
            struct timeval v;memcpy(&v,CMSG_DATA(c),sizeof(v));
            if(v.tv_sec>0 && (unsigned)v.tv_usec<1000000u)
                return (uint64_t)v.tv_sec*1000000u+(unsigned)v.tv_usec;
        }
    }
    return 0;
}
static ssize_t ad12_recv(struct ad12_stats *x,int fd,void *buf,size_t len,struct sockaddr_ll *from){
    union {struct cmsghdr align;unsigned char bytes[96];} ctrl;
    struct iovec io={buf,len};
    struct msghdr msg={.msg_name=from,.msg_namelen=sizeof(*from),.msg_iov=&io,
                       .msg_iovlen=1,.msg_control=ctrl.bytes,.msg_controllen=sizeof(ctrl)};
    ssize_t r=recvmsg(fd,&msg,MSG_DONTWAIT);
    x->rx_stamp=r>0?ad12_stamp(&msg):0;
    return r;
}
static struct ad12_row *ad12_row_at(struct ad12_stats *x,unsigned i){
    (void)x;(void)i;
    return NULL;
}
static void ad12_boundary(struct ad12_stats *x,const struct ad7_tracker *a,
                          unsigned now,unsigned pending,int close_only){
    struct ad12_row *s=ad12_row_at(x,a->ordinal);
    if(s){
        s->closing=pending;s->span=now-a->base;
        s->ack=a->r.acked;s->last_ms=a->r.last_ack;
    }
    s=ad12_row_at(x,a->ordinal+1);
    if(!close_only && s)s->opening=pending;
}
static void ad12_cover(struct ad12_stats *x,unsigned row,unsigned k){
    x->all.cover[k]++;
    struct ad12_row *r=ad12_row_at(x,row);
    if(r)r->early.cover[k]++;
}
static void ad12_sent(struct ad12_stats *x,unsigned ordinal,unsigned early,unsigned why,
                      uint32_t start,unsigned size,uint64_t mono,uint64_t rt,int status){
    struct ad12_row *r=ad12_row_at(x,ordinal);
    x->all.by[why]++;
    if(r)r->total++;
    if(early){
        x->early++;
        if(r)r->early.by[why]++;
    }
    unsigned ix=(r && early)?ordinal:0;
    if(status){ad12_cover(x,ix,A12_FAIL);return;}
    if(x->used>=AD12_WAIT){x->overflow++;return;}
    struct ad12_pending *z=&x->list[x->used++];
    *z=(struct ad12_pending){.real=rt,.mono=mono,.stop=rt?ad12_clock(CLOCK_REALTIME):0,
        .begin=start,.end=start+size,.batch=x->batch,.row=ix,.reason=why};
}
/* Compare a later valid cumulative ACK to the full submitted byte interval.
 * A single ACK can cover several submissions, even across wake boundaries.
 * Monotonic/realtime agreement and a guard band protect the strict count. */
static void ad12_match(struct ad12_stats *x,uint32_t ack){
    if(!x->used)return;
    uint64_t rt=x->rx_stamp?ad12_clock(CLOCK_REALTIME):0;
    uint64_t mt=rt?ad12_clock(CLOCK_MONOTONIC):0;
    unsigned i=0;
    while(i<x->used){
        const struct ad12_pending *z=&x->list[i];
        if((int32_t)(ack-z->end)<0){i++;continue;}
        unsigned row=z->row;
        if(x->batch==z->batch)ad12_cover(x,row,A12_POLL);
        if(rt && z->real && z->mono){
            int64_t drift=(int64_t)(rt-z->real)-(int64_t)(mt-z->mono);
            if(rt<z->stop || z->stop<z->real || mt<z->mono || x->rx_stamp>rt ||
               rt-x->rx_stamp>2000000 || drift>AD12_GUARD || drift< -AD12_GUARD){
                x->bad_clock++;
            }else{
                ad12_cover(x,row,A12_CMP);
                x->compare5+=z->five48;
                if(x->rx_stamp+AD12_GUARD<z->real){
                    ad12_cover(x,row,A12_PRE);
                    x->pre5+=z->five48;x->both5+=z->five48 && z->fully32;
                    x->overlap32+=z->fully32;x->pre33+=z->early33;
                    if(z->reason==R12_PART)ad12_cover(x,row,A12_PREPART);
                    if(z->reason==R12_FAST3 || z->reason==R12_FAST8)ad12_cover(x,row,A12_PREFAST);
                }else if(x->rx_stamp<=z->real+AD12_GUARD)ad12_cover(x,row,A12_NEAR);
                else if(x->rx_stamp<=z->stop)ad12_cover(x,row,A12_DURING);
            }
        }
        x->list[i]=x->list[--x->used];
    }
}
static void ad12_rx(struct ad12_stats *x,const struct ad7_tracker *a,unsigned now,
                    const uint8_t *frame,const uint8_t *tcp,int dlen,uint32_t ack,
                    unsigned advance,unsigned pending,int recovery,int dup){
    /* D15 exports coverage, but no per-MAC duplicate classifications. */
    if(x->rx_stamp)x->stamped++;else x->no_stamp++;
    if(advance)ad12_match(x,ack);
}
#endif
