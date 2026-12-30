#ifndef RADIO37_TYPES_H
#define RADIO37_TYPES_H
/* Typed snapshot of the existing FIFO 1 pending count. All entries are
 * cumulative except 'now'. No access to the hardware status consumer. */
struct fifo37 {
    unsigned magic,now,frames,unicast,alloc_fail,bad,flat;
    unsigned hist[6],sum,new48,new36;
};
#define F37_MAGIC 0x38375146u
_Static_assert(sizeof(struct fifo37)==64,"FIFO snapshot");
enum { R_ALL,R_RETRY,R_FAIL,R_ACK,R_BEACON,R_TXACK,R_CTS,R_RTS,R_REG,R_NOBUF,
       R_NOACK,R_MULTI,R_PHY,R_STATUS,R_N };
struct snap37 {
    struct fifo37 q;
    unsigned mac[R_N],fields,when,bytes,fresh,tries,dup,pending,cmd,poll,full,pace;
    unsigned stamp,shorts,rejects,cut,measure,next_seq;
};
enum { CMD38, PACE38, POLL38, FULL38, BOTH38, SACK38, REPAIR38, N38 };
enum { SYNC44, PIPE44, ARMS44 };
enum { BASE43, JOIN43 };
enum { MAX43=1360 };
struct sizes43 {
    unsigned full,tiny,joined,commands,posted,checks,high,check_window;
    uint64_t usec,send_us,check_us;
};
struct arm37 {
    unsigned actions,offnew,deep_idle,deep_beacon,tail,cross,close_n[2],back[2],depth[2];
    unsigned mapped,late_retries,gap_retries,off_fails;
    uint64_t inside[N38];
    unsigned pairs,wins,loss;
    unsigned paired,issued,paired_sent,closing,min_ack,win_sent;
    struct sizes43 sizes;
    unsigned unbalanced,deferred,deep_new,gap_new,open_repairs;

    unsigned cycles,acks,elapsed,fresh,tries,dup,pending,cmd,poll,full,pace,mac[R_N];
    unsigned mac_n,q_n,qsum,qtotal,hist[6],flat,alloc,uni,bad,queued,new48,new36,shorts,rejects,cut,measure;
    unsigned qmac_n,unmatched,fields;
};
#include "stats/airtime_types.h"
/* D50 uses D49 A throughout. Timing samples span the upload. */
struct cycle48 {
    unsigned eligible,shortened,skipped_sleep,nominal_saved,samples,slow;
    uint64_t total_us,send_us,prep_us;
};
struct pace48 {
    struct cycle48 cur;
    unsigned stop,active,cost,eligible;
    unsigned timing,begin_us,kernel_us;
};
struct radio37 {
    unsigned slots60,gain_cycles60,gain_ack60;
    struct pace48 pace48;
    struct grid47 grid;
    unsigned map_epoch,missed_cut;
    unsigned gap_key,quiet47;
    struct phase39 p39;
    struct arm37 a[ARMS44];
    struct snap37 start,prev,finish;
    unsigned started,edge,seen,seq,skip,broken,stop,off,wl_fail,q_fail,max_us,ms,reads;
    unsigned arm,valid,fields,union_fields,hold,n36;
    unsigned group,bytes[ARMS44],sent[ARMS44];
    unsigned final,order_wins[2],order_pairs[2],miss;
    unsigned peer_mss;
    struct sizes43 sizes;
    /* Only larger segments need a remembered boundary during arm changes.
     * At most 26 can be outstanding under the unchanged 28600-byte cap. */
    struct { unsigned seq,len; } large[32];
    unsigned cursor,repeat43,small_repairs;
    unsigned live[N38];
};
#endif
