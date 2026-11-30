/* In-camera 4-corner (and 3-shot XPan) 16-bit Bayer Mosaic DNG stitcher (V2).
 *
 * V2 upgrades (real-hardware calibrated from SHIFT001.DNG & S2RUN2.BIN):
 *   1. Exact OM-3 BAYER12 (fmt=0x407) hardware layout:
 *      - 16-byte (128-bit AXI) groups: 10 tightly-packed LE12 pixels (15 B) + 1 zero pad byte.
 *      - Exact row stride = 8576 B (536 * 16 B); frame size = 8576 * 3912 = 33,549,312 B.
 *   2. Cached DRAM acceleration (5-10x faster stitch & SD write):
 *      - Pool-3 returns uncached 0xae85ce00 (kept in s2_dng_raw_buf for DMA & pool_free).
 *      - CPU blending & fwrite operate on cached alias 0x6e85ce00 (raw - 0x40000000) with
 *        stock D-cache FLUSH (0x60070e69) around DMA & cross-core handoff.
 *   3. Boosted safe travel (+-4100 X / +-3800 Y -> 6048 x 4680 = 28.30 MP, 56.61 MB DNG).
 *   4. Self-scheduled auto-shutter via stock s2_send_event (0x600460f2):
 *      - Single shutter press in normal Single Shot fires all frames automatically
 *        (0x041b0028 1st2ndpush + 0x041b0029 2nd1strelease), no forced ♥C Drive Mode!
 */

.section .ext13,"ax"
.balign 4
.set S2_SRC_W,       5208
.set S2_SRC_H,       3912
.set S2_SRC_STRIDE,  8576          /* 536 * 16 B (fmt=0x407: 10 px in 16 B, 33,549,312 B/frame) */
.set S2_STRIP_ROWS,  16
.set S2_STRIP_BYTES, 137216        /* 16 * 8576 */
.set S2_DNG_HDR,     4096
.set S2_OX_RIGHT,    840           /* +-4100 X -> 840 px (multiple of 10!) */
.set S2_OY_BOT,      768           /* +-3800 Y -> 768 px (even, preserves RGGB) */
.set S2_CANVAS_W,    6048          /* 5208 + 840 */
.set S2_CANVAS_H4,   4680          /* 3912 + 768 (28.30 MP) */
.set S2_CANVAS_HX,   2224          /* XPan crop height (y = 844..3067) */
.set S2_STRIP_OFF,   56613376      /* 4096 + 6048*4680*2 */
.set S2_ALLOC_BYTES, 56760832      /* 56613376 + 147456 (54.13 MiB < 56 MiB verified) */
.set S2_FX0,         2770          /* 512-px horizontal feather start (multiple of 10! src_x=1930 -> +3088 B) */
.set S2_FX1,         3282
.set S2_FY0,         2084          /* 512-px vertical feather start (2084..2595, even) */
.set S2_FY1,         2596
.set S2_XPAN_Y0,     844           /* (3912 - 2224) / 2 = 844 (even) */
.set S2_F0_OFF,      23200000      /* Frame 0 raw stash inside 56.76MB canvas (23.2M + 33.55M = 56.75M < 56.76M!) */
.set S2_RAW_FULL,    33549312      /* 3912 * 8576 B (Stages 0 & 1) */
.set S2_RAW_HALF,    22263296      /* 2596 * 8576 B (Stages 2 & 3) */
.set S2_RAW_XPAN,    19073024      /* 2224 * 8576 B (XPan stages) */
.set S2_DMA_CHUNK_R, 128           /* 128 rows = 1,097,728 B per fast DMA call (~30 calls/frame, ~35ms!) */
.set S2_EV_1ST_DN,   0x02000100    /* physical shutter 1st-press (half-press) */
.set S2_EV_2ND_DN,   0x02000101    /* physical shutter 2nd-press (full-press) */
.set S2_EV_2ND_UP,   0x02010101    /* physical shutter 2nd-release */
.set S2_EV_1ST_UP,   0x02010100    /* physical shutter 1st-release */

s2_dng_raw_buf: .long 0            /* Pool-3 raw uncached pointer (for DMA & s2_pool_free) */
s2_dng_buf:     .long 0            /* Cached CPU pointer (raw - 0x40000000) for fast stitch & fwrite */
s2_raw_slots:   .long 0, 0, 0, 0   /* Uncached Pool-3 stash ptrs for frames 0..3 (slot 0 inside canvas!) */
s2_raw_cached:  .long 0, 0, 0, 0   /* Cached aliases for fast background stitching in lg_wk */
s2_dng_idx:     .long 0            /* captured frame index 0..4 (or 0..3 for XPan) */
s2_dng_mode:    .long 0            /* 1 = XPan (3 shots), 2 = 4-corner APS-C (4 shots) */
s2_dng_ready:   .long 0            /* 1 = all raw frames stashed, ready for lg_wk background stitch + flush */
s2_dng_size:    .long 0            /* total DNG file size (header + pixels) */
s2_dng_seq:     .long 0            /* SHIFT001..999 sequence counter */
s2_jpg_seq:     .long 9000         /* V18.7: fallback DCF seq (live PlayDB overrides via dcffnode_get) */
s2_dcf_dir:     .long 299          /* V18.7: live 3-digit DCF folder number (100..999, from dnode+22) */
s2_dng_t0:      .long 0            /* capture start USCLK */
s2_dng_st_ms:   .long 0            /* total capture-burst time (ms) */
s2_dng_dma_us:  .long 0            /* per-frame accumulated DMA time (us) */
s2_dng_strips:  .long 0            /* per-frame DMA chunk count */
s2_dng_fr_t0:   .long 0            /* per-frame start USCLK */
s2_dng_dma_t0:  .long 0            /* per-strip DMA start USCLK */
s2_dng_dma_ret: .long 0            /* last DMA return code */
s2_burst_active:.long 0            /* 1 = holding virtual shutter in ♥L continuous burst */
s2_burst_wdog:  .long 0            /* 80-tick (8s) safety watchdog */
s2_rel_trig:    .long 0            /* 1 = lg_wk posts delayed 1st-release (0x02010100) after 100ms */
s2_rel_sent:    .long 0            /* 1 = Frame-4 2nd-release already sent (prevents spam, logs m=6 if frame 6 fires) */
s2_drv_synced:  .long 0            /* 1 = ♥L + S-IS Off synced since boot */
s2_live_rg:     .long 0            /* V16+: live WB RG (base 128) tapped from 0x60585a8e */
s2_live_bg:     .long 0            /* V16+: live WB BG (base 128) tapped from 0x60585a8e */
s2_dng_prog:    .long 0            /* V17.2+: 0=idle, 1..100=stitch/write progress % (blocks shutter + draws corner bar) */
s2_remount_ret: .long 0            /* V18.5: return code of dcfnum_exec(cmd=0, media=0) PlayDB refresh */
s2_dcf_req:     .space 40          /* V18.5: 40-byte request struct for dcfnum_exec(cmd=0, media=0) */
s2_ape_av:      .long 0            /* V17.5: locked shooting Av captured on 1st cmd=0x0080 */
s2_ape_cnt:     .long 0            /* V17.5: count of cmd=0x0080 stop-downs in current burst */
.set S2_DNG_PROG, s2_dng_prog + 0x40000000
s2_dng_mwd:     .asciz "wd"        /* V17.5: DCF-aware write/create mode for os_fopen_ex(..., 128) */
.balign 4
s2_dng_path:    .asciz "C:\\OM3MOD\\SHIFT001.DNG"
.balign 4
s2_jpg_path:    .asciz "C:\\DCIM\\299OMSYS\\P2999001.JPG"
.balign 4
s2_dng_mr:      .asciz "r"
s2_dng_mw:      .asciz "w"
.balign 4
s2_dng_make:    .asciz "OM Digital Solutions"
.balign 4
s2_dng_model:   .asciz "OM-3"
.balign 4
/* OM-3 D65 ColorMatrix1: 9 signed rationals (num, den=10000) */
s2_dng_cm1:
 .long 8940,10000, -3320,10000, -860,10000
 .long -4220,10000, 12230,10000, 2240,10000
 .long -810,10000, 1780,10000, 6360,10000

/* s2_dng_on_frame (V7 Ultimate Zero-Stall DMA Stash):
 * Runs inside s2_bayer_probe (~30-45 ms per frame!). Stashes raw BAYER12 frames via
 * 64-bit hardware DMA into Pool-3, releases virtual ♥L shutter on Return-to-Center,
 * and hands off all CPU stitching + JPEG preview + SD writing to lg_wk background!
 * Frame = 64. */
s2_dng_on_frame:
 mov a0,(44,sp)                    /* save cic_param */
 mov (MF_CFG_SHIFT),d0
 cmp 1,d0
 beq 1f
 cmp 2,d0
 bne .Ldng_ret
1:
 mov (s2_dng_idx+0x40000000),d2    /* d2 = frame index */
 /* Check if this is the Return-to-Center shot (stage 4 in 4c, stage 3 in XPan) -> STOP BURST! */
 mov (s2_dng_ready+0x40000000),d1
 cmp 0,d1
 beq 11f
 /* Return-to-Center frame arrived!
  * First time (s2_rel_sent==0): clear s2_burst_active, post ONLY 2nd-release (0x02010101) now,
  * and arm s2_rel_trig=1 so lg_wk posts 1st-release (0x02010100) 100ms later (human timing!).
  * If a 6th frame still arrives (s2_rel_sent==1): log kind=25 m=6 with ALL OM-3 internal shutter states! */
 mov (s2_rel_sent+0x40000000),d0
 cmp 0,d0
 bne .Ldng_extra_fr
 mov 1,d0
 mov d0,(s2_rel_sent+0x40000000)
 mov d0,(s2_rel_trig+0x40000000)
 mov 10,d0
 mov d0,(S2_DNG_PROG)              /* V17.2: engage progress bar & shutter lock immediately! */
 clr d0
 mov d0,(s2_burst_active+0x40000000)
 mov d0,(s2_burst_wdog+0x40000000)
 mov d0,(s2_ape_cnt+0x40000000)
 mov d0,(s2_ape_av+0x40000000)
 mov s2_dng_log+0x40000000,a0
 mov 1,d0
 mov d0,(a0)
 mov (s2_dng_idx+0x40000000),d0
 mov d0,(4,a0)
 mov (s2_dng_st_ms+0x40000000),d0
 mov d0,(8,a0)
 mov (s2_raw_slots+4+0x40000000),d0
 mov d0,(12,a0)
 mov (s2_raw_slots+8+0x40000000),d0
 mov d0,(16,a0)
 mov (s2_raw_slots+12+0x40000000),d0
 mov d0,(20,a0)
 mov 25,d0
 mov 1,d1
 call it_tap,[d2,d3,a2,a3],24
 mov S2_EV_2ND_UP,d0
 clr d1
 mov 0,a0
 call s2_post_event,[d2,d3,a2,a3],36
 bra .Ldng_ret
