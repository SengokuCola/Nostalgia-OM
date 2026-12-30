#ifndef AD_DIAG32_H
#define AD_DIAG32_H
/* SACK evidence. Relative byte ranges are half-open, sorted and disjoint.
 * Recovery uses fresh evidence at batch end. Only cumulative ACKs retire data. */
enum { S32_CAP=32 };
struct span32 { uint32_t lo,hi; };
struct map32 { struct span32 r[S32_CAP]; unsigned n,bytes; };
struct info32 {
    unsigned new33,ds33,lo33,len33,above33;
    unsigned peer_mss;
    unsigned offer,syn,reply,echo,badsyn,bad,invalid,overflow,checksum,acks,blocks,dsack,first;
    unsigned have,peak,hpeak,holes,clears,stale_full,submitted,full,part,fail;
    unsigned wake,ready,wake_history,hits[4],reason[4];
    unsigned queue;
    uint32_t base;
    uint64_t distinct,submitted_bytes,overlap,historical_bytes;
    struct map32 recent,history;
};
struct w32 {
    uint64_t weight,den,known,historical;
    unsigned peak,any,full,sent;
};
struct opt32 { struct span32 r[4]; unsigned n,permit; };
static inline uint32_t net32(const uint8_t *a){
    return ((uint32_t)a[0]<<24)|((uint32_t)a[1]<<16)|((uint32_t)a[2]<<8)|a[3];
}
static inline int options32(const uint8_t *v,unsigned n,struct opt32 *o){
    o->n=o->permit=0;
    if(n>40)return 0;
    while(n){
        unsigned kind=v[0];
        if(!kind)break;
        if(kind==1){v++;n--;continue;}
        if(n<2 || v[1]<2 || v[1]>n)return 0;
        unsigned size=v[1];
        if(kind==4){
            if(size!=2 || o->permit)return 0;
            o->permit=1;
        }else if(kind==5){
            if(o->n || size<10 || (size-2)%8)return 0;
            for(unsigned i=2;i<size;i+=8)
                o->r[o->n++]=(struct span32){net32(v+i),net32(v+i+4)};
        }
        n-=size;v+=size;
    }
    return 1;
}
static inline void synack32(struct info32 *s,const uint8_t *p,unsigned len,int ok){
    struct opt32 o;
    s->reply=1;
    s->peer_mss=0;
    if(ok && options32(p,len,&o) && !o.n){
        s->echo=o.permit;
        /* This is the peer's receive limit, independent of our SYN. */
        unsigned m=0;
        while(len && p[0]){
            unsigned k=p[0],z=k==1?1:p[1]; /* options32 checked all lengths */
            if(k==2){
                if(z!=4 || m || !(p[2]|p[3]))return;
                m=((unsigned)p[2]<<8)|p[3];
            }
            p+=z;len-=z;
        }
        s->peer_mss=m;
    }
    else s->badsyn=1;
}
static inline void slide32(struct map32 *b,uint32_t d){
    if(!d || !b->n)return;
    unsigned k=0,bytes=0;
    for(unsigned i=0;i<b->n;i++){
        struct span32 v=b->r[i];
        if(v.hi<=d)continue;
        v.lo=v.lo>d?v.lo-d:0;v.hi-=d;
        b->r[k++]=v;bytes+=v.hi-v.lo;
    }
    b->n=k;b->bytes=bytes;
}
static inline unsigned insert32(struct map32 *b,uint32_t lo,uint32_t hi,unsigned *over){
    unsigned i=0,old=0;
    while(i<b->n && b->r[i].hi<lo)i++;
    unsigned j=i;
    while(j<b->n && b->r[j].lo<=hi){
        if(b->r[j].lo<lo)lo=b->r[j].lo;
        if(b->r[j].hi>hi)hi=b->r[j].hi;
        old+=b->r[j].hi-b->r[j].lo;
        j++;
    }
    if(i==j && b->n==S32_CAP){(*over)++;return 0;}
    if(j<b->n && j!=i+1)memmove(&b->r[i+1],&b->r[j],(b->n-j)*sizeof b->r[0]);
    b->r[i]=(struct span32){lo,hi};
    b->n=b->n-(j-i)+1;
    b->bytes+=hi-lo-old;
    return hi-lo-old;
}
static inline unsigned cover32(const struct map32 *b,unsigned off,unsigned len){
    unsigned res=0;
    if(off>65536u || len>65536u)return 0;
    for(unsigned i=0;i<b->n && b->r[i].lo<off+len;i++){
        unsigned a=b->r[i].lo>off?b->r[i].lo:off;
        unsigned z=b->r[i].hi<off+len?b->r[i].hi:off+len;
        if(z>a)res+=z-a;
    }
    return res;
}
/* Caller has already checked the cumulative ACK against SND.UNA and SND.NXT.
 * Only SACK option content is subject to the extra checksum gate. */
