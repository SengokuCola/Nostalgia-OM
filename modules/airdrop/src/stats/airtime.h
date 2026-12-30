#ifndef PHASE39_H
#define PHASE39_H
static inline unsigned bin39(unsigned pos){
    unsigned i=pos>>16;
    return i<9?0:i-8;
}
static inline int on39(unsigned k){return k==1||k==2||(k>=4&&k<=6);}
static inline void data39(struct ad_net_ctx *n,unsigned reason,int rc,unsigned dt){
    int repair=reason!=R12_N;
    struct radio37 *x=&n->radio;
    if(!x->valid || x->grid.mask!=0x3b00 || rc<0)return;
    const struct d25_log *d=&n->diag.joint.audit.watch;
    unsigned pos=d->cmd_at-x->edge;
    if(pos>=D25_PERIOD)return;
    struct counts39 *c=&x->p39.work;
    unsigned k=bin39(pos);
    if(repair)c->r[k].repair++;else c->r[k].fresh++;
    if(on39(k)){
        unsigned left=(k<=2?11u:15u)*D25_SLOT-pos;
        c->tail+=left<=P39_PAD;
        c->cross+=dt>=left;
    }else{
        /* The long gap starts one full slot before the epoch. */
        unsigned start=k==3?11u*D25_SLOT:k==7?15u*D25_SLOT:0;
        unsigned end=k==3?12u*D25_SLOT:k==7?D25_PERIOD+9u*D25_SLOT:9u*D25_SLOT;
        if((!k || pos-start>=P39_PAD) && end-pos>P39_PAD){
            c->deep[repair]++;
            c->idle+=reason==R12_IDLE;c->beacon+=reason==R12_BEACON;
            c->quiet+=!d->has_recent || d->cmd_at-d->recent>16000u;
        }
    }
}
/* Exclusive 8-packet constraint. Count only actual blocking time; neither
 * the send/recovery path nor the time waiting on both limits is charged. */