.Ldng_extra_fr:
 /* Extra frame after 2nd-release! Log full OM-3 shutter state snapshot: kind=25 m=6 */
 mov s2_dng_log+0x40000000,a0
 mov 6,d0
 mov d0,(a0)
 mov (0x60360184),d0               /* trig global shutter bitmask */
 mov d0,(4,a0)
 mov (0x6036d0b0),d0               /* StillShootingTrigger 2ndOn */
 mov d0,(8,a0)
 mov (0x6036d0b4),d0               /* StillShootingTrigger 1stOn */
 mov d0,(12,a0)
 movbu (0xa31f4fc4),d0             /* 0x6044fc94 key-lock byte */
 mov d0,(16,a0)
 movhu (0x62a8ada8),d0             /* 0x60415b0a filter-active flag */
 mov d0,(20,a0)
 mov 25,d0
 mov 6,d1
 call it_tap,[d2,d3,a2,a3],24
 bra .Ldng_ret
11:
 mov (s2_dng_buf+0x40000000),a2
 cmp 0,a2
 bne .Ldng_chk_hdr
 cmp 0,d2
 bne .Ldng_ret
 mov d0,(s2_dng_mode+0x40000000)
 mov 1,d0
 mov d0,(4,sp)
 mov 1433,d0
 mov d0,(8,sp)
 mov S2_ALLOC_BYTES,d0
 mov 2,d1
 mov s2_pool_name,a0
 mov 3,a1
 call s2_pool_alloc,[d2,d3,a2,a3],52
 cmp 0,d0
 bne 12f
 /* Log kind=25 m=0: canvas Pool-3 alloc failed! */
 mov s2_dng_log+0x40000000,a0
 clr d1
 mov d1,(a0)
 mov S2_ALLOC_BYTES,d1
 mov d1,(4,a0)
 clr d1
 mov d1,(8,a0)
 mov d1,(12,a0)
 mov d1,(16,a0)
 mov d1,(20,a0)
 mov 25,d0
 clr d1
 call it_tap,[d2,d3,a2,a3],24
 bra .Ldng_ret
12:
 mov d0,(s2_dng_raw_buf+0x40000000)
 mov d0,a2
 cmp 0xa0000000,d0
 bcs 2f
 cmp 0xb8000000,d0
 bcc 2f
 add -0x40000000,a2
2:
 mov a2,(s2_dng_buf+0x40000000)
 bra .Ldng_init_hdr
.Ldng_chk_hdr:
 cmp 0,d2
 bne .Ldng_have_buf
 mov d0,(s2_dng_mode+0x40000000)
.Ldng_init_hdr:
 call FLUSH,[d2,d3],16
 mov (USCLK),d0
 mov d0,(s2_dng_t0+0x40000000)
 /* Clear raw slot tables & release latch */
 clr d0
 mov d0,(s2_rel_sent+0x40000000)
 mov d0,(s2_raw_slots+0x40000000)
 mov d0,(s2_raw_slots+4+0x40000000)
 mov d0,(s2_raw_slots+8+0x40000000)
 mov d0,(s2_raw_slots+12+0x40000000)
 mov d0,(s2_raw_cached+0x40000000)
 mov d0,(s2_raw_cached+4+0x40000000)
 mov d0,(s2_raw_cached+8+0x40000000)
 mov d0,(s2_raw_cached+12+0x40000000)
 /* Build 4 KB TIFF/DNG 1.4 header at buf[0..4095] */
 mov a2,a0
 mov (44,sp),a1
 mov (s2_dng_mode+0x40000000),d0
 call s2_dng_build_hdr,[d2,d3,a2,a3],40
.Ldng_have_buf:
 mov (s2_dng_mode+0x40000000),d0
 mov (s2_dng_idx+0x40000000),d2
 /* Strict bounds guard: never stash beyond 4 corners (or 3 XPan frames)! */
 mov 4,d1
 cmp 1,d0
 bne 45f
 mov 3,d1
45:
 cmp d1,d2
 bcc .Ldng_ret
 /* v0.5.0 Zero-Pool-0: If S2SHIFT.DAT is present (s2_a53_avail==1), do ZERO Pool-0
  * allocation & ZERO DMA during capture — lg_wk will stream the 4 saved .ORF files
  * into Cortex-A53 after the burst finishes! Otherwise blend inline on AM33 (Pool-3). */
 mov (s2_a53_avail+0x40000000),d0
 cmp 1,d0
 beq 47f
 mov (44,sp),a0                    /* cic_param */
 mov (a0),d0                       /* bayer_lo */
 mov d2,d1                         /* stage 0..3 */
 mov (s2_dng_mode+0x40000000),a1   /* mode 1 or 2 */
 mov (s2_dng_buf+0x40000000),a0    /* cached canvas base */
 call s2_dng_blend_frame,[d2,d3,a2,a3],64
47:
 /* Advance frame index; after 4th corner (or 3rd XPan), flush D-cache & signal lg_wk! */
 mov (s2_dng_idx+0x40000000),d2
 inc d2
 mov d2,(s2_dng_idx+0x40000000)
 mov (s2_dng_mode+0x40000000),d0
 mov 4,d1
 cmp 1,d0
 bne 5f
 mov 3,d1
5:
 cmp d1,d2
 bcs .Ldng_ret
 call FLUSH,[d2,d3],16             /* flush dirty L1 cache lines before handing canvas to lg_wk */
 mov (s2_dng_t0+0x40000000),d0
 mov (USCLK),d1
 sub d1,d0
 call lg_ums,[],0
 mov d0,(s2_dng_st_ms+0x40000000)
 mov 1,d0
 mov d0,(s2_dng_ready+0x40000000)
.Ldng_ret:
 ret [d2,d3,a2,a3],64

/* s2_dng_reset_seq: called when stage 0 prepare begins a new shift sequence. */
s2_dng_reset_seq:
 mov (s2_dng_ready+0x40000000),d0
 cmp 0,d0
 bne 1f
 clr d0
 mov d0,(s2_dng_idx+0x40000000)
1:
 ret [],0

/* s2_auto_trig_poll: called unconditionally from lg_wk every 100ms.
 * Releases virtual ♥L shutter when s2_rel_trig=1 or after 8s safety watchdog! */
s2_auto_trig_poll:
 mov (s2_rel_trig+0x40000000),d0
 cmp 0,d0
 bne .Lat_release
 mov (s2_burst_active+0x40000000),d0
 cmp 0,d0
 beq 9f
 mov (s2_burst_wdog+0x40000000),d0
 cmp 0,d0
 beq .Lat_release
 add -1,d0
 mov d0,(s2_burst_wdog+0x40000000)
 cmp 0,d0
 bne 9f
.Lat_release:
 /* Log kind=25 m=2: [2, rel_trig, *(0x60360184), *(0x6036d0b0), *(u8*)0xa31f4fc4, *(u16*)0x62a8ada8] */
 mov s2_sh_log+0x40000000,a0
 mov 2,d0
 mov d0,(a0)
 mov (s2_rel_trig+0x40000000),d0
 mov d0,(4,a0)
 mov (0x60360184),d0
 mov d0,(8,a0)
 mov (0x6036d0b0),d0
 mov d0,(12,a0)
 movbu (0xa31f4fc4),d0
 mov d0,(16,a0)
 movhu (0x62a8ada8),d0
 mov d0,(20,a0)
 mov 25,d0
 mov 2,d1
 call it_tap,[d2,d3,a2,a3],24
 mov (s2_rel_trig+0x40000000),d2   /* save whether this was normal delayed 1st-up (1) or wdog (0) */
 clr d0
 mov d0,(s2_rel_trig+0x40000000)
 mov d0,(s2_burst_active+0x40000000)
 mov d0,(s2_burst_wdog+0x40000000)
 mov d0,(s2_ape_cnt+0x40000000)
 mov d0,(s2_ape_av+0x40000000)
 cmp 1,d2
 beq .Lat_1st_only                 /* 2nd-up was already sent on Frame 4; now send 1st-up after 100ms! */
 mov S2_EV_2ND_UP,d0
 clr d1
 mov 0,a0
 call s2_post_event,[d2,d3,a2,a3],36
.Lat_1st_only:
 mov S2_EV_1ST_UP,d0
 clr d1
 mov 0,a0
 call s2_post_event,[d2,d3,a2,a3],36
9:
 ret [d2,d3,a2,a3],32

/* s2_dng_stash_frame: fast ~35ms hardware DMA stash of raw BAYER12 frame into Pool-3.
 * Inputs: d0 = bayer_lo, d1 = stage (0..3), a1 = mode (1=XPan, 2=4-corner).
 * Frame = 64 (locals 0..47, saved regs 48..63). */
s2_dng_stash_frame:
 mov d0,(12,sp)                    /* bayer_lo */
 mov d1,(16,sp)                    /* stage */
 mov a1,(20,sp)                    /* mode */
 mov (USCLK),d0
 mov d0,(s2_dng_fr_t0+0x40000000)
 clr d0
 mov d0,(s2_dng_dma_us+0x40000000)
 mov d0,(s2_dng_strips+0x40000000)
 mov d0,(s2_dng_dma_ret+0x40000000)
 /* Skip XPan stage 1 (center) completely! */
 mov a1,d0
 cmp 1,d0
 bne 1f
 cmp 1,d1
 beq .Lst_log
 mov S2_XPAN_Y0,d0
 mov d0,(24,sp)                    /* y_start */
 mov S2_CANVAS_HX,d0
 mov d0,(28,sp)                    /* nrows = 2224 */
 mov S2_RAW_XPAN,d0
 mov d0,(32,sp)                    /* alloc_bytes */
 bra 2f
1:
 clr d0
 mov d0,(24,sp)                    /* y_start = 0 */
 mov S2_SRC_H,d0                   /* V21.0: try full 3912 rows (33.55 MB) for all 4 frames! */
 mov S2_RAW_FULL,d2
 mov d0,(28,sp)                    /* nrows */
 mov d2,(32,sp)                    /* alloc_bytes */
2:
 /* Stage 0 reuses end of 56.76MB canvas (ZERO extra RAM!); Stages 1..3 alloc from Pool-0 */
 mov (16,sp),d1
 cmp 0,d1
 bne 3f
 mov (s2_dng_raw_buf+0x40000000),d0
 add S2_F0_OFF,d0
 bra 4f
3:
 /* Allocate stages 1..3 from OM-3 Main Image DRAM Pool-0 (arg5=0, d1=0, a1=0; 160+ MB capacity!) */
 clr d0
 mov d0,(4,sp)                     /* arg5 = 0 -> Main Image DRAM allocator (0x60542c6b) */
 mov 1435,d0
 mov d0,(8,sp)
 mov (32,sp),d0                    /* alloc_bytes (33.55 MB) */
 clr d1                            /* type = 0 */
 mov s2_pool_name,a0
 mov 0,a1                          /* pool_id = 0 */
 call s2_pool_alloc,[d2,d3,a2,a3],52
 cmp 0,d0
 bne 4f
 /* Graceful fallback for Stages 2 & 3 if Pool-0 is tight: retry 2596 rows (22.26 MB)! */
 mov (16,sp),d1
 cmp 2,d1
 bcs 31f
 mov (20,sp),d1
 cmp 2,d1
 bne 31f
 mov S2_FY1,d0
 mov d0,(28,sp)
 mov S2_RAW_HALF,d0
 mov d0,(32,sp)
 clr d1
 mov d1,(4,sp)
 mov 1435,d1
 mov d1,(8,sp)
 clr d1
 mov s2_pool_name,a0
 mov 0,a1
 call s2_pool_alloc,[d2,d3,a2,a3],52
 cmp 0,d0
 bne 4f
31:
 mov -1,d0
 mov d0,(s2_dng_dma_ret+0x40000000)
 bra .Lst_log                      /* alloc failed -> dma_ret=-1 in kind=23, skip cleanly! */
