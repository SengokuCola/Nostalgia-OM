#ifndef AD_ORIGIN60_H
#define AD_ORIGIN60_H
/* Only target segments are queued. Sequence numbers, not the time at
 * which an ACK arrived, identify useful data from a newly granted slot. */
static void origin60(struct ad23_obs *o,uint32_t seq,unsigned len){
    const struct d25_log *d=&o->watch;
    if(!o->maps.prev_gain || !class47(d,d->cmd_at))return;
    unsigned bit=1u<<(((d->cmd_at-d->start)>>16)&15);
    if(!(bit&d->mask&o->maps.prev_gain&target60()))return;
    struct flow60 *u=&o->flow;
    u->slots|=bit;u->fresh+=len;
    if(u->count==NSEG60){u->overflow++;return;}
    u->list[(u->head+u->count++)%NSEG60]=(struct seg60){seq,len,0};
}
/* Split repairs and partial ACKs may land inside a segment. Only a fully
 * acknowledged original with no overlap with any submitted TCP repair
 * qualifies for the clean count. MAC retries are invisible at this layer. */
static void retried60(struct flow60 *u,uint32_t seq,unsigned len){
    for(unsigned i=0;i<u->count;i++){
        struct seg60 *p=&u->list[(u->head+i)%NSEG60];
        if(seq-p->seq<p->len || p->seq-seq<len)p->retried=1;
    }
}
static void released60(struct flow60 *u,uint32_t ack){
    while(u->count){
        struct seg60 *p=&u->list[u->head];
        if((int32_t)(ack-p->seq-p->len)<0)break;
        u->acked+=p->len;
        if(!p->retried)u->clean+=p->len;
        u->head=(u->head+1)%NSEG60;
        u->count--;
    }
}
#endif
