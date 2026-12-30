#include <stdint.h>
#include "ad_sdio.h"
#include "policy/slots.h"
#include "stats/radio_types.h"

typedef int   (*wlc_ioctl_fn)(void *wlc, int cmd, void *arg, int len, void *wlc_if);
typedef int   (*wl_send_fn)(void *src, void *dev, void *lb);
typedef int   (*memcpy_fn)(void *dst, const void *src, int len);
typedef void* (*memset_fn)(void *dst, int val, int len);
typedef void* (*pkt_get_fn)(void *osh, unsigned int len);
typedef void* (*pkt_free_fn)(void *osh, void *p, int send);
typedef int   (*wlc_d11hdrs_fn)(void *wlc, void *p, void *scb, int short_pre,
                                unsigned int frag, unsigned int nfrag, unsigned int queue,
                                int next_frag_len, int key, int rspec_override);
typedef void* (*wlc_get_txh_fn)(void *wlc, void *p, void *txh);
typedef void  (*wlc_txfifo_fn)(void *wlc, int fifo, void *p, void *txh,
                               unsigned char commit, char txpktpend);

#define ROM_WLC_IOCTL    ((wlc_ioctl_fn)(0x0081A3C8 | 1))
#define ROM_WL_SEND      ((wl_send_fn)(0x00818F28 | 1))
#define ROM_MEMCPY       ((memcpy_fn)(0x00806FA4 | 1))
#define ROM_MEMSET       ((memset_fn)(0x008070AC | 1))
#define ROM_PKT_GET      ((pkt_get_fn)(0x008928FC | 1))
#define ROM_PKT_FREE     ((pkt_free_fn)(0x0080C144 | 1))
#define ROM_WLC_D11HDRS  ((wlc_d11hdrs_fn)(0x008929FC | 1))
#define ROM_WLC_GET_TXH  ((wlc_get_txh_fn)(0x0082B8FC | 1))
#define ROM_WLC_TXFIFO   ((wlc_txfifo_fn)(0x00834194 | 1))

#define NEX_PING             407
#define NEX_MEM_READ         408
#define NEX_INJECT_RAW_80211 409

/* Reserved RAM: 0x00038800..0x00038fff (2 KB)
 *   0x00038800: b.w wlc_ioctl_hook (patched into fw + 0x020928 -> 0x00038801)
 *   0x00038804: b.w wl_send_hook   (patched into fw + 0x0177f0 -> 0x00038805)
 *   0x00038808..0x00038dbf: code
 *   0x00038dc0..0x00038dff: STATIC_STATE ([0]=wlc, [1]=fast_tx_ok, [2]=fast_tx_nobuf, [3]=moff, [4..5]=latest ticket and 32-bit receive history)
 *   0x00038e00..0x00038e7f: STATIC_DBG
 *   0x00038e80..0x00038eff: STATIC_TXH_FAST (wl_send_hook scratch)
 *   0x00038f00..0x00038fff: STATIC_TXH      (wlc_ioctl_hook scratch)
 */
#define STATIC_STATE    ((volatile uint32_t *)0x00038DC0u)
#define STATIC_DBG      ((uint32_t *)0x00038E00u)
#define STATIC_TXH_FAST ((void *)0x00038E80u)
#define STATIC_TXH      ((void *)0x00038F00u)

/* First 64 B of the zero-initialized, reserved 128 B debug area. */
#define FIFO37 ((volatile struct fifo37 *)STATIC_DBG)
static inline unsigned pending37(const uint32_t *w) {
    const volatile uint16_t *pending=(const volatile uint16_t *)(uintptr_t)w[7];
    return pending ? pending[15] : 65535u;
}
static inline void count37(unsigned pre,unsigned post,unsigned group,int rate) {
    volatile struct fifo37 *q=FIFO37;
    q->frames++;q->unicast+=!group;
    if(rate==0x60)q->new48++;
    if(rate==0x48)q->new36++;
    if(pre>1024 || post>1024){q->bad++;return;}
    /* Equal samples are ambiguous because completions may race submission. */
    q->flat+=post<=pre;
    q->sum+=pre;
    q->hist[pre<3?pre:pre<5?3:pre<9?4:5]++;
}