4:
 /* Store uncached ptr in s2_raw_slots[stage], cached alias in s2_raw_cached[stage], and nrows in s2_raw_rows[stage] */
 mov d0,a2                         /* dst_uncached */
 mov (16,sp),d1
 asl 2,d1
 mov s2_raw_rows+0x40000000,a0
 add d1,a0
 mov (28,sp),d0
 mov d0,(a0)
 mov s2_raw_slots+0x40000000,a0
 add d1,a0
 mov a2,(a0)
 mov a2,d0
 cmp 0xa0000000,d0
 bcs 41f
 cmp 0xb8000000,d0
 bcc 41f
 add -0x40000000,d0
41:
 mov s2_raw_cached+0x40000000,a0
 add d1,a0
 mov d0,(a0)
 /* DMA-copy nrows in 128-row (~1MB) chunks from bayer_lo + y_start*8576 -> a2! */
 mov (24,sp),d0
 mov S2_SRC_STRIDE,d1
 mulu d1,d0
 mov (12,sp),d1
 add d1,d0
 mov d0,(36,sp)                    /* cur_src */
 mov a2,(40,sp)                    /* cur_dst */
 mov (28,sp),d2                    /* rem_rows */
.Lst_loop:
 cmp 0,d2
 beq .Lst_log
 mov S2_DMA_CHUNK_R,d3
 cmp d3,d2
 bcc 5f
 mov d2,d3
5:
 mov d3,(44,sp)                    /* chunk_rows */
 mov (36,sp),d0
 mov d0,(4,sp)                     /* src_lo */
 clr d0
 mov d0,(8,sp)                     /* src_hi = 0 */
 mov (40,sp),a0                    /* dst_lo */
 mov 0,a1                          /* dst_hi = 0 */
 mov (USCLK),d1
 mov d1,(s2_dng_dma_t0+0x40000000)
 mov S2_SRC_STRIDE,d0
 mulu d3,d0                        /* byte count */
 mov d0,(32,sp)                    /* save byte count */
 call s2_dma_copy,[d2,a2],64
 exthu d0
 mov d0,(s2_dng_dma_ret+0x40000000)
 mov (s2_dng_dma_t0+0x40000000),d1
 mov (USCLK),d3
 sub d3,d1
 mov (s2_dng_dma_us+0x40000000),d3
 add d1,d3
 mov d3,(s2_dng_dma_us+0x40000000)
 mov (s2_dng_strips+0x40000000),d3
 inc d3
 mov d3,(s2_dng_strips+0x40000000)
 cmp 0,d0
 bne .Lst_log
 mov (32,sp),d0                    /* advance src & dst by byte count */
 mov (36,sp),d1
 add d0,d1
 mov d1,(36,sp)
 mov (40,sp),d1
 add d0,d1
 mov d1,(40,sp)
 mov (44,sp),d3
 sub d3,d2
 bra .Lst_loop
.Lst_log:
 /* Log kind=23 per-frame DMA stash timing: [stage, mode, frame_ms, dma_us, chunks, dma_ret] */
 mov (s2_dng_fr_t0+0x40000000),d0
 mov (USCLK),d1
 sub d1,d0
 call lg_ums,[],0
 mov s2_dng_log+0x40000000,a0
 mov (16,sp),d1
 mov d1,(a0)
 mov (20,sp),d1
 mov d1,(4,a0)
 mov d0,(8,a0)
 mov (s2_dng_dma_us+0x40000000),d1
 mov d1,(12,a0)
 mov (s2_dng_strips+0x40000000),d1
 mov d1,(16,a0)
 mov (s2_dng_dma_ret+0x40000000),d1
 mov d1,(20,a0)
 mov 23,d0
 mov (16,sp),d1
 call it_tap,[d2,d3,a2,a3],24
 ret [d2,d3,a2,a3],64

/* s2_dng_build_hdr: a0 = buf (4096 B), a1 = cic_param, d0 = mode (1=XPan, 2=4-corner).
 * Frame = 40 (locals 0..23, saved [d2,d3,a2,a3] at 24..39). */
s2_dng_build_hdr:
 mov a0,a2                         /* buf */
 mov a1,a3                         /* cic_param */
 mov d0,d3                         /* mode */
 /* Zero first 4096 bytes */
 mov a2,a0
 mov 1024,d1
 clr d0
1:
 mov d0,(a0)
 inc4 a0
 add -1,d1
 bne 1b
 /* Compute H and StripByteCounts */
 mov S2_CANVAS_H4,d2
 cmp 1,d3
 bne 2f
 mov S2_CANVAS_HX,d2
2:
 mov d2,(12,sp)                    /* H */
 mov S2_CANVAS_W,d0
 mulu d2,d0
 add d0,d0                         /* W * H * 2 */
 mov d0,(16,sp)                    /* StripByteCounts */
 add S2_DNG_HDR,d0
 mov d0,(s2_dng_size+0x40000000)
 /* TIFF header: 'II', 42, IFD0 offset = 8 */
 mov 0x002a4949,d0
 mov d0,(a2)
 mov 8,d0
 mov d0,(4,a2)
 mov 22,d0
 movhu d0,(8,a2)
 /* Copy Make (24 B), Model (8 B), ColorMatrix1 (72 B) */
 mov a2,a0; add 0x200,a0; mov s2_dng_make,a1;  mov 24,d1; call ub_cpy,[],0
 mov a2,a0; add 0x220,a0; mov s2_dng_model,a1; mov 8,d1;  call ub_cpy,[],0
 mov a2,a0; add 0x240,a0; mov s2_dng_cm1,a1;   mov 72,d1; call ub_cpy,[],0
 /* Read live 4-channel BlackLevel from cic_param + 8768, fallback 254 */
 mov a2,a0
 add 0x2c0,a0
 mov a3,a1
 add 8768,a1
 mov 4,d1
3:
 mov (a1),d0
 cmp 0,d0
 beq 4f
 cmp 1024,d0
 bcs 5f
4:
 mov 254,d0
5:
 movhu d0,(a0)
 add 2,a0
 inc4 a1
 add -1,d1
 bne 3b
 /* V17: Live camera WB (base-128 RG/BG tapped from 0x60585a8e, real-camera verified!)
  * Log kind=25 m=8: [8, s2_live_rg, s2_live_bg, s2_ae_saved, 0, chosen_rb] */
 mov s2_dng_log+0x40000000,a0
 mov 8,d0
 mov d0,(a0)
 mov (s2_live_rg+0x40000000),d0
 mov d0,(4,a0)
 mov (s2_live_bg+0x40000000),d1
 mov d1,(8,a0)
 clr d2
 mov d2,(12,a0)
 mov d2,(16,a0)
 /* Default fallback: OM-3 D65 daylight [R=512, B=400] (base 256) */
 mov 512,d2                        /* R_gain (base 256) */
 mov 400,d3                        /* B_gain (base 256) */
 /* Validate base-128 live WB: [100, 600] -> double to base 256 for AsShotNeutral [256/R, 256/256, 256/B] */
 cmp 100,d0
 bcs .Lwb_write
 cmp 600,d0
 bcc .Lwb_write
 cmp 100,d1
 bcs .Lwb_write
 cmp 600,d1
 bcc .Lwb_write
 mov d0,d2
 asl 1,d2                          /* base-128 -> base-256 */
 mov d1,d3
 asl 1,d3                          /* base-128 -> base-256 */
.Lwb_write:
 /* Write AsShotNeutral = [256/R_gain, 256/256, 256/B_gain] */
 mov a2,a0
 add 0x2a0,a0
 mov 256,d0
 mov d0,(a0)
 mov d2,(4,a0)
 mov d0,(8,a0)
 mov d0,(12,a0)
 mov d0,(16,a0)
 mov d3,(20,a0)
 /* Finish kind=25 m=8 WB diagnostic log */
 mov d2,d0
 asl 16,d0
 or d3,d0
 mov s2_dng_log+0x40000000,a0
 mov d0,(20,a0)
 mov 25,d0
 mov 8,d1
 call it_tap,[d2,d3,a2,a3],24
 /* Write 22 IFD entries starting at a0 = buf + 10 (2-byte aligned via s2_ifd_ent) */
 mov a2,a0
 add 10,a0
 mov 0x000400fe,d0; mov 1,d1;  mov 0,a1;          call s2_ifd_ent,[],0
 mov 0x00040100,d0; mov 1,d1;  mov S2_CANVAS_W,a1; call s2_ifd_ent,[],0
 mov 0x00040101,d0; mov 1,d1;  mov (12,sp),a1;    call s2_ifd_ent,[],0
 mov 0x00030102,d0; mov 1,d1;  mov 16,a1;         call s2_ifd_ent,[],0
 mov 0x00030103,d0; mov 1,d1;  mov 1,a1;          call s2_ifd_ent,[],0
 mov 0x00030106,d0; mov 1,d1;  mov 32803,a1;      call s2_ifd_ent,[],0
 mov 0x0002010f,d0; mov 21,d1; mov 0x200,a1;      call s2_ifd_ent,[],0
 mov 0x00020110,d0; mov 5,d1;  mov 0x220,a1;      call s2_ifd_ent,[],0
 mov 0x00040111,d0; mov 1,d1;  mov S2_DNG_HDR,a1; call s2_ifd_ent,[],0
 mov 0x00030115,d0; mov 1,d1;  mov 1,a1;          call s2_ifd_ent,[],0
 mov 0x00040116,d0; mov 1,d1;  mov (12,sp),a1;    call s2_ifd_ent,[],0
 mov 0x00040117,d0; mov 1,d1;  mov (16,sp),a1;    call s2_ifd_ent,[],0
 mov 0x0003828d,d0; mov 2,d1;  mov 0x00020002,a1; call s2_ifd_ent,[],0
 mov 0x0001828e,d0; mov 4,d1;  mov 0x02010100,a1; call s2_ifd_ent,[],0
 mov 0x0001c612,d0; mov 4,d1;  mov 0x00000401,a1; call s2_ifd_ent,[],0
 mov 0x0001c613,d0; mov 4,d1;  mov 0x00000101,a1; call s2_ifd_ent,[],0
 mov 0x0003c619,d0; mov 2,d1;  mov 0x00020002,a1; call s2_ifd_ent,[],0
 mov 0x0003c61a,d0; mov 4,d1;  mov 0x2c0,a1;      call s2_ifd_ent,[],0
 mov 0x0004c61d,d0; mov 1,d1;  mov 4095,a1;       call s2_ifd_ent,[],0
 mov 0x000ac621,d0; mov 9,d1;  mov 0x240,a1;      call s2_ifd_ent,[],0
 mov 0x0005c628,d0; mov 3,d1;  mov 0x2a0,a1;      call s2_ifd_ent,[],0
 mov 0x0003c65a,d0; mov 1,d1;  mov 21,a1;         call s2_ifd_ent,[],0
 ret [d2,d3,a2,a3],40

s2_ifd_ent:
 movhu d0,(a0)
 lsr 16,d0
 movhu d0,(2,a0)
 movhu d1,(4,a0)
 lsr 16,d1
 movhu d1,(6,a0)
 mov a1,d0
 movhu d0,(8,a0)
 lsr 16,d0
 movhu d0,(10,a0)
 add 12,a0
 ret [],0

