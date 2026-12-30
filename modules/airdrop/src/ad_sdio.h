#ifndef AD_SDIO_H
#define AD_SDIO_H

#include <stdint.h>

/* Private A53 <-> M3 TX envelope. All offsets here are relative to EtherType.
 * Read bytes individually: the SDIO buffer may have a prefix and tail padding. */
enum { AD_ETH_TYPE = 12, AD_TAG_LEN = 11, AD_FRAME_OFF = AD_ETH_TYPE + AD_TAG_LEN,
       AD_MIN_FRAME = 24, AD_MAX_FRAME = 1480, AD_SILENT_PROBE = 0xff };
#define AD_SDIO_ABI 0x41443436u

static inline void ad_sdio_tag(uint8_t *tag, uint8_t rate, unsigned len) {
    tag[0] = 0x88; tag[1] = 0xb5; tag[2] = 0xad; tag[3] = 0x33;
    tag[4] = rate;
    tag[5] = (uint8_t)(len >> 8);
    tag[6] = (uint8_t)len;
    tag[7]=tag[8]=tag[9]=tag[10]=0;
}
static inline uint32_t tag_id46(const uint8_t *t){
    return ((uint32_t)t[7]<<24)|((uint32_t)t[8]<<16)|((uint32_t)t[9]<<8)|t[10];
}

/* Returns -1 for invalid/truncated data, 0 for a probe, or the exact frame size. */
static inline int ad_sdio_size(const uint8_t *tag, int available) {
    if (available < AD_TAG_LEN) return -1;
    int len = (tag[5] << 8) | tag[6];
    if (tag[4] == AD_SILENT_PROBE) return len == 0 ? 0 : -1;
    if (len < AD_MIN_FRAME || len > AD_MAX_FRAME || len > available - AD_TAG_LEN) return -1;
    return len;
}

#endif
