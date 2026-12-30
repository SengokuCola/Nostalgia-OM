#ifndef AD_DIAG17_H
#define AD_DIAG17_H

/* Within-upload comparison. No additional sends, timers, reads or sleeps.
 * A = original 120 us request. B = D16 scoped timer slack with 1/16 reference.
 * Never count a 37-byte wake as a whole period. Segment consecutive forward
 * ACKs at >=300 ms pauses with outstanding data. ACK ranges are [start,end).
 * The opening ACK retires prior flight; log queue drift for that reason. */
static unsigned ad17_a(unsigned i) { return (0x99u>>i)&1u; }

static int ad17_choose(const struct ad17_trial *s) {
    unsigned rates[8], ack[2]={0}, sent[2]={0}, wins=0;
    for(unsigned i=0;i<8;i++){
        const uint8_t *r=s->row[i];
        unsigned a=ad17_a(i), span=r[2]+930u, got=ad8_le(r);
        int pushed=(int)got+4*(int)(int8_t)r[7];
        if (pushed<=0) return 0;
        rates[i]=got*1000u/span; /* 64-byte units per second */
        ack[a]+=rates[i];
        sent[a]+=(unsigned)pushed*1000u/span;
        if(i&1u) wins+=rates[i-1+a]>rates[i-a];
    }
    /* Require a repeatable gain in both delivered and newly submitted bytes.
     * Otherwise the rest of this upload stays on the known D16 setting. */
    return wins>=3 && ack[1]*100u>ack[0]*108u && sent[1]*100u>sent[0]*108u;
}

static int ad17_table(const struct ad_diag5 *d) {
    return d->ch6==0x3b00 && d->edge.step==3 && d->time14.state==AD14_READY;
}

static void ad17_progress(struct ad_net_ctx *n,unsigned now,unsigned advance) {
    struct ad_diag5 *d=&n->diag;
    struct ad17_trial *s=&d->trial;
    if(s->count==8) return;
    unsigned dt=now-s->start;
    if(now-(unsigned)n->last_ack_ms>=300u){
        unsigned ok=ad17_table(d) && n->data_rspec==0x30 &&
                    now-(unsigned)n->last_live_af_ms<=1200u && d->seq_n;
        if(s->active){
            unsigned k=d->new_segs-s->segs;
            int drift=(n->unack_len-s->pending)/256;
            if(ok && dt>=930 && dt<=1184 && k && d->seq_n!=s->ads &&
               d->edge.seq_change==s->change && d->seq_bad==s->bad &&
               (unsigned)d->file_us==s->file && (unsigned)n->tx_err==s->err &&
               drift>=-127 && drift<=127 && s->bytes<4194240u){
                uint8_t *r=s->row[s->count++];
                ad7_word(r,s->bytes/64);
                r[2]=(uint8_t)(dt-930);
                r[3]=ad7_byte(s->early/1024);
                r[4]=ad7_byte(n->retx_cnt-s->retx);
                r[5]=ad7_byte(d->obs.all.by[R12_PART]-s->part);
                r[6]=ad7_byte(((unsigned)d->obs.new_us-s->cmd)/k/5);
                r[7]=(uint8_t)drift;
                if(s->count==8){
                    s->active=0;
                    s->native=ad17_choose(s);
                    return;
                }
            }else{
                /* Discard an unpaired predecessor as well; never match across a break. */
                s->count&=~1u;
                s->rejected++;
            }
        }
        s->active=ok;
        s->native=ok && ad17_a(s->count);
        if(!ok)return;
        s->start=now;dt=0;s->early=s->bytes=0;
        s->ads=d->seq_n;s->change=d->edge.seq_change;s->bad=d->seq_bad;
        s->segs=d->new_segs;s->retx=n->retx_cnt;s->part=d->obs.all.by[R12_PART];
        s->cmd=(unsigned)d->obs.new_us;s->file=(unsigned)d->file_us;
        s->err=n->tx_err;s->pending=n->unack_len;
    }
    if(s->active){
        s->bytes+=advance;
        if(dt<160) s->early+=advance;
    }
}
#endif