/* s2_dng_blend_frame (V13 Single-Pool-3 Zero-Overlap Blender):
 *   a0 = cached pool_buf base (0x6e85ce00)
 *   d0 = bayer_lo (0x7ffb5000 / 0x81fb5000)
 *   d1 = stage (0..3 for 4-corner, 0..2 for XPan)
 *   a1 = mode (1=XPan, 2=4-corner)
 * Pulls 16 rows at a time via s2_dma_copy into raw_buf + S2_STRIP_OFF (uncached Pool-3),
 * invalidates D-cache, and blends directly into cached canvas! Runs AFTER ♥L exposes all 5 frames! */
s2_dng_blend_frame:
 mov d0,(12,sp)                    /* bayer_lo */
 mov d1,(16,sp)                    /* stage */
 mov a1,(20,sp)                    /* mode */
 mov (USCLK),d0
 mov d0,(s2_dng_fr_t0+0x40000000)
 clr d0
 mov d0,(s2_dng_dma_us+0x40000000)
 mov d0,(s2_dng_strips+0x40000000)
 mov d0,(s2_dng_dma_ret+0x40000000)
 mov a0,a2
 add S2_DNG_HDR,a2
 mov a2,(24,sp)                    /* cached canvas_base */
 mov (s2_dng_raw_buf+0x40000000),a2
 add S2_STRIP_OFF,a2
 mov a2,(28,sp)                    /* uncached DMA strip_base */
 mov a1,d0
 cmp 1,d0
 bne 1f
 cmp 1,d1                          /* XPan stage 1 (center) fully covered by Left+Right, skip! */
 beq .Lblend_done
 mov S2_XPAN_Y0,d0
 mov d0,(32,sp)
 mov S2_XPAN_Y0 + S2_CANVAS_HX,d0
 mov d0,(36,sp)
 bra 2f
1:
 clr d0
 mov d0,(32,sp)
 mov S2_SRC_H,d0
 cmp 2,d1
 bcs 11f
 mov S2_FY1,d0
11:
 mov d0,(36,sp)
2:
 mov (32,sp),d0
 mov d0,(40,sp)                    /* y_cur = y_start */
.Lstrip_loop:
 mov (40,sp),d2                    /* y_cur */
 mov (36,sp),d3                    /* y_end */
 cmp d3,d2
 bcc .Lblend_done
 sub d2,d3                         /* rem = y_end - y_cur */
 cmp S2_STRIP_ROWS,d3
 bcs 3f
 mov S2_STRIP_ROWS,d3
3:
 mov d3,(44,sp)                    /* strip_rows = min(16, rem) */
 mov S2_SRC_STRIDE,d0
 mulu d2,d0
 mov (12,sp),d1
 add d1,d0
 mov d0,(4,sp)                     /* src_lo */
 clr d0
 mov d0,(8,sp)                     /* src_hi = 0 */
 mov (28,sp),a0                    /* dst_lo = uncached strip_base */
 mov 0,a1                          /* dst_hi = 0 */
 mov (USCLK),d1
 mov d1,(s2_dng_dma_t0+0x40000000)
 mov S2_SRC_STRIDE,d0
 mulu d3,d0                        /* byte count */
 call s2_dma_copy,[d2,a2],64
 exthu d0
 mov d0,(s2_dng_dma_ret+0x40000000)
 mov (s2_dng_dma_t0+0x40000000),d1
 mov (USCLK),d3
 sub d3,d1
 mov (s2_dng_dma_us+0x40000000),d3
 add d1,d3
 mov d3,(s2_dng_dma_us+0x40000000)
 mov (s2_dng_strips+0x40000000),d3
 inc d3
 mov d3,(s2_dng_strips+0x40000000)
 cmp 0,d0
 bne .Lblend_done
 call FLUSH,[d2,d3],16             /* invalidate D-cache so cached strip reads fresh DMA bytes */
 clr d3                            /* row_in_strip = 0 */
.Lrow_loop:
 mov (44,sp),d0
 cmp d0,d3
 bcc .Lstrip_next
 mov (40,sp),d0
 add d3,d0                         /* src_y = y_cur + row_in_strip */
 mov S2_SRC_STRIDE,d1
 mulu d3,d1
 mov (s2_dng_buf+0x40000000),a0
 add S2_STRIP_OFF,a0
 add d1,a0                         /* a0 = cached src_row_ptr */
 mov (20,sp),d1                    /* mode */
 cmp 1,d1
 beq .Lxpan_row
 /* 4-corner mode: dst_y = (stage < 2) ? (src_y + S2_OY_BOT) : src_y */
 mov (16,sp),d1                    /* stage */
 mov d0,d2
 cmp 2,d1
 bcc 4f
 add S2_OY_BOT,d2
4:
 mov S2_CANVAS_W * 2,d0
 mulu d2,d0
 mov (24,sp),a1
 add d0,a1                         /* a1 = cached dst_row_ptr */
 mov d2,d0                         /* d0 = dst_y */
 call s2_blend_row_4c,[d2,d3,a2,a3],48
 bra .Lrow_next
.Lxpan_row:
 add -S2_XPAN_Y0,d0
 mov S2_CANVAS_W * 2,d1
 mulu d0,d1
 mov (24,sp),a1
 add d1,a1
 mov (16,sp),d1
 call s2_blend_row_xp,[d2,d3,a2,a3],48
.Lrow_next:
 inc d3
 bra .Lrow_loop
.Lstrip_next:
 mov (40,sp),d0
 mov (44,sp),d1
 add d1,d0
 mov d0,(40,sp)
 bra .Lstrip_loop
.Lblend_done:
 /* Log kind=23 per-frame timing: [stage, mode, frame_ms, dma_us, strips, dma_ret] */
 mov (s2_dng_fr_t0+0x40000000),d0
 mov (USCLK),d1
 sub d1,d0
 call lg_ums,[],0
 mov s2_dng_log+0x40000000,a0
 mov (16,sp),d1
 mov d1,(a0)
 mov (20,sp),d1
 mov d1,(4,a0)
 mov d0,(8,a0)
 mov (s2_dng_dma_us+0x40000000),d1
 mov d1,(12,a0)
 mov (s2_dng_strips+0x40000000),d1
 mov d1,(16,a0)
 mov (s2_dng_dma_ret+0x40000000),d1
 mov d1,(20,a0)
 mov 23,d0
 mov (16,sp),d1
 call it_tap,[d2,d3,a2,a3],24
 ret [d2,d3,a2,a3],64

/* s2_unpack_direct: fast 5-pair (10-pixel / 16-byte) unrolled unpacker with 32-bit stores!
 * Inputs: a2 = src_ptr, a3 = dst_ptr (4-byte aligned uint16_t*), d2 = pair_count, d3 = rem_in_grp (1..5). */
s2_unpack_direct:
 /* Align to 10-px boundary if d3 < 5 */
 cmp 5,d3
 beq .Lud_fast
.Lud_head:
 cmp 0,d2
 beq .Lud_done
 movbu (a2),d0
 movbu (1,a2),d1
 mov d1,a0
 and 0x0f,d1
 asl 8,d1
 or d1,d0                          /* p0 */
 mov d0,a1                         /* save p0 */
 mov a0,d1
 lsr 4,d1
 movbu (2,a2),d0
 asl 4,d0
 or d1,d0                          /* p1 */
 asl 16,d0
 mov a1,d1
 or d1,d0
 mov d0,(a3)
 add 3,a2
 add 4,a3
 add -1,d2
 add -1,d3
 bne .Lud_head
 add 1,a2                          /* skip 16th pad byte */
 mov 5,d3
.Lud_fast:
 /* Unrolled 5-pair (10 pixels, 16 src bytes -> 5 x 32-bit dst words = 20 dst bytes) */
 cmp 5,d2
 bcs .Lud_tail
 /* Pair 0: bytes 0,1,2 -> (0,a3) */
 movbu (0,a2),d0; movbu (1,a2),d1; mov d1,a0; and 0x0f,d1; asl 8,d1; or d1,d0
 mov d0,a1; mov a0,d1; lsr 4,d1; movbu (2,a2),d0; asl 4,d0; or d1,d0; asl 16,d0; mov a1,d1; or d1,d0; mov d0,(0,a3)
 /* Pair 1: bytes 3,4,5 -> (4,a3) */
 movbu (3,a2),d0; movbu (4,a2),d1; mov d1,a0; and 0x0f,d1; asl 8,d1; or d1,d0
 mov d0,a1; mov a0,d1; lsr 4,d1; movbu (5,a2),d0; asl 4,d0; or d1,d0; asl 16,d0; mov a1,d1; or d1,d0; mov d0,(4,a3)
 /* Pair 2: bytes 6,7,8 -> (8,a3) */
 movbu (6,a2),d0; movbu (7,a2),d1; mov d1,a0; and 0x0f,d1; asl 8,d1; or d1,d0
 mov d0,a1; mov a0,d1; lsr 4,d1; movbu (8,a2),d0; asl 4,d0; or d1,d0; asl 16,d0; mov a1,d1; or d1,d0; mov d0,(8,a3)
 /* Pair 3: bytes 9,10,11 -> (12,a3) */
 movbu (9,a2),d0; movbu (10,a2),d1; mov d1,a0; and 0x0f,d1; asl 8,d1; or d1,d0
 mov d0,a1; mov a0,d1; lsr 4,d1; movbu (11,a2),d0; asl 4,d0; or d1,d0; asl 16,d0; mov a1,d1; or d1,d0; mov d0,(12,a3)
 /* Pair 4: bytes 12,13,14 -> (16,a3); byte 15 skipped by add 16,a2! */
 movbu (12,a2),d0; movbu (13,a2),d1; mov d1,a0; and 0x0f,d1; asl 8,d1; or d1,d0
 mov d0,a1; mov a0,d1; lsr 4,d1; movbu (14,a2),d0; asl 4,d0; or d1,d0; asl 16,d0; mov a1,d1; or d1,d0; mov d0,(16,a3)
 add 16,a2
 add 20,a3
 add -5,d2
 bra .Lud_fast
.Lud_tail:
 cmp 0,d2
 beq .Lud_done
 movbu (a2),d0
 movbu (1,a2),d1
 mov d1,a0
 and 0x0f,d1
 asl 8,d1
 or d1,d0
 movhu d0,(a3)
 mov a0,d1
 lsr 4,d1
 movbu (2,a2),d0
 asl 4,d0
 or d0,d1
 movhu d1,(2,a3)
 add 3,a2
 add 4,a3
 add -1,d2
 bra .Lud_tail
.Lud_done:
 ret [],0

/* s2_blend_row_4c: a0 = src_row (fmt=0x407 16B=10px), a1 = dst_row (uint16_t[6048]),
 *                  d0 = dst_y (0..4679), d1 = stage (0..3).
 * Frame = 48 (locals 0..31: (4,sp)=w/cnt, (8,sp)=b1, (12,sp)=wy, (16,sp)=256-wy,
 *             (20,sp)=w_corner, (24,sp)=rem_in_grp; saved regs at 32..47). */
s2_blend_row_4c:
 mov a0,a2
 mov a1,a3
 cmp 0,d1
 beq .L4c_s0
 cmp 1,d1
 beq .L4c_s1
 cmp 2,d1
 beq .L4c_s2
 bra .L4c_s3

/* Stage 0 (TL): direct unpack 2604 pairs (5208 px) -> dst[0..5207] */
.L4c_s0:
 mov 2604,d2
 mov 5,d3
 call s2_unpack_direct,[],0
 ret [d2,d3,a2,a3],48

