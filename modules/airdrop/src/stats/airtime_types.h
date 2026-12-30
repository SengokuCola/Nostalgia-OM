#ifndef PHASE39_TYPES_H
#define PHASE39_TYPES_H
/* Slots relative to the existing D38 boundary at the start of AWDL slot 15.
 * [15,0..7],8,9,10,11,12,13,14. Each slot lasts 65.536 ms. */
enum { P39_BINS=8, P39_WORDS=360, P39_PAD=8192 };
struct region39 {
    unsigned fresh,repair,only8;
    unsigned retry,fail,matched,samples;
};
struct counts39 {
    struct region39 r[P39_BINS];
    unsigned actions,deferred,deep[2],idle,beacon,quiet,cross,tail,timeout8,ready8,off8;
    unsigned close_n[2],back[2],peak[2],depth[2];
};
struct row39 {
    unsigned size,source;
    uint32_t word[P39_WORDS];
};
struct phase39 {
    struct row39 row[9];
    struct counts39 work,total;
    unsigned source,idx[2],count,failures,slow,late,reads,us,max_us,lag,done;
    unsigned gate8[ARMS44],mac_ok,invalid,missing,ver;
    unsigned mask,eth,last_us,sparse,paused,switches,throttle;
    unsigned q_skip,q_errors,q_max,q_late;
};
#endif