struct sk_buff_min {
    uint32_t mem;
    uint32_t offsets;
    uint8_t *data;     /* +0x08 */
    uint16_t len;      /* +0x0c */
    uint16_t flags;    /* +0x0e */
};

__asm__(
    ".section .text.entry,\"ax\",%progbits\n"
    ".thumb\n"
    ".syntax unified\n"
    ".global _patch_entry\n"
    "_patch_entry:\n"
    "  b.w wlc_ioctl_hook\n"
    "  b.w wl_send_hook\n"
);

__attribute__((used))
int wlc_ioctl_hook(void *wlc, int cmd, void *arg, int len, void *wlc_if) {
    if (wlc) STATIC_STATE[0] = (uint32_t)(uintptr_t)wlc;

    if (cmd == NEX_PING && arg && len >= 8) {
        uint32_t *u = (uint32_t *)arg;
        if(len==sizeof(struct fifo37) && u[0]==~F37_MAGIC && wlc) {
            FIFO37->magic=F37_MAGIC;
            FIFO37->now=pending37(wlc);
            for(unsigned i=0;i<sizeof(struct fifo37)/4u;i++)
                u[i]=((volatile uint32_t *)STATIC_DBG)[i];
            return 0;
        }
        u[0] = 0x44524941u;
        u[1] = STATIC_STATE[1]; /* fast_tx_ok count! */
        if (len >= 12) u[2] = STATIC_STATE[2]; /* allocation + envelope rejects */
        if (len >= 16) u[3] = AD_SDIO_ABI;
        if ((len==20 || len==28) && wlc) u[4]=pending37(wlc);
        if(len==28){u[5]=STATIC_STATE[4];u[6]=STATIC_STATE[5];}
        return 0;
    }
    if (cmd == NEX_MEM_READ && arg && len >= 4) {
        uint32_t addr = *(uint32_t *)arg;
        if (len > 4) ROM_MEMCPY((uint8_t *)arg + 4, (const void *)(uintptr_t)addr, len - 4);
        return 0;
    }
    if (cmd == NEX_INJECT_RAW_80211 && arg && len >= 28 && len <= 1604) {
        uint32_t word0 = *(uint32_t *)arg;
        uint32_t stage = word0 & 0xffu;
        int rspec = (int)((word0 >> 16) & 0xffu);
        if (rspec == 0) rspec = 0x0c;
        uint8_t *frame = (uint8_t *)arg + 4;
        int flen = len - 4;

        uint32_t *wu = (uint32_t *)wlc;
        void *osh  = (void *)(uintptr_t)wu[1];
        void *band = (void *)(uintptr_t)wu[8];
        if (!osh || !band) return -1;
        void *hwrs_scb = (void *)(uintptr_t)((uint32_t *)band)[6];
        if (!hwrs_scb) return -2;

        struct sk_buff_min *p = (struct sk_buff_min *)ROM_PKT_GET(osh, (unsigned int)flen + 202u);
        if (!p) {FIFO37->alloc_fail++;return -3;}

        p->data += 202;
        p->len  -= 202;
        ROM_MEMCPY(p->data, frame, flen);
        if (stage == 1) {
            ROM_PKT_FREE(osh, p, 1);
            return 0;
        }

        (void)ROM_WLC_D11HDRS(wlc, p, hwrs_scb, 0, 0, 1, 1, 0, 0, rspec);
        if (stage == 20) {
            ROM_PKT_FREE(osh, p, 1);
            return 0;
        }

        *(void **)((uint8_t *)p + 0x28) = hwrs_scb;
        ROM_MEMSET(STATIC_TXH, 0, 128);
        ROM_WLC_GET_TXH(wlc, p, STATIC_TXH);
        if (stage == 21) {
            ROM_PKT_FREE(osh, p, 1);
            return 0;
        }

        unsigned before=pending37(wu);
        ROM_WLC_TXFIFO(wlc, 1, p, STATIC_TXH, 1, 1);
        count37(before,pending37(wu),frame[4]&1u,rspec);
        return 0;
    }
    return ROM_WLC_IOCTL(wlc, cmd, arg, len, wlc_if);
}

