#ifndef AD_DIAG23_H
#define AD_DIAG23_H
#include "policy/pair.h"
#include "stats/schedule.h"
#include "policy/availability.h"
/* No I/O or clock reads. The phase observer informs upload pacing only.
 * All times relative to upload start, with unsigned elapsed arithmetic. */
struct ad23_group {
    unsigned tx, comparable, jump, errsum, ack20, high;
};
enum { NSEG60=48 };
struct seg60 { uint32_t seq; uint16_t len,retried; };
struct flow60 {
    unsigned fresh,acked,clean,slots,overflow,head,count;
    struct seg60 list[NSEG60];
};
struct ad23_obs {
    struct d25_log watch;
    struct maps60 maps;
    struct flow60 flow;
    unsigned masks[2],usable;
};
static inline unsigned ad23_u16(const uint8_t *p){return p[0]|(unsigned)p[1]<<8;}
static inline unsigned ad23_phase(unsigned aw,unsigned down){
    return (((aw&60u)<<4)+64u-down)&1023u;
}
static void ad23_note(struct ad23_obs *o,unsigned t,const uint8_t *sy,unsigned ns,
                      const uint8_t *li,unsigned nl,unsigned role,unsigned meta,unsigned ap,unsigned ack){
    struct pair_view v;
    unsigned status=inspect_pair(&v,sy,ns,li,nl);
    unsigned pair=status==PAIRED;
    /* Phase is independent of list format, length, duplicate and step. */
    unsigned why=!sy?1:ns<31?2:ad23_u16(sy+5)!=16?3:sy[27]!=4?4:ad23_u16(sy+1)>64?5:0;
    unsigned valid=!why;
    unsigned aw=valid?ad23_u16(sy+29):0,down=valid?ad23_u16(sy+1):0;
    unsigned phase=ad23_phase(aw,down);
    o->usable=valid && pair && !sy[35] && !li[2] && v.step_sync==3 && v.step_list==3;
    struct trace47 *z=&o->watch.trace;
    if(!pair)z->missing++;
    else if(!valid)z->phase_bad++;
    else if(!o->usable)z->format++;
    else if(v.ch6_sync!=v.ch6_list)z->mismatch++;
    unsigned ok=o->usable && v.ch6_sync==v.ch6_list;
    unsigned jump=o->watch.jump,change=o->watch.changed;
    unsigned common=common60(&o->maps,v.ch6_list);
    d25_ad(&o->watch,t*1000u,phase,common,ok,role);
    (void)ack;
    int reset=jump!=o->watch.jump || change!=o->watch.changed;
    int raw_ok=ok && (role==1 || role==2) && v.ch6_list;
    track60(&o->maps,t,ap,meta,&v,raw_ok,pair?li[1]:255,reset);
    note50(&o->watch.sync50,t*1000u,phase,common,ok,role,
           jump!=o->watch.jump,change!=o->watch.changed);
    o->masks[0]=v.ch6_sync;o->masks[1]=v.ch6_list;
}
#endif
