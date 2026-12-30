#ifndef AIRDROP_NET_H
#define AIRDROP_NET_H

/*
 * High-Speed Multi-File Native Apple AirDrop Engine (iOS 13..26+ Auto-Adapt)
 * Built on our 100% OM-3 hardware-verified stack:
 *   - BLE 5.2 Continuity AirDrop wakeup (/dev/ttyS1)
 *   - CYW43439 Cortex-M3 raw 802.11 injector (cmd=407/409, zero leak)
 *   - Multi-device iOS-priority AWDL Force-Master election (Ch 6 ENC=3 OPCLASS, PI-sec counter)
 *   - IPv6 TCP over CMD 409 by default, 24 Mbps initial upload rate, 6 Mbps retries
 *   - OpenSSL 1.1 TLS 1.2 dual-connection (/Discover on Conn#1 -> fresh Conn#2 for /Ask + /Upload)
 *   - Streaming POSIX ODC (070707) CPIO + fast libz DVZip (iOS 13-26+) / gzip (legacy iOS < 13)
 */

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <termios.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <net/if.h>
#include <linux/if_packet.h>
#include <linux/netlink.h>
#include <linux/genetlink.h>
#include <arpa/inet.h>

#include "airdrop_assets.h"
#include "ad_sdio.h"
#include "stats/upload.h"
#include "stats/radio_types.h"

/* D60 maintains the D59 synchronous transport on CH6. */

#include "bplist_enc.h"

/* OpenSSL 1.1 prototypes (OM-3 /usr/lib/libssl.so.1.1) */
typedef struct ssl_ctx_st SSL_CTX;
typedef struct ssl_st SSL;
typedef struct bio_st BIO;
typedef struct bio_method_st BIO_METHOD;
extern const void *TLS_client_method(void);
extern SSL_CTX *SSL_CTX_new(const void *meth);
extern void SSL_CTX_free(SSL_CTX *ctx);
extern int ad_init_client_identity(SSL_CTX *ctx);
extern SSL *SSL_new(SSL_CTX *ctx);
extern void SSL_free(SSL *s);
extern void SSL_set_bio(SSL *s, BIO *rbio, BIO *wbio);
extern void SSL_set_connect_state(SSL *s);
extern int SSL_do_handshake(SSL *s);
extern int SSL_is_init_finished(const SSL *s);
extern int SSL_write(SSL *s, const void *buf, int num);
extern int SSL_read(SSL *s, void *buf, int num);
extern int SSL_get_error(const SSL *s, int ret);
extern const BIO_METHOD *BIO_s_mem(void);
extern BIO *BIO_new(const BIO_METHOD *type);
extern int BIO_write(BIO *b, const void *data, int dlen);
extern int BIO_read(BIO *b, void *data, int dlen);
extern long BIO_ctrl(BIO *bp, int cmd, long larg, void *parg);
#define BIO_CTRL_PENDING 10
#define BIO_pending(b) ((int)BIO_ctrl((b), BIO_CTRL_PENDING, 0, NULL))

/* zlib 1.2.11 prototypes (OM-3 /usr/lib/libz.so.1.2.11) */
extern int compress2(uint8_t *dest, unsigned long *destLen, const uint8_t *source, unsigned long sourceLen, int level);
extern unsigned long crc32(unsigned long crc, const uint8_t *buf, unsigned int len);

#define NL80211_CMD_VENDOR         103
#define NL80211_ATTR_IFINDEX       3
#define NL80211_ATTR_VENDOR_ID     195
#define NL80211_ATTR_VENDOR_SUBCMD 196
#define NL80211_ATTR_VENDOR_DATA   197

struct brcmf_vndr_dcmd_hdr { uint32_t cmd; int32_t len; uint32_t offset; uint32_t set; uint32_t magic; };

static long ad_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

static uint64_t ad_now_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)(ts.tv_nsec / 1000L);
}

