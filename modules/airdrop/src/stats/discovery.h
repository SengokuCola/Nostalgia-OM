#ifndef AD_DIAG9_H
#define AD_DIAG9_H
#include "stats/peer.h"
#include "stats/selection.h"

/* Observations only. No addresses, network identifiers, packet bodies, timers
 * or file handles. Pre-selection records live alongside existing candidates,
 * not in the upload counters which are cleared when leaving the gallery. */
struct ad9_lead {
    struct ad20_lead early;
    uint8_t latest[6];
    unsigned seen_ms, saw_high;
    unsigned n, camera, high, first, first_cam, last_cam, first_high;
    unsigned mdns, mdns_ms, probes, background, first_probe;
    unsigned last_mask, role, infra, rt;
};
struct ad9_group {
    uint64_t ack, opening, dup, retry, tx_ms;
    unsigned n, tx_n;
};
struct ad9_detail {
    uint64_t age_bytes[8];
    unsigned prev_dup, opening;
    struct ad9_group group[2];
    uint8_t high_rounds[8]; /* first 64 complete intervals, >=32 KiB each */
    uint8_t rows[AD8_ROUNDS][7];
    struct ad9_lead selected;
    unsigned picked;
};

static struct rt24_item ad9_lead_frame(struct ad9_lead *p,const uint8_t *src,int len,
                           const uint8_t *local,const uint8_t *peer,unsigned now) {
    /* Reuse the verified D8 parser, including its conditional DPS layout.
     * An empty per-frame tracker prevents cross-frame field carry-over. */
    struct ad8_tracker one={.phase=AD8_CONNECT,.origin=now};
    ad8_observe(&one,src,len,local,peer,now,0,0);
    if (!one.count) return one.item24;
    memcpy(p->latest,one.path.snap[AD18_CONN_LAST],6);
    p->seen_ms=now;
    ad20_sample(&p->early,now,p->latest);
    if(one.path.snap[AD18_PRE_HIGH][5])p->saw_high=1;
    return one.item24;

}

/* Reuse the same parser as a normal candidate. Keep only a summary of
 * each valid sequence, after the normal reply. No new candidate or TX. */
static struct rt24_item ad21_remember(struct ad21_ring *r,const uint8_t *f,int len,
                          const uint8_t *local,unsigned now){
    struct ad8_tracker one={.phase=AD8_CONNECT,.origin=now};
    if(len<40)return one.item24;
    ad8_observe(&one,f,len,local,f+10,now,0,0);
    if(!one.item24.meta)return one.item24;
    struct ad21_item *v=&r->item[r->next];
    v->time=now;v->item24=one.item24;
    memcpy(v->key,f+10,6);
    memcpy(v->snap,one.path.snap[AD18_CONN_LAST],6);
    r->next=(r->next+1)%AD21_KEEP;
    return one.item24;
}
static void ad21_merge(struct ad21_ring *r,struct ad9_lead *p,const uint8_t *peer,unsigned now){
    if(p->early.count || p->early.probes)return;
    for(unsigned i=0;i<AD21_KEEP;i++){
        struct ad21_item *v=&r->item[(r->next+i)%AD21_KEEP];
        if(!v->snap[5] && !v->item24.meta)continue;
        if(now-v->time>AD21_AGE){memset(v,0,sizeof(*v));continue;}
        if(memcmp(v->key,peer,6))continue;
        if(!v->snap[5]){memset(v,0,sizeof(*v));continue;}
        ad20_sample(&p->early,v->time,v->snap);
        p->early.audit.merged++;
        p->seen_ms=v->time;p->saw_high=!!p->early.high;
        memcpy(p->latest,v->snap,6);
        memset(v,0,sizeof(*v));
    }
}

static void ad18_select(struct ad8_tracker *j,struct ad9_lead *lead) {
    if(!lead->latest[5])return;
    uint8_t *dst=j->path.snap[AD18_PICK];
    memcpy(dst,lead->latest,6);
    ad7_word(dst,(j->origin-lead->seen_ms)/10);
    dst[5]&=0xcf; /* phase zero, timestamp is age before selection */
    j->path.pre_high=lead->saw_high;
    unsigned mask=ad8_le(dst+2);
    ad19_state(&j->track,0,j->origin-lead->seen_ms,mask,__builtin_popcount(mask),
               (dst[5]>>2)&3,dst[5]>>6);
    lead->latest[5]=0;lead->saw_high=0;
}

#endif