/* Stage 1 (TR, ox=840):
 *   x_dst = 2770..3281 (x_src = 1930..2441, byte off = 193*16 = 3088, 256 pairs): horizontal feather
 *   x_dst = 3282..6047 (x_src = 2442..5207, 1383 pairs): direct store */
.L4c_s1:
 add 3088,a2                       /* 1930 / 10 * 16 = 3088 */
 add 5540,a3                       /* 2770 * 2 = 5540 */
 mov 5,d0
 mov d0,(24,sp)                    /* rem_in_grp = 5 */
 clr d2                            /* w = 0..255 */
1:
 movbu (a2),d0
 movbu (1,a2),d1
 mov d2,(4,sp)
 mov d1,(8,sp)
 and 0x0f,d1
 asl 8,d1
 or d1,d0                          /* p0 */
 movhu (a3),d1                     /* old0 */
 mov 256,d3
 sub d2,d3
 mulu d3,d1
 mulu d2,d0
 add d1,d0
 add 128,d0
 lsr 8,d0
 movhu d0,(a3)
 mov (8,sp),d3
 lsr 4,d3
 movbu (2,a2),d0
 asl 4,d0
 or d3,d0                          /* p1 */
 mov (4,sp),d2
 movhu (2,a3),d1                   /* old1 */
 mov 256,d3
 sub d2,d3
 mulu d3,d1
 mulu d2,d0
 add d1,d0
 add 128,d0
 lsr 8,d0
 movhu d0,(2,a3)
 add 3,a2
 add 4,a3
 mov (24,sp),d0
 add -1,d0
 bne 11f
 add 1,a2
 mov 5,d0
11:
 mov d0,(24,sp)
 inc d2
 cmp 256,d2
 bcs 1b
 /* Remaining 1383 pairs -> dst[3282..6047], carrying over rem_in_grp (=4) */
 mov 1383,d2
 mov (24,sp),d3
 call s2_unpack_direct,[],0
 ret [d2,d3,a2,a3],48

/* Stage 2 (BR, ox=840, oy=0):
 *   dst_y < 2084: direct store 1639 pairs -> dst[2770..6047]
 *   2084 <= dst_y < 2596: 256 pairs bilinear partial + 1383 pairs pure vertical feather */
.L4c_s2:
 add 3088,a2                       /* x_src = 1930 */
 add 5540,a3                       /* x_dst = 2770 */
 cmp S2_FY0,d0
 bcc .L4c_s2_vblend
 mov 1639,d2
 mov 5,d3
 call s2_unpack_direct,[],0
 ret [d2,d3,a2,a3],48

.L4c_s2_vblend:
 add -S2_FY0,d0
 lsr 1,d0                          /* wy = 0..255 */
 mov d0,(12,sp)
 mov 256,d1
 sub d0,d1
 mov d1,(16,sp)                    /* 256 - wy */
 mov 5,d0
 mov d0,(24,sp)                    /* rem_in_grp = 5 */
 clr d2                            /* w = 0..255 */
1:
 mov d2,(4,sp)
 mov (16,sp),d3
 mulu d2,d3
 lsr 8,d3                          /* w_br = (w * (256 - wy)) >> 8 */
 mov d3,(20,sp)
 movbu (a2),d0
 movbu (1,a2),d1
 mov d1,(8,sp)
 and 0x0f,d1
 asl 8,d1
 or d1,d0                          /* p0 */
 mulu d3,d0
 movhu (a3),d1
 mov (12,sp),d3
 mulu d3,d1
 add d1,d0
 add 128,d0
 lsr 8,d0
 movhu d0,(a3)
 mov (8,sp),d3
 lsr 4,d3
 movbu (2,a2),d0
 asl 4,d0
 or d3,d0                          /* p1 */
 mov (20,sp),d3
 mulu d3,d0
 movhu (2,a3),d1
 mov (12,sp),d3
 mulu d3,d1
 add d1,d0
 add 128,d0
 lsr 8,d0
 movhu d0,(2,a3)
 add 3,a2
 add 4,a3
 mov (24,sp),d0
 add -1,d0
 bne 11f
 add 1,a2
 mov 5,d0
11:
 mov d0,(24,sp)
 mov (4,sp),d2
 inc d2
 cmp 256,d2
 bcs 1b
 /* Next 1383 pairs (dst[3282..6047]): pure vertical feather */
 mov 1383,d2
2:
 mov d2,(4,sp)
 movbu (a2),d0
 movbu (1,a2),d1
 mov d1,(8,sp)
 and 0x0f,d1
 asl 8,d1
 or d1,d0
 mov (16,sp),d3
 mulu d3,d0
 movhu (a3),d1
 mov (12,sp),d3
 mulu d3,d1
 add d1,d0
 add 128,d0
 lsr 8,d0
 movhu d0,(a3)
 mov (8,sp),d3
 lsr 4,d3
 movbu (2,a2),d0
 asl 4,d0
 or d3,d0
 mov (16,sp),d3
 mulu d3,d0
 movhu (2,a3),d1
 mov (12,sp),d3
 mulu d3,d1
 add d1,d0
 add 128,d0
 lsr 8,d0
 movhu d0,(2,a3)
 add 3,a2
 add 4,a3
 mov (24,sp),d0
 add -1,d0
 bne 21f
 add 1,a2
 mov 5,d0
21:
 mov d0,(24,sp)
 mov (4,sp),d2
 add -1,d2
 bne 2b
 ret [d2,d3,a2,a3],48

/* Stage 3 (BL, ox=0, oy=0):
 *   dst_y < 2084: 1385 pairs direct (dst[0..2769]) + 256 pairs horiz feather (dst[2770..3281])
 *   2084 <= dst_y < 2596: 1385 pairs vert feather + 256 pairs 4-corner bilinear add */
.L4c_s3:
 cmp S2_FY0,d0
 bcc .L4c_s3_vblend
 mov 1385,d2                       /* 1385 = 277*5 -> ends cleanly on 10px boundary! */
 mov 5,d3
 call s2_unpack_direct,[],0
 mov 5,d0
 mov d0,(24,sp)
 clr d2
2:
 mov d2,(4,sp)
 movbu (a2),d0
 movbu (1,a2),d1
 mov d1,(8,sp)
 and 0x0f,d1
 asl 8,d1
 or d1,d0
 mov 256,d3
 sub d2,d3
 mulu d3,d0
 movhu (a3),d1
 mulu d2,d1
 add d1,d0
 add 128,d0
 lsr 8,d0
 movhu d0,(a3)
 mov (8,sp),d3
 lsr 4,d3
 movbu (2,a2),d0
 asl 4,d0
 or d3,d0
 mov (4,sp),d2
 mov 256,d3
 sub d2,d3
 mulu d3,d0
 movhu (2,a3),d1
 mulu d2,d1
 add d1,d0
 add 128,d0
 lsr 8,d0
 movhu d0,(2,a3)
 add 3,a2
 add 4,a3
 mov (24,sp),d0
 add -1,d0
 bne 22f
 add 1,a2
 mov 5,d0
22:
 mov d0,(24,sp)
 inc d2
 cmp 256,d2
 bcs 2b
 ret [d2,d3,a2,a3],48

.L4c_s3_vblend:
 add -S2_FY0,d0
 lsr 1,d0
 mov d0,(12,sp)
 mov 256,d1
 sub d0,d1
 mov d1,(16,sp)
 mov 5,d0
 mov d0,(24,sp)
 mov 1385,d2
1:
 mov d2,(4,sp)
 movbu (a2),d0
 movbu (1,a2),d1
 mov d1,(8,sp)
 and 0x0f,d1
 asl 8,d1
 or d1,d0
 mov (16,sp),d3
 mulu d3,d0
 movhu (a3),d1
 mov (12,sp),d3
 mulu d3,d1
 add d1,d0
 add 128,d0
 lsr 8,d0
 movhu d0,(a3)
 mov (8,sp),d3
 lsr 4,d3
 movbu (2,a2),d0
 asl 4,d0
 or d3,d0
 mov (16,sp),d3
 mulu d3,d0
 movhu (2,a3),d1
 mov (12,sp),d3
 mulu d3,d1
 add d1,d0
 add 128,d0
 lsr 8,d0
 movhu d0,(2,a3)
 add 3,a2
 add 4,a3
 mov (24,sp),d0
 add -1,d0
 bne 12f
 add 1,a2
 mov 5,d0
12:
 mov d0,(24,sp)
 mov (4,sp),d2
 add -1,d2
 bne 1b
 clr d2
2:
 mov d2,(4,sp)
 mov 256,d3
 sub d2,d3
 mov (16,sp),d1
 mulu d1,d3
 lsr 8,d3                          /* w_bl = ((256-w)*(256-wy)) >> 8 */
 mov d3,(20,sp)
 movbu (a2),d0
 movbu (1,a2),d1
 mov d1,(8,sp)
 and 0x0f,d1
 asl 8,d1
 or d1,d0
 mulu d3,d0
 add 128,d0
 lsr 8,d0
 movhu (a3),d1
 add d1,d0
 movhu d0,(a3)
 mov (8,sp),d3
 lsr 4,d3
 movbu (2,a2),d0
 asl 4,d0
 or d3,d0
 mov (20,sp),d3
 mulu d3,d0
 add 128,d0
 lsr 8,d0
 movhu (2,a3),d1
 add d1,d0
 movhu d0,(2,a3)
 add 3,a2
 add 4,a3
 mov (24,sp),d0
 add -1,d0
 bne 23f
 add 1,a2
 mov 5,d0
23:
 mov d0,(24,sp)
 mov (4,sp),d2
 inc d2
 cmp 256,d2
 bcs 2b
 ret [d2,d3,a2,a3],48

/* s2_blend_row_xp: XPan 3-shot row blender (stage 0=Left ox=0, 1=Center skip, 2=Right ox=840). */
s2_blend_row_xp:
 mov a0,a2
 mov a1,a3
 cmp 0,d1
 beq .L4c_s0
 cmp 2,d1
 beq .L4c_s1
 ret [d2,d3,a2,a3],48

/* V18.7 s2_dcf_pick_pair:
 * Input:  a0 = 32-byte path buffer.
 * Output: writes "C:\DCIM\NNNOMSYS\PNNNMMMM.DNG\0" into [a0], where NNN is the live
 *         3-digit DCF folder number (from dnode+22, proven at 0x608b6a9b) and MMMM is
 *         the next strictly free 4-digit slot where NEITHER .JPG NOR .DNG exists.
 *         Returns d0 = chosen MMMM (1..9999). Frame = 32. */
s2_dcf_pick_pair:
 mov a0,a2
 mov s2_jpg_path,a1
 mov 32,d1
 call ub_cpy,[],0
 mov (s2_dcf_dir+0x40000000),d2
 mov (s2_jpg_seq+0x40000000),d3
 clr d0
 call dcffnode_count,[d2,d3,a2],24
 cmp 0,d0
 beq .Ldp_dir_fmt
 mov d0,d1
 clr d0
 call dcffnode_get,[d2,d3,a2,a3],36
 cmp 0,a0
 beq .Ldp_dir_fmt
 movhu (38,a0),d1                  /* live newest 4-digit file_num */
 mov d1,(4,sp)
 mov (8,a0),a1                     /* dnode = *(fnode + 8) */
 cmp 0,a1
 beq .Ldp_chk_file
 movhu (22,a1),d0                  /* live 3-digit dir_num (100..999) */
 cmp 100,d0
 bcs .Ldp_chk_file
 cmp 1000,d0
 bcc .Ldp_chk_file
 cmp d2,d0
 beq .Ldp_chk_file
 mov d0,d2                         /* folder changed (fresh card or 299->300 rollover!) */
 mov d2,(s2_dcf_dir+0x40000000)
 clr d3                            /* reset seq so new folder's file_num is adopted */
