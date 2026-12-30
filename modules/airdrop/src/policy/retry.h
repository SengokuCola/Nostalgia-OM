#ifndef AD_RETRY47_H
#define AD_RETRY47_H
/* Attribute by the current validated map, independent of the paired
 * experiment. Link a repair to the segment containing its first byte.
 * Only aggregate counts leave RAM. No packet content is retained. */
static inline unsigned zone_at47(const struct d25_log *d){
    return zone47(d->mask,d->cmd_at-d->start);
}
static void fresh47(struct d25_log *d,uint32_t seq,unsigned len,unsigned path){
    struct trace47 *z=&d->trace;
    unsigned k=class47(d,d->cmd_at),j=z->cursor++%96;
    z->band[k].fresh++;
    unsigned slot=((d->cmd_at-d->start)>>16)&15;
    if(k==5)z->new_slot[slot]++;
    if(k==9)z->n9new[slot]++;
    unsigned zone=k==5?zone_at47(d):UNKNOWN47;
    if(k==5)z->starts[zone]++;
    z->sent[j]=(typeof(z->sent[0])){seq,len,zone,0,path,d->cmd_at};
}
static unsigned repair47(struct d25_log *d,uint32_t seq,unsigned why,
                         unsigned full,unsigned short_retry,int rc){
    struct trace47 *z=&d->trace;
    unsigned k=class47(d,d->cmd_at);
    z->band[k].tries++;
    if(k!=5)return 0;
    if(why<8)z->why[why]++;
    unsigned here=zone_at47(d);
    z->where[here]++;z->covered+=!!full;z->shorter+=short_retry;z->failed+=rc!=0;
    unsigned zone=UNKNOWN47;
    for(unsigned i=0;i<96;i++){
        typeof(z->sent[0]) *b=&z->sent[(z->cursor+95-i)%96];
        if(seq-b->seq>=b->len)continue;
        zone=b->zone;
        struct lane50 *l=&d->sync50.lane[b->source];
        l->hits+=!b->attempts;l->attempts++;
        if(b->source==EXTRA50 && l->hits>=4 && l->hits*5u>l->frames)
            d->sync50.stop=2;
        z->again+=b->attempts++!=0;
        z->delay+=d->cmd_at-b->stamp>=100000u;
        break;
    }
    z->origin[zone]++;
    return 1;
}
#endif
