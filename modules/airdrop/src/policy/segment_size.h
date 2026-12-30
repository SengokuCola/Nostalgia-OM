#ifndef AD_TRIAL43_H
#define AD_TRIAL43_H
/* Both pacing arms use D43/D. The fallback MSS is independent of arm. */
static unsigned segment43(const struct radio37 *x,unsigned mode){
    unsigned want=mode==JOIN43?MAX43:1100u;
    unsigned cap=x->peer_mss?x->peer_mss:1100u;
    return want<cap?want:cap;
}
#endif