/* ==================== 1. Firmware Patcher & BLE Wakeup ==================== */
static uint8_t g_fw_buf[0x39000];
static int ad_patch_fw(void) {
    int fd = open("/lib/firmware/cypress/cyfmac43439-sdio.bin", O_RDONLY);
    if (fd < 0) return -1;
    memset(g_fw_buf, 0, sizeof(g_fw_buf));
    ssize_t tot = 0;
    while (tot < 0x38800) {
        ssize_t r = read(fd, g_fw_buf + tot, 0x38800 - tot);
        if (r <= 0) break;
        tot += r;
    }
    close(fd);
    if (tot < 231352) return -2;
    *(uint32_t *)(g_fw_buf + 0x020928) = 0x00038801u; /* wlc_ioctl_hook @ 0x38800 */
    static const uint32_t heap_ptrs[4] = { 0x01865c, 0x019044, 0x019844, 0x019974 };
    for (int i = 0; i < 4; i++)
        if (*(uint32_t *)(g_fw_buf + heap_ptrs[i]) == 0x00038684u)
            *(uint32_t *)(g_fw_buf + heap_ptrs[i]) = 0x00039000u;
    memcpy(g_fw_buf + 0x038800, PATCH_M3, sizeof(PATCH_M3));
    int ofd = open("/tmp/cyfmac43439-nex12.bin", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (ofd < 0) return -4;
    ssize_t wt = write(ofd, g_fw_buf, sizeof(g_fw_buf));
    close(ofd);
    return (wt == (ssize_t)sizeof(g_fw_buf)) ? 0 : -5;
}

#include "stats/startup.h"
#include "bluetooth.h"

static int ad_start_ble_wakeup(struct start27 *s){
    struct wake27 *w=s->count?&s->last:&s->first;
    s->count++;
    memset(w,0,sizeof(*w));memset(w->status,255,5);
    w->at=stamp27(s,(unsigned)ad_now_ms());
    int fd=open("/dev/ttyS1",O_RDWR|O_NOCTTY|O_NONBLOCK);
    if(fd<0){w->err=1;goto done;}
    struct termios t;
    if(tcgetattr(fd,&t)<0){w->err=2;goto done;}
    t.c_iflag=0;t.c_oflag=0;t.c_lflag=0;
    t.c_cflag=B115200|CS8|CREAD|CLOCAL|CRTSCTS;
    if(tcsetattr(fd,TCSANOW,&t)<0 || tcflush(fd,TCIFLUSH)<0){w->err=2;goto done;}
    static const uint8_t c_reset[4] = { 0x01, 0x03, 0x0c, 0x00 };
    static const uint8_t c_rand[10] = { 0x01, 0x05, 0x20, 0x06, 0xae, 0x92, 0x65, 0x3a, 0x65, 0xd4 };
    static const uint8_t c_param[19] = {
        0x01, 0x06, 0x20, 0x0f,
        0x20, 0x00, 0x30, 0x00, 0x03, 0x01, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x07, 0x00
    };
    static const uint8_t c_data[36] = {
        0x01, 0x08, 0x20, 0x20,
        0x1b,
        0x02, 0x01, 0x06,
        0x17, 0xff, 0x4c, 0x00,
        0x05, 0x12,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x01,
        0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88,
        0x00, 0x00, 0x00, 0x00, 0x00
    };
    static const uint8_t c_en[5] = { 0x01, 0x0a, 0x20, 0x01, 0x01 };
    const uint8_t *cmd[]={c_reset,c_rand,c_param,c_data,c_en};
    for(unsigned i=0;i<5;i++){
        if(i==4)w->sent=stamp27(s,(unsigned)ad_now_ms());
        int rc=hci27_command(fd,cmd[i],cmd[i][3]+4);
        if(rc<0){w->err=(uint8_t)-rc;break;}
        w->status[i]=(uint8_t)rc;
        if(rc){w->err=8;break;}
    }
done:
    if(fd>=0)close(fd);
    w->end=stamp27(s,(unsigned)ad_now_ms());
    return w->err?-(int)w->err:0;
}

/* ==================== 2. NL80211 Nexmon Injector ==================== */
static uint8_t *ad_put_nla(uint8_t *p, uint16_t type, const void *data, uint16_t dlen) {
    struct nlattr *a = (struct nlattr *)p;
    a->nla_len = (uint16_t)(4 + dlen);
    a->nla_type = type;
    memcpy(p + 4, data, dlen);
    uint16_t al = (uint16_t)((4 + dlen + 3) & ~3);
    for (uint16_t i = 4 + dlen; i < al; i++) p[i] = 0;
    return p + al;
}

static int ad_resolve_nl80211(int nl, uint32_t pid) {
    uint8_t req[128], rsp[2048];
    memset(req, 0, sizeof(req));
    struct nlmsghdr *nlh = (struct nlmsghdr *)req;
    struct genlmsghdr *gh = (struct genlmsghdr *)(req + 16);
    nlh->nlmsg_type = GENL_ID_CTRL; nlh->nlmsg_flags = NLM_F_REQUEST; nlh->nlmsg_seq = 1; nlh->nlmsg_pid = pid;
    gh->cmd = CTRL_CMD_GETFAMILY; gh->version = 1;
    uint8_t *p = ad_put_nla(req + 20, CTRL_ATTR_FAMILY_NAME, "nl80211", 8);
    nlh->nlmsg_len = (uint32_t)(p - req);
    struct sockaddr_nl dst; memset(&dst, 0, sizeof(dst)); dst.nl_family = AF_NETLINK;
    sendto(nl, req, nlh->nlmsg_len, 0, (struct sockaddr *)&dst, sizeof(dst));
    ssize_t n = recvfrom(nl, rsp, sizeof(rsp), 0, NULL, NULL);
    if (n < 20) return -1;
    uint8_t *cur = rsp + 20, *end = rsp + n;
    while (cur + 4 <= end) {
        struct nlattr *a = (struct nlattr *)cur;
        if (a->nla_len < 4) break;
        if (a->nla_type == CTRL_ATTR_FAMILY_ID && a->nla_len >= 6) return *(uint16_t *)(cur + 4);
        cur += (a->nla_len + 3) & ~3;
    }
    return -2;
}

/* ==================== 3. ODC CPIO + DVZip/Gzip Multi-File Streamer ==================== */
/* Format exact 76-byte POSIX ODC (070707) header + NUL-terminated name */
static int odc_format_hdr(uint8_t *out, const char *name, uint32_t fsize, uint32_t mode,
                          uint32_t ino, uint32_t nlink, uint32_t mtime) {
    int nlen = (int)strlen(name) + 1;
    int h = snprintf((char *)out, 80,
                     "070707%06o%06o%06o%06o%06o%06o%06o%011o%06o%011o",
                     0u, ino, mode, 0u, 0u, nlink, 0u, mtime, (unsigned)nlen, fsize);
    if (h != 76) return -1;
    memcpy(out + 76, name, (size_t)nlen);
    return 76 + nlen;
}

/* Compress one 64 KiB (or smaller) CPIO slice into a standard Apple DVZip zlib frame (iOS 13-26+):
 *   Always emits [u32 BE zlen][standard RFC 1950 zlib stream] (NO 0x80000000 high bit — prevents
 *   iOS 26 sharingd 2.14GB chunk-length sanity RST at Chunk #2 / 135 KB!). */
static size_t dvzip_frame_block(const uint8_t *raw, size_t rlen, uint8_t *out, size_t out_cap, int level) {
    if (out_cap < 4 + rlen + 64) return 0;
    unsigned long zlen = (unsigned long)(out_cap - 4);
    if (compress2(out + 4, &zlen, raw, (unsigned long)rlen, level) != 0) return 0;
    out[0] = (uint8_t)((zlen >> 24) & 0xff);
    out[1] = (uint8_t)((zlen >> 16) & 0xff);
    out[2] = (uint8_t)((zlen >> 8) & 0xff);
    out[3] = (uint8_t)(zlen & 0xff);
    return 4 + (size_t)zlen;
}

/* Compress one 64 KiB CPIO slice into a standalone RFC 1952 gzip member (legacy iOS < 13) */
static size_t gzip_member_block(const uint8_t *raw, size_t rlen, uint8_t *out, size_t out_cap, int level) {
    if (out_cap < 18 + rlen + 64) return 0;
    unsigned long zlen = (unsigned long)(out_cap - 18);
    if (compress2(out + 8, &zlen, raw, (unsigned long)rlen, level) != 0 || zlen < 6) return 0;
    /* out+8..out+8+zlen has [2B zlib hdr][raw deflate][4B adler32] -> overwrite first 10B with gzip hdr */
    static const uint8_t ghdr[10] = { 0x1f, 0x8b, 0x08, 0x00, 0,0,0,0, 0x00, 0x03 };
    memcpy(out, ghdr, 10);
    size_t def_len = (size_t)zlen - 6;
    uint32_t c = (uint32_t)crc32(0L, raw, (unsigned int)rlen);
    uint32_t sz = (uint32_t)rlen;
    uint8_t *tr = out + 10 + def_len;
    tr[0] = (uint8_t)(c & 0xff); tr[1] = (uint8_t)((c >> 8) & 0xff);
    tr[2] = (uint8_t)((c >> 16) & 0xff); tr[3] = (uint8_t)((c >> 24) & 0xff);
    tr[4] = (uint8_t)(sz & 0xff); tr[5] = (uint8_t)((sz >> 8) & 0xff);
    tr[6] = (uint8_t)((sz >> 16) & 0xff); tr[7] = (uint8_t)((sz >> 24) & 0xff);
    return 18 + def_len;
}

/* ==================== 4. Dynamic Multi-File /Discover & /Ask Binary Plists ==================== */
struct ad_send_item {
    int      photo_idx;
    char     filename[32];  /* e.g. "P4120001.JPG" */
    uint32_t file_size;
};

static size_t build_discover_plist(uint8_t *buf, size_t cap) {
    struct bp_enc e;
    bp_init(&e, buf, cap);
    int k0 = bp_ascii(&e, "DeviceSupportFlags");
    int v0 = bp_uint(&e, 111611);
    int root = bp_dict(&e, &k0, &v0, 1);
    return bp_finish(&e, root);
}

static size_t build_ask_plist(uint8_t *buf, size_t cap,
                              const char *transfer_id,
                              const struct ad_send_item *items, int nitems,
                              const uint8_t *icon_jp2, size_t icon_len) {
    struct bp_enc e;
    bp_init(&e, buf, cap);

    /* TransferID = {"id": transfer_id} */
    int k_id = bp_ascii(&e, "id");
    int v_id = bp_ascii(&e, transfer_id);
    int d_tid = bp_dict(&e, &k_id, &v_id, 1);

    /* TransferType = {"files": {}} */
    int d_empty = bp_dict(&e, NULL, NULL, 0);
    int k_files_t = bp_ascii(&e, "files");
    int d_ttype = bp_dict(&e, &k_files_t, &d_empty, 1);

    /* Shared keys/constants for Files[] entries */
    int k_fn   = bp_ascii(&e, "FileName");
    int k_ft   = bp_ascii(&e, "FileType");
    int k_fs   = bp_ascii(&e, "FileSize");
    int k_fbp  = bp_ascii(&e, "FileBomPath");
    int k_fdir = bp_ascii(&e, "FileIsDirectory");
    int k_fcmf = bp_ascii(&e, "ConvertMediaFormats");
    int v_jpg  = bp_ascii(&e, "public.jpeg");
    int v_false = bp_bool(&e, 0);

    int file_objs[64];
    int cnt = nitems > 64 ? 64 : nitems;
    for (int i = 0; i < cnt; i++) {
        char bom[48];
        snprintf(bom, sizeof(bom), "./%s", items[i].filename);
        int fk[6] = { k_fn, k_ft, k_fs, k_fbp, k_fdir, k_fcmf };
        int fv[6] = {
            bp_ascii(&e, items[i].filename),
            v_jpg,
            bp_uint(&e, items[i].file_size),
            bp_ascii(&e, bom),
            v_false,
            v_false,
        };
        file_objs[i] = bp_dict(&e, fk, fv, 6);
    }
    int a_files = bp_array(&e, file_objs, cnt);
    int a_items = bp_array(&e, NULL, 0);

    int rk[12], rv[12], rn = 0;
    rk[rn] = bp_ascii(&e, "TransferID");          rv[rn++] = d_tid;
    rk[rn] = bp_ascii(&e, "TransferType");        rv[rn++] = d_ttype;
    rk[rn] = bp_ascii(&e, "SenderID");            rv[rn++] = bp_ascii(&e, "0123456789ab");
    rk[rn] = bp_ascii(&e, "BundleID");            rv[rn++] = bp_ascii(&e, "com.apple.finder");
    rk[rn] = bp_ascii(&e, "SenderComputerName");  rv[rn++] = bp_ascii(&e, "OM-3");
    rk[rn] = bp_ascii(&e, "SenderModelName");     rv[rn++] = bp_ascii(&e, "MacBookPro18,3");
    rk[rn] = bp_ascii(&e, "Items");               rv[rn++] = a_items;
    rk[rn] = bp_ascii(&e, "Files");               rv[rn++] = a_files;
    rk[rn] = k_fcmf;                              rv[rn++] = v_false;
    if (icon_jp2 && icon_len > 32 && icon_len <= 57344) {
        rk[rn] = bp_ascii(&e, "FileIcon");
        rv[rn++] = bp_data(&e, icon_jp2, icon_len);
    }
    int root = bp_dict(&e, rk, rv, rn);
    return bp_finish(&e, root);
}

/* ==================== 5. Sliding-Window AWDL + TCP + TLS AirDrop Session ==================== */
static const uint8_t AWDL_BSSID[6] = {0x00, 0x25, 0x00, 0xff, 0x94, 0x73};
static const uint8_t AWDL_SNAP[8]  = {0xaa, 0xaa, 0x03, 0x00, 0x17, 0xf2, 0x08, 0x00};

struct __attribute__((packed)) awdl_election_v1_tlv {
    uint8_t type; uint16_t length;
    uint8_t flags; uint16_t id; uint8_t distancetop; uint8_t unknown;
    uint8_t top_master_addr[6];
    uint32_t top_master_metric;
    uint32_t self_metric;
    uint8_t pad[2];
};
struct __attribute__((packed)) awdl_election_v2_tlv {
    uint8_t type; uint16_t length;
    uint8_t master_addr[6];
    uint8_t sync_addr[6];
    uint32_t master_counter;
    uint32_t distance_to_master;
    uint32_t master_metric;
    uint32_t self_metric;
    uint32_t unknown;
    uint32_t reserved;
    uint32_t self_counter;
};
struct __attribute__((packed)) awdl_service_params_tlv {
    uint8_t type; uint16_t length;
    uint8_t unknown[3]; uint16_t sui; uint32_t bitmask;
};
struct __attribute__((packed)) awdl_ht_caps_tlv {
    uint8_t type; uint16_t length;
    uint16_t unknown; uint16_t ht_capabilities; uint8_t ampdu_params; uint8_t rx_mcs; uint16_t unknown2;
};
struct __attribute__((packed)) awdl_data_path_tlv {
    uint8_t type; uint16_t length;
    uint16_t flags; char country_code[3]; uint16_t social_channels;
    uint8_t awdl_addr[6]; uint16_t ext_flags;
};
struct __attribute__((packed)) awdl_version_tlv {
    uint8_t type; uint16_t length;
    uint8_t version; uint8_t devclass;
};

#define AD_MAX_PEERS 5

/* Transfer status callback into UI */
enum ad_stage {
    AD_ST_WAKE     = 1, /* Waking nearby Apple devices via BLE + AWDL */
    AD_ST_PICK     = 2, /* Interactive Multi-Device Picker (live-updating!) */
    AD_ST_CONNECT  = 3, /* Connecting TLS 1.2 */
    AD_ST_ASKING   = 4, /* Waiting for user to tap Accept on chosen device */
    AD_ST_UPLOAD   = 5, /* Streaming photos */
    AD_ST_DONE     = 6, /* Success! */
    AD_ST_DECLINED = 7, /* User tapped Decline */
    AD_ST_ERR      = 8, /* Error / timeout / cancelled */
};

struct ad_peer_info {
    char    name[96];
    uint8_t devclass;     /* 0x02 = iOS/iPadOS, 0x01 = macOS */
    uint8_t mac_tail[2];
};

struct ad_progress {
    enum ad_stage stage;
    char     peer_name[96];
    uint8_t  peer_awdl_ver;
    uint8_t  slow_hint, shown_hints; /* UI only. Uses padding before peer_count. */
    int      peer_count;
    int      peer_sel;
    struct ad_peer_info peers[AD_MAX_PEERS];
    int      cur_file;      /* 1..total_files */
    int      total_files;
    char     cur_name[32];
    uint64_t bytes_sent;
    uint64_t bytes_total;
    uint32_t kbps, avg_kbps, countdown46;
    char     detail[96];
    char     error_summary[64];
};

typedef int (*ad_ui_cb_t)(const struct ad_progress *prog, void *ud);
/* Prepare file[photo_idx] in SD buffer (keeping AWDL alive!) and copy [off..off+len) slices on demand */
typedef int (*ad_prep_file_cb_t)(int photo_idx, uint32_t *out_size, void *ud);
typedef int (*ad_read_slice_cb_t)(uint32_t offset, uint8_t *dst, uint32_t len, void *ud);

#define AD_TCP_MSS       1100
_Static_assert(MAX43 + 100 <= 1460 && MAX43 + 100 + 4 + 16 <= 1518, "TCP segment exceeds CMD 409 limit");
#define AD_TCP_WND_CAP   65536

struct ad_peer_cand {
    uint8_t  mac[6];
    uint8_t  ip6[16];
    uint8_t  ver, dc;
    uint16_t dport;
    int      adopted;
    int      probed;       /* 0=pending/retrying, 1=valid AirDrop receiver */
    int      probe_tries;
    long     first_adopt_ms;
    long     last_seen_ms;
    long     next_probe_ms;
    char     name[96];
    struct ad9_lead lead;
};

struct stage60 {
    unsigned copied,used,partial,hits,misses,errors,calls,max_us,spent_us;
    unsigned checked_at,backoff,overruns;
};

struct ad_net_ctx {
    struct start27 boot27;
    int (*prefetch60)(void *);
    void *prefetch_arg60;
    struct stage60 stage60;
    unsigned af60[3]; /* pre-upload, upload, rejected locally */
    int pfd, nl, fam, ifidx;
    uint32_t pid;
    uint8_t my_mac[6], peer_mac[6], my_ip6[16], peer_ip6[16];
    uint16_t seq, sport, dport;
    int peer_adopted;
    uint8_t peer_ver, peer_dc;
    struct ad_peer_cand cands[AD_MAX_PEERS];
    int cand_count;
    int picked_slot;
    int wl_mbps;
    int pkts_since_rx;
    int awake_rto_streak;
    uint32_t avg_kbps;
    unsigned icon_bytes;
    int warm_peers;
    uint32_t m3_fast_ok;
    uint32_t m3_fast_drop;
    int bg_disc_ok;
    struct ad21_ring before21;
    unsigned share_start20;
    long bg_last_mdns_ms;
    int bg_mdns_qu;
    uint16_t bg_port_seq;
    uint32_t fixed_metric, fixed_ctr;
    long fixed_ctr_t0;
    uint8_t last_af[1300];
    int last_af_len;
    uint64_t last_af_rx_us;
    long last_live_af_ms;
    long peer_awake_ms;
    long win_t0_ms;
    int  ucast_wake_flag;
    int  fifo_backpress;
    long last_psf_tx;
    int aw_step;
    int live_af_flag;
    int live_af_rx, rx_ns_cnt, rx_tcp_cnt, ucast_rx, mdns_rx;
    int disc_att, disc_syn_ok, disc_tls_ok, disc_http_st;
    int c2_syn_ok, c2_tls_ok, ask_http_st, up_http_st, last_rc;
    /* TCP NewReno + Auto-Rate Fallback (ARF) sliding window state */
    uint32_t tcp_seq, tcp_ack, peer_acked, unack_base, recover_seq;
    uint8_t  unack_buf[AD_TCP_WND_CAP];
    int      unack_len;
    long     last_ack_ms, last_retx_ms;
    int      dup_acks, in_recovery;
    int      rate_idx, max_rate_idx, clean_acks;
    int      rate_fails[5];
    uint32_t data_rspec;
    int      data_pace_us;
    const char *rate_label;
    uint32_t tier_rspec[4];
    const char *tier_lbl[4];
    int      tier_pace[4];
    int      cur_tier;
    int      loss_streak;
    long ask_started_ms;
    int connect_ms, ask_send_ms, ask_ack_ms;
    int pre_upload_retx;
    /* Segment counts. Wake and timeout counters cover upload only. Partial
     * ACKs cover the whole transfer, so rx - partial matches the older log. */
    unsigned queued_wake_retx, immediate_wake_retx, partial_retx, timeout_retx;
    int      batch_cap;
    int      retx_cnt;
    uint32_t peak_kbps;
    int      consec_rtos;
    int      upload_ack_seen;
    int      peer_closed;
    uint64_t upload_acked_bytes;
    long     upload_t0_ms;
    uint64_t rate_win_bytes;
    long     rate_win_ms;
    uint32_t live_kbps;
    /* TLS */
    SSL_CTX *ssl_ctx;
    SSL *ssl;
    BIO *rbio, *wbio;
    /* HTTP RX */
    uint8_t rx_http[8192];
    int rx_http_len;
    /* NL80211 scratch space. CMD 409 carries one complete frame per request. */
    uint8_t nl_req[8192], nl_rsp[2048], nl_vdata[7800], tx_wrap[7600];
    int tx_ok, tx_err;
    unsigned enabled37;
    struct radio37 radio;
    struct ad_diag5 diag;
};

static uint16_t ad_ipv6_cksum(const uint8_t src[16], const uint8_t dst[16], uint8_t proto, const uint8_t *pl, int len) {
    uint32_t sum = 0;
    for (int i = 0; i < 16; i += 2) sum += (uint32_t)((src[i] << 8) | src[i+1]);
    for (int i = 0; i < 16; i += 2) sum += (uint32_t)((dst[i] << 8) | dst[i+1]);
    sum += (uint32_t)len + (uint32_t)proto;
    for (int i = 0; i + 1 < len; i += 2) sum += (uint32_t)((pl[i] << 8) | pl[i+1]);
    if (len & 1) sum += (uint32_t)(pl[len-1] << 8);
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    uint16_t r = (uint16_t)(~sum);
    if (proto == 17 && r == 0) r = 0xFFFF;
    return r;
}

static void ad_mac_to_ip6(const uint8_t mac[6], uint8_t ip6[16]) {
    memset(ip6, 0, 16);
    ip6[0] = 0xfe; ip6[1] = 0x80;
    ip6[8] = mac[0] ^ 0x02; ip6[9] = mac[1]; ip6[10] = mac[2];
    ip6[11] = 0xff; ip6[12] = 0xfe;
    ip6[13] = mac[3]; ip6[14] = mac[4]; ip6[15] = mac[5];
}

static struct ad_peer_cand *ad_find_or_add_cand(struct ad_net_ctx *n, const uint8_t mac[6]) {
    for (int i = 0; i < n->cand_count; i++)
        if (memcmp(n->cands[i].mac, mac, 6) == 0) return &n->cands[i];
    if (n->cand_count >= AD_MAX_PEERS) return NULL;
    struct ad_peer_cand *c = &n->cands[n->cand_count++];
    memset(c, 0, sizeof(*c));
    memcpy(c->mac, mac, 6);
    ad_mac_to_ip6(mac, c->ip6);
    c->ver = 0x40;
    c->dc  = 0x02;
    return c;
}

static int ad_nex_dcmd(struct ad_net_ctx *n, uint32_t cmd, int set, void *buf, int len) {
    struct nlmsghdr *nlh = (struct nlmsghdr *)n->nl_req;
    struct genlmsghdr *gh = (struct genlmsghdr *)(n->nl_req + 16);
    memset(n->nl_req, 0, 20);
    nlh->nlmsg_type = (uint16_t)n->fam;
    nlh->nlmsg_flags = NLM_F_REQUEST | NLM_F_ACK;
    nlh->nlmsg_seq = cmd; nlh->nlmsg_pid = n->pid;
    gh->cmd = NL80211_CMD_VENDOR; gh->version = 1;
    uint32_t oui = 0x001018u, subcmd = 1u;
    struct brcmf_vndr_dcmd_hdr *h = (struct brcmf_vndr_dcmd_hdr *)n->nl_vdata;
    h->cmd = cmd; h->len = len; h->offset = sizeof(*h); h->set = (uint32_t)set; h->magic = 0;
    memcpy(n->nl_vdata + sizeof(*h), buf, (size_t)len);
    uint8_t *p = n->nl_req + 20;
    p = ad_put_nla(p, NL80211_ATTR_IFINDEX, &n->ifidx, 4);
    p = ad_put_nla(p, NL80211_ATTR_VENDOR_ID, &oui, 4);
    p = ad_put_nla(p, NL80211_ATTR_VENDOR_SUBCMD, &subcmd, 4);
    p = ad_put_nla(p, NL80211_ATTR_VENDOR_DATA, n->nl_vdata, (uint16_t)(sizeof(*h) + len));
    nlh->nlmsg_len = (uint32_t)(p - n->nl_req);
    struct sockaddr_nl dst; memset(&dst, 0, sizeof(dst)); dst.nl_family = AF_NETLINK;
    struct pace48 *split=&n->radio.pace48; /* time49 */
    if(split->timing)split->begin_us=(unsigned)ad_now_us(); /* time49 */
    if (sendto(n->nl, n->nl_req, nlh->nlmsg_len, 0, (struct sockaddr *)&dst, sizeof(dst)) < 0) return -1;
    if(split->timing)split->kernel_us=(unsigned)ad_now_us()-split->begin_us; /* time49 */
    int got = 0;
    for (int tries = 0; tries < 3; tries++) {
        ssize_t r = recvfrom(n->nl, n->nl_rsp, sizeof(n->nl_rsp), 0, NULL, NULL);
        if (r < 20) {
            if (cmd == 409 && n->upload_t0_ms) n->diag.cmd_short++;
            if (cmd == 409 && n->upload_t0_ms) n->diag.joint.audit.watch.cmd_short++; /* D25 */
            break;
        }
        struct nlmsghdr *rh = (struct nlmsghdr *)n->nl_rsp;
        if (rh->nlmsg_type == NLMSG_ERROR) {
            int err = *(int *)(n->nl_rsp + 16);
            if (err != 0) return err;
            break;
        }
        uint8_t *cur = n->nl_rsp + 20, *end = n->nl_rsp + r;
        while (cur + 4 <= end) {
            struct nlattr *a = (struct nlattr *)cur;
            if (a->nla_len < 4) break;
            if ((a->nla_type & 0x3fff) == NL80211_ATTR_VENDOR_DATA) {
                uint8_t *vp = cur + 4; int vlen = a->nla_len - 4;
                if (vlen >= 4) {
                    struct nlattr *na = (struct nlattr *)vp;
                    if ((na->nla_type & 0x3fff) == 2 && na->nla_len >= 4 && na->nla_len <= vlen) { vp += 4; vlen = na->nla_len - 4; }
                }
                if (vlen > len) vlen = len;
                memcpy(buf, vp, (size_t)vlen);
                got = vlen;
            }
            cur += (a->nla_len + 3) & ~3;
        }
    }
    return got;
}

#include "stats/radio.h"

/* CMD 409 is the only path for synchronization, control and retransmission.
 * Never poll recursively while an outgoing TCP sequence is being committed. */
static int ad_inject_rate(struct ad_net_ctx *n, const uint8_t *frame, int flen, uint8_t rspec_byte, int retry_on_full) {
    if (flen < AD_MIN_FRAME || flen > AD_MAX_FRAME) return -1;
    uint8_t rsp = rspec_byte ? rspec_byte : 0x0cu;
    uint32_t word0 = 3u | ((uint32_t)rsp << 16);
    for (int att = 0; ; att++) {
        *(uint32_t *)n->tx_wrap = word0;
        memcpy(n->tx_wrap + 4, frame, (size_t)flen);
        uint64_t t = n->upload_t0_ms ? ad_now_us() : 0;
        struct pace48 *split=&n->radio.pace48; /* time49 */
        split->timing=t && (split->active || n->diag.joint.audit.watch.sync50.boosted) && !att && rsp==0x48 && flen==100+MAX43; /* time49 */
        int rc = ad_nex_dcmd(n, 409, 1, n->tx_wrap, 4 + flen);
        if (t) {
            unsigned dt = (unsigned)(ad_now_us() - t);
            struct d25_log *watch=&n->diag.joint.audit.watch; /* D25 */
            if (!att) watch->cmd_at=d25_us(t,(unsigned)n->upload_t0_ms); /* D25 */
            if(split->timing && rc>=0){ /* time49 */
                struct cycle48 *c=&split->cur; /* time49 */
                c->samples++;c->slow+=dt>=1000;c->total_us+=dt; /* time49 */
                c->prep_us+=split->begin_us-(unsigned)t;c->send_us+=split->kernel_us; /* time49 */
            } /* time49 */
            split->timing=0; /* time49 */
            if (watch->cmd_max<dt)watch->cmd_max=dt; /* D25 */
            if (att)watch->cmd_retry++; /* D25 */
            if (rc<0)watch->cmd_reject++; /* D25 */
            n->diag.cmd_n++;
            n->diag.cmd_us += dt;
            n->radio.live[CMD38]+=inside38(&n->radio,d25_us(t,(unsigned)n->upload_t0_ms),dt);
            if (n->diag.cmd_max_us < dt) n->diag.cmd_max_us = dt;
            if (dt >= 5000) n->diag.cmd_slow++;
        }
        if (rc >= 0) {
            n->tx_ok++;
            return 0;
        }
        if (!retry_on_full || att >= 4) {
            n->tx_err++;
            return rc;
        }
        n->fifo_backpress++;
        usleep(2000);
    }
}

#include "policy/epoch.h"
#include "policy/retry.h"
#include "policy/rate.h"
#include "policy/guard.h"
#include "policy/segment_origin.h"

static int ad_inject_ex(struct ad_net_ctx *n, const uint8_t *frame, int flen, int retry_on_full) {
    return ad_inject_rate(n, frame, flen, 0x0cu, retry_on_full);
}

static int ad_inject(struct ad_net_ctx *n, const uint8_t *frame, int flen) {
    return ad_inject_rate(n, frame, flen, 0x0cu, 0);
}

static void ad_write_ch6_chanseq(uint8_t *p,unsigned mask) {
    p[0] = 15; p[1] = 3; p[2] = 0; p[3] = 3; p[4] = 0xff; p[5] = 0xff;
    for (unsigned i=0;i<16;i++){
        int present=bit47(mask,i);
        p[6+2*i]=present?6:0;p[7+2*i]=present?81:0;
    }
}

static inline void t26_le(uint8_t *b,unsigned v){b[0]=(uint8_t)v;b[1]=(uint8_t)(v>>8);}
static int ad_build_af(struct ad_net_ctx *n, uint8_t *dst, const uint8_t *src, int len, uint8_t subtype, uint64_t src_rx_us) {
    if (len < 44) return 0;
    unsigned mask60=advert60(&n->diag.joint.audit.maps);
    memcpy(dst, src, 40);
    memcpy(dst + 10, n->my_mac, 6);
    uint16_t s = n->seq++;
    dst[22] = (uint8_t)((s & 0x0f) << 4);
    dst[23] = (uint8_t)((s >> 4) & 0xff);
    dst[30] = subtype;
    /* Keep Master TSF strictly monotonic to microsecond accuracy (prevents 220ms backwards TSF jumps!) */
    uint32_t dt_us = (src_rx_us > 0) ? (uint32_t)(ad_now_us() - src_rx_us) : 0u;
    if (dt_us > 500000u) dt_us = 500000u;
    uint32_t phy_tx, tgt_tx;
    memcpy(&phy_tx, dst + 32, 4); memcpy(&tgt_tx, dst + 36, 4);
    phy_tx += dt_us + 450u; tgt_tx += dt_us + 450u;
    memcpy(dst + 32, &phy_tx, 4); memcpy(dst + 36, &tgt_tx, 4);

    uint8_t peer_ver = 0x40, peer_dc = 0x02;
    const uint8_t *src_mac = src + 10;
    for (int p2 = 40; p2 + 3 <= len; ) {
        uint8_t t2 = src[p2];
        uint16_t l2 = (uint16_t)(src[p2+1] | (src[p2+2] << 8));
        if (p2 + 3 + l2 > len) break;
        if (t2 == 0x15 && l2 >= 2) { peer_ver = src[p2+3]; peer_dc = src[p2+4]; }
        p2 += 3 + l2;
    }

    uint8_t *out = dst + 40;
    uint32_t peer_metric = 500, peer_counter = 0;
    for (int pos = 40; pos + 3 <= len; ) {
        uint8_t t = src[pos];
        uint16_t tlen = (uint16_t)(src[pos+1] | (src[pos+2] << 8));
        if (pos + 3 + tlen > len) break;
        if (t == 0x04 && tlen >= 33) {
            out[0] = 0x04; out[1] = 73; out[2] = 0;
            memcpy(out + 3, src + pos + 3, 33);
            out[3 + 0] = 6; out[3 + 3] = 6;
            /* Authorize up to 16 extended unicast AWs on Ch 6 while More Data (0x20) is set! */
            out[3 + 17] = 3; out[3 + 18] = 3; out[3 + 19] = 16; out[3 + 20] = 3;
            memcpy(out + 3 + 21, n->my_mac, 6);
            out[3 + 27] = 4;
            ad_write_ch6_chanseq(out + 3 + 33,mask60);
            out[3 + 71] = 0; out[3 + 72] = 0;
            out += 3 + 73;
        } else if (t == 0x18 && tlen >= 40) {
            const struct awdl_election_v2_tlv *pe = (const struct awdl_election_v2_tlv *)(src + pos);
            peer_counter = pe->master_counter > pe->self_counter ? pe->master_counter : pe->self_counter;
            peer_metric  = pe->master_metric > pe->self_metric ? pe->master_metric : pe->self_metric;
            if (memcmp(pe->master_addr, n->my_mac, 6) == 0) {
                struct ad_peer_cand *c = ad_find_or_add_cand(n, src_mac);
                if (c) {
                    long ams = ad_now_ms();
                    c->ver = peer_ver;
                    c->dc  = peer_dc;
                    c->last_seen_ms = ams;
                    if (!c->adopted) {
                        c->adopted = 1;
                        c->first_adopt_ms = ams;
                    }
                }
                if (!n->peer_adopted) {
                    memcpy(n->peer_mac, src_mac, 6);
                    ad_mac_to_ip6(n->peer_mac, n->peer_ip6);
                    n->peer_ver = peer_ver;
                    n->peer_dc  = peer_dc;
                    n->peer_adopted = 1;
                }
            }
        }
        pos += 3 + tlen;
    }
    long cur_ms = ad_now_ms();
    if (n->fixed_metric == 0 || peer_metric + 1000 > n->fixed_metric)
        n->fixed_metric = (peer_metric > 1000 ? peer_metric : 1000) + 5000;
    uint32_t cur_ctr = n->fixed_ctr + (uint32_t)((cur_ms - n->fixed_ctr_t0) / 3140L);
    if (n->fixed_ctr == 0 || peer_counter + 5 > cur_ctr) {
        n->fixed_ctr = peer_counter + 20;
        n->fixed_ctr_t0 = cur_ms;
        cur_ctr = n->fixed_ctr;
    }

    out[0] = 0x12; out[1] = 41; out[2] = 0;
    ad_write_ch6_chanseq(out + 3,mask60);
    out[3+38] = out[3+39] = out[3+40] = 0;
    out += 3 + 41;

    struct awdl_election_v1_tlv e1; memset(&e1, 0, sizeof(e1));
    e1.type = 0x05; e1.length = sizeof(e1) - 3;
    memcpy(e1.top_master_addr, n->my_mac, 6);
    e1.top_master_metric = e1.self_metric = n->fixed_metric;
    memcpy(out, &e1, sizeof(e1)); out += sizeof(e1);

    struct awdl_election_v2_tlv e2; memset(&e2, 0, sizeof(e2));
    e2.type = 0x18; e2.length = sizeof(e2) - 3;
    memcpy(e2.master_addr, n->my_mac, 6);
    memcpy(e2.sync_addr, n->my_mac, 6);
    e2.master_counter = e2.self_counter = cur_ctr;
    e2.master_metric = e2.self_metric = n->fixed_metric;
    memcpy(out, &e2, sizeof(e2)); out += sizeof(e2);

    struct awdl_service_params_tlv sp; memset(&sp, 0, sizeof(sp));
    sp.type = 0x06; sp.length = sizeof(sp) - 3;
    memcpy(out, &sp, sizeof(sp)); out += sizeof(sp);

    if (subtype == 3) {
        struct awdl_ht_caps_tlv ht; memset(&ht, 0, sizeof(ht));
        ht.type = 0x07; ht.length = sizeof(ht) - 3;
        ht.ht_capabilities = 0x11ce; ht.ampdu_params = 0x1b; ht.rx_mcs = 0xff;
        memcpy(out, &ht, sizeof(ht)); out += sizeof(ht);
        static const uint8_t arpa[10] = { 0x10, 7, 0, 3, 3, 'o', 'm', '3', 0xc0, 0x0c };
        memcpy(out, arpa, sizeof(arpa)); out += sizeof(arpa);
    }

    struct awdl_data_path_tlv dp; memset(&dp, 0, sizeof(dp));
    dp.type = 0x0c; dp.length = sizeof(dp) - 3;
    dp.flags = 0x8f04; dp.country_code[0] = 'X'; dp.country_code[1] = '0'; dp.social_channels = 0x0001;
    memcpy(dp.awdl_addr, n->my_mac, 6);
    {
        dp.flags|=1;dp.length+=8;
        memcpy(out,&dp,10);memset(out+10,0,6);t26_le(out+16,6);
        memcpy(out+18,dp.awdl_addr,6);t26_le(out+24,0);out+=26;
    }

    uint8_t st[9]; st[0] = 0x14; st[1] = 6; st[2] = 0;
    memcpy(st + 3, n->my_mac, 6);
    memcpy(out, st, sizeof(st)); out += sizeof(st);

    struct awdl_version_tlv ver = { 0x15, 2, peer_ver, 0x01 };
    memcpy(out, &ver, sizeof(ver)); out += sizeof(ver);
    return (int)(out - dst);
}

static inline void posted60(struct ad_net_ctx *n,int rc){
    n->af60[rc<0?2:!!n->upload_t0_ms]++;
    if(rc>=0 && n->diag.joint.audit.maps.widen)n->diag.joint.audit.maps.wide_sent=1;
}

/* Format one 24-byte non-QoS 802.11 Data (fc=0x0800, 100% compatible with CYW43439 hwrs_scb!) TCP frame */
static int ad_build_tcp_frame(struct ad_net_ctx *n, uint8_t *out, uint32_t seq_val,
                              uint8_t flags, const uint8_t *pl, int plen, int more_data) {
    int opt_len = (flags & 0x02) ? (n->diag.joint.audit.watch.sack.offer ? 8 : 4) : 0;
    int tcp_len = 20 + opt_len + plen;
    int total = 24 + 16 + 40 + tcp_len; /* CRITICAL: 24B 0x08 hdr matches CYW43439 non-WME hwrs_scb! */
    if (total > 1460) return 0;
    memset(out, 0, 80);
    uint16_t s = n->seq++;
    out[0] = 0x08; out[1] = more_data ? 0x20 : 0x00;
    memcpy(out + 4, n->peer_mac, 6);
    memcpy(out + 10, n->my_mac, 6);
    memcpy(out + 16, AWDL_BSSID, 6);
    out[22] = (uint8_t)((s & 0x0f) << 4); out[23] = (uint8_t)((s >> 4) & 0xff);
    memcpy(out + 24, AWDL_SNAP, 8);
    out[32] = 0x03; out[33] = 0x04;
    out[34] = (uint8_t)(s & 0xff); out[35] = (uint8_t)((s >> 8) & 0xff);
    out[38] = 0x86; out[39] = 0xdd;
    uint8_t *ip6 = out + 40;
    ip6[0] = 0x60;
    ip6[4] = (uint8_t)(tcp_len >> 8); ip6[5] = (uint8_t)(tcp_len & 0xff);
    ip6[6] = 6; ip6[7] = 64;
    memcpy(ip6 + 8, n->my_ip6, 16); memcpy(ip6 + 24, n->peer_ip6, 16);
    uint8_t *tcp = ip6 + 40;
    memset(tcp, 0, (size_t)(20 + opt_len));
    tcp[0] = (uint8_t)(n->sport >> 8); tcp[1] = (uint8_t)(n->sport & 0xff);
    tcp[2] = (uint8_t)(n->dport >> 8); tcp[3] = (uint8_t)(n->dport & 0xff);
    uint32_t seq_be = htonl(seq_val), ack_be = htonl(n->tcp_ack);
    memcpy(tcp + 4, &seq_be, 4); memcpy(tcp + 8, &ack_be, 4);
    tcp[12] = (uint8_t)(((20 + opt_len) / 4) << 4);
    tcp[13] = flags;
    tcp[14] = 0xff; tcp[15] = 0xff;
    if (opt_len) {
        tcp[20] = 2; tcp[21] = 4;
        tcp[22] = (uint8_t)(AD_TCP_MSS >> 8); tcp[23] = (uint8_t)(AD_TCP_MSS & 0xff);
        if(opt_len==8){tcp[24]=1;tcp[25]=1;tcp[26]=4;tcp[27]=2;}
    }
    if (plen > 0) memcpy(tcp + 20 + opt_len, pl, (size_t)plen);
    uint16_t ck = ad_ipv6_cksum(n->my_ip6, n->peer_ip6, 6, tcp, tcp_len);
    tcp[16] = (uint8_t)(ck >> 8); tcp[17] = (uint8_t)(ck & 0xff);
    return total;
}

static void ad_send_tcp_raw(struct ad_net_ctx *n, uint32_t seq_val, uint8_t flags, const uint8_t *pl, int plen) {
    uint8_t out[1480];
    int more_data = (plen > 0) && ((n->wbio && BIO_pending(n->wbio) > 0) || n->unack_len > AD_TCP_MSS);
    int total = ad_build_tcp_frame(n, out, seq_val, flags, pl, plen, more_data);
    if (total <= 0) return;
    uint8_t rsp = (n->upload_t0_ms > 0 && plen > 0 && n->data_rspec > 0x0cu) ? (uint8_t)n->data_rspec : 0x0cu;
    if (n->upload_t0_ms > 0 && plen > 0) {
        n->pkts_since_rx++;
        n->diag.new_segs++;
        struct phase50 *sync=&n->diag.joint.audit.watch.sync50;
        rsp=rate37(n,rsp);
        sync->boosted=rsp==0x30 && sync->requested && plen==MAX43 &&
            offer50(n,d25_us(ad_now_us(),(unsigned)n->upload_t0_ms));
        if(sync->boosted)rsp=0x48;
        sync->requested=0;
        if ((unsigned)n->unack_len > n->diag.peak) n->diag.peak = (unsigned)n->unack_len;
    }
    uint64_t cmd_before=n->diag.cmd_us;
    int submit=ad_inject_rate(n,out,total,rsp,1);
    if(n->upload_t0_ms && plen>0){
        unsigned dt=(unsigned)(n->diag.cmd_us-cmd_before);
        struct pace48 *p48=&n->radio.pace48;
        p48->cost=dt;
        p48->eligible=!submit && rsp==0x48 && plen==MAX43 && !n->in_recovery &&
                      !n->ucast_wake_flag && n->upload_ack_seen && n->pkts_since_rx<8;
        data39(n,R12_N,submit,dt);
        struct d25_log *trace=&n->diag.joint.audit.watch;
        fresh47(trace,seq_val,(unsigned)plen,path50(n,rsp,(unsigned)plen,dt,submit));
        if(!submit)origin60(&n->diag.joint.audit,seq_val,(unsigned)plen);
        struct sizes43 *size=&n->radio.sizes;
        size->commands++;size->usec+=dt;
        size->tiny+=plen<256;
        size->full+=(unsigned)plen==segment43(&n->radio,JOIN43);
    }
    if(n->upload_t0_ms && plen>0)n->diag.obs.new_us+=n->diag.cmd_us-cmd_before;
    if(n->upload_t0_ms && plen>0)d25_send(&n->diag.joint.audit.watch,(unsigned)plen,0,0,(unsigned)(n->diag.cmd_us-cmd_before)); /* D25 */
    if (submit == 0 && n->upload_t0_ms && plen > 0)
        ad7_tx(&n->diag.edge, ad_now_ms());
}

/* A hole can survive a change of policy. Retain the exact range of
 * outstanding long segments. A partial ACK only retires its prefix. */
static unsigned range43(struct ad_net_ctx *n,unsigned off,int sending){
    if(!n->upload_t0_ms){
        unsigned nleft=(unsigned)n->unack_len-off;
        return nleft<AD_TCP_MSS?nleft:AD_TCP_MSS;
    }
    struct radio37 *x=&n->radio;
    unsigned at=n->unack_base+off,left=(unsigned)n->unack_len-off;
    unsigned limit=segment43(x,BASE43);
    if(left<limit)limit=left;
    for(unsigned i=0;i<32 && i<x->cursor;i++){
        unsigned k=(x->cursor-1-i)%32,start=x->large[k].seq,len=x->large[k].len;
        unsigned part=at-start;
        if(part<len){
            unsigned span=len-part<left?len-part:left;
            /* Retry at the original length once, then split a persistent
             * long hole without changing retry timing, rate or burst count. */
            if(span>AD_TCP_MSS){
                if(x->repeat43&(1u<<k)){
                    if(sending)x->small_repairs++;
                    return AD_TCP_MSS;
                }
                if(sending)x->repeat43|=1u<<k;
            }
            return span;
        }
        if(start-at<limit)limit=start-at;
    }
    return limit;
}
static unsigned repair43(struct ad_net_ctx *n,unsigned off){
    return range43(n,off,0);
}
static int ad_send_tcp_retx_tagged(struct ad_net_ctx *n, uint32_t off, unsigned why) {
    if ((int)off >= n->unack_len) return -1;
    int rc = -1;
    int c = (int)range43(n,off,1);
    uint8_t out[1480];
    int total = ad_build_tcp_frame(n, out, n->unack_base + off, 0x18, n->unack_buf + off, c, 1);
    if (total > 0) {
        n->retx_cnt++;
        unsigned early=n->upload_t0_ms && n->diag.edge.ordinal &&
            ad7_age(&n->diag.edge, ad_now_ms()) <= 120;
        if(early)n->diag.edge.r.early_retx++;
        struct ad12_stats *x=&n->diag.obs;
        uint64_t before=n->diag.cmd_us;
        uint64_t mt=x->enabled?ad12_clock(CLOCK_MONOTONIC):0;
        uint64_t rt=x->enabled?ad12_clock(CLOCK_REALTIME):0;
        rc=ad_inject_ex(n, out, total, 1);
        if(n->upload_t0_ms){
            data39(n,why,rc,(unsigned)(n->diag.cmd_us-before));
            if(!rc)retried60(&n->diag.joint.audit.flow,n->unack_base+off,(unsigned)c);
            x->retry_us+=n->diag.cmd_us-before;
            n->radio.live[REPAIR38]+=inside38(&n->radio,n->diag.joint.audit.watch.cmd_at,(unsigned)(n->diag.cmd_us-before));
            d25_send(&n->diag.joint.audit.watch,(unsigned)c,1,why,(unsigned)(n->diag.cmd_us-before)); /* D25 */
            unsigned used32=x->used;
            ad12_sent(x,n->diag.edge.ordinal,early,why,n->unack_base+off,c,mt,rt,rc);
            struct d25_log *log32=&n->diag.joint.audit.watch;
            unsigned cls=why==R12_IMM?0:why==R12_QUEUE?1:why<=R12_IDLE?2:3;
            unsigned full=retry32(&log32->sack,cls,n->unack_base+off,(unsigned)c,!off,rc);
            unsigned five48=repair47(log32,n->unack_base+off,why,full,(unsigned)c<AD_TCP_MSS,rc);
            if(x->used>used32){x->list[used32].fully32=full;x->list[used32].five48=five48;}
            struct trial33 *obs33=&log32->t33;
            unsigned tag33=(obs33->sending==1 && why==R12_FAST3)?D33_EARLY:why;
            if(!rc)sent33(obs33,n->unack_base+off,(unsigned)c,tag33,log32->cmd_at,rt);
            else if(tag33==D33_EARLY){obs33->fail++;obs33->stop=2;}
            if(x->used>used32)x->list[used32].early33=tag33==D33_EARLY;
            unsigned pos32=log32->cmd_at-log32->start;
            if(!rc && log32->armed && log32->valid && pos32<D25_PERIOD &&
               log32->cmd_at-log32->last<=D25_STALE){
                unsigned k=d25_kind(log32->mask,pos32);
                if(k<2){log32->live.w[k].s32.sent++;log32->live.w[k].s32.full+=full;}
            }
        }
    }
    n->last_retx_ms = ad_now_ms();
    return rc;
}

/* Keep the existing direct fixture entry point. Production calls carry a reason. */
static inline void ad_send_tcp_retx_one(struct ad_net_ctx *n,uint32_t off) {
    ad_send_tcp_retx_tagged(n,off,R12_PART);
}

static void ad_send_tcp_seg(struct ad_net_ctx *n, uint8_t flags, const uint8_t *pl, int plen) {
    if (plen > 0) {
        if (n->unack_len == 0) {
            n->unack_base = n->tcp_seq;
            n->last_ack_ms = ad_now_ms();
            /* The synchronous uploader consumes a pending wake at the next tick,
             * even when the previous batch was fully acknowledged. */
            if (!n->upload_t0_ms) n->ucast_wake_flag = 0;
        }
        if (n->unack_len + plen <= AD_TCP_WND_CAP) {
            if(plen>AD_TCP_MSS && n->upload_t0_ms){
                unsigned k=n->radio.cursor++%32;
                n->radio.repeat43&=~(1u<<k);
                n->radio.large[k].seq=n->tcp_seq;
                n->radio.large[k].len=(unsigned)plen;
            }
            memcpy(n->unack_buf + n->unack_len, pl, (size_t)plen);
            n->unack_len += plen;
        }
    }
    ad_send_tcp_raw(n, n->tcp_seq, flags, pl, plen);
    if (flags & 0x02) n->tcp_seq += 1;
    if (flags & 0x01) n->tcp_seq += 1;
    if (plen > 0) n->tcp_seq += (uint32_t)plen;
}

/* Smooth 1-notch OFDM rate step-down: 24M (0x30) -> 18M (0x24) -> 12M (0x18) -> 6M (0x0c) in 0us! */
static void ad_step_down_rate(struct ad_net_ctx *n) {
    if (n->data_rspec >= 0x30u)      { n->data_rspec = 0x24u; n->wl_mbps = 18; n->rate_label = "18M"; }
    else if (n->data_rspec >= 0x24u) { n->data_rspec = 0x18u; n->wl_mbps = 12; n->rate_label = "12M"; }
    else                             { n->data_rspec = 0x0cu; n->wl_mbps = 6;  n->rate_label = "6M"; }
    n->loss_streak = 0;
    n->awake_rto_streak = 0;
    n->clean_acks  = 0;
}

/* A batch owns at most one request for the current oldest byte.
 * No ACK or payload pointer survives the receive loop. */
struct ad_head_repair {
    unsigned reason; /* 0 (none), R12_PART, R12_FAST3 or R12_FAST8 */
    struct ad12_row *early;
};

struct ad_rx_batch {
    struct ad_head_repair repair;
    struct hint33 sack;
    uint32_t wake_ack;
    int wake;
};

/* The asynchronous and pre-upload paths retain immediate recovery. */
static void ad_request_fast(struct ad_net_ctx *n, struct ad_head_repair *plan, unsigned reason) {
    if (plan) {
        if (!plan->reason) plan->reason = reason;
        return;
    }
    if (n->upload_t0_ms) n->diag.fast_retx++;
    ad_send_tcp_retx_tagged(n, 0, reason);
}

static void ad_repair_partial(struct ad_net_ctx *n) {
    ad_send_tcp_retx_tagged(n, 0, R12_PART);
    n->partial_retx++;
}

#include "policy/pacing.h"

static void ad_on_peer_ack_batch(struct ad_net_ctx *n, uint32_t pack, struct ad_head_repair *repair) {
    uint32_t adv = pack - n->peer_acked;
    if (adv > n->tcp_seq - n->peer_acked) {
        if (n->upload_t0_ms) n->diag.bad++;
        return; /* stale or beyond SND.NXT, including wrap */
    }
    if (adv > 0) {
        long now = ad_now_ms();
        if (repair && repair->reason && repair->reason != R12_PART) {
            n->diag.joint.audit.watch.t33.fast_cancel++;
            repair->reason = 0;
        }
        /* Measure the OLD candidate before sliding the retransmission buffer.
         * A shorter advance supersedes the prefix only. It must not count as
         * a fully retired segment. Stale/future/duplicate ACKs never get here. */
        if (repair && repair->reason) {
            int len = (int)repair43(n,0);
            if ((int32_t)(pack - n->unack_base) >= len) {
                n->diag.obs.retired++;
                if (repair->early) repair->early->retired++;
            } else {
                n->diag.obs.rebased++;
            }
            repair->reason = 0;
        }
        if (n->upload_t0_ms && n->unack_len > 0) {
            ad17_progress(n,(unsigned)now,adv);
            ad5_progress(&n->diag, now, n->last_ack_ms, adv);
        }
        n->peer_acked = pack;
        n->last_ack_ms = now;
        if (n->upload_t0_ms > 0) {
            if(!n->upload_ack_seen)
                n->diag.joint.path.first_ack=(unsigned)now-(unsigned)n->upload_t0_ms+1u;
            n->upload_ack_seen = 1;
            n->consec_rtos = 0;
            n->awake_rto_streak = 0;
            released60(&n->diag.joint.audit.flow,pack);
            n->upload_acked_bytes += (uint64_t)adv;
            d25_ack(&n->diag.joint.audit.watch,((unsigned)now-(unsigned)n->upload_t0_ms)*1000u,adv); /* D25 */
            n->rate_win_bytes += (uint64_t)adv;
            long wdt = now - n->rate_win_ms;
            long min_w = (n->live_kbps == 0) ? 140 : 480;
            if (wdt >= min_w) {
                uint32_t inst = (uint32_t)((n->rate_win_bytes * 1000ULL) / (uint64_t)wdt / 1024ULL);
                n->live_kbps = (n->live_kbps == 0) ? inst : (uint32_t)((n->live_kbps * 2u + inst * 3u) / 5u);
                if (n->live_kbps > n->peak_kbps) n->peak_kbps = n->live_kbps;
                n->rate_win_bytes = 0;
                n->rate_win_ms = now;
            }
        }
        if (n->unack_len > 0) {
            int32_t acked = (int32_t)(pack - n->unack_base);
            if (acked >= n->unack_len) {
                n->unack_len = 0;
            } else if (acked > 0) {
                memmove(n->unack_buf, n->unack_buf + acked, (size_t)(n->unack_len - acked));
                n->unack_base += (uint32_t)acked;
                n->unack_len -= acked;
            }
        }
        /* A TCP ACK measures delivery to the peer, independent of the user's tap. */
        if (n->ask_started_ms && !n->unack_len && n->wbio && BIO_pending(n->wbio) == 0) {
            n->ask_ack_ms = (int)(now - n->ask_started_ms);
            n->ask_started_ms = 0;
        }
        /* Advance recovery immediately. Only the physical partial repair may wait
         * for the end of this bounded, nonblocking receive batch. */
        if (n->in_recovery) {
            if ((int32_t)(pack - n->recover_seq) >= 0 || n->unack_len == 0) {
                n->in_recovery = 0;
                n->diag.joint.audit.watch.t33.sending=0;
                n->dup_acks = 0;
            } else if (repair) {
                struct ad7_tracker *a = &n->diag.edge;
                repair->reason = R12_PART;
                repair->early = a->ordinal && ad7_age(a, now) <= 120 ?
                    ad12_row_at(&n->diag.obs, a->ordinal) : NULL;
            } else {
                ad_repair_partial(n);
            }
        } else {
            n->dup_acks = 0;
            /* Only forgive 1 prior loss event after 24 consecutive clean ACKs! */
            if (n->upload_t0_ms > 0 && ++n->clean_acks >= 24) {
                n->clean_acks = 0;
                if (n->loss_streak > 0) n->loss_streak--;
            }
        }
    } else if (n->unack_len > 0) {
        n->dup_acks++;
        if (n->upload_t0_ms) {
            n->diag.dup++;
        }
        if (!n->in_recovery && n->dup_acks == 3) {
            n->in_recovery = 1;
            n->recover_seq = n->tcp_seq;
            n->clean_acks = 0;
            /* CMD 409 recovers a hole at 6 Mbps without downshifting new data.
             * Only repeated awake timeouts lower its rate, as in 21:49.
             */
            ad_request_fast(n, repair, R12_FAST3);
        } else if (n->in_recovery && (n->dup_acks % 8) == 0 &&
                   !(repair && repair->reason) && ad_now_ms() - n->last_retx_ms >= 35) {
            /* A pending partial repair already covers this same oldest hole. */
            ad_request_fast(n, repair, R12_FAST8);
        }
    }
}

/* Keep the direct, non-batched entry point for isolated ACK tests. */
static inline void ad_on_peer_ack(struct ad_net_ctx *n, uint32_t pack) {
    ad_on_peer_ack_batch(n, pack, NULL);
}

static int ad_burst_progress(struct ad_net_ctx *, unsigned, unsigned);
static unsigned ad_tcp_retx_burst(struct ad_net_ctx *n, int max_segs,unsigned reason) {
    if (n->unack_len <= 0 || max_segs <= 0) return 0;
    unsigned attempted = 0;
    /* Retransmissions use 6 Mbps regardless of the current new-data rate. */
    uint32_t off = 0;
    for (int s = 0; s < max_segs && (int)off < n->unack_len; s++) {
        if (s > 0) {
            usleep(240);
            if (n->upload_t0_ms &&
                ad_burst_progress(n, off, (unsigned)max_segs - s)) break;
        }
        attempted++;
        unsigned advance=repair43(n,off);
        if (ad_send_tcp_retx_tagged(n, off, reason) != 0) break;
        off += advance;
    }
    n->last_retx_ms = ad_now_ms();
    return n->upload_t0_ms ? attempted : 0;
}

static void ad_after_rto(struct ad_net_ctx *n) {
    /* End the old duplicate-ACK run with this recovery attempt. Otherwise
     * a run already at three can never reach the == 3 trigger again. */
    if (n->upload_t0_ms) {
        if (n->dup_acks) n->diag.dup_reset++;
        n->dup_acks = 0;
    }
    n->in_recovery = 0;
    n->diag.joint.audit.watch.t33.sending=0;
}


static int ad_rto_due(const struct ad_net_ctx *n, long now) {
    int awake = now - n->peer_awake_ms <= 60;
    return n->unack_len > 0 && now - n->last_ack_ms >= (awake ? 65 : 110) &&
           now - n->last_retx_ms >= (awake ? 50 : 95);
}

static void ad_tcp_tick_retx(struct ad_net_ctx *n) {
    long now = ad_now_ms();
    if (n->unack_len <= 0) return;
    int awake = (now - n->peer_awake_ms <= 60);
    /* 1) Real Ch 6 37B Unicast-Wakeup: flush up to 4 unacked segments immediately! */
    if (n->ucast_wake_flag && now - n->last_retx_ms >= 18) {
        n->ucast_wake_flag = 0;
        n->live_af_flag = 0;
        n->queued_wake_retx += ad_tcp_retx_burst(n, 4,R12_QUEUE);
        return;
    }
    /* Multicast PSF/MIF beacon:
     *   - During handshake/control (upload_t0_ms == 0): retransmit 1 segment immediately (25ms) for 1-AW TLS!
     *   - During bulk upload while asleep: probe with ONLY 1 segment (eliminates 2,000 off-channel frames!) */
    if (n->live_af_flag) {
        n->live_af_flag = 0;
        long min_idle = (n->upload_t0_ms == 0) ? 25 : 55;
        if ((n->upload_t0_ms == 0 || !awake) && now - n->last_ack_ms >= min_idle && now - n->last_retx_ms >= 25) {
            if (n->upload_t0_ms) n->diag.beacon_retx++;
            ad_send_tcp_retx_tagged(n, 0,R12_BEACON);
            return;
        }
    }
    /* 2) Active Ch 6 RTO vs Off-channel gentle 110ms keep-warm probe */
    if (!ad_rto_due(n, now)) return;
    if (!awake && defer41(n,now)) return;
    ad_after_rto(n);
    if(n->upload_t0_ms)timeout32(&n->diag.joint.audit.watch.sack);
    if (awake) {
        if (n->upload_t0_ms) n->diag.awake_rto++;
        if (n->upload_t0_ms > 0 && n->data_rspec > 0x0cu && (now - n->peer_awake_ms <= 35) &&
            ++n->awake_rto_streak >= 5) {
            ad_step_down_rate(n);
        }
        n->timeout_retx += ad_tcp_retx_burst(n, 2,R12_ACTIVE);
    } else {
        unsigned idle = ad_tcp_retx_burst(n, 1,R12_IDLE);
        n->diag.idle_rto += idle;
        n->timeout_retx += idle;
    }
}

/* Active mDNS query for _airdrop._tcp.local (exact AIR16 proven packet!) */
static void ad_send_mdns_query(struct ad_net_ctx *n, int qu) {
    if(!n->boot27.query)n->boot27.query=stamp27(&n->boot27,(unsigned)ad_now_ms());
    static const uint8_t MDNS_MAC[6]  = {0x33, 0x33, 0x00, 0x00, 0x00, 0xfb};
    static const uint8_t MDNS_IP6[16] = {0xff,0x02,0,0,0,0,0,0,0,0,0,0,0,0,0,0xfb};
    uint8_t q[38] = {
        0x00,0x00, 0x00,0x00, 0x00,0x01, 0x00,0x00, 0x00,0x00, 0x00,0x00,
        8,'_','a','i','r','d','r','o','p',
        4,'_','t','c','p',
        5,'l','o','c','a','l', 0,
        0x00,0x0c,
        (uint8_t)(qu ? 0x80 : 0x00), 0x01
    };
    int udp_len = 8 + 38;
    uint8_t out[24 + 16 + 40 + 46];
    memset(out, 0, sizeof(out));
    uint16_t s = n->seq++;
    out[0] = 0x08; out[1] = 0x00;
    memcpy(out + 4, MDNS_MAC, 6);
    memcpy(out + 10, n->my_mac, 6);
    memcpy(out + 16, AWDL_BSSID, 6);
    out[22] = (uint8_t)((s & 0x0f) << 4); out[23] = (uint8_t)((s >> 4) & 0xff);
    memcpy(out + 24, AWDL_SNAP, 8);
    out[32] = 0x03; out[33] = 0x04;
    out[34] = (uint8_t)(s & 0xff); out[35] = (uint8_t)((s >> 8) & 0xff);
    out[38] = 0x86; out[39] = 0xdd;
    uint8_t *ip6 = out + 40;
    ip6[0] = 0x60; ip6[5] = (uint8_t)udp_len; ip6[6] = 17; ip6[7] = 255;
    memcpy(ip6 + 8, n->my_ip6, 16); memcpy(ip6 + 24, MDNS_IP6, 16);
    uint8_t *udp = ip6 + 40;
    udp[0] = 0x14; udp[1] = 0xe9; udp[2] = 0x14; udp[3] = 0xe9;
    udp[5] = (uint8_t)udp_len;
    memcpy(udp + 8, q, 38);
    uint16_t ck = ad_ipv6_cksum(n->my_ip6, MDNS_IP6, 17, udp, udp_len);
    udp[6] = (uint8_t)(ck >> 8); udp[7] = (uint8_t)(ck & 0xff);
    ad_inject(n, out, (int)sizeof(out));
}

/* IPv6 Echo Request (exact AIR16 ping that triggers iPhone ICMPv6 NS + path wakeup) */
static void ad_send_icmp6_ping(struct ad_net_ctx *n) {
    uint8_t out[24 + 16 + 40 + 16];
    memset(out, 0, sizeof(out));
    uint16_t s = n->seq++;
    out[0] = 0x08; out[1] = 0x00;
    memcpy(out + 4, n->peer_mac, 6);
    memcpy(out + 10, n->my_mac, 6);
    memcpy(out + 16, AWDL_BSSID, 6);
    out[22] = (uint8_t)((s & 0x0f) << 4); out[23] = (uint8_t)((s >> 4) & 0xff);
    memcpy(out + 24, AWDL_SNAP, 8);
    out[32] = 0x03; out[33] = 0x04;
    out[34] = (uint8_t)(s & 0xff); out[35] = (uint8_t)((s >> 8) & 0xff);
    out[38] = 0x86; out[39] = 0xdd;
    uint8_t *ip6 = out + 40;
    ip6[0] = 0x60; ip6[5] = 16; ip6[6] = 58; ip6[7] = 64;
    memcpy(ip6 + 8, n->my_ip6, 16); memcpy(ip6 + 24, n->peer_ip6, 16);
    uint8_t *ic = ip6 + 40;
    ic[0] = 128; ic[4] = 0x12; ic[5] = 0x34; ic[6] = 0x00; ic[7] = 0x01;
    memcpy(ic + 8, "OM3PING!", 8);
    uint16_t ck = ad_ipv6_cksum(n->my_ip6, n->peer_ip6, 58, ic, 16);
    ic[2] = (uint8_t)(ck >> 8); ic[3] = (uint8_t)(ck & 0xff);
    ad_inject(n, out, (int)sizeof(out));
}

/* Read & decompress an RFC 1035 DNS domain name into lowercase ASCII (follows 0xC0 pointers safely) */
static int ad_dns_read_name(const uint8_t *dns, int dlen, int off, char *out, int out_cap) {
    int pos = off, next_off = -1, out_len = 0, hops = 0;
    if (out_cap > 0) out[0] = 0;
    while (pos >= 0 && pos < dlen && hops++ < 24) {
        uint8_t c = dns[pos];
        if (c == 0) {
            if (out_cap > 0) out[out_len] = 0;
            return (next_off >= 0) ? next_off : (pos + 1);
        }
        if ((c & 0xc0) == 0xc0) {
            if (pos + 1 >= dlen) return -1;
            if (next_off < 0) next_off = pos + 2;
            pos = ((c & 0x3f) << 8) | dns[pos + 1];
            continue;
        }
        if (c & 0xc0) return -1;
        pos++;
        if (pos + c > dlen) return -1;
        if (out_len > 0 && out_len + 1 < out_cap) out[out_len++] = '.';
        for (int k = 0; k < c; k++) {
            uint8_t ch = dns[pos + k];
            if (ch >= 'A' && ch <= 'Z') ch = (uint8_t)(ch + 32);
            if (out_len + 1 < out_cap) out[out_len++] = (char)ch;
        }
        pos += c;
    }
    return -1;
}

/* Extract SRV port ONLY from an RR whose own decompressed owner name belongs to _airdrop._tcp!
 * Prevents _companion-link._tcp (e.g. port 50776) in multi-RR Apple mDNS packets from hijacking dport! */
static uint16_t ad_extract_airdrop_srv_port(const uint8_t *dns, int dlen) {
    if (dlen < 12) return 0;
    int qd = (dns[4] << 8) | dns[5];
    int an = (dns[6] << 8) | dns[7];
    int ns = (dns[8] << 8) | dns[9];
    int ar = (dns[10] << 8) | dns[11];
    int total_rr = an + ns + ar;
    if (qd > 32 || total_rr <= 0) return 0;
    if (total_rr > 64) total_rr = 64;

    char name[192];
    int pos = 12;
    for (int q = 0; q < qd; q++) {
        pos = ad_dns_read_name(dns, dlen, pos, name, sizeof(name));
        if (pos < 0 || pos + 4 > dlen) return 0;
        pos += 4;
    }
    uint16_t saw_8770 = 0;
    for (int r = 0; r < total_rr; r++) {
        pos = ad_dns_read_name(dns, dlen, pos, name, sizeof(name));
        if (pos < 0 || pos + 10 > dlen) break;
        uint16_t rtype  = (uint16_t)((dns[pos] << 8) | dns[pos + 1]);
        uint16_t rclass = (uint16_t)(((dns[pos + 2] << 8) | dns[pos + 3]) & 0x7fff);
        uint16_t rdlen  = (uint16_t)((dns[pos + 8] << 8) | dns[pos + 9]);
        pos += 10;
        if (pos + rdlen > dlen) break;
        if (rtype == 33 /* SRV */ && rclass == 1 && rdlen >= 7) {
            uint16_t port = (uint16_t)((dns[pos + 4] << 8) | dns[pos + 5]);
            if (port >= 1024 && strstr(name, "_airdrop._tcp") != NULL) return port;
            if (port == 8770) saw_8770 = 8770;
        }
        pos += rdlen;
    }
    return saw_8770;
}

/* IPv6 Neighbor Advertisement to a specific peer MAC/IPv6 (supports all nearby Apple devices!) */
static void ad_send_ndp_na_to(struct ad_net_ctx *n, const uint8_t dst_mac[6], const uint8_t dst_ip6[16]) {
    uint8_t out[24 + 16 + 40 + 32];
    memset(out, 0, sizeof(out));
    uint16_t s = n->seq++;
    out[0] = 0x08; out[1] = 0x00;
    memcpy(out + 4, dst_mac, 6);
    memcpy(out + 10, n->my_mac, 6);
    memcpy(out + 16, AWDL_BSSID, 6);
    out[22] = (uint8_t)((s & 0x0f) << 4); out[23] = (uint8_t)((s >> 4) & 0xff);
    memcpy(out + 24, AWDL_SNAP, 8);
    out[32] = 0x03; out[33] = 0x04;
    out[34] = (uint8_t)(s & 0xff); out[35] = (uint8_t)((s >> 8) & 0xff);
    out[38] = 0x86; out[39] = 0xdd;
    uint8_t *ip6 = out + 40;
    ip6[0] = 0x60; ip6[5] = 32; ip6[6] = 58; ip6[7] = 255;
    memcpy(ip6 + 8, n->my_ip6, 16); memcpy(ip6 + 24, dst_ip6, 16);
    uint8_t *ic = ip6 + 40;
    ic[0] = 136; ic[4] = 0x60;
    memcpy(ic + 8, n->my_ip6, 16);
    ic[24] = 2; ic[25] = 1; memcpy(ic + 26, n->my_mac, 6);
    uint16_t ck = ad_ipv6_cksum(n->my_ip6, dst_ip6, 58, ic, 32);
    ic[2] = (uint8_t)(ck >> 8); ic[3] = (uint8_t)(ck & 0xff);
    ad_inject(n, out, (int)sizeof(out));
}

static void ad_send_ndp_na(struct ad_net_ctx *n) {
    ad_send_ndp_na_to(n, n->peer_mac, n->peer_ip6);
}

/* One parser for ordinary polls and nonblocking reads between repairs.
 * In synchronous uploads it only records recovery requests. No timer tick. */
static int ad_receive_frames(struct ad_net_ctx *n, int active_tcp, int *got_synack,
                             struct ad_rx_batch *batch, int budget) {
    int upload = active_tcp && n->upload_t0_ms > 0;
    uint8_t buf[2048], af_tx[1024];
    int handled = 0;
    for (int burst = 0; burst < budget && handled < 96; burst++) {
        struct sockaddr_ll rll;
        socklen_t rll_len = sizeof(rll);
        ssize_t r = upload && n->diag.obs.enabled ?
            ad12_recv(&n->diag.obs,n->pfd,buf,sizeof(buf),&rll) :
            recvfrom(n->pfd, buf, sizeof(buf), MSG_DONTWAIT, (struct sockaddr *)&rll, &rll_len);
        if (r <= 0) break;
        if (rll.sll_pkttype == 4 /* PACKET_OUTGOING */) continue;

        /* 0) CRITICAL: Catch iPhone's 37-byte Unicast Action Frame (fc=0xd000, dst=my_mac)!
         * Hardware trace AIR14 proved iOS 26 emits this exact 37B frame at t=0.0ms of EVERY
         * Channel-6 unicast data window (previously dropped by `r < 40`!). */
        if (r >= 24 && buf[0] == 0xd0 && memcmp(buf + 4, n->my_mac, 6) == 0 &&
            memcmp(buf + 10, n->my_mac, 6) != 0) {
            if (!n->peer_adopted || memcmp(buf + 10, n->peer_mac, 6) == 0) {
                long now2 = ad_now_ms();
                int was_asleep = (now2 - n->peer_awake_ms > 45);
                if (was_asleep) n->win_t0_ms = now2;
                n->peer_awake_ms = now2;
                if(upload)d25_contact(&n->diag.joint.audit.watch,((unsigned)now2-(unsigned)n->upload_t0_ms)*1000u); /* D25 */
                n->pkts_since_rx = 0;
                n->ucast_wake_flag = 1;
                n->ucast_rx++;
                if (upload) {
                    if (r == 37) ad12_boundary(&n->diag.obs,&n->diag.edge,now2,n->unack_len,0);
                    if (r == 37) ad7_begin(&n->diag.edge,now2,n->unack_len);
                    ad5_wake(&n->diag, now2, (int)r);
                }
                if (active_tcp && was_asleep && n->unack_len > 0) {
                    n->ucast_wake_flag = 0;
                    if (batch) {
                        batch->wake = 1;
                        batch->wake_ack = n->peer_acked;
                    } else {
                        n->immediate_wake_retx += ad_tcp_retx_burst(n, 3,R12_IMM);
                    }
                }
            }
            handled++;
            continue;
        }

        if (r < 40 || memcmp(buf + 16, AWDL_BSSID, 6) != 0) continue;

        /* 1) AWDL Action Frame (LIVE from iPhone -> reply immediately with fresh timestamps!) */
        if (buf[0] == 0xd0 && buf[24] == 0x7f && buf[25] == 0x00 && buf[26] == 0x17 && buf[27] == 0xf2 &&
            memcmp(buf + 10, n->my_mac, 6) != 0) {
            int clean_len = (int)r - 4;
            if (clean_len > 44 && clean_len <= (int)sizeof(n->last_af)) {
                uint64_t rx_us = ad_now_us();
                int plen = ad_build_af(n, af_tx, buf, clean_len, (n->aw_step & 1) ? 0 : 3, rx_us);
                if (!n->peer_adopted || memcmp(buf + 10, n->peer_mac, 6) == 0) {
                    memcpy(n->last_af, buf, (size_t)clean_len);
                    n->last_af_len = clean_len;
                    n->last_af_rx_us = rx_us;
                    n->last_live_af_ms = ad_now_ms();
                    n->live_af_flag = 1;
                    n->live_af_rx++;
                    if (upload && !memcmp(buf + 10, n->peer_mac, 6)) {
                        unsigned prior=n->diag.seq_n;
                        ad5_channel(&n->diag, buf, clean_len, n->my_mac);
                        if (prior!=n->diag.seq_n)
                            ad15_slots(&n->diag,(unsigned)n->last_live_af_ms-(unsigned)n->upload_t0_ms,
                                       n->upload_acked_bytes,0);
                    }
                }
                int live22=0,live_rc27=0;
                if (ad_now_ms() - n->last_psf_tx >= 105 && plen > 40) {
                    n->last_psf_tx = ad_now_ms();
                    n->aw_step++;
                    int rc26=ad_inject(n, af_tx, plen);
                    posted60(n,rc26);
                    live_rc27=rc26;live22=1;
                }
                /* Observe after the timing-sensitive reply, using the original receive time. */
                if(upload && n->diag.joint.phase==AD8_UPLOAD && !memcmp(buf+10,n->peer_mac,6)){
                    uint64_t a=ad_now_us();
                    uint64_t rt=ad12_clock(CLOCK_REALTIME);
                    uint64_t b=ad_now_us();
                    stamp50(&n->diag.joint.audit.watch.sync50,rx_us,
                        n->diag.obs.enabled?n->diag.obs.rx_stamp:0,a,rt,b);
                }
                ad8_observe(&n->diag.joint, buf, clean_len, n->my_mac, n->peer_mac,
                            (unsigned)n->last_live_af_ms, n->upload_acked_bytes, n->diag.edge.ordinal);
                struct rt24_item rx27_item=n->diag.joint.item24;
                if (!n->diag.joint.phase) {
                    /* Never create a candidate for diagnostics. Only the selected
                     * one is copied into the final report. */
                    int ci;
                    for (ci=0;ci<n->cand_count;ci++) {
                        struct ad_peer_cand *known=&n->cands[ci];
                        if (memcmp(known->mac,buf+10,6)) continue;
                        ad21_merge(&n->before21,&known->lead,known->mac,(unsigned)(rx_us/1000u));
                        if(known->probed==1 && !known->lead.early.probes)known->lead.early.stage=A20_CACHE;
                        rx27_item=ad9_lead_frame(&known->lead,buf,clean_len,n->my_mac,
                                       known->mac,(unsigned)(rx_us/1000u));
                        break;
                    }
                    if(ci==n->cand_count)
                        rx27_item=ad21_remember(&n->before21,buf,clean_len,n->my_mac,(unsigned)(rx_us/1000u));
                }
                /* Account for the incoming observation before its own reply. */
                if(!n->upload_t0_ms){
                    if(!n->diag.joint.phase || !memcmp(buf+10,n->peer_mac,6))
                        rx27(&n->boot27,buf+10,(unsigned)(rx_us/1000u),rx27_item);
                    if(live22)tx27(&n->boot27,buf+10,(unsigned)n->last_psf_tx,live_rc27);
                }
            }
            handled++;
            continue;
        }

        /* 2) AWDL IPv6 Data */
        if ((buf[0] == 0x08 || buf[0] == 0x88) && r > 60 && memcmp(buf + 10, n->my_mac, 6) != 0) {
            int off = (buf[0] == 0x88) ? 26 : 24;
            if (memcmp(buf + off, AWDL_SNAP, 8) != 0 || buf[off+14] != 0x86 || buf[off+15] != 0xdd) continue;
            const uint8_t *ip6 = buf + off + 16;
            int ip6_len = (int)(r - (off + 16));
            if (ip6_len < 40) continue;
            int pay_len = (ip6[4] << 8) | ip6[5];
            if (pay_len > ip6_len - 40) pay_len = ip6_len - 40;
            uint8_t nh = ip6[6];

            /* mDNS port discovery: ALWAYS record _airdrop._tcp SRV port into cands[] (even while active_tcp==1!) */
            if (nh == 17 && pay_len > 20 && ((ip6[42] << 8) | ip6[43]) == 5353) {
                const uint8_t *dns = ip6 + 48;
                int dlen = pay_len - 8;
                uint16_t port = ad_extract_airdrop_srv_port(dns, dlen);
                if (port >= 1024) {
                    n->mdns_rx++;
                    struct ad_peer_cand *c = ad_find_or_add_cand(n, buf + 10);
                    if (c) {
                        long mms = ad_now_ms();
                        if(!n->diag.joint.phase){
                            ad21_merge(&n->before21,&c->lead,c->mac,(unsigned)mms);
                            meet27(&n->boot27,c->mac,(unsigned)mms,0);
                            ad20_mdns(&c->lead.early,(unsigned)mms);
                        }
                        c->dport = port;
                        c->last_seen_ms = mms;
                        memcpy(c->ip6, ip6 + 8, 16);
                        if (!c->adopted) { c->adopted = 1; c->first_adopt_ms = mms; }
                    }
                    if (!active_tcp && n->dport == 0 && (!n->peer_adopted || memcmp(buf + 10, n->peer_mac, 6) == 0)) {
                        n->dport = port;
                        if (!n->peer_adopted) {
                            memcpy(n->peer_mac, buf + 10, 6);
                            memcpy(n->peer_ip6, ip6 + 8, 16);
                            n->peer_adopted = 1;
                        }
                    }
                }
                handled++;
                continue;
            }

            /* ICMPv6 Neighbor Solicitation */
            if (nh == 58 && pay_len >= 16) {
                if (ip6[40] == 135 && pay_len >= 24) {
                    n->rx_ns_cnt++;
                    ad_send_ndp_na_to(n, buf + 10, ip6 + 8);
                    handled++;
                    continue;
                }
            }

            /* TCP segment */
            if (nh == 6 && pay_len >= 20 && active_tcp) {
                const uint8_t *tcp = ip6 + 40;
                uint16_t sp = (uint16_t)((tcp[0] << 8) | tcp[1]);
                uint16_t dp = (uint16_t)((tcp[2] << 8) | tcp[3]);
                if (sp != n->dport || dp != n->sport) continue;
                if (memcmp(ip6 + 8, n->peer_ip6, 16) != 0) {
                    if (upload) n->diag.bad_peer++;
                    continue;
                }
                int thl = (tcp[12] >> 4) * 4;
                if (thl < 20 || thl > pay_len) {
                    if (upload) n->diag.reject++;
                    continue;
                }
                /* The monitor path has no host TCP stack. Check close indications
                 * before touching ACK, wake or loss recovery state. */
                int closing=(upload || n->diag.wait_reply) && (tcp[13]&5);
                if (closing && ((ip6[4]<<8|ip6[5])!=pay_len ||
                    memcmp(ip6+24,n->my_ip6,16) ||
                    ad_ipv6_cksum(ip6+8,ip6+24,6,tcp,pay_len))) {
                    n->diag.close_bad++;
                    continue;
                }
                uint32_t seq_ack[2];
                memcpy(seq_ack,tcp+4,sizeof(seq_ack));
                uint32_t pseq=ntohl(seq_ack[0]), pack=ntohl(seq_ack[1]);
                int dlen=pay_len-thl;
                uint8_t fl=tcp[13];
                if (closing && ((int32_t)(pseq-n->tcp_ack)>0 ||
                    (int32_t)(pseq-n->tcp_ack)<-((fl&4)?0:dlen))) {
                    n->diag.close_order++;
                    ad_send_tcp_seg(n,0x10,NULL,0);
                    continue;
                }
                if (upload) {
                    n->diag.tcp++;
                    if (buf[1] & 8) n->diag.retry++;
                    if (!tcp[14] && !tcp[15]) n->diag.zero++;
                }
                n->rx_tcp_cnt++;
                n->pkts_since_rx = 0;
                {
                    long now3 = ad_now_ms();
                    if (now3 - n->peer_awake_ms > 45) n->win_t0_ms = now3;
                    n->peer_awake_ms = now3;
                if(upload)d25_contact(&n->diag.joint.audit.watch,((unsigned)now3-(unsigned)n->upload_t0_ms)*1000u); /* D25 */
                }
                if(closing && !n->diag.joint.path.closing[0]){
                    const struct ad8_tracker *j=&n->diag.joint;
                    uint8_t *e=n->diag.joint.path.closing;
                    unsigned t=(unsigned)n->peer_awake_ms;
                    uint32_t dt=t-j->origin;
                    e[0]=(uint8_t)j->path.step;e[1]=fl;
                    ad7_word(e+2,dlen);
                    ad7_word(e+4,n->upload_ack_seen?t-(unsigned)n->last_ack_ms:65535);
                    ad7_word(e+6,j->valid_up?t-(unsigned)n->last_live_af_ms:65535);
                    ad7_word(e+8,n->unack_len);
                    ad7_word(e+10,(fl&0x10) && pack-n->peer_acked<=n->tcp_seq-n->peer_acked?
                            pack-n->peer_acked:65535);
                    memcpy(e+12,&dt,4);
                }
                if (fl & 0x04) { n->peer_closed = 2; handled++; break; } /* RST */
                if ((fl & 0x12) == 0x12 && pack != n->tcp_seq) continue;
                if (upload && (fl&0x10) && pack-n->peer_acked<=n->tcp_seq-n->peer_acked){
                    struct d25_log *w28=&n->diag.joint.audit.watch;
                    unsigned t28=((unsigned)n->peer_awake_ms-(unsigned)n->upload_t0_ms)*1000u;
                    if(w28->sack.offer && !(fl&3))ack32(&w28->sack,pack,n->tcp_seq,tcp+20,(unsigned)thl-20,
                        (unsigned)n->peer_awake_ms-(unsigned)n->upload_t0_ms,
                        thl==20 || (((ip6[4]<<8)|ip6[5])==pay_len && !memcmp(ip6+24,n->my_ip6,16) &&
                        !ad_ipv6_cksum(ip6+8,ip6+24,6,tcp,pay_len)));
                    if(w28->sack.offer && !(fl&3)){
                        struct info32 *s33=&w28->sack;
                        if(class47(w28,t28)==5){
                            w28->trace.dsack+=!!s33->ds33;
                            w28->trace.sack_new+=!!s33->new33;
                        }
                        if(s33->ds33)ds33(&w28->t33,s33->lo33,s33->len33,s33->above33,
                            pack,buf[22]|((unsigned)buf[23]<<8),!!(buf[1]&8),t28,
                            n->diag.obs.enabled?n->diag.obs.rx_stamp:0);
                        if(pack!=n->peer_acked)progress33(&w28->t33,pack,t28);
                        if(batch && !dlen && !n->in_recovery && n->diag.joint.path.step==AD18_DATA)
                            hint33(w28,&batch->sack,pack,t28,AD_TCP_MSS);
                    }
                    if(pack!=n->peer_acked){
                        uint64_t stamp28=n->diag.obs.enabled?n->diag.obs.rx_stamp:0;
                        d28_lag(w28,t28,stamp28,stamp28?ad12_clock(CLOCK_REALTIME):0,pack-n->peer_acked);
                    }else if(n->unack_len && w28->valid && w28->armed && t28-w28->start<D25_PERIOD){
                        unsigned k28=d25_kind(w28->mask,t28-w28->start);
                        if(k28<2)w28->live.w[k28].dup28++;
                    }
                    ad12_rx(&n->diag.obs,&n->diag.edge,n->peer_awake_ms,buf,tcp,dlen,pack,
                            pack-n->peer_acked,n->unack_len,n->in_recovery,n->dup_acks);
                }
                if ((fl & 0x10) && (!closing || pack!=n->peer_acked)) ad_on_peer_ack_batch(n, pack, batch ? &batch->repair : NULL);
                if (got_synack && !*got_synack && (fl & 0x12) == 0x12) {
                    struct info32 *s32=&n->diag.joint.audit.watch.sack;
                    if(s32->offer)synack32(s32,tcp+20,(unsigned)thl-20,
                        ((ip6[4]<<8)|ip6[5])==pay_len && !memcmp(ip6+24,n->my_ip6,16) &&
                        !ad_ipv6_cksum(ip6+8,ip6+24,6,tcp,pay_len));
                    n->tcp_ack = pseq + 1;
                    n->peer_acked = pack;
                    *got_synack = 1;
                    ad_send_tcp_seg(n, 0x10, NULL, 0);
                    handled++;
                    break;
                }
                if (dlen > 0) {
                    const uint8_t *seg = tcp + thl;
                    int slen = dlen;
                    int32_t diff = (int32_t)(pseq - n->tcp_ack);
                    if (diff < 0) {
                        int skip = -diff;
                        if (skip >= slen && !closing) { ad_send_tcp_seg(n, 0x10, NULL, 0); handled++; continue; }
                        seg += skip; slen -= skip;
                    } else if (diff > 0) {
                        ad_send_tcp_seg(n, 0x10, NULL, 0);
                        handled++;
                        continue;
                    }
                    n->tcp_ack += (uint32_t)slen;
                    if (!closing) ad_send_tcp_seg(n, 0x10, NULL, 0);
                    if (n->rbio) BIO_write(n->rbio, seg, slen);
                    if (n->ssl && SSL_is_init_finished(n->ssl)) {
                        while (n->rx_http_len < (int)sizeof(n->rx_http) - 1) {
                            int rn = SSL_read(n->ssl, n->rx_http + n->rx_http_len, (int)sizeof(n->rx_http) - 1 - n->rx_http_len);
                            if (rn <= 0) break;
                            n->rx_http_len += rn;
                        }
                        n->rx_http[n->rx_http_len] = 0;
                    }
                }
                if (fl & 0x01) {
                    n->peer_closed=1;
                    if (closing) {
                        n->tcp_ack++; /* the FIN follows any in-order response bytes */
                        ad_send_tcp_seg(n,0x10,NULL,0);
                        handled++;
                        break;
                    }
                }
                handled++;
            }
        }
    }
    return handled;
}

#include "upload_recovery.h"

/* Poll & DRAIN all queued monitor frames (skips non-AWDL Ch6 Wi-Fi noise in microseconds!),
 * maintain 110ms AWDL Master heartbeat, and feed TCP/TLS with ZERO socket backlog! */
static int ad_net_poll(struct ad_net_ctx *n, int wait_ms, int active_tcp, int *got_synack) {
    uint8_t af_tx[1024];
    long now = ad_now_ms();
    if(n->upload_t0_ms && n->radio.started){
        tick37(n,(unsigned)now);
        sample50(n,d25_us(ad_now_us(),(unsigned)n->upload_t0_ms));
        now=ad_now_ms();
    }
    if (n->last_af_len > 44 && now - n->last_psf_tx >= 220 && now - n->last_live_af_ms >= 220) {
        n->last_psf_tx = now;
        uint8_t st = (n->aw_step++ & 1) ? 0 : 3;
        int plen = ad_build_af(n, af_tx, n->last_af, n->last_af_len, st, n->last_af_rx_us);
        if (plen > 40) {
            int rc26=ad_inject(n, af_tx, plen);
            posted60(n,rc26);
            if(!n->upload_t0_ms)tx27(&n->boot27,n->last_af+10,(unsigned)now,rc26);
        }
    }
    /* In synchronous uploads let queued ACKs retire outstanding data before
     * either timeout or wake recovery. Control handshakes keep their timing. */
    if(n->peer_closed && n->upload_t0_ms) active_tcp=0;
    int upload = active_tcp && n->upload_t0_ms > 0;
    int drain_first = upload;
    int was_due = drain_first && ad_rto_due(n, now);
    uint32_t ack_before = n->peer_acked;
    struct ad_rx_batch batch = {0};
    if (upload) {
        n->diag.obs.batch++;
        unsigned dt = (unsigned)(now - n->diag.loop_ms);
        if (n->diag.loop_ms && dt > n->diag.loop_max_ms) n->diag.loop_max_ms = dt;
        n->diag.loop_ms = now;
    }
    if (active_tcp && !drain_first) ad_tcp_tick_retx(n);
    if (wait_ms > 0) {
        struct pollfd p = { n->pfd, POLLIN, 0 };
        if(upload && n->diag.joint.audit.watch.poll28){
            struct gate31 *g=&n->diag.joint.audit.watch.gate31;
            g->real=g->bytes>=g->limit && n->diag.obs.enabled ? ad12_clock(CLOCK_REALTIME) : 0;
        }
        uint64_t t = upload ? ad_now_us() : 0;
        int pr = poll(&p, 1, wait_ms);
        if (upload) {
            uint64_t elapsed28=ad_now_us()-t;
            n->diag.poll_us += elapsed28;
            unsigned dt38=inside38(&n->radio,d25_us(t,(unsigned)n->upload_t0_ms),(unsigned)elapsed28);
            struct d25_log *d38=&n->diag.joint.audit.watch;
            wait39(&n->radio,d38,d25_us(t,(unsigned)n->upload_t0_ms),(unsigned)elapsed28,pr);
            n->radio.live[POLL38]+=dt38;
            if(d38->poll28 && d38->gate31.bytes>=d38->gate31.limit){
                n->radio.live[FULL38]+=dt38;
                if(d38->poll28==1)n->radio.live[BOTH38]+=dt38;
                if(d38->sack.recent.bytes)n->radio.live[SACK38]+=dt38;
            }
            if(n->diag.joint.audit.watch.poll28 && n->diag.joint.audit.watch.gate31.bytes>=n->diag.joint.audit.watch.gate31.limit)
                n->radio.hold+=(unsigned)elapsed28;
            d28_poll(&n->diag.joint.audit.watch,d25_us(t,(unsigned)n->upload_t0_ms),(unsigned)elapsed28,pr);
        }
        if (pr <= 0) {
            if (drain_first) ad_tcp_tick_retx(n);
            return 0;
        }
    }

    int handled = ad_receive_frames(n, active_tcp, got_synack, drain_first ? &batch : NULL, 2048);
    if (drain_first && !n->peer_closed) {
        if (n->peer_acked != ack_before) {
            if (was_due) n->diag.timer_saved++;
            n->ucast_wake_flag = 0;
        }
        ad_finish_batch(n, &batch);
    }
    return handled;
}

static void ad_sync_live_upload_stats(struct ad_net_ctx *n, struct ad_progress *prog) {
    if (!prog || prog->stage != AD_ST_UPLOAD || n->upload_t0_ms <= 0) return;
    uint64_t b = n->upload_acked_bytes;
    if (b > prog->bytes_total) b = prog->bytes_total;
    if (b > prog->bytes_sent) prog->bytes_sent = b;
    if (n->live_kbps > 0) {
        prog->kbps = n->live_kbps;
    } else {
        long dt = ad_now_ms() - n->upload_t0_ms;
        if (dt > 50 && n->upload_acked_bytes > 0)
            prog->kbps = (uint32_t)((n->upload_acked_bytes * 1000ULL) / (uint64_t)dt / 1024ULL);
    }
}

/* Compute optimal in-flight byte limit with window-age tapering + active extension:
 *  - Early/extending window (wage <= 56ms OR ACKs arrived within last 16ms): 26 segments (28.6 KB)
 *  - Late window (56ms < wage <= 78ms): taper to 10 segments (11 KB) before 5 GHz hop
 *  - Off-channel (idle > 42ms): hold 3 segments (3.3 KB) armed for 0ms wakeup! */
static int ad_compute_wnd_lim(const struct ad_net_ctx *n) {
    if (n->upload_t0_ms == 0) return 16 * AD_TCP_MSS;
    long now = ad_now_ms();
    long idle = now - n->peer_awake_ms;
    if (idle > 42) return 3 * AD_TCP_MSS;
    long wage = now - n->win_t0_ms;
    int hi = (n->data_rspec >= 0x24u) ? 26 : 22;
    if (wage <= 56 || idle <= 16) return hi * AD_TCP_MSS;
    if (wage <= 78) return 10 * AD_TCP_MSS;
    return 4 * AD_TCP_MSS;
}

#include "policy/prefetch_idle.h"
static int flush43(struct ad_net_ctx *n, ad_ui_cb_t cb, struct ad_progress *prog, void *ud,int more_piece) {
    uint8_t tmp[MAX43];
    long t_last_ui = ad_now_ms();
    while (BIO_pending(n->wbio) > 0) {
        long w0 = ad_now_ms();
        for (;;) {
            if (n->peer_closed) return -3;
            if (n->unack_len == 0) n->pkts_since_rx = 0;
            int wnd_lim = ad_compute_wnd_lim(n);
            int fifo_ok = !n->upload_t0_ms || n->pkts_since_rx < 8;
            admit41(n,&wnd_lim,&fifo_ok);
            if (n->unack_len < wnd_lim && fifo_ok) break;

            uint32_t prev_ack = n->peer_acked;
            uint64_t blocked = n->upload_t0_ms ? ad_now_us() : 0;
            if(blocked)n->diag.joint.audit.watch.poll28=fifo_ok?2:1;
            if(blocked){
                struct gate31 *g=&n->diag.joint.audit.watch.gate31;
                g->limit=(unsigned)wnd_lim;g->bytes=(unsigned)n->unack_len;
                g->high=(n->data_rspec>=0x24u?26u:22u)*AD_TCP_MSS;g->mss=AD_TCP_MSS;
            }
            int events60=ad_net_poll(n, 2, 1, NULL);
            if(blocked)n->diag.joint.audit.watch.poll28=0;
            if (blocked) {
                uint64_t elapsed = ad_now_us() - blocked;
                if (!fifo_ok) n->diag.gate_us += elapsed;
                else n->diag.wnd_us += elapsed;
                d25_span(&n->diag.joint.audit.watch,d25_us(blocked,(unsigned)n->upload_t0_ms),(unsigned)elapsed,!fifo_ok?D25_FIFO:D25_WND); /* D25 */
            }
            if (n->peer_acked != prev_ack) w0 = ad_now_ms();
            else if(blocked && !events60 && n->prefetch60)gap_copy60(n);
            ad_sync_live_upload_stats(n, prog);
            if (ad_now_ms() - w0 > 15000) return -1;
            if (cb && ad_now_ms() - t_last_ui >= 350) {
                t_last_ui = ad_now_ms();
                int urc = cb(prog, ud);
                if (urc == 1) return -2;
                if (prog && prog->stage == AD_ST_PICK && urc >= 100) { n->picked_slot = urc - 100; return -5; }
            }
        }
        if (n->peer_closed) return -3;

        int wnd_lim = ad_compute_wnd_lim(n);
        int avail = wnd_lim - n->unack_len;
        const struct radio37 *x=&n->radio;
        struct phase50 *sync=&n->diag.joint.audit.watch.sync50;
        unsigned us=n->upload_t0_ms?d25_us(ad_now_us(),(unsigned)n->upload_t0_ms):0;
        int regular=x->valid && position41(n,us)<D25_PERIOD;
        int extra=!regular && n->upload_t0_ms && offer50(n,us) && avail>=MAX43 && BIO_pending(n->wbio)>=MAX43;
        unsigned variant=regular || extra?JOIN43:BASE43;
        int mss=n->upload_t0_ms?(int)segment43(x,variant):AD_TCP_MSS;
        /* Only an interior HTTP chunk flush has an unconditional next
         * SSL_write. Carry its partial ciphertext tail in the same BIO.
         * Always flush the delimiter, close, headers and application drain. */
        if(more_piece && variant==JOIN43 && BIO_pending(n->wbio)<mss){
            n->radio.sizes.joined++;
            return 0;
        }
        int want = avail < mss ? avail : mss;
        if (want < 128) want = mss;
        int got = BIO_read(n->wbio, tmp, want);
        if (got <= 0) break;
        sync->requested=extra;
        n->radio.pace48.eligible=0;
        ad_send_tcp_seg(n, 0x18, tmp, got);
        uint8_t rsp = (n->upload_t0_ms > 0 && n->data_rspec > 0x0cu) ? (uint8_t)n->data_rspec : 0x0cu;
        int arm = -1;
        uint64_t pacing = n->upload_t0_ms ? ad_now_us() : 0;
        if (n->upload_t0_ms) {
            int native=n->diag.trial.native && ad17_table(&n->diag);
            unsigned guard=guard48(n,d25_us(pacing,(unsigned)n->upload_t0_ms),native);
            if(!guard) arm=-1; /* Even with no sleep we still poll ACKs below. */
            else if (rsp == 0x30u && native) {
                usleep(guard);
                arm=0;
            } else if (rsp == 0x30u) arm = (int)ad14_guard_us(&n->diag.time14,guard);
            else usleep(rsp >= 0x30u ? 120 : (rsp >= 0x24u ? 240 : (rsp >= 0x18u ? 500 : 1150)));
        } else {
            usleep(rsp >= 0x30u ? 100 : (rsp >= 0x24u ? 220 : (rsp >= 0x18u ? 480 : 1100)));
        }
        if (pacing) {
            uint64_t actual = ad_now_us() - pacing;
            n->diag.pace_us += actual;
            n->radio.live[PACE38]+=inside38(&n->radio,d25_us(pacing,(unsigned)n->upload_t0_ms),(unsigned)actual);
            d25_span(&n->diag.joint.audit.watch,d25_us(pacing,(unsigned)n->upload_t0_ms),(unsigned)actual,D25_PACE); /* D25 */
            if (arm >= 0) {
                if(arm==1 && !n->diag.time14.samples[1])
                    n->diag.joint.path.scoped=(unsigned)(pacing/1000u)-(unsigned)n->upload_t0_ms+1u;
                n->diag.time14.samples[arm]++;
                n->diag.time14.sleep_us[arm] += actual;
            }
        }
        ad_net_poll(n, 0, 1, NULL);
        ad_sync_live_upload_stats(n, prog);
        if (cb && ad_now_ms() - t_last_ui >= 350) {
            t_last_ui = ad_now_ms();
            int urc = cb(prog, ud);
            if (urc == 1) return -2;
            if (prog && prog->stage == AD_ST_PICK && urc >= 100) { n->picked_slot = urc - 100; return -5; }
        }
    }
    return 0;
}

static int ad_flush_ssl(struct ad_net_ctx *n, ad_ui_cb_t cb, struct ad_progress *prog, void *ud) {
    return flush43(n,cb,prog,ud,0);
}

/* Wait for all in-flight bytes to be ACKed */
static int ad_drain_unack(struct ad_net_ctx *n, int timeout_ms, ad_ui_cb_t cb, struct ad_progress *prog, void *ud) {
    long t0 = ad_now_ms(), t_ui = t0;
    while (n->unack_len > 0 && !n->peer_closed) {
        uint64_t t = n->upload_t0_ms ? ad_now_us() : 0;
        ad_net_poll(n, 5, 1, NULL);
        if (t) n->diag.wnd_us += ad_now_us() - t;
        long now = ad_now_ms();
        if (now - t0 > timeout_ms) return -1;
        if (cb && now - t_ui >= 80) {
            t_ui = now;
            int urc = cb(prog, ud);
            if (urc == 1) return -2;
            if (prog && prog->stage == AD_ST_PICK && urc >= 100) { n->picked_slot = urc - 100; return -5; }
        }
    }
    return n->peer_closed ? -3 : 0;
}

static int ad_http_ready(const uint8_t *rx, int len, int *out_status) {
    if (len < 16) return 0;
    const char *s = (const char *)rx;
    const char *he = strstr(s, "\r\n\r\n");
    if (!he) return 0;
    int hlen = (int)(he + 4 - s);
    int st = 0;
    const char *sp = strchr(s, ' ');
    if (sp && sp < he) st = atoi(sp + 1);
    *out_status = st;
    const char *te = strcasestr(s, "Transfer-Encoding: chunked");
    if (te && te < he) {
        const char *bp = he + 4;
        int blen = len - hlen;
        for (int k = 0; k + 5 <= blen; k++) {
            if (memcmp(bp + k, "0\r\n\r\n", 5) == 0 && (k == 0 || bp[k-1] == '\n')) return 1;
        }
        return 0;
    }
    int clen = 0;
    const char *cl = strcasestr(s, "Content-Length:");
    if (cl && cl < he) clen = atoi(cl + 15);
    return (len >= hlen + clen) ? 1 : 0;
}

/* Exact bplist00 root-dict ReceiverComputerName extractor (handles HTTP chunked + UTF-8/UTF-16BE!) */
static uint32_t ad_bp_read_be(const uint8_t *p, int sz) {
    uint32_t v = 0;
    for (int i = 0; i < sz; i++) v = (v << 8) | p[i];
    return v;
}

static int ad_bp_obj_len(const uint8_t *bp, int bplen, int off, int *hdr_bytes) {
    int n = bp[off] & 0x0f;
    if (n != 15) { *hdr_bytes = 1; return n; }
    if (off + 2 >= bplen || (bp[off + 1] & 0xf0) != 0x10) return -1;
    int isz = 1 << (bp[off + 1] & 0x03);
    if (off + 2 + isz > bplen) return -1;
    *hdr_bytes = 2 + isz;
    return (int)ad_bp_read_be(bp + off + 2, isz);
}

static void ad_extract_peer_name(const uint8_t *rx, int len, char out[96], uint8_t dc, const uint8_t mac[6]) {
    snprintf(out, 96, "%s (%02X:%02X)", (dc == 1 ? "Mac" : "iPhone"), mac[4], mac[5]);
    const char *he = strstr((const char *)rx, "\r\n\r\n");
    const uint8_t *body = he ? (const uint8_t *)(he + 4) : rx;
    int blen = len - (int)(body - rx);
    if (blen < 40) return;

    uint8_t raw[4096];
    int rlen = 0;
    if (he && strcasestr((const char *)rx, "Transfer-Encoding: chunked") &&
        strcasestr((const char *)rx, "Transfer-Encoding: chunked") < he) {
        const char *p = (const char *)body, *end = (const char *)body + blen;
        while (p < end) {
            char *ep = NULL;
            unsigned long csz = strtoul(p, &ep, 16);
            const char *rn = ep ? strstr(ep, "\r\n") : NULL;
            if (!rn) break;
            p = rn + 2;
            if (csz == 0 || p + csz > end) break;
            size_t cp = csz < (size_t)(sizeof(raw) - rlen) ? csz : (size_t)(sizeof(raw) - rlen);
            memcpy(raw + rlen, p, cp);
            rlen += (int)cp;
            p += csz;
            if (p + 2 <= end && p[0] == '\r' && p[1] == '\n') p += 2;
        }
    } else {
        for (int i = 0; i + 8 < blen; i++) {
            if (memcmp(body + i, "bplist00", 8) == 0) {
                rlen = blen - i;
                if (rlen > (int)sizeof(raw)) rlen = (int)sizeof(raw);
                memcpy(raw, body + i, (size_t)rlen);
                break;
            }
        }
    }
    if (rlen < 40 || memcmp(raw, "bplist00", 8) != 0) return;

    const uint8_t *tr = raw + rlen - 32;
    int off_sz = tr[6], ref_sz = tr[7];
    uint32_t nobj = ad_bp_read_be(tr + 12, 4);
    uint32_t top  = ad_bp_read_be(tr + 20, 4);
    uint32_t otbl = ad_bp_read_be(tr + 28, 4);
    if (off_sz < 1 || off_sz > 4 || (ref_sz != 1 && ref_sz != 2) ||
        nobj == 0 || nobj > 256 || top >= nobj ||
        otbl + nobj * (uint32_t)off_sz > (uint32_t)(rlen - 32)) return;

    uint32_t top_off = ad_bp_read_be(raw + otbl + top * (uint32_t)off_sz, off_sz);
    if (top_off >= (uint32_t)(rlen - 32) || (raw[top_off] & 0xf0) != 0xd0) return;
    int dhdr = 0;
    int dcnt = ad_bp_obj_len(raw, rlen - 32, (int)top_off, &dhdr);
    if (dcnt <= 0 || dcnt > 64 || (int)top_off + dhdr + 2 * dcnt * ref_sz > rlen - 32) return;

    const uint8_t *krefs = raw + top_off + dhdr;
    const uint8_t *vrefs = krefs + dcnt * ref_sz;
    for (int i = 0; i < dcnt; i++) {
        uint32_t ki = ad_bp_read_be(krefs + i * ref_sz, ref_sz);
        uint32_t vi = ad_bp_read_be(vrefs + i * ref_sz, ref_sz);
        if (ki >= nobj || vi >= nobj) continue;
        uint32_t ko = ad_bp_read_be(raw + otbl + ki * (uint32_t)off_sz, off_sz);
        uint32_t vo = ad_bp_read_be(raw + otbl + vi * (uint32_t)off_sz, off_sz);
        if (ko >= (uint32_t)(rlen - 32) || vo >= (uint32_t)(rlen - 32)) continue;
        if ((raw[ko] & 0xf0) != 0x50) continue;
        int kh = 0, kl = ad_bp_obj_len(raw, rlen - 32, (int)ko, &kh);
        if (kl != 20 || (int)ko + kh + kl > rlen - 32) continue;
        if (memcmp(raw + ko + kh, "ReceiverComputerName", 20) != 0) continue;

        uint8_t vt = raw[vo] & 0xf0;
        int vh = 0, vl = ad_bp_obj_len(raw, rlen - 32, (int)vo, &vh);
        if (vl <= 0) break;
        const uint8_t *vp = raw + vo + vh;
        if (vt == 0x50 && (int)vo + vh + vl <= rlen - 32) {
            int cp = vl < 90 ? vl : 90;
            memcpy(out, vp, (size_t)cp);
            out[cp] = 0;
        } else if (vt == 0x60 && (int)vo + vh + vl * 2 <= rlen - 32) {
            int oi = 0;
            for (int k = 0; k < vl && oi < 88; k++, vp += 2) {
                uint16_t u = (uint16_t)((vp[0] << 8) | vp[1]);
                if (u < 0x80) out[oi++] = (char)u;
                else if (u < 0x800) { out[oi++] = (char)(0xc0 | (u >> 6)); out[oi++] = (char)(0x80 | (u & 0x3f)); }
                else { out[oi++] = (char)(0xe0 | (u >> 12)); out[oi++] = (char)(0x80 | ((u >> 6) & 0x3f)); out[oi++] = (char)(0x80 | (u & 0x3f)); }
            }
            if (oi > 0) out[oi] = 0;
        }
        break;
    }
}

/* Open a fresh TCP + TLS 1.2 connection to peer:dport (with configurable SYN timeout) */
static int ad21_open_run(struct ad_net_ctx *n, uint16_t sport, uint32_t isn, int syn_tmo_ms,
                                ad_ui_cb_t cb, struct ad_progress *prog, void *ud,struct ad21_conn *trace) {
    if (n->ssl) { SSL_free(n->ssl); n->ssl = NULL; n->rbio = NULL; n->wbio = NULL; }
    n->ssl  = SSL_new(n->ssl_ctx);
    n->rbio = BIO_new(BIO_s_mem());
    n->wbio = BIO_new(BIO_s_mem());
    SSL_set_bio(n->ssl, n->rbio, n->wbio);
    SSL_set_connect_state(n->ssl);

    n->sport = sport;
    n->tcp_seq = isn;
    n->tcp_ack = 0;
    n->peer_acked = isn;
    n->unack_len = 0;
    n->dup_acks = 0;
    n->in_recovery = 0;
    n->peer_closed = 0;
    n->rx_http_len = 0;

    int got_sa = 0, syn_cnt = 0;
    long t0 = ad_now_ms(), t_syn = 0, t_ui = t0;
    trace->start=(unsigned)t0;
    /* Clear any stale pre-call flags; fire 1 optimistic SYN immediately, then fire on EVERY real live
     * AWDL PSF / 37B Unicast wakeup (15ms cooldown -> 100% locked in-phase with iPhone's Ch 6 AW!) */
    n->live_af_flag = 0;
    n->ucast_wake_flag = 0;
    while (!got_sa && !n->peer_closed && ad_now_ms() - t0 < syn_tmo_ms) {
        long now = ad_now_ms();
        int real_wake = (n->ucast_wake_flag || n->live_af_flag);
        n->ucast_wake_flag = 0;
        n->live_af_flag = 0;
        int fire_syn = (t_syn == 0) ||
                       (real_wake && (now - t_syn >= 15)) ||
                       (now - t_syn >= 360);
        if (fire_syn) {
            t_syn = now;
            trace->syn++;
            if(n->diag.joint.audit.watch.sack.offer)n->diag.joint.audit.watch.sack.syn++;
            if ((syn_cnt++ & 1) == 0) ad_send_ndp_na(n);
            n->tcp_seq = isn;
            ad_send_tcp_seg(n, 0x02, NULL, 0);
        }
        ad_net_poll(n, 8, 1, &got_sa);
        if (cb && now - t_ui >= 80) {
            t_ui = now;
            int urc = cb(prog, ud);
            if (urc == 1) return -2;
            if (prog && prog->stage == AD_ST_PICK && urc >= 100) { n->picked_slot = urc - 100; return -5; }
        }
    }
    if (!got_sa) return -1;
    trace->tcp_ms=(unsigned)ad_now_ms()-trace->start;
    trace->tls=1;

    SSL_do_handshake(n->ssl);
    { int frc = ad_flush_ssl(n, cb, prog, ud); if (frc == -2 || frc == -5) return frc; }

    t0 = ad_now_ms();
    while (!SSL_is_init_finished(n->ssl) && !n->peer_closed && ad_now_ms() - t0 < 6000) {
        ad_net_poll(n, 10, 1, NULL);
        if (BIO_pending(n->rbio) > 0) {
            SSL_do_handshake(n->ssl);
            int frc = ad_flush_ssl(n, cb, prog, ud);
            if (frc == -2 || frc == -5) return frc;
        }
        if (cb && ad_now_ms() - t_ui >= 80) {
            t_ui = ad_now_ms();
            int urc = cb(prog, ud);
            if (urc == 1) return -2;
            if (prog && prog->stage == AD_ST_PICK && urc >= 100) { n->picked_slot = urc - 100; return -5; }
        }
    }
    return SSL_is_init_finished(n->ssl) ? 0 : -3;
}

static int ad_open_tls_conn_tmo(struct ad_net_ctx *n, uint16_t sport, uint32_t isn, int syn_tmo_ms,
                                ad_ui_cb_t cb, struct ad_progress *prog, void *ud,struct ad21_audit *a,int route) {
    /* route -1 is the selected connection, 1 is the existing port fallback. */
    struct ad21_conn trace={0};
    if(route>=0)trace.flags=(!prog?A21_BG:0)|(n->dport!=8770?A21_ALT:0)|(route?A21_FALLBACK:0);
    struct info32 *diag32=&n->diag.joint.audit.watch.sack;
    memset(diag32,0,sizeof(*diag32));diag32->offer=route<0;
    int rc=ad21_open_run(n,sport,isn,syn_tmo_ms,cb,prog,ud,&trace);
    ad21_finish(&trace,(unsigned)ad_now_ms(),rc,n->peer_closed);
    if(route<0)a->ask=trace;
    else if(!a->connects++)a->first=trace;
    else a->last=trace;
    return rc;
}

static int ad_open_tls_conn(struct ad_net_ctx *n, uint16_t sport, uint32_t isn,
                            ad_ui_cb_t cb, struct ad_progress *prog, void *ud) {
    return ad_open_tls_conn_tmo(n, sport, isn, 11000, cb, prog, ud,&n->diag.detail.selected.early.audit,-1);
}

static int ad_send_post_small(struct ad_net_ctx *n, const char *path, const char *ctype,
                              const uint8_t *body, size_t blen,
                              ad_ui_cb_t cb, struct ad_progress *prog, void *ud) {
    char hdr[512];
    int hlen = snprintf(hdr, sizeof(hdr),
        "POST %s HTTP/1.1\r\n"
        "Host: [%02x%02x::%02x%02x:%02x%02x:%02x%02x:%02x%02x]:%u\r\n"
        "Content-Type: %s\r\n"
        "Connection: keep-alive\r\n"
        "Accept: */*\r\n"
        "User-Agent: AirDrop/1.0\r\n"
        "Accept-Language: en-us\r\n"
        "Accept-Encoding: br, gzip, deflate\r\n"
        "Content-Length: %u\r\n\r\n",
        path,
        n->peer_ip6[0], n->peer_ip6[1], n->peer_ip6[8], n->peer_ip6[9],
        n->peer_ip6[10], n->peer_ip6[11], n->peer_ip6[12], n->peer_ip6[13],
        n->peer_ip6[14], n->peer_ip6[15], n->dport, ctype, (unsigned)blen);
    n->rx_http_len = 0;
    if (hlen < 0 || (size_t)hlen >= sizeof(hdr) || SSL_write(n->ssl, hdr, hlen) != hlen) return -3;
    if (blen && SSL_write(n->ssl, body, (int)blen) != (int)blen) return -3;
    return ad_flush_ssl(n, cb, prog, ud);
}

static int ad_wait_http(struct ad_net_ctx *n, int timeout_ms, int *out_status,
                        ad_ui_cb_t cb, struct ad_progress *prog, void *ud) {
    long t0 = ad_now_ms(), t_ui = t0;
    while (!n->peer_closed && ad_now_ms() - t0 < timeout_ms) {
        ad_net_poll(n, 12, 1, NULL);
        if (ad_http_ready(n->rx_http, n->rx_http_len, out_status)) return 0;
        long now = ad_now_ms();
        if (cb && now - t_ui >= 80) {
            t_ui = now;
            int urc = cb(prog, ud);
            if (urc == 1) return -2;
            if (prog && prog->stage == AD_ST_PICK && urc >= 100) { n->picked_slot = urc - 100; return -5; }
        }
    }
    return n->peer_closed ? -3 : -1;
}

/* ICMP replies can miss the channel window or be suppressed. Use the
 * known-good starting rate and retain the TCP-based step-down policy. */
static void ad_begin_upload(struct ad_net_ctx *n) {
    n->radio.peer_mss=n->diag.joint.audit.watch.sack.peer_mss;
    n->radio.started=1;
    snapshot37(n,&n->radio.start);
    n->pre_upload_retx = n->retx_cnt;
    ad12_begin(&n->diag.obs,n->pfd);
    ad14_begin(&n->diag.time14);
    n->data_rspec = 0x30u;
    n->wl_mbps = 24;
    n->rate_label = "24M";
    n->awake_rto_streak = 0;
    /* PACKET_STATISTICS returns and clears the bound socket's counters. */
    n->diag.drops = ad5_drops(n->pfd) == 65535 ? 65535 : 0;
    n->upload_t0_ms = n->rate_win_ms = n->diag.loop_ms = ad_now_ms();
    n->diag.joint.audit.watch.pending28=(unsigned)n->unack_len;
    n->diag.joint.phase = AD8_UPLOAD;
    n->diag.joint.upload = (unsigned)n->upload_t0_ms - n->diag.joint.origin + 1u;
}

static void ad_end_upload(struct ad_net_ctx *n) {
    if (!n->upload_t0_ms) return;
    long end_ms = ad_now_ms();
    n->diag.ack_age=n->upload_ack_seen ? (unsigned)(end_ms-n->last_ack_ms) : 65535;
    n->diag.elapsed_ms = (unsigned)(end_ms - n->upload_t0_ms);
    if(n->radio.started)sample50(n,d25_us(ad_now_us(),(unsigned)n->upload_t0_ms));
    account47(&n->diag.joint.audit.watch,n->diag.elapsed_ms*1000u);
    d25_tick(&n->diag.joint.audit.watch,n->diag.elapsed_ms*1000u); /* D25 */
    ad15_slots(&n->diag,n->diag.elapsed_ms,n->upload_acked_bytes,1);
    ad12_boundary(&n->diag.obs,&n->diag.edge,end_ms,n->unack_len,1);
    ad14_restore(&n->diag.time14);
    ad12_disable(&n->diag.obs,n->pfd);
    ad7_close(&n->diag.edge,end_ms,n->unack_len,1);
    n->diag.joint.phase = 0;
    n->upload_t0_ms = 0;
    if (n->diag.drops != 65535) n->diag.drops = ad5_drops(n->pfd);
    if(n->radio.started){snapshot37(n,&n->radio.finish);}
}

/* The final 200 may have been read in the same poll as the last data
 * ACK and FIN. Require the complete body, empty send queue and HTTP reply. */
static int ad_upload_reply(struct ad_net_ctx *n,int *status,ad_ui_cb_t cb,
                           struct ad_progress *p,void *ud) {
    if (n->peer_closed==2 || n->unack_len || BIO_pending(n->wbio)) return -3;
    if (ad_http_ready(n->rx_http,n->rx_http_len,status)) return 0;
    n->diag.wait_reply=1;
    int rc=ad_wait_http(n,15000,status,cb,p,ud);
    n->diag.wait_reply=0;
    return rc;
}

/* Close the local half once. Never send more data after FIN or answer RST. */
static void ad_upload_close(struct ad_net_ctx *n) {
    /* A later SD wait can still poll. Disarm the retry queue first. */
    n->diag.pending_end=n->unack_len;
    n->unack_len=0;
    if(n->peer_closed!=2) ad_send_tcp_seg(n,0x11,NULL,0);
}

static int ad_bg_abort_cb(const struct ad_progress *prog, void *ud) {
    (void)prog;
    volatile int *abort_req = (volatile int *)ud;
    return (abort_req && *abort_req) ? 1 : 0;
}

/* Probe one adopted AWDL candidate via /Discover (shared by background pre-discovery & foreground):
 *   Returns: 1 = probed OK (c->name filled!), 0 = not ready yet (retry scheduled), -2 = aborted/cancelled, -5 = user picked */
static int ad20_discover_run(struct ad_net_ctx *n, struct ad_peer_cand *c,
                                  const uint8_t *disc_pl, size_t disc_len,
                                  uint16_t *io_port, int syn_tmo_ms,
                                  ad_ui_cb_t ui_cb, struct ad_progress *prog, void *ud) {
    memcpy(n->peer_mac, c->mac, 6);
    memcpy(n->peer_ip6, c->ip6, 16);
    n->dport    = c->dport ? c->dport : 8770;
    n->peer_ver = c->ver;
    n->peer_dc  = c->dc;
    c->probe_tries++;
    ad_send_ndp_na(n);
    ad_send_icmp6_ping(n);
    usleep(8000);
    ad_send_ndp_na(n);

    *io_port += 3;
    n->disc_att++;
    int crc = ad_open_tls_conn_tmo(n, *io_port, 0x11223344u + (uint32_t)(n->disc_att) * 0x10000u,
                                   syn_tmo_ms, ui_cb, prog, ud,&c->lead.early.audit,0);
    if (n->tcp_ack != 0) n->disc_syn_ok++;
    if (crc == -2 || crc == -5) return crc;
    if (crc != 0 && n->dport != 8770) {
        n->dport = 8770;
        *io_port += 2;
        n->disc_att++;
        crc = ad_open_tls_conn_tmo(n, *io_port, 0x15223344u + (uint32_t)(n->disc_att) * 0x10000u,
                                       syn_tmo_ms, ui_cb, prog, ud,&c->lead.early.audit,1);
        if (n->tcp_ack != 0) n->disc_syn_ok++;
        if (crc == -2 || crc == -5) return crc;
    }
    if (crc == 0) {
        n->disc_tls_ok++;
        int st = 0;
        ad20_post(&c->lead.early,(unsigned)ad_now_ms());
        meet27(&n->boot27,c->mac,c->lead.early.last[0].post,2);
        int prc = ad_send_post_small(n, "/Discover", "application/octet-stream", disc_pl, disc_len, ui_cb, prog, ud);
        int wrc2 = (prc == 0) ? ad_wait_http(n, 2600, &st, ui_cb, prog, ud) : prc;
        n->disc_http_st = st ? st : wrc2;
        c->lead.early.last[0].status=(unsigned)st;
        if (wrc2 == -2) return -2;
        if (wrc2 == -5) { ad_send_tcp_seg(n, 0x11, NULL, 0); return -5; }
        if (wrc2 == 0 && st == 200) {
            c->dport = n->dport;
            c->last_seen_ms = ad_now_ms();
            ad_extract_peer_name(n->rx_http, n->rx_http_len, c->name, c->dc, c->mac);
            c->probed = 1;
            ad_send_tcp_seg(n, 0x11, NULL, 0);
            return 1;
        }
        ad_send_tcp_seg(n, 0x11, NULL, 0);
    }
    c->next_probe_ms = ad_now_ms() + 320;
    ad_send_mdns_query(n, 1);
    return 0;
}

/* Record all return paths including early UI pause and TLS failure. */
static int ad_probe_cand_discover(struct ad_net_ctx *n, struct ad_peer_cand *c,
                                  const uint8_t *disc_pl, size_t disc_len,
                                  uint16_t *io_port, int syn_tmo_ms,
                                  ad_ui_cb_t ui_cb, struct ad_progress *prog, void *ud) {
    unsigned begin=(unsigned)ad_now_ms();
    ad21_merge(&n->before21,&c->lead,c->mac,begin);
    meet27(&n->boot27,c->mac,begin,1);
    ad20_begin(&c->lead.early,begin,prog==NULL);
    int rc=ad20_discover_run(n,c,disc_pl,disc_len,io_port,syn_tmo_ms,ui_cb,prog,ud);
    ad20_end(&c->lead.early,(unsigned)ad_now_ms(),rc);
    return rc;
}

/* Silent background AWDL Force-Master + mDNS + /Discover pre-fetcher while user browses thumbnails!
 * Aborts within <=15ms when *abort_req is set so pressing INFO hands over radio in 0ms! */
static void ad_bg_discover_tick(struct ad_net_ctx *n, volatile int *abort_req) {
    if (abort_req && *abort_req) return;
    ad_net_poll(n, 15, 0, NULL);
    if (abort_req && *abort_req) return;

    long now = ad_now_ms();
    if (n->bg_port_seq < 44000) n->bg_port_seq = (uint16_t)(44000 + (now & 0x0fff));

    int need_mdns = 0;
    for (int i = 0; i < n->cand_count; i++) {
        if (n->cands[i].adopted && !n->cands[i].probed) need_mdns = 1;
    }
    if (n->peer_adopted && (need_mdns || now - n->bg_last_mdns_ms >= 2000) && now - n->bg_last_mdns_ms >= 280) {
        n->bg_last_mdns_ms = now;
        ad_send_mdns_query(n, n->bg_mdns_qu);
        n->bg_mdns_qu ^= 1;
    }

    for (int i = 0; i < n->cand_count; i++) {
        if (abort_req && *abort_req) return;
        struct ad_peer_cand *c = &n->cands[i];
        if (c->probed == 1 || !c->adopted) continue;
        if (c->probe_tries >= 20 || now < c->next_probe_ms) continue;
        /* Probe IMMEDIATELY on mDNS SRV port, or after just 350ms on standard port :8770! */
        if (c->dport == 0 && (now - c->first_adopt_ms < 350)) continue;

        uint8_t disc_pl[256];
        size_t disc_len = build_discover_plist(disc_pl, sizeof(disc_pl));
        int prc = ad_probe_cand_discover(n, c, disc_pl, disc_len, &n->bg_port_seq, 1100,
                                         ad_bg_abort_cb, NULL, (void *)abort_req);
        if (prc == 1) n->bg_disc_ok++;
        break;
    }
}

/* Keep the synchronous header in the TLS output BIO. The first HTTP chunk
 * drains it with the payload, matching the 21:49 sender's first TCP segment. */
static int ad_start_upload(struct ad_net_ctx *n, const char *hdr, int len,
                           ad_ui_cb_t cb, struct ad_progress *prog, void *ud) {
    n->rx_http_len = 0;
    n->upload_acked_bytes = 0;
    n->rate_win_bytes = 0;
    n->live_kbps = 0;
    n->in_recovery = 0;
    n->dup_acks = 0;
    n->clean_acks = 0;
    n->loss_streak = 0;
    n->pkts_since_rx = 0;
    n->consec_rtos = 0;
    n->upload_ack_seen = 0;

    ad_begin_upload(n);
    if (SSL_write(n->ssl, hdr, len) != len) return -5;
    return 0;
}

/* Stream one HTTP chunked block over TLS + flush sliding window */
static int ad_send_http_chunk(struct ad_net_ctx *n, const uint8_t *data, size_t len,
                              ad_ui_cb_t cb, struct ad_progress *prog, void *ud) {
    if (len == 0) return 0;
    char chdr[24];
    int clen = snprintf(chdr, sizeof(chdr), "%x\r\n", (unsigned)len);
    if (SSL_write(n->ssl, chdr, clen) != clen) return -5;
    size_t off = 0;
    while (off < len) {
        size_t piece = len - off;
        if (piece > 16384) piece = 16384;
        if (SSL_write(n->ssl, data + off, (int)piece) != (int)piece) return -5;
        off += piece;
        int rc = flush43(n, cb, prog, ud, 1);
        if (rc != 0) return rc;
    }
    if (SSL_write(n->ssl, "\r\n", 2) != 2) return -5;
    return ad_flush_ssl(n, cb, prog, ud);
}

/* A short, independently readable backup when the camera has not flushed its log. */
static void ad18_error_summary(struct ad_progress *p,const struct ad_diag5 *d){
    static const char *const names[]={"传输","连接","读卡","发送照片","结束传输","结束传输","等待确认","等待响应"};
    const struct ad8_tracker *j=&d->joint;
    unsigned step=j->path.closing[0]?j->path.closing[0]:j->path.step;
    if(!j->upload || step>AD18_HTTP)return;
    snprintf(p->error_summary,sizeof(p->error_summary),"%s中断，已用时 %u 秒",
             names[step],d->elapsed_ms/1000);
}

/* Run complete end-to-end Multi-File AirDrop transfer for items[0..nitems-1]! */
static int ad_run_transfer(struct ad_net_ctx *n,
                           const struct ad_send_item *items, int nitems,
                           int (*ready)(struct ad_progress *,const uint8_t **,size_t *,void *),
                           ad_prep_file_cb_t prep_file, ad_read_slice_cb_t read_slice,
                           ad_ui_cb_t ui_cb, void *ud) {
    struct ad_progress prog;
    memset(&prog, 0, sizeof(prog));
    prog.total_files = nitems;
    uint64_t total_bytes = 0;
    for (int i = 0; i < nitems; i++) total_bytes += items[i].file_size;
    prog.bytes_total = total_bytes;

    /* Reset per-transfer telemetry while PRESERVING warm AWDL Master & background-discovered peers! */
    memset(&n->stage60,0,sizeof n->stage60);
    memset(&n->radio,0,sizeof(n->radio));
    memset(&n->diag, 0, sizeof(n->diag));
    n->boot27.share=stamp27(&n->boot27,n->share_start20);
    n->boot27.pick=0;
    n->picked_slot = -1;
    n->ucast_wake_flag = 0;
    n->fifo_backpress = 0;
    n->c2_syn_ok = 0;
    n->c2_tls_ok = 0;
    n->ask_http_st = 0;
    n->up_http_st = 0;
    n->last_rc = 0;
    n->upload_t0_ms = 0;
    n->ask_started_ms = 0;
    n->connect_ms = n->ask_send_ms = n->ask_ack_ms = -1;
    n->pre_upload_retx = 0;
    n->queued_wake_retx = n->immediate_wake_retx = 0;
    n->partial_retx = n->timeout_retx = 0;
    n->data_rspec = 0x0cu;
    n->wl_mbps = 6;
    n->rate_label = "6M";
    n->retx_cnt = 0;
    n->peak_kbps = n->avg_kbps = 0;
    n->icon_bytes = 0;
    n->upload_acked_bytes = 0;
    n->tx_ok = 0;
    n->tx_err = 0;

    long boot_now = ad_now_ms();
    int valid_map[AD_MAX_PEERS];
    for (int i = 0; i < n->cand_count; i++) {
        struct ad_peer_cand *c = &n->cands[i];
        c->lead.early.cached=0;
        /* Expire stale peers (>30s unseen); reset failed probe budget for active unprobed peers */
        if (c->last_seen_ms > 0 && boot_now - c->last_seen_ms > 30000) {
            c->lead.early.expired=1;
            c->adopted = 0;
            c->probed = 0;
            continue;
        }
        if (!c->probed) {
            c->probe_tries = 0;
            c->next_probe_ms = 0;
        } else if (prog.peer_count < AD_MAX_PEERS) {
            c->lead.early.cached=1;
            int slot = prog.peer_count++;
            valid_map[slot] = i;
            strncpy(prog.peers[slot].name, c->name, sizeof(prog.peers[slot].name) - 1);
            prog.peers[slot].devclass = c->dc;
            prog.peers[slot].mac_tail[0] = c->mac[4];
            prog.peers[slot].mac_tail[1] = c->mac[5];
        }
    }

    n->warm_peers = prog.peer_count;
    if (prog.peer_count > 0) {
        prog.stage = AD_ST_PICK;
        int urc0 = ui_cb(&prog, ud);
        if (urc0 == 1) return -2;
        if (urc0 >= 100 && urc0 - 100 < prog.peer_count) n->picked_slot = urc0 - 100;
    } else {
        prog.stage = AD_ST_WAKE;
        snprintf(prog.detail, sizeof(prog.detail), "请亮屏并开启隔空投送「所有人 10 分钟」");
        if (ui_cb(&prog, ud) == 1) return -2;
        ad_start_ble_wakeup(&n->boot27);
    }

    uint8_t disc_pl[256];
    size_t disc_len = build_discover_plist(disc_pl, sizeof(disc_pl));
    uint16_t base_port = (uint16_t)(52000 + (ad_now_ms() & 0x1fff));
    int chosen_cand = -1;

    long t0 = ad_now_ms(), t_ui = t0, t_mdns = 0;
    int qu = 0;
    while (chosen_cand < 0) {
        ad_net_poll(n, 12, 0, NULL);
        long now = ad_now_ms();

        /* Timeout only if ZERO valid AirDrop devices found after 22s */
        if (prog.peer_count == 0 && now - t0 >= 22000) break;

        /* Fast 350ms active mDNS _airdrop._tcp query while unprobed devices exist */
        if (n->peer_adopted && now - t_mdns >= 350) {
            int need_mdns = (prog.peer_count == 0 && now - t0 < 10000);
            for (int i = 0; i < n->cand_count; i++)
                if (n->cands[i].adopted && n->cands[i].probed == 0) need_mdns = 1;
            if (need_mdns) {
                t_mdns = now;
                ad_send_mdns_query(n, qu);
                qu ^= 1;
            }
        }

        /* Probe any unprobed AWDL peer IMMEDIATELY on mDNS SRV port, or after 350ms on :8770! */
        for (int i = 0; i < n->cand_count; i++) {
            struct ad_peer_cand *c = &n->cands[i];
            if (c->probed == 1 || !c->adopted) continue;
            if (c->probe_tries >= 20 || now < c->next_probe_ms) continue;
            if (c->dport == 0 && (now - c->first_adopt_ms < 350)) continue;

            if (prog.peer_count == 0) {
                snprintf(prog.detail, sizeof(prog.detail), "已发现设备，正在获取名称...");
                if (ui_cb(&prog, ud) == 1) return -2;
            }

            int prc = ad_probe_cand_discover(n, c, disc_pl, disc_len, &base_port, 1150, ui_cb, &prog, ud);
            if (prc == -2) return -2;
            if (prc == -5) break;
            if (prc == 1 && prog.peer_count < AD_MAX_PEERS) {
                int slot = prog.peer_count++;
                valid_map[slot] = i;
                strncpy(prog.peers[slot].name, c->name, sizeof(prog.peers[slot].name) - 1);
                prog.peers[slot].devclass = c->dc;
                prog.peers[slot].mac_tail[0] = c->mac[4];
                prog.peers[slot].mac_tail[1] = c->mac[5];
                prog.stage = AD_ST_PICK;
            }
            break; /* Probe 1 peer per poll cycle so UI keys remain instant! */
        }

        if (n->picked_slot >= 0 && n->picked_slot < prog.peer_count) {
            chosen_cand = valid_map[n->picked_slot];
            break;
        }
        if (now - t_ui >= (prog.stage == AD_ST_PICK ? 30 : 140)) {
            t_ui = now;
            int urc = ui_cb(&prog, ud);
            if (urc == 1) return -2;
            if (prog.stage == AD_ST_PICK && urc >= 100) {
                int sel = urc - 100;
                if (sel >= 0 && sel < prog.peer_count) {
                    chosen_cand = valid_map[sel];
                    break;
                }
            }
        }
    }

    if (chosen_cand < 0) {
        prog.stage = AD_ST_ERR;
        if (!n->peer_adopted)
            snprintf(prog.detail, sizeof(prog.detail), "未发现附近设备，请开启隔空投送「所有人」");
        else
            snprintf(prog.detail, sizeof(prog.detail), "附近设备未开启可接收状态 (af=%d t=%d)", n->live_af_rx, n->rx_tcp_cnt);
        ui_cb(&prog, ud);
        return -1;
    }

    /* Lock onto user's chosen target Apple device for Conn #2 (/Ask + /Upload)! */
    long connect_start = ad_now_ms();
    n->boot27.pick=stamp27(&n->boot27,(unsigned)connect_start);
    n->diag.joint.origin = (unsigned)connect_start;
    n->diag.joint.phase = AD8_CONNECT;
    struct ad_peer_cand *target = &n->cands[chosen_cand];
    struct peer27 *target27=peer27_find(&n->boot27,target->mac,1);
    if(target27){
        memset(&target27->e[5],0,sizeof(target27->e[5]));
        memset(&target27->e[7],0,sizeof(target27->e[7]));
    }
    n->diag.detail.selected=target->lead;
    memset(&n->before21,0,sizeof(n->before21));
    ad18_select(&n->diag.joint,&target->lead);
    memset(&target->lead.early,0,sizeof(target->lead.early));
    n->diag.detail.picked=(unsigned)chosen_cand+1u;
    memcpy(n->peer_mac, target->mac, 6);
    memcpy(n->peer_ip6, target->ip6, 16);
    n->dport    = target->dport ? target->dport : 8770;
    n->peer_ver = target->ver;
    n->peer_dc  = target->dc;
    prog.peer_awdl_ver = target->ver;
    strncpy(prog.peer_name, target->name, sizeof(prog.peer_name) - 1);
    prog.peer_name[sizeof(prog.peer_name) - 1] = 0;

    prog.stage = AD_ST_CONNECT;
    snprintf(prog.detail, sizeof(prog.detail), "正在建立安全连接...");
    if (ui_cb(&prog, ud) == 1) return -2;

    ad_send_ndp_na(n);
    usleep(10000);
    ad_send_ndp_na(n);

    /* 3) Conn #2: POST /Ask (ALL selected photos in ONE transfer!) */
    char tid[40];
    uint32_t rnd = (uint32_t)ad_now_ms();
    snprintf(tid, sizeof(tid), "03AD%04X-5566-4777-8888-99AABB%06X",
             (unsigned)(rnd & 0xffff), (unsigned)((rnd * 2654435761u) & 0xffffff));

    base_port += 4;
    int c2rc = ad_open_tls_conn(n, base_port, 0x22334455u, ui_cb, &prog, ud);
    if (n->tcp_ack != 0) n->c2_syn_ok = 1;
    if (c2rc == -2) return -2;
    if (c2rc != 0) {
        n->last_rc = c2rc;
        prog.stage = AD_ST_ERR;
        snprintf(prog.detail, sizeof(prog.detail), "建立传输通道失败 (:%u t=%d)", n->dport, n->rx_tcp_cnt);
        ui_cb(&prog, ud);
        return -1;
    }
    n->c2_tls_ok = 1;
    n->connect_ms = (int)(ad_now_ms() - connect_start);
    /* Let SD reads overlap device selection and the handshake. FileSize and
     * TotalBytes must be finalized before the first /Ask byte is sent. */
    const uint8_t *icon_jp2=NULL;
    size_t icon_len=0;
    int ready_rc=ready(&prog,&icon_jp2,&icon_len,ud);
    if (ready_rc && !n->peer_closed) ad_upload_close(n);
    if (ready_rc==-2) return -2;
    if (ready_rc) {
        prog.stage=AD_ST_ERR;
        snprintf(prog.detail,sizeof(prog.detail),"无法读取所选照片");
        ui_cb(&prog,ud);
        return -1;
    }
    total_bytes=0;
    for (int i=0;i<nitems;i++) total_bytes+=items[i].file_size;
    prog.bytes_total=total_bytes;
    n->icon_bytes=(unsigned)icon_len;
    static uint8_t ask_pl[65536];
    size_t ask_len = build_ask_plist(ask_pl, sizeof(ask_pl), tid, items, nitems, icon_jp2, icon_len);
    if (ask_len == 0) { prog.stage = AD_ST_ERR; snprintf(prog.detail, sizeof(prog.detail), "构造 /Ask 失败"); ui_cb(&prog, ud); return -1; }
    long ask_start = ad_now_ms();
    n->ask_started_ms = ask_start;
    n->diag.joint.path.ask=(unsigned)ask_start-n->diag.joint.origin+1u;
    n->diag.joint.path.ask_bytes=(unsigned)ask_len;
    n->diag.joint.phase = AD8_ASK;
    int ask_rc = ad_send_post_small(n, "/Ask", "application/octet-stream", ask_pl, ask_len, ui_cb, &prog, ud);
    n->ask_send_ms = (int)(ad_now_ms() - ask_start);
    if (ask_rc != 0) {
        n->ask_started_ms = 0;
        if (ask_rc == -2) { ad_upload_close(n); return -2; }
        prog.stage = AD_ST_ERR; snprintf(prog.detail, sizeof(prog.detail), "/Ask 发送失败"); ui_cb(&prog, ud); return -1;
    }
    prog.stage = AD_ST_ASKING;
    snprintf(prog.detail, sizeof(prog.detail), "请在接收设备上点击「接受」");
    if (ui_cb(&prog, ud) == 1) { n->ask_started_ms = 0; ad_upload_close(n); return -2; }

    int status = 0;
    int wrc = ad_wait_http(n, 40000, &status, ui_cb, &prog, ud);
    n->ask_started_ms = 0;
    n->ask_http_st = status ? status : wrc;
    if (wrc == -2) { ad_upload_close(n); return -2; }
    if (wrc != 0) {
        prog.stage = AD_ST_ERR; snprintf(prog.detail, sizeof(prog.detail), "等待接受超时"); ui_cb(&prog, ud); return -1;
    }
    if (status != 200) {
        prog.stage = AD_ST_DECLINED;
        snprintf(prog.detail, sizeof(prog.detail), "对方已拒绝接收 (HTTP %d)", status);
        ui_cb(&prog, ud);
        return -4;
    }

    n->diag.joint.accepted = (unsigned)ad_now_ms() - n->diag.joint.origin + 1u;
    /* 4) Reuse the accepted TLS connection for /Upload. */
    status = 0;
    uint32_t preloaded_sz0 = items[0].file_size;
    if (prep_file(items[0].photo_idx, &preloaded_sz0, ud) != 0 || preloaded_sz0 != items[0].file_size) {
        ad_upload_close(n);
        prog.stage = AD_ST_ERR; snprintf(prog.detail, sizeof(prog.detail), "读取照片失败: %s", items[0].filename);
        ui_cb(&prog, ud); return -1;
    }

    char up_hdr[640];
    int use_dvzip = (n->peer_ver >= 0x30);
    int hlen = snprintf(up_hdr, sizeof(up_hdr),
        "POST /Upload HTTP/1.1\r\n"
        "Host: [%02x%02x::%02x%02x:%02x%02x:%02x%02x:%02x%02x]:%u\r\n"
        "Content-Type: %s\r\n"
        "TotalBytes: %llu\r\n"
        "TransferID: %s\r\n"
        "Connection: keep-alive\r\n"
        "Accept: */*\r\n"
        "User-Agent: AirDrop/1.0\r\n"
        "Accept-Language: en-us\r\n"
        "Accept-Encoding: br, gzip, deflate\r\n"
        "Transfer-Encoding: chunked\r\n\r\n",
        n->peer_ip6[0], n->peer_ip6[1], n->peer_ip6[8], n->peer_ip6[9],
        n->peer_ip6[10], n->peer_ip6[11], n->peer_ip6[12], n->peer_ip6[13],
        n->peer_ip6[14], n->peer_ip6[15], n->dport,
        use_dvzip ? "application/x-dvzip" : "application/x-cpio",
        (unsigned long long)total_bytes, tid);
    int rc = -5;
    if (hlen <= 0 || (size_t)hlen >= sizeof(up_hdr)) goto upload_err;
    n->diag.joint.path.step=AD18_HDR;
    rc = ad_start_upload(n, up_hdr, hlen, ui_cb, &prog, ud);
    if (rc != 0) goto upload_err;
    prog.stage = AD_ST_UPLOAD;
    prog.bytes_sent = 0;
    prog.cur_file = 1;
    n->diag.joint.path.file_no=1;
    strncpy(prog.cur_name, items[0].filename, sizeof(prog.cur_name) - 1);
    snprintf(prog.detail, sizeof(prog.detail), "%s  (1 / %d)", items[0].filename, nitems);
    if (ui_cb(&prog, ud) == 1) { rc = -2; goto upload_err; }

    /* 63 KiB (64,512-byte) DVZip block accumulator so BOTH compressed zlen (<= 64,540) AND
     * uncompressed slice (<= 64,512) stay strictly < 65,536 (0x10000) even on 100% incompressible JPEGs! */
    static uint8_t cpio_blk[64512];
    static uint8_t dvz_blk[65536];
    static uint8_t file_slice[32768];
    size_t blk_fill = 0;
    uint64_t cpio_written = 0;
    uint32_t mtime = (uint32_t)time(NULL);
    if (mtime < 1700000000u) mtime = 1766670000u;

    #define FLUSH_CPIO_BLOCK() do { \
        if (blk_fill > 0) { \
            uint64_t zip_start = ad_now_us(); \
            size_t fl = use_dvzip ? dvzip_frame_block(cpio_blk, blk_fill, dvz_blk, sizeof(dvz_blk), 0) \
                                  : gzip_member_block(cpio_blk, blk_fill, dvz_blk, sizeof(dvz_blk), 1); \
            uint64_t zip_elapsed=ad_now_us()-zip_start; n->diag.zip_us += zip_elapsed; /* D25 */ \
            d25_span(&n->diag.joint.audit.watch,d25_us(zip_start,(unsigned)n->upload_t0_ms),(unsigned)zip_elapsed,D25_ZIP); /* D25 */ \
            if (fl == 0) { rc = -5; goto upload_err; } \
            int crc2 = ad_send_http_chunk(n, dvz_blk, fl, ui_cb, &prog, ud); \
            if (crc2 != 0) { rc = crc2; goto upload_err; } \
            blk_fill = 0; \
        } \
    } while (0)

    #define PUSH_CPIO(ptr, sz) do { \
        const uint8_t *_p = (const uint8_t *)(ptr); size_t _rem = (sz); \
        while (_rem > 0) { \
            size_t _sp = sizeof(cpio_blk) - blk_fill; \
            size_t _tk = _rem < _sp ? _rem : _sp; \
            memcpy(cpio_blk + blk_fill, _p, _tk); \
            blk_fill += _tk; _p += _tk; _rem -= _tk; cpio_written += _tk; \
            if (blk_fill == sizeof(cpio_blk)) { FLUSH_CPIO_BLOCK(); } \
        } \
    } while (0)

    /* Leading "." directory entry (standard Apple ODC CPIO) */
    uint8_t ohdr[160];
    int oh = odc_format_hdr(ohdr, ".", 0, 0040755, 1, 2, mtime);
    PUSH_CPIO(ohdr, (size_t)oh);

    for (int fi = 0; fi < nitems; fi++) {
        prog.cur_file = fi + 1;
        n->diag.joint.path.file_no=prog.cur_file;
        strncpy(prog.cur_name, items[fi].filename, sizeof(prog.cur_name) - 1);
        snprintf(prog.detail, sizeof(prog.detail), "%s  (%d / %d)", items[fi].filename, fi + 1, nitems);
        if (ui_cb(&prog, ud) == 1) { rc = -2; goto upload_err; }

        uint32_t actual_sz = items[fi].file_size;
        if (fi > 0) {
            n->diag.joint.path.step=AD18_SD;
            uint64_t file_start = ad_now_us();
            int file_rc = prep_file(items[fi].photo_idx, &actual_sz, ud);
            uint64_t prep_elapsed=ad_now_us()-file_start; n->diag.file_us += prep_elapsed; /* D25 */
            d25_span(&n->diag.joint.audit.watch,d25_us(file_start,(unsigned)n->upload_t0_ms),(unsigned)prep_elapsed,D25_FILE); /* D25 */
            if (file_rc != 0 || actual_sz != items[fi].file_size) {
                prog.stage = AD_ST_ERR; snprintf(prog.detail, sizeof(prog.detail), "读取照片失败: %s", items[fi].filename);
                ad_end_upload(n);
                ad_upload_close(n);
                n->last_rc = -6;
                ui_cb(&prog, ud); return -1;
            }
        }
        n->diag.joint.path.step=AD18_DATA;
        char bom_path[48];
        snprintf(bom_path, sizeof(bom_path), "./%s", items[fi].filename);
        oh = odc_format_hdr(ohdr, bom_path, actual_sz, 0100644, (uint32_t)(fi + 2), 1, mtime);
        PUSH_CPIO(ohdr, (size_t)oh);

        /* Stream file data in 32 KiB slices into 64 KiB DVZip frames */
        uint32_t foff = 0;
        while (foff < actual_sz) {
            uint32_t step = actual_sz - foff;
            if (step > sizeof(file_slice)) step = (uint32_t)sizeof(file_slice);
            uint64_t read_start25=ad_now_us(); /* D25 */
            if (read_slice(foff, file_slice, step, ud) != 0) { rc = -6; goto upload_err; }
            d25_span(&n->diag.joint.audit.watch,d25_us(read_start25,(unsigned)n->upload_t0_ms),(unsigned)(ad_now_us()-read_start25),D25_FILE); /* D25 */
            ad_net_poll(n, 0, 1, NULL);
            PUSH_CPIO(file_slice, step);
            foff += step;
            ad_sync_live_upload_stats(n, &prog);
            if (ui_cb(&prog, ud) == 1) { rc = -2; goto upload_err; }
        }
    }

    n->diag.joint.path.step=AD18_TAIL;
    /* TRAILER!!! + 512-byte padding */
    oh = odc_format_hdr(ohdr, "TRAILER!!!", 0, 0, 0, 1, 0);
    PUSH_CPIO(ohdr, (size_t)oh);
    size_t pad = (512 - (size_t)(cpio_written % 512)) % 512;
    if (pad > 0) {
        uint8_t zeros[512]; memset(zeros, 0, pad);
        PUSH_CPIO(zeros, pad);
    }
    FLUSH_CPIO_BLOCK();
    #undef PUSH_CPIO
    #undef FLUSH_CPIO_BLOCK

    n->diag.joint.path.step=AD18_END;
    /* Terminate HTTP chunked stream */
    if (SSL_write(n->ssl, "0\r\n\r\n", 5) != 5) { rc = -5; goto upload_err; }
    rc = ad_flush_ssl(n, ui_cb, &prog, ud);
    if (rc != 0) goto upload_err;
    n->diag.joint.path.step=AD18_ACK;
    rc = ad_drain_unack(n, 15000, ui_cb, &prog, ud);
    if (rc && !(rc==-3 && n->peer_closed==1 && !n->unack_len)) goto upload_err;

    status = 0;
    ad_end_upload(n);
    if (n->diag.elapsed_ms > 0)
        n->avg_kbps = (uint32_t)(total_bytes * 1000ULL / n->diag.elapsed_ms / 1024ULL);
    n->diag.joint.path.step=AD18_HTTP;
    rc=ad_upload_reply(n,&status,ui_cb,&prog,ud);
    if (!rc && status == 200) {
        n->up_http_st = 200;
        n->last_rc = 0;
        ad_upload_close(n);
        prog.stage = AD_ST_DONE;
        prog.bytes_sent = prog.bytes_total;
        prog.avg_kbps = n->avg_kbps;
        prog.detail[0]=0; /* completion details are formatted by the display callback */
        ui_cb(&prog, ud);
        return 0;
    }

upload_err:
    ad_end_upload(n);
    ad_upload_close(n);
    n->last_rc = rc ? rc : -1;
    if (rc != -2) {
        if (n->rx_http_len > 0) (void)ad_http_ready(n->rx_http, n->rx_http_len, &status);
        n->up_http_st = status;
        prog.stage = AD_ST_ERR;
        ad18_error_summary(&prog,&n->diag);
        snprintf(prog.detail,sizeof(prog.detail),"%s  %d/%d  %u KB  HTTP %d  rc=%d",
                 n->peer_closed==2?"RST":n->peer_closed?"FIN":"TCP",
                 prog.cur_file,nitems,(unsigned)(n->upload_acked_bytes/1024ULL),status,n->last_rc);
        ui_cb(&prog, ud);
    }
    return rc ? rc : -1;
}

#endif
