/*
 * Offline test of the real BIO -> TCP -> SDIO routing and ACK loop.
 * gcc -O2 test_transfer.c -lssl -lcrypto -lz -o /tmp/test_transfer && /tmp/test_transfer
 */
#define _GNU_SOURCE
#include <assert.h>
#include <poll.h>
#include <sys/socket.h>
#include <time.h>
#ifdef NDEBUG
#error These tests require assertions enabled
#endif

static ssize_t mock_send(int, const void *, size_t, int, const struct sockaddr *, socklen_t);
static ssize_t mock_recv(int, void *, size_t, int, struct sockaddr *, socklen_t *);
static int mock_poll(struct pollfd *, nfds_t, int);
static int mock_time(clockid_t, struct timespec *);
#define sendto mock_send
#define recvfrom mock_recv
#define poll mock_poll
#define clock_gettime mock_time
#define SSL_write mock_ssl_write
#include "airdrop_net.h"
extern int BIO_free(BIO *);

enum { MSS = AD_TCP_MSS };
/* The first complete segment ends at sequence number zero. */
static const uint32_t start = 0u - MSS;
static struct ad_net_ctx n, peer;
static unsigned fast, sync409, failed;
static int fail_fast, last_rate, last_size;
static uint8_t payload[4 * MSS];
static size_t step;
static int ready, ping_reply;
static uint32_t probe_abi;
static int short_write;

/* Pass bytes into a real memory BIO without a network TLS session. */
int mock_ssl_write(SSL *ssl, const void *buf, int len) {
    assert(ssl == n.ssl && len > 0);
    if (short_write) return len - 1;
    return BIO_write(n.wbio, buf, len);
}

/* One event per blocking poll, after two sends across separate BIO flushes.
 * Inspect the sender BEFORE the next event, so a spurious credit is observable. */
static const struct { unsigned sent; int ack_offset; } events[] = {
    {2, -1},           /* 37-byte unicast wake */
    {2, -2},           /* valid ACK from a different IPv6 address */
    {2, 0},            /* duplicate ACK */
    {2, -3},           /* stale ACK */
    {2, 2 * MSS + 1},  /* ACK beyond SND.NXT */
    {2, MSS - 1},      /* partial ACK, first segment still outstanding */
    {2, MSS},          /* first complete segment, one credit */
    {3, MSS},          /* duplicate ACK with two outstanding again */
    {3, 3 * MSS},      /* cumulative ACK, two credits */
};

static int mock_time(clockid_t id, struct timespec *t) {
    assert(id == CLOCK_MONOTONIC);
    *t = (struct timespec){ .tv_sec = 100 }; /* Avoid real-time RTOs. */
    return 0;
}

static ssize_t mock_send(int fd, const void *data, size_t len, int flags,
                         const struct sockaddr *to, socklen_t addrlen) {
    (void)addrlen;
    const uint8_t *p = data;
    if (fd == n.nl) {
        assert(to->sa_family == AF_NETLINK && data == n.nl_req);
        const struct brcmf_vndr_dcmd_hdr *cmd = (const void *)n.nl_vdata;
        if (cmd->cmd == 407) {
            assert(!cmd->set && cmd->len == 16);
            ping_reply = 1;
            return (ssize_t)len;
        }
        assert(cmd->cmd == 409 && cmd->set && cmd->len >= 28 && cmd->len <= 1518);
        last_rate = n.nl_vdata[cmd->offset + 2];
        last_size = cmd->len - 4;
        sync409++;
    } else {
        assert(fd == n.pfd && to->sa_family == AF_PACKET && (flags & MSG_DONTWAIT));
        if (len == 64) {
            assert(!memcmp(p + 12, "\x88\xb5\xad\x33\xff\0\0", 7));
            return 64;
        }
        assert(len == 19 + 100 + MSS);
        assert(!memcmp(p + 12, "\x88\xb5\xad\x33", 4));
        assert(p[16] == 0x30 && ((p[17] << 8) | p[18]) == 100 + MSS);
        const uint8_t *frame = p + 19;
        uint32_t seq;
        memcpy(&seq, frame + 84, 4);
        assert(frame[0] == 8 && frame[46] == 6 && frame[93] == 0x18);
        assert(fast < 4 && ntohl(seq) == start + fast * MSS);
        assert(!memcmp(frame + 100, payload + fast * MSS, MSS));
        if (fail_fast) { failed++; errno = ENOBUFS; return -1; }
        fast++;
    }
    return (ssize_t)len;
}