/* SDIO data channel for new upload segments only. */
__attribute__((used))
int wl_send_hook(void *src, void *dev, struct sk_buff_min *lb) {
    void *wlc = (void *)(uintptr_t)STATIC_STATE[0];
    if (!wlc || !lb || !lb->data || lb->len < 18) {
        return ROM_WL_SEND(src, dev, lb);
    }
    uint8_t *d = lb->data;
    int llen = (int)lb->len;
    int moff = -1;
    for (int i = 8; i <= 36 && i + 4 <= llen; i++) {
        if (d[i] == 0x88 && d[i + 1] == 0xb5 && d[i + 2] == 0xad && d[i + 3] == 0x33) {
            moff = i;
            break;
        }
    }
    if (moff < 0) {
        return ROM_WL_SEND(src, dev, lb);
    }

    uint32_t *wu = (uint32_t *)wlc;
    void *osh  = (void *)(uintptr_t)wu[1];
    void *band = (void *)(uintptr_t)wu[8];
    if (!osh || !band) return ROM_WL_SEND(src, dev, lb);
    void *hwrs_scb = (void *)(uintptr_t)((uint32_t *)band)[6];
    if (!hwrs_scb) return ROM_WL_SEND(src, dev, lb);

    int flen = ad_sdio_size(d + moff, llen - moff);
    if (flen <= 0) {
        if (flen == 0) {
            STATIC_STATE[1]++;
            STATIC_STATE[3] = (uint32_t)moff;
        } else {
            STATIC_STATE[2]++;
        }
        ROM_PKT_FREE(osh, lb, 1);
        return 0;
    }
    uint32_t ticket=tag_id46(d+moff);
    uint8_t rspec_b = d[moff + 4];
    int hdr_end = moff + AD_TAG_LEN;
    struct sk_buff_min *p = (struct sk_buff_min *)ROM_PKT_GET(osh, (unsigned int)flen + 202u);
    if (!p) {
        STATIC_STATE[2] = STATIC_STATE[2] + 1u;
        ROM_PKT_FREE(osh, lb, 1);
        return 0;
    }

    p->data += 202;
    p->len = (uint16_t)flen;
    ROM_MEMCPY(p->data, d + hdr_end, flen);
    /* Immediately free incoming SDIO lbuf (send=1 returns SDIO TX credit to Linux brcmfmac!) */
    ROM_PKT_FREE(osh, lb, 1);

    int rspec = (rspec_b != 0) ? (int)rspec_b : 0x0c;
    (void)ROM_WLC_D11HDRS(wlc, p, hwrs_scb, 0, 0, 1, 1, 0, 0, rspec);
    *(void **)((uint8_t *)p + 0x28) = hwrs_scb;
    ROM_MEMSET(STATIC_TXH_FAST, 0, 128);
    ROM_WLC_GET_TXH(wlc, p, STATIC_TXH_FAST);
    unsigned before=pending37(wu);
    ROM_WLC_TXFIFO(wlc, 1, p, STATIC_TXH_FAST, 1, 1);
    /* Only unicast photo data is admitted to this queue. */
    count37(before,pending37(wu),0,rspec);
    /* Track SDIO queue order after the FIFO call. No RF ACK is inferred. */
    uint32_t top=STATIC_STATE[4],delta=ticket-top;
    if((int32_t)delta>0){
        STATIC_STATE[5]=(delta<32?STATIC_STATE[5]<<delta:0)|1u;
        STATIC_STATE[4]=ticket;
    }else if(top-ticket<32) STATIC_STATE[5]|=1u<<(top-ticket);
    STATIC_STATE[1] = STATIC_STATE[1] + 1u;
    return 0;
}
