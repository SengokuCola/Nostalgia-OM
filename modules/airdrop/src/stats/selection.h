#ifndef AD_DIAG20_H
#define AD_DIAG20_H
#include "stats/connection.h"
/* Backfill only the matching candidate. Copy one candidate at selection.
 * All time math uses wrapping monotonic uint32 milliseconds. */
enum { A20_FIRST, A20_UP, A20_LAST, A20_FALL, A20_SINGLE, A20_CLEAR, A20_SET,
       A20_LAST_SINGLE, A20_EVENTS };
enum { A20_WAIT, A20_BG_TLS, A20_BG_POST, A20_FG_TLS, A20_FG_POST,
       A20_NAMED, A20_RETRY, A20_CACHE };
enum { A20_NO, A20_OK, A20_FAIL, A20_PAUSE, A20_CANCEL };
struct ad20_event {
    uint32_t at;
    uint16_t mask;
    uint8_t ap,flags,stage;
};
struct ad20_attempt {
    uint32_t start, post, end;
    unsigned bg, posted, result, status;
};
struct ad20_lead {
    struct ad21_audit audit;
    struct ad20_event e[A20_EVENTS];
    struct ad20_attempt last[3];
    unsigned count, high, rt[2], high_rt[2], flips[2], falls, known;
    unsigned mdns, first_mdns, probes, background, first_probe;
    unsigned paused, cached, expired, stage, prev, prev_slots, max_gap;
    unsigned after_high;
};
static inline void ad20_mdns(struct ad20_lead *a,unsigned now){
    if(!a->mdns++)a->first_mdns=now;
}
static inline void ad20_begin(struct ad20_lead *a,unsigned now,int bg){
    if(!a->probes++){
        a->first_probe=now;
        a->audit.prior_count=a->count;
        if(a->count)a->audit.age=now-a->prev;
    }
    a->background+=bg;
    a->stage=bg?A20_BG_TLS:A20_FG_TLS;
    a->last[2]=a->last[1];a->last[1]=a->last[0];
    a->last[0]=(struct ad20_attempt){.start=now,.bg=bg};
}
static inline void ad20_post(struct ad20_lead *a,unsigned now){
    struct ad20_attempt *r=&a->last[0];
    r->post=now;r->posted=1;
    a->stage=r->bg?A20_BG_POST:A20_FG_POST;
}
static inline void ad20_end(struct ad20_lead *a,unsigned now,int rc){
    struct ad20_attempt *r=&a->last[0];
    r->end=now;
    r->result=rc==1?A20_OK:rc==-5?A20_PAUSE:rc==-2?A20_CANCEL:A20_FAIL;
    a->paused|=rc==-5;
    a->stage=rc==1?A20_NAMED:A20_RETRY;
}
static void ad20_sample(struct ad20_lead *a,unsigned now,const uint8_t v[6]){
    unsigned mask=ad8_le(v+2), slots=__builtin_popcount(mask);
    unsigned rt=(v[5]>>2)&3, delta=now-a->prev;
    unsigned gap=!a->count || delta>1300?3:delta>500?2:delta>150?1:0;
    if(a->count && delta>a->max_gap)a->max_gap=delta;
    struct ad20_event cur={now,(uint16_t)mask,v[4],(uint8_t)((v[5]&0xcf)|(gap<<4)),(uint8_t)a->stage};
    if(!a->probes){
        a->audit.slots=slots;
        a->audit.meta=v[5]&0xcf;
    }
    if(!a->count++)a->e[A20_FIRST]=cur;
    if(rt){
        a->rt[rt-1]++;
        if(a->known && a->known!=rt && !a->flips[rt-1]++)a->e[A20_CLEAR+rt-1]=cur;
        a->known=rt;
    }
    if(slots>=5){
        if(!a->high++)a->e[A20_UP]=cur;
        a->e[A20_LAST]=cur;
        if(rt)a->high_rt[rt-1]++;
        a->after_high=1;
    }else{
        if(a->prev_slots>=5 && !a->falls++)a->e[A20_FALL]=cur;
        if(a->after_high && slots==1){
            if(!a->e[A20_SINGLE].flags)a->e[A20_SINGLE]=cur;
            a->e[A20_LAST_SINGLE]=cur;
            a->after_high=0;
        }
    }
    a->prev=now;a->prev_slots=slots;
}
#endif
