#ifndef MAPS60_H
#define MAPS60_H
/* Fixed availability from the Y run. Widen only after advertising it. */
enum { BASE60=0x3b00, HOME60=0xc0c0, SOCIAL60=0x043f, CAP60=16 };
static unsigned offer60(void){return 0x3f07u;}
static unsigned target60(void){return 0x400u;}
struct rank60 { uint32_t map; unsigned ads; };
struct maps60 {
    struct rank60 bucket[CAP60];
    unsigned used,n,peak,rt1,invalid,ap,quality;
    uint32_t first,best,prev_map;
    unsigned hit,gain,stable,ms,longest,run,prev_t,prev_gain;
    unsigned bridge,early,psf,mif,first5;
    unsigned widen,wide_sent;
};
/* The measured peer schedule stays raw. Only the common slots are used
 * by the planner. When the AP goes away/changes and the phone uses other
 * positions, publish the normal full availability before unlocking them. */
static inline unsigned common60(const struct maps60 *m,unsigned mask){
    return m->wide_sent?mask:mask&offer60();
}
static inline unsigned advert60(const struct maps60 *m){
    return m->widen?0xffffu:offer60();
}
static void span60(struct maps60 *m,unsigned t){
    if(!m->prev_gain)return;
    unsigned dt=t-m->prev_t;
    if(dt<=0x7fffffffu)m->ms+=dt>D25_STALE/1000u?D25_STALE/1000u:dt;
}
/* The cumulative duration expires after D25_STALE. A stable gain needs
 * matching observations spanning two periods, with no phase discontinuity.
 * No credit for time after the final observation in this second metric. */
static void track60(struct maps60 *m,unsigned t,unsigned ap,unsigned meta,
                    const struct pair_view *v,int valid,unsigned enc,int reset){
    span60(m,t);
    unsigned dt=t-m->prev_t;m->prev_t=t;
    if(!valid || enc!=3){
        m->prev_gain=m->run=0;m->invalid++;return;
    }
    unsigned six=v->ch6_list,home=0,n=__builtin_popcount(six),other=0;
    uint32_t bits=0;
    for(unsigned i=0;i<16;i++){
        unsigned ch=v->channels[1][i];
        unsigned code=ch==6?1:ch==44?2:ch==149?3:0;
        if(ch==44)home|=1u<<i;
        if(!code && ch)other=1;
        bits|=(uint32_t)code<<(2*i);
    }
    unsigned rt=(meta>>2)&3;
    if(!m->n){m->first=bits;m->ap=ap;}
    if(m->ap!=ap)m->ap=254;
    if(!rt || ap==255 || (meta>>4)!=2)m->quality|=1;
    if(other)m->quality|=2;
    if(rt==2)m->rt1++;
    if((meta&3)==1)m->psf++;
    if((meta&3)==2)m->mif++;
    if(n>=5 && !m->first5)m->first5=t+1;
    if(six&~offer60()){
        m->quality|=8;
        if((ap<254 && ap!=44) || !(six&offer60()))m->widen=1;
    }
    if((six&SOCIAL60) && (six&BASE60)!=BASE60)m->quality|=16;
    unsigned extra=six&SOCIAL60;
    int hit=ap==44 && rt==1 && (meta>>4)==2 && home==HOME60 &&
            (six&BASE60)==BASE60 && extra && !other && !m->widen;
    if(!m->n || n>m->peak){m->best=bits;m->peak=n;}
    if(hit){
        m->hit++;m->gain|=extra;
        m->bridge+=!!(extra&0x400);m->early+=!!(extra&0x38);
    }
    if(!hit || !m->prev_gain || dt>D25_STALE/1000u || m->prev_map!=bits || reset)m->run=0;
    else{
        m->run+=dt;
        if(m->run>m->longest)m->longest=m->run;
        if(m->run>=(2u*D25_PERIOD+999u)/1000u)m->stable|=extra;
    }
    m->prev_map=bits;m->prev_gain=hit?extra:0;m->n++;
    for(unsigned i=0;i<m->used;i++)if(m->bucket[i].map==bits){
        m->bucket[i].ads++;return;
    }
    if(m->used<CAP60)m->bucket[m->used++]=(struct rank60){bits,1};
    else m->quality|=4;
}
#endif
