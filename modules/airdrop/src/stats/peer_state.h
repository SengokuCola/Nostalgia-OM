#ifndef AD_DIAG19_H
#define AD_DIAG19_H

/* D19 records received states without changing local announcements.
 * No clock reads, SD writes or allocations. Timestamps wrap as unsigned ms. */
enum { AD19_FRESH=1300 };
enum { AD19_PRE, AD19_CLEAR, AD19_SET, AD19_UP_OFF, AD19_MULTI, AD19_HIGH,
       AD19_LAST_CLEAR, AD19_LAST_SET, AD19_CHANGES, AD19_N=12 };
struct ad19_track {
    uint32_t event[AD19_N];
    unsigned last_known, last_seen, flips[2], one[2], state;
    unsigned seen;
};
static inline uint32_t ad19_event(unsigned ms,unsigned slots,unsigned rt,unsigned phase,unsigned kind){
    return (ms<0x1fffff?ms:0x1fffff) | slots<<21 | rt<<26 | phase<<28 | kind<<30;
}
static void ad19_state(struct ad19_track *s,unsigned phase,unsigned ms,unsigned mask,
                       unsigned slots,unsigned rt,unsigned kind){
    uint32_t v=ad19_event(ms,slots,rt,phase,kind);
    uint32_t *e=s->event;
    if(rt){
        if(phase!=AD8_UPLOAD)e[AD19_PRE]=v;
        if(s->last_known && rt!=s->last_known){
            unsigned k=rt-1;
            s->flips[k]++;
            if(!e[AD19_CLEAR+k])e[AD19_CLEAR+k]=v;
            e[AD19_LAST_CLEAR+k]=v;
        }
        s->last_known=rt;
    }
    if(phase!=AD8_UPLOAD)return;
    s->last_seen=rt; /* missing DPS is unknown even if a previous frame had it */
    if(slots==1 && rt)s->one[rt-1]++;
    s->seen=ms;
    if(rt==1 && !e[AD19_UP_OFF])e[AD19_UP_OFF]=v;
    if(slots>1 && !e[AD19_MULTI])e[AD19_MULTI]=v;
    if(e[AD19_HIGH])return;
    if(slots>=5){e[AD19_HIGH]=v;return;}
    /* Keep four actual changes before the first high, or the latest four
     * in a slow session. Exclude routine PSF/MIF alternation. */
    unsigned state=mask | rt<<16;
    if(!e[AD19_N-1] || s->state!=state){
        memmove(e+AD19_CHANGES,e+AD19_CHANGES+1,3*sizeof(*e));
        e[AD19_N-1]=v;
        s->state=state;
    }
}
#endif
