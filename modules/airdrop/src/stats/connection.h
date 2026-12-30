#ifndef AD_DIAG21_H
#define AD_DIAG21_H
/* Short-lived summaries from the application's existing receive path.
 * The matching key is local to this cache and never exported. */
enum { AD21_KEEP=64, AD21_AGE=8000, AD21_BYTES=24 };
struct ad21_item { struct rt24_item item24; unsigned time; uint8_t key[6], snap[6]; };
struct ad21_ring { struct ad21_item item[AD21_KEEP]; unsigned next; };
struct ad21_conn { unsigned start, tcp_ms, tls_ms, syn, flags, tls; };
struct ad21_audit {
    struct ad21_conn first, last, ask;
    unsigned merged, prior_count, age, slots, meta, connects;
};
enum { A21_OK=1, A21_TCP_WAIT, A21_TLS_WAIT, A21_TCP_FIN, A21_TCP_RST,
       A21_TLS_FIN, A21_TLS_RST, A21_TCP_CANCEL, A21_TLS_CANCEL,
       A21_TCP_PAUSE, A21_TLS_PAUSE, A21_BG=16, A21_ALT=32, A21_FALLBACK=64 };
static void ad21_finish(struct ad21_conn *z,unsigned now,int rc,unsigned close){
    unsigned elapsed=now-z->start;
    if(z->tls)z->tls_ms=elapsed-z->tcp_ms;
    else z->tcp_ms=elapsed;
    z->flags|=!rc?A21_OK:rc==-2?A21_TCP_CANCEL+z->tls:
              rc==-5?A21_TCP_PAUSE+z->tls:
              (close==1 || close==2)?A21_TCP_FIN+2*z->tls+close-1:
              z->tls?A21_TLS_WAIT:A21_TCP_WAIT;
}
#endif
