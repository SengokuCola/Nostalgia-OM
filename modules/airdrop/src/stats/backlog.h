#ifndef AD_DIAG31_H
#define AD_DIAG31_H
/* Passive observer. Each live window owns a fresh chain. No extra I/O or
 * decisions in the sender. Relative times wrap modulo 2^32 as in D25. */
enum { B31_GATE, B31_BOTH, B31_BYTES, B31_CUT, B31_MID, B31_RECOVERY,
       B31_QUIET, B31_TX, B31_POLL, B31_FRESH, B31_CLOSED, B31_TIMED,
       B31_PRE, B31_COVER, B31_JUMP, B31_MATCH,
       B31_QUICK, B31_R10, B31_R4, B31_R3, B31_PRE_N, B31_QUIET_N,
       B31_FIRST, B31_TIMED_BYTES, B31_OCC, B31_CUTBOTH, B31_NEAR, B31_QUIET_BYTES,
       B31_N };
struct sums31 { uint64_t v[B31_N]; };
struct mark31 {
    unsigned wait,all,cut,at,queue,retry,dup0,retry0,tx0,fresh0;
    uint64_t started;
};
struct gate31 { unsigned bytes,limit,high,mss; uint64_t real; };
static inline void add31(struct sums31 *a,const struct sums31 *b){
    for(unsigned i=0;i<B31_N;i++)a->v[i]+=b->v[i];
}
#endif