static int mock_poll(struct pollfd *fd, nfds_t count, int timeout) {
    assert(count == 1 && fd->fd == n.pfd && timeout > 0 && !ready);
    assert(step < sizeof(events) / sizeof(events[0]));
    assert(fast == events[step].sent && sync409 == 0);
    ready = 1;
    fd->revents = POLLIN;
    return 1;
}

static ssize_t mock_recv(int fd, void *data, size_t len, int flags,
                         struct sockaddr *addr, socklen_t *alen) {
    (void)flags;
    if (fd == n.nl) {
        if (ping_reply) {
            uint32_t reply[4] = {0x44524941u, 1, 0, probe_abi};
            assert(len >= 40);
            memset(data, 0, 40);
            ad_put_nla((uint8_t *)data+20, NL80211_ATTR_VENDOR_DATA, reply, sizeof(reply));
            ping_reply = 0;
            return 40;
        }
        struct nlmsghdr *ack = data;
        assert(len >= 20);
        memset(data, 0, 20);
        ack->nlmsg_type = NLMSG_ERROR; /* errno 0: successful vendor command */
        ack->nlmsg_len = 20;
        ack->nlmsg_seq = 409;
        return 20;
    }
    assert(fd == n.pfd);
    if (!ready) { errno = EAGAIN; return -1; }
    assert(len >= 100 && *alen >= sizeof(struct sockaddr_ll));
    memset(addr, 0, sizeof(struct sockaddr_ll));
    ready = 0;
    int offset = events[step++].ack_offset;
    if (offset == -1) {
        uint8_t *frame = data;
        memset(frame, 0, 37);
        frame[0] = 0xd0;
        memcpy(frame + 4, n.my_mac, 6);
        memcpy(frame + 10, n.peer_mac, 6);
        return 37;
    }
    peer.my_ip6[15] = offset == -2 ? 3 : n.peer_ip6[15];
    peer.tcp_ack = start + (offset == -2 ? MSS : (uint32_t)offset);
    return ad_build_tcp_frame(&peer, data, n.tcp_ack, 0x10, NULL, 0, 0);
}

static void reset(int upload) {
    if (n.wbio) BIO_free(n.wbio);
    memset(&n, 0, sizeof(n));
    memset(&peer, 0, sizeof(peer));
    ready = fail_fast = 0;
    step = fast = sync409 = failed = 0;
    n.wbio = BIO_new(BIO_s_mem());
    assert(n.wbio);
    n.nl = 100;
    n.pfd = 101;
    n.data_rspec = 0x30;
    n.peer_adopted = 1;
    n.my_mac[5] = peer.peer_mac[5] = 1;
    n.peer_mac[5] = peer.my_mac[5] = 2;
    n.my_ip6[15] = peer.peer_ip6[15] = 1;
    n.peer_ip6[15] = peer.my_ip6[15] = 2;
    n.sport = peer.dport = 44001;
    n.dport = peer.sport = 8770;
    n.tcp_seq = n.peer_acked = start;
    n.last_retx_ms = n.peer_awake_ms = n.win_t0_ms = ad_now_ms();
    if (upload) n.upload_t0_ms = n.rate_win_ms = ad_now_ms();
}

static void flush(const uint8_t *bytes, int size) {
    assert(BIO_write(n.wbio, bytes, size) == size);
    assert(ad_flush_ssl(&n, NULL, NULL, NULL) == 0);
    assert(!BIO_pending(n.wbio));
}

