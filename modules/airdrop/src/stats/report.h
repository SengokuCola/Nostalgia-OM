#ifndef AD_DIAG12_PACK_H
#define AD_DIAG12_PACK_H
#include "stats/wire.h"
static unsigned ad12_infra(const struct ad8_tracker *j){
    unsigned infra=255;
    for(unsigned i=0;i<j->count;i++){
        unsigned c=j->event[i][4];
        if(c==255)continue;
        if(infra!=255 && c!=infra)return 254;
        infra=c;
    }
    return infra;
}
static int ad12_pack(char *out,const char *tag,struct ad_net_ctx *n,
                     const struct ad_progress *prog,uint8_t *saved){
    const struct ad_diag5 *d=&n->diag;
    const struct ad8_tracker *j=&d->joint;
    uint8_t raw[252]={0};
    /* Bytes 0 and 29 are updated by the exit checkpoint. */
    raw[1]=prog->shown_hints;
    ad7_word(raw+2,n->radio.peer_mss);
    ad7_word(raw+4,prog->kbps);ad7_word(raw+6,n->peak_kbps);
    ad7_word(raw+8,(uint16_t)n->up_http_st);ad7_word(raw+10,(uint16_t)n->last_rc);
    uint32_t values[3]={prog->bytes_total/1024,d->elapsed_ms,n->upload_acked_bytes/1024};
    memcpy(raw+12,values,12);
    raw[24]=ad7_byte(prog->total_files);
    raw[25]=ad9_slots(j,0);raw[26]=ad9_slots(j,1);
    raw[27]=j->path.closing[0]?j->path.closing[0]:j->path.step;
    raw[28]=ad12_infra(j);
    ad7_word(raw+30,n->retx_cnt>=n->pre_upload_retx?n->retx_cnt-n->pre_upload_retx:0);
    ad7_word(raw+32,n->tx_err);
    ad7_word(raw+34,d->pending_end);
    ad7_word(raw+36,d->ack_age);
    ad7_word(raw+38,d->drops);
    /* Aggregate only. Slot classes are inferred from peer announcements. */
    for (unsigned k=0; k<4; k++) {
        uint32_t bucket[]={d->by_slots[k].ms,d->by_slots[k].ack/1024};
        memcpy(raw+40+k*8,bucket,sizeof bucket);
    }
    uint32_t ms[]={d->cmd_us/1000,d->pace_us/1000,d->file_us/1000,
                   d->poll_us/1000,d->wnd_us/1000,d->gate_us/1000};
    memcpy(raw+72,ms,sizeof ms);
    if(saved)memcpy(saved,raw,248);
    return ad7_print(out,tag,90,raw);
}
#endif