static inline void parse_ack32(struct info32 *s,uint32_t ack,uint32_t next,
                         const uint8_t *v,unsigned len,unsigned t,int ok){
    s->new33=s->ds33=0;
    if(!s->offer)return;
    if(s->have){
        if((int32_t)(ack-s->base)<0){s->invalid++;return;}
        slide32(&s->recent,ack-s->base);slide32(&s->history,ack-s->base);
    }
    s->have=1;s->base=ack;
    if(!len)return;
    if(!ok){s->checksum++;return;}
    struct opt32 o;
    if(!options32(v,len,&o) || o.permit){s->bad++;return;}
    if(!o.n)return;
    unsigned ds=0;
    s->lo33=o.r[0].lo;s->len33=o.r[0].hi-o.r[0].lo;
    for(unsigned i=0;i<o.n;i++){
        uint32_t a=o.r[i].lo,b=o.r[i].hi;
        if(!((b-a)>0 && (b-a)<=65536u)){s->invalid++;return;}
        if(!i && (int32_t)(b-ack)<=0 && ack-b<=65536u){ds=1;continue;}
        if(!((a-ack)>0 && (a-ack)<(b-ack) && (b-ack)<=next-ack && (b-ack)<=65536u)){
            s->invalid++;return;
        }
        o.r[i].lo-=ack;o.r[i].hi-=ack;
    }
    if(!ds && o.n>1 && o.r[0].lo>=o.r[1].lo && o.r[0].hi<=o.r[1].hi)ds=1;
    s->dsack+=ds;s->ds33=ds;s->above33=(int32_t)(s->lo33-ack)>0;
    if(!s->acks)s->first=t;
    s->acks++;s->blocks+=o.n-ds;
    for(unsigned i=ds;i<o.n;i++){
        unsigned l=o.r[i].lo,h=o.r[i].hi;
        s->new33+=insert32(&s->recent,l,h,&s->overflow);
        s->distinct+=insert32(&s->history,l,h,&s->overflow);
    }
    if(s->peak<s->recent.bytes)s->peak=s->recent.bytes;
    if(s->hpeak<s->history.bytes)s->hpeak=s->history.bytes;
    if(s->holes<s->recent.n)s->holes=s->recent.n;
}
/* Diagnostic counts are cumulative. Bad input invalidates the current
 * evidence only. Rebuild from a new verified block, never from history.
 * A bad handshake still disables SACK recovery for the connection. */
static inline unsigned sack_errors(const struct info32 *s) {
    return s->checksum + s->invalid + s->bad + s->overflow;
}
static inline void ack32(struct info32 *s,uint32_t ack,uint32_t next,
                         const uint8_t *v,unsigned len,unsigned t,int ok) {
    unsigned before = sack_errors(s);
    parse_ack32(s,ack,next,v,len,t,ok);
    if (sack_errors(s) != before) {
        s->new33 = s->ds33 = 0;
        s->recent.n = s->recent.bytes = 0;
    }
}
static inline void timeout32(struct info32 *s){
    if(s->recent.n)s->clears++;
    s->recent.n=0;s->recent.bytes=0;
}
/* Classes: immediate, queued wake, beacon/timeouts, fast/partial recovery. */
static inline unsigned retry32(struct info32 *s,unsigned cls,uint32_t seq,unsigned len,
                               unsigned first,int rc){
    if(first && cls<2){
        s->wake++;s->ready+=!!s->recent.n;s->wake_history+=!!s->history.n;
        if(cls)s->queue++;
    }
    if(rc){s->fail++;return 0;}
    unsigned off=seq-s->base;
    unsigned c=cover32(&s->recent,off,len),h=cover32(&s->history,off,len);
    s->submitted++;s->reason[cls]++;s->submitted_bytes+=len;
    s->overlap+=c;s->historical_bytes+=h;
    s->stale_full+=h==len && c<len;
    if(c==len){s->hits[cls]++;s->full++;}
    else if(c)s->part++;
    return c==len;
}
static inline void add32(struct w32 *a,const struct w32 *b){
    a->weight+=b->weight;a->den+=b->den;a->known+=b->known;a->historical+=b->historical;
    if(a->peak<b->peak)a->peak=b->peak;
    a->any+=b->any;a->full+=b->full;a->sent+=b->sent;
}
#endif
