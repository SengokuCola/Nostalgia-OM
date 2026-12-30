#ifndef AD_DIAG14_H
#define AD_DIAG14_H
#include <sys/prctl.h>

/* Only the current thread, only during a 24M new-data usleep. Maintain
 * D7's requested guard and interleave one unmodified reference in 16. */
enum { AD14_OFF, AD14_READY, AD14_NO_GET, AD14_LOW, AD14_NO_SET,
       AD14_RESTORED, AD14_RESTORE_ERR };
struct ad14_stats {
    unsigned slack_ns, state, samples[2];
    uint64_t sleep_us[2];
};

/* Eight complete five-slot periods in A B B A A B B A order.
 * Keep the calibrated setting only for this upload. */
struct ad17_trial {
    uint8_t row[8][8];
    unsigned count, rejected, active, native, start, early, bytes;
    unsigned ads, change, bad, segs, retx, part, cmd, file, err;
    int pending;
};
static void ad14_begin(struct ad14_stats *s) {
    int old = prctl(PR_GET_TIMERSLACK,0UL,0UL,0UL,0UL);
    if (old <= 0) {s->state=AD14_NO_GET; return;}
    s->slack_ns=(unsigned)old;
    s->state=old>1000 ? AD14_READY : AD14_LOW;
}
static int ad14_set(unsigned long ns) {
    return prctl(PR_SET_TIMERSLACK,ns,0UL,0UL,0UL);
}
static void ad14_restore(struct ad14_stats *s) {
    if (s->state==AD14_RESTORE_ERR && !ad14_set(s->slack_ns))
        s->state=AD14_RESTORED; /* No further changes after an error. */
}
static unsigned ad14_guard_us(struct ad14_stats *s,unsigned guard_us) {
    unsigned adjusted=0;
    if (s->state==AD14_READY && ((s->samples[0]+s->samples[1])&15)) {
        if (!ad14_set(1000UL)) adjusted=1;
        else s->state=AD14_NO_SET;
    }
    usleep(guard_us);
    if (adjusted && ad14_set(s->slack_ns)) {
        s->state=AD14_RESTORE_ERR;
        ad14_restore(s);
    }
    return adjusted;
}
static inline unsigned ad14_guard(struct ad14_stats *s){return ad14_guard_us(s,120);}
#endif
