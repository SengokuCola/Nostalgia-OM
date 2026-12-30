#ifndef AD_DIAG8_H
#define AD_DIAG8_H
#include "stats/rounds.h"

/* Pure observer on the selected peer. No I/O, clock calls or retained addresses.
 * All RAM is reset with diag5 at the start of a transfer. */
enum { AD8_CONNECT=1, AD8_ASK=2, AD8_UPLOAD=3 };
enum { AD8_UNKNOWN, AD8_CAMERA, AD8_PHONE, AD8_OTHER };
#include "stats/peer_state.h"
enum { AD8_PRE=4, AD8_CAP=16, AD8_ROUNDS=16 };
/* Each milestone is copied from one original communication from the chosen
 * peer, after the control reply. No addresses or photo contents in the log.
 * A zero meta byte always indicates a missing sample, even at t=0. */
enum { AD18_PICK, AD18_CONN_FIRST, AD18_CONN_LAST, AD18_ASK_LAST, AD18_PRE_HIGH,
       AD18_UP_FIRST, AD18_UP_HIGH, AD18_FALL, AD18_ASK_FIRST, AD18_N };
enum { AD18_HDR=1, AD18_SD, AD18_DATA, AD18_TAIL, AD18_END, AD18_ACK, AD18_HTTP };
struct ad18_path {
    unsigned step;
    uint8_t closing[16]; /* first validated FIN/RST, before the final ACK is applied */
    uint8_t snap[AD18_N][6];  /* 10 ms pre, 20 ms upload, mask LE, infra, meta */
    unsigned split[8];       /* PSF, MIF, RT off, RT on x <5 or >=5 */
    unsigned ask, ask_bytes, scoped, first_ack, ack5, file_no, file5, pre_high, before_scope, before_200;
};
#include "stats/channel_pair.h"
#include "stats/realtime.h"
struct ad8_tracker {
    struct ad23_obs audit;
    struct rt24_item item24;
    struct ad18_path path;
    struct ad19_track track;
    unsigned origin, phase, accepted, upload;
    unsigned first[3], min_slots, max_slots, valid_up;
    unsigned joint[8]; /* by role, fewer than 5 vs >=5 ch6 slots, valid upload AFs */
    unsigned count, pre, lost_pre, lost_up;
    uint8_t event[AD8_CAP][8]; /* t10, mask, infra, flags, ACK KiB */
    unsigned round_valid, round_value, round_changed;
    uint8_t rounds[AD8_ROUNDS][4];
};

static unsigned ad9_slots(const struct ad8_tracker *j,int maximum) {
    return j->valid_up ? (maximum ? j->max_slots : j->min_slots) : 255;
}
static unsigned ad8_le(const uint8_t *p) { return p[0] | (unsigned)p[1]<<8; }

static void ad18_observe(struct ad8_tracker *a,unsigned now,unsigned mask,unsigned slots,
                         unsigned role,unsigned rt,unsigned infra,unsigned kind,uint64_t acked){
    struct ad18_path *p=&a->path;
    unsigned high=slots>=5, phase=a->phase;
    if (!phase || phase>AD8_UPLOAD) return;
    uint8_t v[6];
    ad7_word(v,(now-a->origin)/10);
    ad7_word(v+2,mask);
    v[4]=(uint8_t)infra;
    v[5]=(uint8_t)(role | rt<<2 | phase<<4 | kind<<6);
    unsigned elapsed=now-a->origin;
    if(phase==AD8_UPLOAD)elapsed=elapsed+1u-a->upload;
    ad19_state(&a->track,phase,elapsed,mask,slots,rt,kind);
    if(phase!=AD8_UPLOAD){
        unsigned i=phase==AD8_ASK?AD18_ASK_FIRST:AD18_CONN_FIRST;
        if(!p->snap[i][5])memcpy(p->snap[i],v,6);
        memcpy(p->snap[phase==AD8_ASK?AD18_ASK_LAST:AD18_CONN_LAST],v,6);
        if(high && !p->snap[AD18_PRE_HIGH][5]){
            memcpy(p->snap[AD18_PRE_HIGH],v,6);
            p->before_200=!a->accepted;
        }
        return;
    }
    /* The upload origin is stored with a +1 sentinel, relative to selection. */
    ad7_word(v,(now-a->origin+1u-a->upload)/20);
    if(kind==1 || kind==2)p->split[(kind-1)*2+high]++;
    if(rt)p->split[2+rt*2+high]++;
    if(!p->snap[AD18_UP_FIRST][5])memcpy(p->snap[AD18_UP_FIRST],v,6);
    if(high && !p->snap[AD18_UP_HIGH][5]){
        memcpy(p->snap[AD18_UP_HIGH],v,6);
        p->ack5=(unsigned)(acked/1024);
        p->file5=p->file_no;
        p->before_scope=!p->scoped;
    }else if(!high && p->snap[AD18_UP_HIGH][5] && !p->snap[AD18_FALL][5])
        memcpy(p->snap[AD18_FALL],v,6);
}