.Ldp_chk_file:
 mov (4,sp),d0
 cmp 1,d0
 bcs .Ldp_dir_fmt
 cmp 9999,d0
 bcc .Ldp_dir_fmt
 cmp d3,d0
 bls .Ldp_dir_fmt
 mov d0,d3
.Ldp_dir_fmt:
 /* Format 3-digit dir_num (d2) into a2[8..10] and a2[18..20] */
 mov d2,d0
 mov 100,d1; ext d0; div d1,d0; mov mdr,d1; add 48,d0
 movbu d0,(8,a2); movbu d0,(18,a2)
 mov d1,d0
 mov 10,d1; ext d0; div d1,d0; mov mdr,d1; add 48,d0
 movbu d0,(9,a2); movbu d0,(19,a2)
 add 48,d1
 movbu d1,(10,a2); movbu d1,(20,a2)
.Ldp_next:
 inc d3
 cmp 9999,d3
 bls .Ldp_fmt4
 mov 9999,d3
.Ldp_fmt4:
 /* Format 4-digit file_num (d3) into a2[21..24] */
 mov d3,d0
 mov 1000,d1; ext d0; div d1,d0; mov mdr,d2; add 48,d0; movbu d0,(21,a2)
 mov d2,d0
 mov 100,d1; ext d0; div d1,d0; mov mdr,d2; add 48,d0; movbu d0,(22,a2)
 mov d2,d0
 mov 10,d1; ext d0; div d1,d0; mov mdr,d2; add 48,d0; movbu d0,(23,a2)
 add 48,d2; movbu d2,(24,a2)
 /* Probe .JPG first */
 mov 74,d0; movbu d0,(26,a2)       /* 'J' */
 mov 80,d0; movbu d0,(27,a2)       /* 'P' */
 mov 71,d0; movbu d0,(28,a2)       /* 'G' */
 mov a2,a0; mov s2_dng_mr,a1
 call fopen,[],4
 cmp 0,a0
 beq .Ldp_probe_dng
 call fclose,[d2,a2,a3],16
 cmp 9999,d3
 bcs .Ldp_next
 bra .Ldp_set_dng
.Ldp_probe_dng:
 mov 68,d0; movbu d0,(26,a2)       /* 'D' */
 mov 78,d0; movbu d0,(27,a2)       /* 'N' */
 mov 71,d0; movbu d0,(28,a2)       /* 'G' */
 mov a2,a0; mov s2_dng_mr,a1
 call fopen,[],4
 cmp 0,a0
 beq .Ldp_done
 call fclose,[d2,a2,a3],16
 cmp 9999,d3
 bcs .Ldp_next
.Ldp_set_dng:
 mov 68,d0; movbu d0,(26,a2)
 mov 78,d0; movbu d0,(27,a2)
 mov 71,d0; movbu d0,(28,a2)
.Ldp_done:
 mov d3,(s2_jpg_seq+0x40000000)
 mov d3,d0
 ret [d2,d3,a2,a3],32

/* s2_dng_flush (V18.7 Paired DCIM DNG + JPEG Preview + Live PlayDB Refresh):
 * Runs in lg_wk background after the ~2s ♥L burst finishes and virtual shutter releases.
 * Stitches stashed raw frames directly from L1-cached DRAM, frees Pool-3 raw slots 1..3,
 * encodes 752x576 DCF preview JPEG, writes SHIFTNNN.DNG + P2999NNN.JPG, frees canvas,
 * and logs kind=22. Frame = 96. */
s2_dng_flush:
 /* v0.5.0: Probe C:\OM3MOD\S2SHIFT.DAT once safely from lg_wk (NEVER from shutter ISR!) */
 mov (s2_a53_avail+0x40000000),d0
 cmp 0,d0
 bne .Lfl_chk_ready
 call s2_a53_check_avail,[],4
.Lfl_chk_ready:
 mov (s2_dng_ready+0x40000000),d0
 cmp 1,d0
 beq .Lfl_is_ready
 /* While completely idle (not bursting, idx==0), track baseline dcffnode_count(0)
  * so after the next Shift burst we know the EXACT 1-based DCF indices of F0..F3! */
 mov (s2_burst_active+0x40000000),d0
 cmp 0,d0
 bne .Lfl_ret
 mov (s2_dng_idx+0x40000000),d0
 cmp 0,d0
 bne .Lfl_ret
 clr d0
 call dcffnode_count,[d2,d3,a2],24
 mov d0,(s2_orf_pre_cnt+0x40000000)
 bra .Lfl_ret
.Lfl_is_ready:
 /* Wait until ♥L virtual shutter is completely released before stitching & writing! */
 mov (s2_burst_active+0x40000000),d0
 cmp 0,d0
 bne .Lfl_ret
 mov (s2_rel_trig+0x40000000),d0
 cmp 0,d0
 bne .Lfl_ret
 clr d0
 mov d0,(s2_dng_ready+0x40000000)
 mov (s2_dng_buf+0x40000000),a2
 cmp 0,a2
 beq .Lfl_ret
 call FLUSH,[d2,d3],16             /* invalidate lg_wk D-cache before reading Pool-3 canvas */
 mov (USCLK),d0
 mov d0,(12,sp)
 /* v0.5.0 Zero-Pool-0: If S2SHIFT.DAT is present, stream the 4 saved .ORF files to A53! */
 mov (s2_a53_avail+0x40000000),d0
 cmp 1,d0
 bne .Lfl_do_jpg
 call s2_a53_run_v21,[d2,d3,a2,a3],96
 cmp 1,d0
 beq .Lfl_do_jpg                   /* A53 succeeded ("S2OK") -> encode preview JPEG & write DNG! */
 clr d3
 bra .Lfl_free                     /* No .ORF or A53 error -> free Pool-3 canvas cleanly! */
.Lfl_do_jpg:
 mov 30,d0
 mov d0,(S2_DNG_PROG)              /* V17.2: 30% -> encoding JPEG preview */
 mov (USCLK),d0
 mov d0,(64,sp)                    /* jpg_t0 */
 /* If Cortex-A53 already encoded 1120x864/416 color-calibrated preview JPEG, skip MN s2_jpg_encode! */
 mov (s2_a53_jpg_len+0x40000000),d0
 cmp 0,d0
 beq .Lfl_mn_jpg
 mov d0,(56,sp)                    /* save A53 jpg_len */
 clr d0
 mov d0,(s2_a53_jpg_len+0x40000000)
 bra .Lfl_have_jpg
.Lfl_mn_jpg:
 /* Encode 752x576 (or 752x272) Baseline YCbCr 4:2:0 JPEG preview into strip buffer! */
 mov S2_STRIP_OFF,d0
 mov d0,(s2_a53_jpg_off+0x40000000)
 clr d0
 mov d0,(s2_a53_jpg_w+0x40000000)
 mov d0,(s2_a53_jpg_h+0x40000000)
 mov a2,a0
 add S2_DNG_HDR,a0                 /* canvas_base */
 mov a2,a1
 add S2_STRIP_OFF,a1               /* out_buf (144 KB strip buf) */
 mov (s2_dng_mode+0x40000000),d0
 call s2_jpg_encode,[d2,d3,a2,a3],64
 mov d0,(56,sp)                    /* save jpg_len (outside 32B path at 24..55,sp) */
.Lfl_have_jpg:
 /* Log kind=25 m=4: [4, jpg_ms, jpg_len, s2_dng_seq, 0, 0] */
 mov (64,sp),d0
 mov (USCLK),d1
 sub d1,d0
 call lg_ums,[],0
 mov s2_dng_log+0x40000000,a0
 mov 4,d1
 mov d1,(a0)
 mov d0,(4,a0)
 mov (56,sp),d1
 mov d1,(8,a0)
 mov (s2_dng_seq+0x40000000),d1
 mov d1,(12,a0)
 clr d1
 mov d1,(16,a0)
 mov d1,(20,a0)
 mov 25,d0
 mov 4,d1
 call it_tap,[d2,d3,a2,a3],24
 mov (56,sp),d0
 cmp 0,d0
 beq .Lfl_no_ifd1
 /* Skip duplicating full-res A53 JPEG (>=1600w) inside DNG IFD1 -> write standalone P*.JPG only! */
 mov (s2_a53_jpg_w+0x40000000),d0
 cmp 1600,d0
 bcc .Lfl_no_ifd1
 /* Attach IFD1 (9 entries at buf+0x300) to DNG header pointing to appended upright JPEG preview! */
 mov 0x0300,d0
 movhu d0,(274,a2)                 /* IFD0 next_ifd = 0x300 (low) */
 clr d0
 movhu d0,(276,a2)                 /* IFD0 next_ifd = 0x300 (high) */
 mov a2,a0
 add 0x300,a0
 mov 9,d0
 movhu d0,(a0)
 add 2,a0
 mov 0x000400fe,d0; mov 1,d1; mov 1,a1; call s2_ifd_ent,[],0          /* 254 NewSubfileType=1 (preview) */
 mov (s2_a53_jpg_w+0x40000000),a1
 cmp 0,a1
 bne 10f
 mov S2_JPG_W,a1
10:
 mov 0x00040100,d0; mov 1,d1; call s2_ifd_ent,[],0                    /* 256 ImageWidth */
 mov (s2_a53_jpg_h+0x40000000),a1
 cmp 0,a1
 bne 11f
 mov (s2_dng_mode+0x40000000),d0
 mov S2_JPG_H4,a1
 cmp 1,d0
 bne 11f
 mov S2_JPG_HX,a1
11:
 mov 0x00040101,d0; mov 1,d1; call s2_ifd_ent,[],0                    /* 257 ImageLength */
 mov 0x00030103,d0; mov 1,d1; mov 7,a1; call s2_ifd_ent,[],0          /* 259 Compression=7 (JPEG) */
 mov 0x00030106,d0; mov 1,d1; mov 6,a1; call s2_ifd_ent,[],0          /* 262 Photometric=6 (YCbCr) */
 mov 0x00030112,d0; mov 1,d1; mov 1,a1; call s2_ifd_ent,[],0          /* 274 Orientation=1 (upright!) */
 mov 0x00030115,d0; mov 1,d1; mov 3,a1; call s2_ifd_ent,[],0          /* 277 SamplesPerPixel=3 */
 mov (s2_dng_size+0x40000000),a1
 mov 0x00040201,d0; mov 1,d1; call s2_ifd_ent,[],0                    /* 513 JPEGInterchangeFormat */
 mov (56,sp),a1
 mov 0x00040202,d0; mov 1,d1; call s2_ifd_ent,[],0                    /* 514 JPEGInterchangeFormatLength */
