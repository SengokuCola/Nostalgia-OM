#ifndef AD_DIAG30_H
#define AD_DIAG30_H
/* All inputs come from D28's observer, no extra packet reads or clocks.
 * One chain per continuous window. Never join through an inactive slot. */
struct gap30 {
    uint64_t before[4],after,empty,prior;
    unsigned n,late,large,broken,maxgap,dupfirst,repeat,covered_pending;
};
struct mark30 {
    uint64_t stamp,real;
    unsigned at,dup,repair,pending,first;
};
static inline void lag30(struct gap30 *a,struct mark30 *m,unsigned t,
                        uint64_t rx,uint64_t real,unsigned dup,unsigned repair){
    if(!rx || real<rx || real-rx>1000000u){
        m->real=0;m->first=0;
        return;
    }
    a->late+=real-rx>=4000;
    if(m->real){
        unsigned dt=t-m->at;
        uint64_t gap=real-m->real;
        /* Reject clock steps or reordering. t is monotonic, in 1 ms bins. */
        if(real<m->real || rx<m->stamp || gap>200000 || dt>200000 ||
           gap>dt+2000u || dt>gap+2000u)a->broken++;
        else if(gap>=8000u){
            if(!m->pending)a->empty+=gap;
            else{
                unsigned which=(dup!=m->dup) | ((repair!=m->repair)<<1);
                uint64_t pre=rx>m->real?rx-m->real:0;
                a->before[which]+=pre;
                a->after+=gap-pre;
                a->n++;
                a->prior+=m->pending;
                a->repeat+=(repair-m->repair)>1;
                a->dupfirst+=which==3 && m->first==1;
                a->covered_pending+=rx<=m->real;
                if(gap>a->maxgap)a->maxgap=(unsigned)gap;
            }
        }
    }
    m->real=real;m->stamp=rx;m->at=t;m->dup=dup;m->repair=repair;m->first=0;
}
static inline void add30(struct gap30 *s,const struct gap30 *a){
    for(unsigned i=0;i<4;i++)s->before[i]+=a->before[i];
    s->after+=a->after;s->empty+=a->empty;s->n+=a->n;s->large+=a->large;
    s->late+=a->late;s->broken+=a->broken;s->prior+=a->prior;
    s->dupfirst+=a->dupfirst;s->repeat+=a->repeat;
    s->covered_pending+=a->covered_pending;
    if(a->maxgap>s->maxgap)s->maxgap=a->maxgap;
}
#endif
