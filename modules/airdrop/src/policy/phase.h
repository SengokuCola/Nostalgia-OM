#ifndef AD_PHASE50_H
#define AD_PHASE50_H
/* Independent receive-time estimate. No writes to AWDL or the raw observer. */
enum { NORMAL50, EXTRA50, BASE50, OTHER50, PATHS50 };
enum { INIT50, JUMP50, CHANGE50, LOST50, OBS50, RATE50, CAUSES50 };
struct lane50 {
    uint64_t bytes,cmd;
    unsigned frames,full,hits,attempts;
};
struct phase50 {
    struct lane50 lane[PATHS50];
    uint64_t offset,base_us,extra_us,unknown_us;
    unsigned age,ready,stamps,missing,bad,max_age,late,too_old;
    unsigned last,anchor,role,confirm,locks,reset,raw_jump,explained,disagree;
    unsigned cause,reason[CAUSES50],stop,requested,boosted,used;
    unsigned sampled,tick,state,entries,peak,base_run,progress;
};
static inline unsigned delta50(unsigned a,unsigned b){
    unsigned v=(a-b)&(D25_PERIOD-1u);
    return v>D25_PERIOD/2?D25_PERIOD-v:v;
}
/* Reconstruct realtime at AF processing start, excluding our response. */
static void stamp50(struct phase50 *s,uint64_t rx,uint64_t arrival,
                    uint64_t before,uint64_t rt,uint64_t after){
    s->ready=0;
    if(!arrival){s->missing++;return;}
    if(!rx || before<rx || after<before || after-before>200 || rt<after || rt<arrival){
        s->bad++;return;
    }
    uint64_t off=rt-(before+(after-before)/2),old=s->offset;
    s->offset=off;
    if(!old)return;
    if((off>old?off-old:old-off)>400){s->bad++;return;}
    uint64_t mapped=rx+off;
    if(arrival>mapped+150){s->bad++;return;}
    uint64_t age=mapped>arrival?mapped-arrival:0;
    s->stamps++;
    if(age>s->max_age)s->max_age=age>65535?65535:(unsigned)age;
    s->late+=age>D25_TOL;
    if(age>20000){s->too_old++;return;}
    s->age=(unsigned)age;s->ready=1;
}
static void note50(struct phase50 *s,unsigned now,unsigned phase,unsigned mask,
                   unsigned valid,unsigned role,unsigned jumped,unsigned changed){
    unsigned timed=s->ready;s->ready=0;
    if(!valid || (role!=1 && role!=2)){s->cause=LOST50;s->confirm=0;return;}
    if(changed)s->cause=CHANGE50;
    if(jumped)s->cause=JUMP50;
    if(mask!=0x3b00 || !timed){s->confirm=0;return;}
    unsigned raw=now-phase*1024u,corrected=raw-s->age,dt=now-s->last;
    if(!s->confirm || dt>320000 || s->role!=role){
        s->anchor=corrected;s->confirm=1;
    }else{
        unsigned er=delta50(raw,s->anchor),ec=delta50(corrected,s->anchor);
        if(jumped){
            s->raw_jump++;
            if(er>D25_TOL && ec<=2048 && s->age>=6144)s->explained++;
        }
        if(ec>3072){
            s->disagree+=er<=D25_TOL && ec>D25_TOL;
            s->reset++;s->anchor=corrected;s->confirm=1;
        }else if(dt>=4000 && s->confirm==1){
            s->confirm=2;s->locks++;
        }
    }
    s->last=now;s->role=role;
}
#endif