static inline void wait39(struct radio37 *x,const struct d25_log *d,unsigned t,unsigned dt,int pr){
    const struct gate31 *g=&d->gate31;
    if(!x->valid || x->grid.mask!=0x3b00 || d->poll28!=1 || g->bytes>=g->limit || !dt || dt>D25_PERIOD)return;
    unsigned pos=t-x->edge;
    if(pos>=D25_PERIOD)return;
    unsigned end=pos+dt;
    if(end>D25_PERIOD)end=D25_PERIOD;
    struct counts39 *c=&x->p39.work;
    while(pos<end){
        unsigned k=bin39(pos),stop=(9u+k)*D25_SLOT;
        if(stop>end)stop=end;
        unsigned u=stop-pos;
        c->r[k].only8+=u;
        if(on39(k)){
            if(!pr)c->timeout8+=u;
            /* Upper bound with one MSS of space, recent peer contact and
             * at least 8.192 ms from both ends of this continuous run. */
            unsigned lo=(k<=2?9u:12u)*D25_SLOT+P39_PAD;
            unsigned hi=(k<=2?11u:15u)*D25_SLOT-P39_PAD;
            unsigned a=pos>lo?pos:lo,b=stop<hi?stop:hi;
            if(b>a && d->has_recent && g->mss && g->limit-g->bytes>=g->mss){
                unsigned age=x->edge+a-d->recent;
                if(age<16000u)c->ready8+=(b-a<16000u-age?b-a:16000u-age);
            }
        }else c->off8+=u;
        pos=stop;
    }
}
static int column39(const struct row39 *r,unsigned k){
    unsigned ver=r->word[0]&65535;
    if(ver==10)return k?106:3;
    if(ver==30){
        for(unsigned i=1;i<r->size;){
            unsigned len=r->word[i]>>16;
            unsigned step=1+(len+3u)/4u;
            if(step>r->size-i)return -1;
            if((r->word[i]&65535)==256 && len>=204)return (int)i+1+(k?50:2);
            i+=step;
        }
    }
    return -1;
}
static int match39(const struct phase39 *p,unsigned k,unsigned lo,unsigned hi){
    const struct row39 *a=p->row,*b=p->row+8;
    int found=-1;
    if(a->source==1)return a->word[k]==lo && b->word[k]==hi?(int)k:-1;
    if(a->source!=2)return -1;
    int known=column39(a,k);
    if(known>=1 && (unsigned)known<a->size && known==column39(b,k) &&
        a->word[known]==lo && b->word[known]==hi){
        return known;
    }
    if(lo==hi)return -1;
    for(unsigned i=1;i<a->size;i++)if(a->word[i]==lo && b->word[i]==hi){
        if(found>=0)return -1;
        found=(int)i;
    }
    return found;
}
static void tally39(struct radio37 *x,const struct snap37 *a,const struct snap37 *b){
    struct phase39 *p=&x->p39;
    struct counts39 *w=&p->work,*s=&p->total;
    for(unsigned k=0;k<8;k++){
        s->r[k].fresh+=w->r[k].fresh;s->r[k].repair+=w->r[k].repair;
        s->r[k].only8+=w->r[k].only8;
        if(on39(k))p->gate8[x->arm]+=w->r[k].only8;
    }
    for(unsigned j=0;j<2;j++){
        s->deep[j]+=w->deep[j];s->close_n[j]+=w->close_n[j];s->back[j]+=w->back[j];
        s->depth[j]+=w->depth[j];if(w->peak[j]>s->peak[j])s->peak[j]=w->peak[j];
    }
    s->cross+=w->cross;s->quiet+=w->quiet;s->tail+=w->tail;
    s->timeout8+=w->timeout8;s->ready8+=w->ready8;s->off8+=w->off8;
    struct arm37 *a41=&x->a[x->arm];
    a41->deferred+=w->deferred;a41->deep_new+=w->deep[0];
    a41->gap_new+=w->r[0].fresh;a41->open_repairs+=w->r[1].repair+w->r[4].repair;
    a41->actions+=w->actions;a41->deep_idle+=w->idle;a41->deep_beacon+=w->beacon;
    a41->tail+=w->tail;a41->cross+=w->cross;
    a41->offnew+=w->r[0].fresh+w->r[3].fresh+w->r[7].fresh;
    for(unsigned i=0;i<2;i++){
        a41->close_n[i]+=w->close_n[i];a41->back[i]+=w->back[i];
        a41->depth[i]+=w->depth[i];
    }
    s->idle+=w->idle;s->beacon+=w->beacon;
    /* Calibrate at both independent wl endpoints. A missing interior edge
     * only invalidates its two neighboring differences. Never interpolate. */
    const struct row39 *r=p->row;
    if((mac37(a,b)&6)!=6 || !r[0].size || r[8].size!=r[0].size ||
       r[0].source!=r[8].source ||
       (r[0].source==2 && r[0].word[0]!=r[8].word[0])){p->missing++;return;}
    int u=match39(p,0,a->mac[R_RETRY],b->mac[R_RETRY]);
    int v=match39(p,1,a->mac[R_FAIL],b->mac[R_FAIL]);
    if(u<0 || v<0 || u==v){p->invalid++;return;}
    unsigned good=1,prev=0;
    for(unsigned i=1;i<=8;i++){
        if(r[i].size!=r[0].size || r[i].source!=r[0].source)continue;
        if(r[0].source==2 && (r[0].word[0]!=r[i].word[0] ||
            column39(r,0)!=column39(r+i,0)||column39(r,1)!=column39(r+i,1)))continue;
        if(r[i].word[u]<r[prev].word[u] || r[i].word[v]<r[prev].word[v]){
            p->invalid++;return;
        }
        good|=1u<<i;prev=i;
    }
    if(good==511u){
        p->mac_ok++;a41->mapped++;
        for(unsigned i=0;i<8;i++)if(!on39(i)){
            unsigned retry=r[i+1].word[u]-r[i].word[u];
            if(i)a41->late_retries+=retry;
            else a41->gap_retries+=retry;
            a41->off_fails+=r[i+1].word[v]-r[i].word[v];
        }
    }
    else p->missing++;
    for(unsigned i=0;i<8;i++)if(((good>>i)&3u)==3u){
        s->r[i].samples++;
        s->r[i].retry+=r[i+1].word[u]-r[i].word[u];
        s->r[i].fail+=r[i+1].word[v]-r[i].word[v];
        s->r[i].matched+=w->r[i].fresh+w->r[i].repair;
    }
}
static void rotate39(struct phase39 *p){
    p->row[0]=p->row[8];
    for(unsigned i=1;i<=8;i++)p->row[i].size=0;
    p->done=0;memset(&p->work,0,sizeof(p->work));
}
#endif