static void ad8_store(struct ad8_tracker *a, unsigned now, unsigned mask,
                      unsigned slots, unsigned role, unsigned rt, unsigned infra,
                      unsigned kind, uint64_t acked, unsigned ordinal) {
    if (a->phase==AD8_UPLOAD) {
        if (!a->valid_up || slots<a->min_slots) a->min_slots=slots;
        if (slots>a->max_slots) a->max_slots=slots;
        a->valid_up++;
        ++a->joint[role*2+(slots>=5)];
    }
    /* The legacy table is used only for the common infrastructure channel
     * in the app. D18 milestones are stored independently. Merge every valid observation, even after 16 changes. */
    if(!a->count){a->event[0][4]=255;a->count=1;}
    uint8_t *v=&a->event[0][4];
    if(infra!=255)*v=(*v==255 || *v==infra)?infra:254;
}

/* Parse the same original, non-unicast AF used by D7. Keep simultaneous
 * observations together even if several fields changed in this frame. */
static void ad8_observe(struct ad8_tracker *a, const uint8_t *src, int len,
                        const uint8_t *local, const uint8_t *peer,
                        unsigned now, uint64_t acked, unsigned ordinal) {
    if (!a->phase || len<40 || memcmp(src+10,peer,6)) return;
    unsigned dps24=0,seen24=0;
    const uint8_t *seq=NULL,*sync22=NULL,*sy=NULL,*li=NULL;
    unsigned ns=0,nl=0;
    unsigned role=0, elections=0, rt=0, infra=255, preferred=255;
    for (int pos=40; pos+3<=len; ) {
        unsigned type=src[pos];
        int l=(int)ad8_le(src+pos+1);
        pos+=3;
        if (l>len-pos) break;
        const uint8_t *v=src+pos;
        if(type==4){sy=v;ns=l;}
        if(type==0x12){li=v;nl=l;}
        if (type==0x12 && l>=38) seq=v;
        else if (type==4 && l>=71){sync22=v+33;if(!seq)seq=sync22;}
        else if (type==0x18 && l>=40) {
            ++elections;
            role=!memcmp(v,local,6) ? AD8_CAMERA :
                 !memcmp(v,peer,6) ? AD8_PHONE :
                 (!memcmp(v,"\0\0\0\0\0\0",6) || (v[0]&1)) ? AD8_UNKNOWN : AD8_OTHER;
        } else if (type==0x0c && l>=2) {
            unsigned f=ad8_le(v);dps24=f;seen24++;
            rt=(f&0x2000) ? 2 : 1;
            int off=2+((f&0x100)?3:0)+((f&0x200)?2:0);
            if ((f&1) && l>=off+8) {
                unsigned c=ad8_le(v+off+6);
                if (c<254) infra=c;
            }
        } else if (type==0x21 && l==14 && v[0]==1 && !v[1] && !v[2] && !v[3]) {
            preferred=v[4]; /* empirical cross-check only */
        }
        pos+=l;
    }
    if(a->phase==AD8_UPLOAD){
        unsigned r=elections==1?role:AD8_UNKNOWN;
        ad23_note(&a->audit,now-a->origin+1u-a->upload,sy,ns,li,nl,r,
            (src[30]==0?1:src[30]==3?2:3)|((seen24==1?rt:0)<<2)|(r<<4),
            seen24==1 && (preferred==255 || preferred==infra)?infra:255,(unsigned)acked);
    }
    {
        uint8_t ch[16],cl[16];uint16_t bits=0;
        int have=ad24_table(li,nl,ch,cl,&bits)==PAIRED;
        if(!have && sy && ns>=33)have=ad24_table(sy+33,ns-33,ch,cl,&bits)==PAIRED;
        unsigned kind=src[30]==0?1:src[30]==3?2:3;
        unsigned ap=infra!=255 && preferred!=255 && preferred!=infra?254:infra;
        a->item24=(struct rt24_item){now,bits,dps24,ap,(elections==1?role:0)|(kind<<2),seen24==1,have};
    }
    if (!seq || seq[0]!=15 || seq[1]!=3) return;
    if (elections!=1) role=AD8_UNKNOWN;
    if (infra!=255 && preferred!=255 && preferred!=infra) infra=254;
    unsigned mask=0, slots=0;
    for (unsigned i=0;i<16;i++)
        if (seq[6+i*2]==6) { mask|=1u<<i; slots++; }
    unsigned kind=src[30]==0 ? 1 : src[30]==3 ? 2 : 3;
    ad18_observe(a,now,mask,slots,role,rt,infra,kind,acked);
    ad8_store(a,now,mask,slots,role,rt,infra,kind,acked,ordinal);
}

#endif
