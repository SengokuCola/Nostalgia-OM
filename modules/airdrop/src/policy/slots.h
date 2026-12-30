#ifndef AD_SLOTS47_H
#define AD_SLOTS47_H
/* A cyclic 16-bit CH6 map has at most eight runs. Put the sampling cut
 * inside the longest silence, one slot after closing if there is room.
 * This keeps the original 0x3b00 origin at slot index 15. */
struct grid47 {
    unsigned mask,cut,n,lo[8],hi[8];
};
static inline int bit47(unsigned m,unsigned k){return (m>>(k&15))&1u;}
static inline void build47(struct grid47 *g,unsigned m){
    *g=(struct grid47){.mask=m};
    if(!m)return;
    if(m==65535){g->n=1;g->hi[0]=1048576;return;}
    unsigned best=0;
    for(unsigned i=0;i<16;i++){
        if(bit47(m,i) || !bit47(m,i+15))continue;
        unsigned k=1;
        while(k<16 && !bit47(m,i+k))k++;
        if(k>best){best=k;g->cut=(i+(k>=2))&15;}
    }
    for(unsigned i=0;i<16;){
        if(!bit47(m,g->cut+i)){i++;continue;}
        unsigned k=g->n++;
        g->lo[k]=i<<16;
        while(i<16 && bit47(m,g->cut+i))i++;
        g->hi[k]=i<<16;
    }
}
static inline unsigned run47(const struct grid47 *g,unsigned p){
    unsigned i=0;while(i<g->n && p>=g->hi[i])i++;
    return i;
}
static inline int interior47(const struct grid47 *g,unsigned p){
    if(p>=1048576)return 0;
    if(g->mask==65535)return 1;
    unsigned i=run47(g,p);
    return i<g->n && p>=g->lo[i]+8192 && p<g->hi[i]-8192;
}
enum { OPEN47, CORE47, TAIL47, GAP47, UNKNOWN47 };
static inline unsigned zone47(unsigned m,unsigned phase){
    unsigned k=(phase>>16)&15,t=phase&65535;
    if(!bit47(m,k))return GAP47;
    if(t<8192 && !bit47(m,k+15))return OPEN47;
    if(t>=65536-8192 && !bit47(m,k+1))return TAIL47;
    return CORE47;
}
struct band47 {
    unsigned ads,us,ack,tries,fresh,first,changes,last;
};
struct trace47 {
    struct band47 band[17];
    unsigned begin,nslots,missing,mismatch,role_bad,zero,format,phase_bad;
    unsigned why[8],where[4],origin[5],again,covered,shorter,late_ack,delay,failed;
    unsigned starts[4],async,original_async,retry_cross,dsack,sack_new;
    unsigned hw_retry,hw_fail,hw_epochs,cycles5,mac_new,mac_rep,dwell9;
    unsigned cursor,ack_slot[16],new_slot[16],n9new[16],n9ack[16];
    struct {uint32_t seq;unsigned len,zone,attempts,source,stamp;} sent[96];
};
#endif