.Lfl_no_ifd1:
 call FLUSH,[d2,d3],16             /* flush dirty L1 cache lines to DRAM before FAT32 SD writes */
 mov 45,d0
 mov d0,(S2_DNG_PROG)              /* V17.2: 45% -> streaming 56 MB DNG to SD */
 /* V18.7: Pick paired live DCIM slot "C:\DCIM\NNNOMSYS\PNNNMMMM.DNG" first! */
 mov sp,a0
 add 24,a0
 call s2_dcf_pick_pair,[d2,d3,a2,a3],32
 mov d0,(s2_dng_seq+0x40000000)
 clr d3
 mov sp,a0
 add 24,a0
 mov s2_dng_mwd,a1                 /* Direct-DMA "wd" (fallback "w") with uncached Pool-3 ptr! */
 call fopen,[],4
 cmp 0,a0
 bne .Lfl_dcim_ok
 mov sp,a0
 add 24,a0
 mov s2_dng_mw,a1
 call fopen,[],4
 cmp 0,a0
 beq .Lfl_om3mod_fb                /* fallback to C:\OM3MOD\SHIFTNNN.DNG if DCIM open fails */
.Lfl_dcim_ok:
 mov 1,d0
 mov d0,(72,sp)                    /* paired DCIM mode succeeded! */
 bra .Lfl_wr_open
.Lfl_om3mod_fb:
 clr d0
 mov d0,(72,sp)
 mov sp,a0
 add 24,a0
 mov s2_dng_path,a1
 mov 24,d1
 call ub_cpy,[],0
 mov (s2_dng_seq+0x40000000),d3
.Lfl_find:
 inc d3
 cmp 1000,d3
 bcs 1f
 mov 1,d3
1:
 mov d3,d0
 mov 100,d1
 ext d0
 div d1,d0
 mov mdr,d2
 add 48,d0
 movbu d0,(39,sp)
 mov d2,d0
 mov 10,d1
 ext d0
 div d1,d0
 mov mdr,d2
 add 48,d0
 movbu d0,(40,sp)
 add 48,d2
 movbu d2,(41,sp)
 mov sp,a0
 add 24,a0
 mov s2_dng_mr,a1
 call fopen,[],4
 cmp 0,a0
 beq .Lfl_open_w
 call fclose,[d2,a2,a3],16
 cmp 999,d3
 bcs .Lfl_find
.Lfl_open_w:
 mov d3,(s2_dng_seq+0x40000000)
 clr d3
 mov sp,a0
 add 24,a0
 mov s2_dng_mw,a1
 call fopen,[],4
 cmp 0,a0
 beq .Lfl_free
.Lfl_wr_open:
 mov a0,a3
 mov (s2_dng_size+0x40000000),d2
 mov (s2_dng_raw_buf+0x40000000),d0 /* UNCACHED Pool-3 base (0xae...) for safe Direct-DMA "wd"! */
 mov d0,(16,sp)
.Lfl_wr_loop:
 cmp 0,d2
 beq .Lfl_close
 mov 4194304,d1                    /* 4 MB chunks for faster FAT32 streaming */
 cmp d1,d2
 bcc 2f
 mov d2,d1
2:
 mov (16,sp),a0
 mov 1,d0
 mov a3,a1
 call fwrite,[d2,d3,a2,a3],24
 cmp 0,d0
 beq .Lfl_close
 add d0,d3
 sub d0,d2
 mov (16,sp),a0
 add d0,a0
 mov a0,(16,sp)
 /* V17.2: advance progress bar 45% -> 90% as 4 MB DNG chunks finish */
 mov d3,d0
 lsr 20,d0                         /* written MiB (0..56) */
 mov 45,d1
 mulu d1,d0
 lsr 6,d0                          /* approx (MiB * 45) / 64 -> 0..40 */
 add 45,d0
 cmp 90,d0
 bcs 21f
 mov 90,d0
21:
 mov d0,(S2_DNG_PROG)
 bra .Lfl_wr_loop
.Lfl_close:
 /* Append embedded JPEG preview bytes to DNG ONLY for MN fallback (<1600w); full-res writes standalone! */
 mov (s2_a53_jpg_w+0x40000000),d0
 cmp 1600,d0
 bcc .Lfl_do_close
 mov (56,sp),d1                    /* jpg_len */
 cmp 0,d1
 beq .Lfl_do_close
 mov (s2_dng_raw_buf+0x40000000),a0
 mov (s2_a53_jpg_off+0x40000000),d0
 add d0,a0
 mov 1,d0
 mov a3,a1
 call fwrite,[d2,d3,a2,a3],24
 add d0,d3
.Lfl_do_close:
 mov a3,a0
 call fclose,[d2,a2,a3],16
 /* V18.7: Write paired DCF preview JPEG "C:\DCIM\NNNOMSYS\PNNNMMMM.JPG" (exact same stem
  * as the DNG!), then refresh live PlayDB & DCF counter via dcfnum_exec(cmd=0, media=0)! */
 mov (56,sp),d1
 cmp 0,d1
 beq .Lfl_free
 mov d3,(68,sp)                    /* preserve DNG written_bytes for kind=22 */
 mov (72,sp),d0
 cmp 1,d0
 beq .Lfl_jext                     /* (24,sp) already holds exact C:\DCIM\NNNOMSYS\PNNNMMMM.DNG! */
 mov sp,a0
 add 24,a0
 call s2_dcf_pick_pair,[d2,d3,a2,a3],32
.Lfl_jext:
 /* Swap extension at (24+26..24+28,sp) = (50..52,sp) from "DNG" to "JPG" */
 mov 74,d0; movbu d0,(50,sp)       /* 'J' */
 mov 80,d0; movbu d0,(51,sp)       /* 'P' */
 mov 71,d0; movbu d0,(52,sp)       /* 'G' */
 mov 92,d0
 mov d0,(S2_DNG_PROG)              /* V18.7: 92% -> writing paired DCF preview JPEG */
 mov (68,sp),d3                    /* restore DNG written_bytes for kind=22 */
 /* Direct-DMA "wd" (fallback "w") using UNCACHED Pool-3 ptr (4 KB aligned!) */
 mov sp,a0
 add 24,a0
 mov s2_dng_mwd,a1
 call fopen,[],4
 cmp 0,a0
 bne .Lfl_jopen_ok
 mov sp,a0
 add 24,a0
 mov s2_dng_mw,a1
 call fopen,[],4
 cmp 0,a0
 beq .Lfl_free
.Lfl_jopen_ok:
 mov a0,a3
 mov (s2_dng_raw_buf+0x40000000),a0
 mov (s2_a53_jpg_off+0x40000000),d0
 add d0,a0
 mov 1,d0
 mov (56,sp),d1
 mov a3,a1
 call fwrite,[d2,d3,a2,a3],24
 mov a3,a0
 call fclose,[d2,a2,a3],16
 /* V18.5: Refresh live OM-3 PlayDB & DCF counter via dcfnum_exec(cmd=0, media=0)! */
 mov 96,d0
 mov d0,(S2_DNG_PROG)
 mov s2_dcf_req,a0
 clr d0
 mov 10,d1
.Lfl_dcf_z:
 mov d0,(0,a0)
 add 4,a0
 add -1,d1
 bne .Lfl_dcf_z
 mov s2_dcf_req,a0
 call dcfnum_exec,[d2,d3,a2,a3],36
 exthu d0
 mov d0,(s2_remount_ret+0x40000000)
.Lfl_free:
 mov 1,d0
 mov d0,(4,sp)
 mov 1454,d0
 mov d0,(8,sp)
 mov (s2_dng_raw_buf+0x40000000),d0
 mov 2,d1
 mov s2_pool_name,a0
 mov 3,a1
 call s2_pool_free,[d2,d3,a2,a3],36
 clr d0
 mov d0,(s2_dng_raw_buf+0x40000000)
 mov d0,(s2_dng_buf+0x40000000)
 mov d0,(s2_dng_idx+0x40000000)
 mov d0,(s2_rel_sent+0x40000000)
 mov d0,(S2_DNG_PROG)              /* V17.2: 0 -> clear progress bar & unlock shutter! */
 mov (12,sp),d0
 mov (USCLK),d1
 sub d1,d0
 call lg_ums,[],0
 mov d0,(20,sp)
 mov s2_dng_log+0x40000000,a0
 mov (s2_dng_seq+0x40000000),d0
 mov d0,(a0)
 mov d3,(4,a0)
 mov a2,(8,a0)
 mov (s2_dng_st_ms+0x40000000),d0
 mov d0,(12,a0)
 mov (20,sp),d0
 mov d0,(16,a0)
 mov (s2_remount_ret+0x40000000),d0
 asl 8,d0
 mov (s2_dng_mode+0x40000000),d1
 or d1,d0
 mov d0,(20,a0)
 mov 22,d0
 mov (s2_dng_size+0x40000000),d1
 call it_tap,[d2,d3,a2,a3],24
.Lfl_ret:
 ret [d2,d3,a2,a3],96

/* s2_prog_draw_yuv: `call s2_prog_draw_yuv,[d2,d3,a2,a3],32`, a1 = FB_PAGES YUV422 buffer, d0 = prog (1..100).
 * V18.0: Draws a crisp 240x36 YUV422 floating progress bar (120 pixel-pairs/row, FB_PITCH = 640 B/row)
 * on the hardware-proven FB_PAGES double-buffered surface. */
s2_prog_draw_yuv:
 mov a1,(4,sp)
 cmp 100,d0
 bls 1f
 mov 100,d0
1:
 /* fill_pairs = (prog * 112) / 100, clamped [2..112] (each pair = 2 px, inner bar = 224 px wide) */
 mov 112,d1
 mulu d1,d0
 mov 100,d1
 ext d0
 div d1,d0
 cmp 2,d0
 bcc 2f
 mov 2,d0
2:
 cmp 112,d0
 bls 3f
 mov 112,d0
3:
 mov d0,d2                         /* d2 = fill_pairs (2..112) */
 clr d3                            /* y = 0..35 */
4:
 mov (4,sp),a3
 mov d3,d0
 mov 640,d1                        /* FB_PITCH = 640 bytes/row */
 mulu d1,d0
 add d0,a3
 clr d1                            /* pair x = 0..119 (240 px) */
5:
 /* 2px outer gold border: y < 2 || y >= 34 || x < 1 || x >= 119 */
 cmp 2,d3
 bcs 51f
 cmp 34,d3
 bcc 51f
 cmp 1,d1
 bcs 51f
 cmp 119,d1
 bcc 51f
 /* Dark padding frame: y < 6 || y >= 30 || x < 4 || x >= 116 */
 cmp 6,d3
 bcs 52f
 cmp 30,d3
 bcc 52f
 cmp 4,d1
 bcs 52f
 cmp 116,d1
 bcc 52f
 /* Inner fill: (x - 4) < fill_pairs */
 mov d1,d0
 add -4,d0
 cmp d2,d0
 bcc 53f
 mov 0xa8d020d0,d0                 /* bright warm gold fill (UYVY/YUYV: Y=d0, U=20, V=a8) */
 bra 54f
51:
 mov 0x98e030e0,d0                 /* crisp light-gold border */
 bra 54f
52:
 mov 0x80108010,d0                 /* dark charcoal frame */
 bra 54f
53:
 mov 0x80288028,d0                 /* mid-dark track */
54:
 mov d0,(a3)
 inc4 a3
 inc d1
 cmp 120,d1
 bcs 5b
 inc d3
 cmp 36,d3
 bcs 4b
 ret [d2,d3,a2,a3],32

.include "jpg-preview.inc"
.include "a53-shift.inc"

.balign 4
s2_dng_log: .space 24
s2_sh_log:  .space 24

/* s2_pr_hook: runs BEFORE stock trig(a0) at 0x60415216!
 * Swallows physical 2nd/1st release (and duplicate presses) while s2_burst_active==1 so BOTH
 * trig's internal key bitmask (0x60360184) AND the shooting manager stay cleanly in 2ND_PRESSED! */