static void check_sdio_envelope(void) {
    uint8_t wire[AD_FRAME_OFF + AD_MAX_FRAME + 65];
    for (int prefix = 0; prefix <= 24; prefix++) {
        uint8_t *tag = wire + AD_ETH_TYPE + prefix;
        int len = MSS + 100;
        ad_sdio_tag(tag, 0x30, len);
        assert(tag[5] == 0x04 && tag[6] == 0xb0);
        for (int pad = 0; pad <= 32; pad++)
            assert(ad_sdio_size(tag, AD_TAG_LEN + len + pad) == len);
        assert(ad_sdio_size(tag, AD_TAG_LEN + len - 1) == -1);
        assert(ad_sdio_size(tag, AD_TAG_LEN - 1) == -1);
        ad_sdio_tag(tag, 0x30, AD_MAX_FRAME + 1);
        assert(ad_sdio_size(tag, AD_TAG_LEN + AD_MAX_FRAME + 1) == -1);
        ad_sdio_tag(tag, 0x30, AD_MIN_FRAME - 1);
        assert(ad_sdio_size(tag, 63) == -1);
        ad_sdio_tag(tag, AD_SILENT_PROBE, 0);
        assert(ad_sdio_size(tag, 52) == 0);
        tag[6] = 1;
        assert(ad_sdio_size(tag, 52) == -1);
    }
}

static void check_upload_header(void) {
    static const char hdr[] = "POST /Upload HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n";
    const int len = (int)sizeof(hdr) - 1;
    reset(0);
    short_write = 1;
    assert(ad_start_upload(&n, hdr, len, NULL, NULL, NULL) == -5);
    assert(!sync409 && !fast);
    short_write = 0;
    reset(0);
    n.retx_cnt = 3;
    assert(ad_start_upload(&n, hdr, len, NULL, NULL, NULL) == 0);
    assert(n.pre_upload_retx == 3 && n.wl_mbps == 24);
    {
        assert(!sync409 && !fast && !n.unack_len && (int)BIO_pending(n.wbio) == len);
        assert(ad_send_http_chunk(&n, payload, 37, NULL, NULL, NULL) == 0);
        /* One header + body segment, followed by the final CRLF. */
        assert(sync409 == 2 && last_rate == 0x30 && last_size == 102);
        assert(n.unack_len == len + 4 + 37 + 2);
        assert(!memcmp(n.unack_buf, hdr, len));
        assert(!memcmp(n.unack_buf + len, "25\r\n", 4));
        assert(!memcmp(n.unack_buf + len + 4, payload, 37));
        assert(!memcmp(n.unack_buf + len + 4 + 37, "\r\n", 2));
    }
    ad_on_peer_ack(&n, n.tcp_seq);
    assert(!n.unack_len);
}

static void check_sync_wake(void) {
    /* A wake from an already active peer arms the next tick. An idle peer
     * instead receives three segments immediately, with no second burst. */
    reset(1);
    flush(payload, 4 * MSS);
    n.last_retx_ms = ad_now_ms() - 17;
    ready = 1; step = 0;
    assert(ad_net_poll(&n, 0, 1, NULL) == 1 && n.ucast_wake_flag);
    ad_tcp_tick_retx(&n);
    assert(n.retx_cnt == 0 && n.ucast_wake_flag);
    n.last_retx_ms--;
    ad_tcp_tick_retx(&n);
    assert(n.queued_wake_retx == 4 && n.retx_cnt == 4 && !n.ucast_wake_flag);
    assert(sync409 == 8 && !fast && last_rate == 0x0c);
    n.peer_awake_ms = ad_now_ms() - 46;
    ready = 1; step = 0;
    assert(ad_net_poll(&n, 0, 1, NULL) == 1 && !n.ucast_wake_flag);
    assert(n.immediate_wake_retx == 3 && n.retx_cnt == 7);
    n.last_retx_ms -= 20;
    ad_tcp_tick_retx(&n);
    assert(n.retx_cnt == 7);
    ad_on_peer_ack(&n, n.tcp_seq);
    ready = 1; step = 0;
    assert(ad_net_poll(&n, 0, 1, NULL) == 1 && n.ucast_wake_flag);
    flush(payload, 37);
    assert(n.queued_wake_retx == 5 && n.retx_cnt == 8 && last_size == 137);
    assert(!n.ucast_wake_flag && n.unack_len == 37 && n.timeout_retx == 0);
    ad_on_peer_ack(&n, n.tcp_seq);
    assert(!n.unack_len);
}

