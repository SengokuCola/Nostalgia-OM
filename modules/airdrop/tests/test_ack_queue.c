/* Offline regression test. Run in airdrop_suite under WSL.
 * gcc -O2 test_ack_queue.c -lssl -lcrypto -lz -o /tmp/om3_ack && /tmp/om3_ack
 */
#define _GNU_SOURCE
#include <assert.h>
#include <poll.h>
#include <sys/socket.h>
#include <time.h>

/* Reuse test_transfer's frame builders, Netlink mock and fixed clock. Only
 * the receive queue differs, so a wake and an ACK can be pending together. */
static ssize_t mock_send(int, const void *, size_t, int, const struct sockaddr *, socklen_t);
static ssize_t queue_recv(int, void *, size_t, int, struct sockaddr *, socklen_t *);
static int queue_poll(struct pollfd *, nfds_t, int);
static int mock_time(clockid_t, struct timespec *);
#define sendto mock_send
#define recvfrom queue_recv
#define poll queue_poll
#define clock_gettime mock_time
#define SSL_write mock_ssl_write
#include "airdrop_net.h"
#undef recvfrom
#undef poll
#define main transfer_tests_main
#include "test_transfer.c"
#undef main
#undef poll
#undef recvfrom

static int wake_pending, ack_pending, failures;
enum { WAKE_EVENT = 0, ACK_EVENT = 8 };

static int queue_poll(struct pollfd *fd, nfds_t count, int timeout) {
    assert(count == 1 && fd->fd == n.pfd && timeout >= 0);
    fd->revents = (wake_pending || ack_pending) ? POLLIN : 0;
    return fd->revents ? 1 : 0;
}

static ssize_t queue_recv(int fd, void *data, size_t len, int flags,
                          struct sockaddr *addr, socklen_t *alen) {
    if (fd == n.pfd) {
        if (wake_pending) {
            wake_pending = 0;
            step = WAKE_EVENT;
            ready = 1;
        } else if (ack_pending) {
            ack_pending = 0;
            step = ACK_EVENT;
            ready = 1;
        }
    }
    return mock_recv(fd, data, len, flags, addr, alen);
}

static void outstanding(void) {
    reset(1);
    n.wl_mbps = 24;
    wake_pending = ack_pending = 0;
    flush(payload, 3 * MSS);
    assert(n.unack_len == 3 * MSS && sync409 == 3 && !fast);
}

static void report(const char *label, int ok) {
    printf("%s %-28s tx=%u retx=%d unack=%d recovery=%d dup=%d\n",
           ok ? "PASS" : "FAIL", label, sync409, n.retx_cnt, n.unack_len,
           n.in_recovery, n.dup_acks);
    if (!ok) failures++;
}

/* A cumulative ACK covers all three segments. No segment should be retried
 * before draining those already queued frames. The negative controls prove
 * that the same wake / timeout still triggers a retry without the ACK. */
static void replay(const char *label, int idle, int wake, int ack,
                   int wait_ms, int expected_retx) {
    outstanding();
    n.last_ack_ms = n.last_retx_ms = ad_now_ms() - idle;
    n.peer_awake_ms = ad_now_ms() - idle;
    wake_pending = wake;
    ack_pending = ack;
    ad_net_poll(&n, wait_ms, 1, NULL);
    assert(n.diag.timer_saved == (unsigned)(ack && idle >= 110));
    assert(n.diag.wake_saved == (unsigned)(ack && wake));
    if (ack) assert(n.upload_acked_bytes == 3 * MSS && n.last_ack_ms == ad_now_ms());
    if (!ack && !wake) assert(n.diag.idle_rto == 1);
    report(label, !wake_pending && !ack_pending && n.unack_len == (ack ? 0 : 3 * MSS) &&
           n.retx_cnt == expected_retx && sync409 == 3u + (unsigned)expected_retx &&
           (!expected_retx || last_rate == 0x0c));
}

static void recovery(int awake) {
    outstanding();
    for (int i = 0; i < 3; i++) ad_on_peer_ack(&n, n.peer_acked);
    assert(n.in_recovery && n.dup_acks == 3 && n.retx_cnt == 1);
    n.last_ack_ms = n.last_retx_ms = ad_now_ms() - (awake ? 66 : 111);
    n.peer_awake_ms = awake ? ad_now_ms() : n.last_ack_ms;
    ad_tcp_tick_retx(&n);
    int after_rto = awake ? 3 : 2;
    assert(n.diag.dup_reset == 1 && n.diag.awake_rto == (unsigned)awake);
    report(awake ? "awake RTO reset" : "idle RTO reset",
           !n.in_recovery && n.dup_acks == 0 && n.retx_cnt == after_rto);
    for (int i = 0; i < 2; i++) ad_on_peer_ack(&n, n.peer_acked);
    assert(!n.in_recovery && n.retx_cnt == after_rto);
    ad_on_peer_ack(&n, n.peer_acked);
    report(awake ? "awake RTO then 3 dup ACKs" : "idle RTO then 3 dup ACKs",
           n.in_recovery && n.dup_acks == 3 && n.retx_cnt == after_rto + 1 &&
           last_rate == 0x0c);
    ad_on_peer_ack(&n, n.tcp_seq);
    assert(n.unack_len == 0 && !n.in_recovery);
}

int main(void) {

    assert(events[WAKE_EVENT].ack_offset == -1 && events[ACK_EVENT].ack_offset == 3 * MSS);
    replay("queued ACK before RTO", 111, 0, 1, 0, 0);
    replay("queued ACK blocking poll", 111, 0, 1, 2, 0);
    replay("wake then queued ACK", 46, 1, 1, 0, 0);
    replay("RTO without ACK", 111, 0, 0, 0, 1);
    replay("poll timeout without ACK", 111, 0, 0, 2, 1);
    replay("wake without ACK", 46, 1, 0, 0, 3);
    recovery(1);
    recovery(0);
    BIO_free(n.wbio);
    if (failures) {
        printf("ACK_QUEUE_FAILED=%d\n", failures);
        return 1;
    }
    puts("ACK_QUEUE_OK");
    return 0;
}
