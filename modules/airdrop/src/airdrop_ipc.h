#ifndef AIRDROP_IPC_H
#define AIRDROP_IPC_H

#include <stdint.h>

/*
 * Pool-3 Shared Memory Map (44 MiB total = 0x02c00000 bytes)
 * Used ONLY while AIRDROP_ACTIVE == 1 (never overlaps physical film).
 *
 *  +0x00000000 .. +0x00280000 (2.5 MiB) : FB Pair 0 (TFT 800x600 pitch 1664 @ +0, EVF 1024x768 pitch 2048 @ +0x100000)
 *  +0x00280000 .. +0x00500000 (2.5 MiB) : FB Pair 1 (double buffer for tear-free UI)
 *  +0x00500000 .. +0x00501000 (4 KiB)   : struct airdrop_ctrl (uncached/O_SYNC)
 *  +0x00501000 .. +0x00511000 (64 KiB)  : struct airdrop_photo_entry[512] (128 B each, newest first)
 *  +0x00520000 .. +0x00540000 (128 KiB) : SD_THUMB_BUF (first 64 KiB of requested JPEG for fast EXIF thumbnail)
 *  +0x00540000 .. +0x00580000 (256 KiB) : AIRDROP_DAT staging (MN -> A53 unpack)
 *  +0x00580000 .. +0x00581000 (4 KiB)   : Port 14 command staging
 *  +0x00600000 .. +0x02600000 (32 MiB)  : SD_FILE_BUF (full-resolution real camera JPEG for /Upload!)
 */
#define AD_FB_PAIR_SZ     0x00280000u
#define AD_FB_EVF_OFF     0x00100000u
#define AD_CTRL_OFF       0x00500000u
#define AD_LIST_OFF       0x00501000u
#define AD_THUMB_OFF      0x00520000u
#define AD_THUMB_MAX      0x00010000u  /* 64 KiB EXIF header read */
#define AD_DAT_OFF        0x00540000u
#define AD_CMD_OFF        0x00580000u
#define AD_FILE_OFF       0x00600000u
#define AD_FILE_MAX       0x02000000u  /* 32 MiB max single JPEG */

#define AD_CTRL_MAGIC     0x49554441u  /* "ADUI" */
#define AD_MAX_PHOTOS     512
#define AD_KEY_RING_SZ    32

/* Normalized key codes written by MN103E fb_event into ctrl->keys[] */
#define AD_KEY_UP         1
#define AD_KEY_DOWN       2
#define AD_KEY_LEFT       3
#define AD_KEY_RIGHT      4
#define AD_KEY_OK         5
#define AD_KEY_MENU       6
#define AD_KEY_INFO       7
#define AD_KEY_PLAY       8
#define AD_KEY_DELETE     9
#define AD_KEY_S2         10
#define AD_KEY_RDIAL_NEXT 11  /* Rear dial CW  -> Zoom In  (5x4 -> 4x3 -> 3x2 -> 1x1) */
#define AD_KEY_RDIAL_PREV 12  /* Rear dial CCW -> Zoom Out (1x1 -> 3x2 -> 4x3 -> 5x4) */
#define AD_KEY_FDIAL_NEXT 13  /* Front dial CW  -> Scroll Next (+1) */
#define AD_KEY_FDIAL_PREV 14  /* Front dial CCW -> Scroll Prev (-1) */

/* SD read RPC commands (A53 writes sd_idx & sd_cmd != 0; MN103E executes & sets sd_cmd = 0) */
#define AD_SD_IDLE        0
#define AD_SD_READ_THUMB  1  /* Read up to 64 KiB of photo[sd_idx] into AD_THUMB_OFF */
#define AD_SD_READ_FULL   2  /* Read full file of photo[sd_idx] into AD_FILE_OFF */
#define AD_SD_STAT_SIZE   3  /* Stat file size of photo[sd_idx] into sd_bytes (fast) */

struct airdrop_photo_entry {
    char     path[64];       /* e.g. "C:\\DCIM\\100OLYMP\\P4120001.JPG" */
    char     name[24];       /* e.g. "P4120001.JPG" */
    uint32_t file_size;      /* 0 until stat/read */
    uint32_t dos_date;       /* packed FAT date/time or 0 */
    uint32_t reserved[8];
}; /* exactly 128 bytes */

struct airdrop_ctrl {
    volatile uint32_t magic;        /* +0:  "ADUI" */
    volatile uint32_t req_mode;     /* +4:  1 = Multi-select gallery, other values reserved */
    volatile uint32_t photo_count;  /* +8:  number of valid entries in PHOTO_LIST (0..512) */
    volatile uint32_t active_fb;    /* +12: 0 or 1 (which FB pair MN displays on IMG2) */
    volatile uint32_t fb_seq;       /* +16: incremented by A53 on every frame publish */
    volatile uint32_t exit_flag;    /* +20: A53 sets 1 when cleanly finished -> MN shuts down */
    volatile uint32_t a53_alive;    /* +24: A53 heartbeat counter */
    volatile uint32_t sd_cmd;       /* +28: 0=idle, 1=read thumb(64K), 2=read full, 3=stat */
    volatile uint32_t sd_idx;       /* +32: photo index for sd_cmd */
    volatile uint32_t sd_bytes;     /* +36: bytes read / file size returned by MN */
    volatile uint32_t sd_err;       /* +40: 0=ok, non-zero=error */
    volatile uint32_t key_head;     /* +44: written by MN103E (mod 32) */
    volatile uint32_t key_tail;     /* +48: written by A53 (mod 32) */
    volatile uint32_t log_len,log_result,log_cap; /* +52..63, a18 only */
    volatile uint32_t keys[AD_KEY_RING_SZ]; /* +64..191 */
    volatile uint32_t checkpoint[83]; /* +192..523, immutable until log_len clears */
};

#endif