static void check_sync_recovery(void) {
    reset(1);
    n.wl_mbps = 24;
    for (int i = 0; i < 18; i++) {
        flush(payload, 4 * MSS);
        assert(last_rate == 0x30);
        for (int d = 0; d < 3; d++) ad_on_peer_ack(&n, n.peer_acked);
        assert(n.in_recovery && last_rate == 0x0c);
        ad_on_peer_ack(&n, n.peer_acked + MSS);
        assert(n.partial_retx == (unsigned)i + 1 && n.unack_len == 3 * MSS);
        ad_on_peer_ack(&n, n.tcp_seq);
        assert(!n.in_recovery && n.wl_mbps == 24);
    }
    assert(n.retx_cnt == 36 && !n.timeout_retx);
    flush(payload, 2 * MSS);
    for (int i = 1; i <= 5; i++) {
        n.last_ack_ms = ad_now_ms() - 65;
        n.last_retx_ms = ad_now_ms() - 50;
        ad_tcp_tick_retx(&n);
        assert(n.timeout_retx == 2u * (unsigned)i && last_rate == 0x0c);
        assert(n.wl_mbps == (i == 5 ? 18 : 24));
    }
    ad_on_peer_ack(&n, n.tcp_seq);
    assert(!n.unack_len && !n.awake_rto_streak);
}

int main(void) {
    check_sdio_envelope();
    assert(MSS == 1100);
    for (size_t i = 0; i < sizeof(payload); i++) payload[i] = (uint8_t)i;

    check_upload_header();
    reset(0);
    {
        probe_abi = AD_SDIO_ABI;
        n.ask_started_ms = ad_now_ms() - 25;
        flush(payload, 3 * MSS + 37);
        assert(sync409 == 4 && !fast && last_rate == 0x0c);
        ad_on_peer_ack(&n, n.tcp_seq - 1);
        assert(n.ask_started_ms && n.unack_len == 1);
        ad_on_peer_ack(&n, n.tcp_seq);
        assert(!n.ask_started_ms && n.ask_ack_ms == 25);
        n.data_rspec = 0x0c;
        n.wl_mbps = 6;
        ad_begin_upload(&n);
        assert(n.wl_mbps == 24 && n.data_rspec == 0x30);
        flush(payload, 4 * MSS);
        assert(sync409 == 8 && !fast && last_rate == 0x30);
        ad_send_tcp_retx_one(&n, 0);
        assert(sync409 == 9 && last_rate == 0x0c && n.retx_cnt == 1);
        ad_on_peer_ack(&n, n.tcp_seq);
        assert(n.upload_acked_bytes == 4 * MSS && !n.unack_len);
        ad_step_down_rate(&n);
        flush(payload, MSS);
        assert(sync409 == 10 && last_rate == 0x24 && n.wl_mbps == 18);
        ad_step_down_rate(&n);
        assert(n.wl_mbps == 12 && n.data_rspec == 0x18);
        ad_step_down_rate(&n);
        assert(n.wl_mbps == 6 && n.data_rspec == 0x0c);
        ad_begin_upload(&n);
        assert(n.wl_mbps == 24 && n.data_rspec == 0x30);
        check_sync_wake();
        check_sync_recovery();
        BIO_free(n.wbio);
        puts("R4_OK: header with payload, queued and immediate wakes, CMD409 only, no probe, Ask ACK timing, 24M start, 6M retry, TCP fallback");
        return 0;
    }
}
