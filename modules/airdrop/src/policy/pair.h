#ifndef CHANNEL_PAIR_VIEW_H
#define CHANNEL_PAIR_VIEW_H
#include <stdint.h>
#include <stddef.h>
enum pair_status { NOT_BOTH, SHORT_HEADER, OTHER_FORMAT, SHORT_LIST, PAIRED };
struct pair_view {
    uint16_t changed_channels,changed_classes,ch6_sync,ch6_list;
    uint8_t header_fields,step_sync,step_list,channels[2][16],classes[2][16];
};
/* AWDL channel sequence: count-1, encoding, duplicate, step, fill[2].
 * Only compare complete 16-entry tables. Legacy flags are not opclasses. */
static unsigned ad24_table(const uint8_t *s,size_t len,uint8_t *ch,uint8_t *cl,uint16_t *mask){
    if(!s)return NOT_BOTH;
    if(len<6)return SHORT_HEADER;
    unsigned enc=s[1],width=enc?2:1;
    if(s[0]!=15 || (enc!=0 && enc!=1 && enc!=3))return OTHER_FORMAT;
    if(len<6+16*width)return SHORT_LIST;
    *mask=0;
    for(unsigned i=0;i<16;i++){
        const uint8_t *p=s+6+width*i;
        ch[i]=p[enc==1];
        cl[i]=enc==3?p[1]:255;
        if(ch[i]==6)*mask|=1u<<i;
    }
    return PAIRED;
}
static enum pair_status inspect_pair(struct pair_view *v,const uint8_t *sync,
      size_t ns,const uint8_t *list,size_t nl){
    *v=(struct pair_view){0};
    if(!sync || !list)return NOT_BOTH;
    if(ns<39 || nl<6)return SHORT_HEADER;
    sync+=33; ns-=33;
    for(unsigned i=0;i<6;i++)if(sync[i]!=list[i])v->header_fields|=1u<<i;
    v->step_sync=sync[3];v->step_list=list[3];
    unsigned a=ad24_table(sync,ns,v->channels[0],v->classes[0],&v->ch6_sync);
    unsigned b=ad24_table(list,nl,v->channels[1],v->classes[1],&v->ch6_list);
    if(a!=PAIRED || b!=PAIRED)return a==OTHER_FORMAT||b==OTHER_FORMAT?OTHER_FORMAT:SHORT_LIST;
    for(unsigned i=0;i<16;i++){
        if(v->channels[0][i]!=v->channels[1][i])v->changed_channels|=1u<<i;
        if(v->classes[0][i]!=v->classes[1][i] && sync[1]==3 && list[1]==3)v->changed_classes|=1u<<i;
    }
    return PAIRED;
}
#endif
