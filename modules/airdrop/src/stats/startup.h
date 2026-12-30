#ifndef AD_START27_H
#define AD_START27_H
/* Session-local observations. Nothing identifying a peer is serialized.
 * Store time since socket + control path readiness, with +1 for presence. */
struct wake27 {unsigned at, sent, end;uint8_t status[5],err;};
struct event27 {unsigned at;uint16_t mask;uint8_t flags,ap;};
struct peer27 {
    uint8_t key[6];
    unsigned tx,mdns,probe,post,known,prev,first_flags;
    struct event27 e[8];
};
struct start27 {
    unsigned base,ready_ms,count,flags,rx,tx,query,share,pick,overflow;
    struct wake27 first,last;
    struct peer27 peer[12];
};
static inline unsigned stamp27(const struct start27 *s,unsigned now){return now-s->base+1;}
static struct peer27 *peer27_find(struct start27 *s,const uint8_t *key,int create){
    for(unsigned i=0;i<12;i++){
        struct peer27 *p=s->peer+i;
        if(!p->known){
            if(!create)return NULL;
            memcpy(p->key,key,6);p->known=1;return p;
        }
        if(!memcmp(p->key,key,6))return p;
    }
    if(create)s->overflow=1;
    return NULL;
}
static void tx27(struct start27 *s,const uint8_t *key,unsigned t,int rc){
    if(rc<0){s->flags|=32;return;}
    unsigned v=stamp27(s,t);
    if(!s->tx)s->tx=v;
    struct peer27 *p=peer27_find(s,key,1);
    if(p && !p->tx)p->tx=v;
}
static void rx27(struct start27 *s,const uint8_t *key,unsigned t,struct rt24_item v){
    unsigned at=stamp27(s,t);
    if(!s->rx)s->rx=at;
    struct peer27 *p=peer27_find(s,key,1);
    if(!p)return;
    unsigned rt=v.known?1+((v.dps>>13)&1):0;
    struct event27 x={at,v.mask,(uint8_t)((v.meta&15)|(rt<<4)|(!!v.valid<<6)),v.ap};
    if(!p->e[0].at){
        p->e[0]=x;
        p->first_flags=(!!s->tx)|((!!p->tx)<<1)|((!!p->mdns)<<2)|((!!p->probe)<<3)|((!!p->post)<<4)|
                       ((s->count>1)<<5)|((!!s->pick)<<6);
    }
    if(rt && !p->e[1].at)p->e[1]=x;
    if(p->tx && !p->e[2].at)p->e[2]=x;
    if(rt && p->prev && rt!=p->prev && !p->e[3].at)p->e[3]=x;
    if(rt)p->prev=rt;
    if(!s->pick)p->e[4]=x;
    if(s->pick && !p->e[5].at)p->e[5]=x;
    if(v.valid && __builtin_popcount(v.mask)>=5){
        if(!p->e[6].at)p->e[6]=x;
        if(s->pick && !p->e[7].at)p->e[7]=x;
    }
}
static void meet27(struct start27 *s,const uint8_t *key,unsigned t,int type){
    struct peer27 *p=peer27_find(s,key,1);
    if(!p)return;
    unsigned *a=type==0?&p->mdns:type==1?&p->probe:&p->post;
    if(!*a)*a=stamp27(s,t);
}
#endif