s2_pr_hook:
 mov (s2_burst_active+0x40000000),d0
 cmp 1,d0
 bne 1f
 mov (16,sp),d0
 cmp S2_EV_2ND_UP,d0
 beq 2f
 cmp S2_EV_1ST_UP,d0
 beq 2f
 cmp S2_EV_2ND_DN,d0
 beq 2f
 cmp S2_EV_1ST_DN,d0
 bne 1f
2:
 mov (20,sp),d1
 call s2_shutter_trace,[d2,d3,a2,a3],24
 clr d0
 mov d0,(16,sp)
 jmp trig_resume
1:
 mov (12,sp),a0
 call trig,[d2,d3,a2,a3],36
 jmp pr_hook_after

/* s2_shutter_trace: d0 = event_word, d1 = param.
 * Logs kind=24: [ev, *(0x60360184), (s2_burst_active<<8)|*(u8*)0xa31f1cca,
 *                *(0x6036d0b0), *(u8*)0xa31f4fc4, *(u16*)0x62a8ada8]. */
s2_shutter_trace:
 mov s2_sh_log+0x40000000,a0
 mov d0,(a0)
 mov (0x60360184),d1
 mov d1,(4,a0)
 mov (s2_burst_active+0x40000000),d0
 asl 8,d0
 movbu (0xa31f1cca),d1
 or d0,d1
 mov d1,(8,a0)
 mov (0x6036d0b0),d1
 mov d1,(12,a0)
 movbu (0xa31f4fc4),d1
 mov d1,(16,a0)
 movhu (0x62a8ada8),d1
 mov d1,(20,a0)
 mov 24,d0
 mov (a0),d1
 call it_tap,[d2,d3,a2,a3],24
 ret [d2,d3,a2,a3],24

/* V12 Native ♥L Burst Frame Limiter Hook at getShootLimit (0x60d0735a):
 * Forces OM-3's own native ♥L continuous engine to count 5->4->3->2->1->0 (4c) or 4->0 (XPan)
 * and execute stock Stop:Limit (0x60ce9086) for a 100% clean, zero-runaway 2.1s burst! */
.section .hook_s2_limit,"ax"
 jmp s2_shoot_limit
 nop

.section .ext13,"ax"
s2_shoot_limit:
 mov (MF_CFG_SHIFT),d0
 cmp 2,d0
 beq .Llim_4c
 cmp 1,d0
 beq .Llim_xp
 mov 65536,d0
 jmp s2_limit_back
.Llim_4c:
 mov 5,d3
 bra .Llim_ret
.Llim_xp:
 mov 4,d3
.Llim_ret:
 /* Log kind=25 m=7: [7, shift_mode, limit, *(0x6036d0ec), 0, 0] */
 mov s2_dng_log+0x40000000,a0
 mov 7,d1
 mov d1,(a0)
 mov d0,(4,a0)
 mov d3,(8,a0)
 mov (0x6036d0ec),d1
 mov d1,(12,a0)
 clr d1
 mov d1,(16,a0)
 mov d1,(20,a0)
 mov 25,d0
 mov 7,d1
 call it_tap,[d2,d3,a2,a3],24
 mov d3,d0
 ret [d2,d3,a2,a3],28

/* V16+ Live WB Tap Hook at exp_dbg_wb (0x60585a8e, 7 bytes):
 * Captures exact live RG (d0) & BG (d1) (base 128) into s2_live_rg / s2_live_bg! */
.section .hook_s2_wb_tap,"ax"
 jmp s2_wb_tap
 nop
 nop

.section .ext13,"ax"
s2_wb_tap:
 cmp 0,d0
 beq 1f
 cmp 0,d1
 beq 1f
 exthu d0
 exthu d1
 mov d0,(s2_live_rg+0x40000000)
 mov d1,(s2_live_bg+0x40000000)
1:
 mov d1,d3
 mov (0xa337108c),d1
 jmp s2_wb_tap_resume

/* V17.8 Native sub=1 OPEN-Only Aperture Lock at cam_aperture.c (0x6017c079, 6 bytes):
 *   - cmd=0x0080 (STOP DOWN): ALWAYS run normally (sub=0) so the exposure sequencer gets genuine
 *     lens-stopped-down completion (setting sub=1 on 0x0080 deadlocked Frame 1 in V17.7 S2RUN2.BIN!).
 *     Because intermediate cmd=0x0081 (OPEN) is bypassed via sub=1, the blades are already at target Av -> 0 steps!
 *   - Intermediate cmd=0x0081 (OPEN, cnt < N): sets *(u16*)(a0+2) = 1 (sub=1 native dry-run bypass -> ZERO open!).
 *   - Final cmd=0x0081 (OPEN, cnt >= N): untouched (sub=0) -> blades smoothly open wide open ONCE at end! */
.section .hook_s2_lens_ape,"ax"
 jmp s2_lens_ape_entry
 nop

.section .fb_runtime,"ax"
/* Boot-safe trampoline: folded-LCD boot runs lens init BEFORE .ext13 finishes loading! */
s2_lens_ape_entry:
 mov (SEC_READY),d0
 and 32,d0
 beq 1f
 jmp s2_lens_ape_tap
1:
 movhu (a0),d0
 cmp 7,d0
 bne 2f
 jmp s2_lens_ape_eq7
2:
 jmp s2_lens_ape_resume

.section .ext13,"ax"
s2_lens_ape_tap:
 mov (s2_burst_active+0x40000000),d0
 cmp 1,d0
 bne 1f
 cmp 0,a0
 beq 1f
 movhu (a0),d0
 cmp 0x0080,d0
 bne 10f
 /* cmd=0x0080 (STOP DOWN): always run with sub=0 so Frame 1..4 exposure never deadlocks! */
 mov (s2_ape_cnt+0x40000000),d1
 cmp 0,d1
 bne 111f
 movhu (4,a0),d0
 mov d0,(s2_ape_av+0x40000000)
111:
 inc d1
 mov d1,(s2_ape_cnt+0x40000000)
 bra 12f
10:
 cmp 0x0081,d0
 beq 100f
 cmp 0x0083,d0
 bne 12f
 /* V17.9: cmd=0x0083 (exposure-end 44ms lens aperture release):
  * For intermediate frames (cnt < N), bypass lens motor by posting a0 directly to completion
  * queue (0x629b1e68) with OM-3's native dry-run completion handler 0x6017c63b! */
 mov (MF_CFG_SHIFT),d1
 cmp 1,d1
 beq 103f
 mov 5,d1
 bra 104f
103:
 mov 4,d1
104:
 mov (s2_ape_cnt+0x40000000),d0
 cmp d1,d0
 bcc 12f                           /* final frame reached -> allow normal 0x0083 release! */
 add -8,sp
 mov a0,(4,sp)
 mov a0,a1
 mov s2_dng_log+0x40000000,a0
 mov 10,d0
 mov d0,(a0)
 mov 0x0083,d0
 mov d0,(4,a0)
 mov 0x0001,d0                     /* mark sub=1 in trace so we see bypass fired */
 mov d0,(8,a0)
 movhu (4,a1),d0
 mov d0,(12,a0)
 mov (s2_ape_cnt+0x40000000),d0
 mov d0,(16,a0)
 mov (36,a1),d0
 mov d0,(20,a0)
 mov 25,d0
 mov 10,d1
 call it_tap,[d2,d3,a2,a3],24
 mov (4,sp),a0
 add 8,sp
 /* Post native dry-run completion to (0x629b1e68) with handler s2_lens_ape_drycb (0x6017c63b) */
 mov a0,d1
 mov (0x629b1e68),a0
 mov s2_lens_ape_drycb,a1
 clr d0
 call s2_lens_ape_post,[d2,d3,a2,a3],36
 jmp s2_lens_ape_ret
100:
 /* cmd=0x0081 (OPEN): native dry-run bypass (sub=1) for intermediate frames; allow final open! */
 mov (MF_CFG_SHIFT),d1
 cmp 1,d1
 beq 101f
 mov 5,d1                          /* 4-corner APS-C: 5 frames total */
 bra 102f
101:
 mov 4,d1                          /* 3-shot XPan: 4 frames total */
102:
 mov (s2_ape_cnt+0x40000000),d0
 cmp d1,d0
 bcc 12f                           /* final frame reached -> allow normal wide-open (sub=0)! */
 mov 1,d0
 movhu d0,(2,a0)                   /* V17.7: sub=1 native dry-run bypass -> ZERO lens MCU command! */
12:
 add -8,sp
 mov a0,(4,sp)
 mov a0,a1
 mov s2_dng_log+0x40000000,a0
 mov 10,d0
 mov d0,(a0)
 movhu (a1),d0
 mov d0,(4,a0)
 movbu (6,a1),d0
 asl 8,d0
 movhu (2,a1),d1
 or d1,d0
 mov d0,(8,a0)
 movhu (4,a1),d0
 mov d0,(12,a0)
 mov (s2_ape_cnt+0x40000000),d0
 mov d0,(16,a0)
 mov (32,a1),d0
 mov d0,(20,a0)
 mov 25,d0
 mov 10,d1
 call it_tap,[d2,d3,a2,a3],24
 mov (4,sp),a0
 add 8,sp
1:
 movhu (a0),d0
 cmp 7,d0
 bne 2f
 jmp s2_lens_ape_eq7
2:
 jmp s2_lens_ape_resume

/* V18.0 MFT Lens Serial Bus Hook at 0x607155f2 (6 stock bytes: fc dc 10 56 71 60 = mov 0x60715610,a0):
 * Only caller of 0x60715b23 (physical MFT lens aperture MCU packet send).
 * During Shift burst on Frames 1..4 (s2_ape_cnt >= 2), jump straight to stock immediate-completion
 * path 0x60715601 (call 0x602f9214; call 0x60715615) -> ZERO lens motor command, ZERO deadlock! */
.section .hook_s2_lens_bus,"ax"
 jmp s2_lens_bus_entry
 nop

.section .fb_runtime,"ax"
/* Boot-safe trampoline: guard against early folded-LCD lens init before .ext13 is loaded! */
s2_lens_bus_entry:
 mov (SEC_READY),d0
 and 32,d0
 beq 1f
 jmp s2_lens_bus_tap
1:
 mov 0x60715610,a0
 jmp s2_lens_bus_resume

.section .ext13,"ax"
s2_lens_bus_tap:
 mov (s2_burst_active+0x40000000),d0
 cmp 1,d0
 bne 9f
 mov (s2_ape_cnt+0x40000000),d0
 cmp 2,d0
 bcs 9f                            /* Frame 0 (cnt < 2) -> allow genuine stop-down! */
 /* Log kind=25 tag=11: [11, d2, s2_ape_cnt, 1(bypassed), 0, 0] */
 mov s2_dng_log+0x40000000,a0
 mov 11,d0
 mov d0,(a0)
 mov d2,(4,a0)
 mov (s2_ape_cnt+0x40000000),d0
 mov d0,(8,a0)
 mov 1,d0
 mov d0,(12,a0)
 clr d0
 mov d0,(16,a0)
 mov d0,(20,a0)
 mov 25,d0
 mov 11,d1
 call it_tap,[d2,d3,a2,a3],24
 jmp s2_lens_bus_bypass
9:
 mov 0x60715610,a0
 jmp s2_lens_bus_resume
