/* Screen-test diagnostics. No card access from DISPLAY, no new hooks.
 * Counters only advance while armed. Text uses the existing DEBUG/card/release
 * logger and is bounded by lg_lim. MMIO snapshots are read-only, non-atomic.
 */
fs_diag_capture:                  /* d0 channel; caller already validated 1/2 */
 asl 15,d0
 add 0x9bb80000,d0
 mov d0,a3
 mov cap_regs,a2
 mov FS_D_RAW,a1
 mov 13,d3
1:
 mov (a2),d1
 mov a3,a0
 add d1,a0
 mov (a0),d0
 mov d0,(a1)
 add 4,a1
 add 4,a2
 add -1,d3
 bne 1b
 ret [d2,d3,a2,a3],20

fs_diag_text:
 .ifdef OM3_HIGHLIGHT_TRIAL
 LGS hilat_summary
 mov hilat_enabled+0x40000000,a2
 mov 6,d3
 clr d2
 call fs_diag_words,[d2,d3,a2,a3],24
 mov hilat_other_pairs+0x40000000,a3
3:
 mov (4,a3),d0
 cmp 0,d0
 beq 4f
 LGS hilat_pair_label
 mov a3,a2
 mov 2,d3
 clr d2
 call fs_diag_words,[d2,d3,a2,a3],24
 add 8,a3
 cmp hilat_other_pairs+0x40000000+96,a3
 bne 3b
4:
 LGS hilat_overflow_label
 mov hilat_other_overflow+0x40000000,a2
 mov 1,d3
 clr d2
 call fs_diag_words,[d2,d3,a2,a3],24
 LGS hilat_legend
 mov hilat_ring+0x40000000,a3
1:
 mov (a3),d0
 cmp 0,d0
 beq 2f
 LGS hilat_row
 mov a3,a2
 mov 14,d3
 clr d2
 call fs_diag_words,[d2,d3,a2,a3],24
2:
 add 64,a3
 cmp hilat_ring+0x40000000+1024,a3
 bne 1b
 .endif
 LGS sb_diag_label
 mov sb_diag_fields,a2
 mov 10,d3
 mov 1,d2
 call fs_diag_words,[d2,d3,a2,a3],24
 LGS fs_diag_title
 LGS fb_diag_label
 mov fb_diag_fields,a2
 mov 10,d3
 mov 1,d2
 call fs_diag_words,[d2,d3,a2,a3],24
 LGS fb_timing_label
 mov FB_PAINT_US,a2
 mov 3,d3
 clr d2
 call fs_diag_words,[d2,d3,a2,a3],24
 LGS fb_queue_label
 mov FB_Q_WRITE,a2
 mov 2,d3
 clr d2
 call fs_diag_words,[d2,d3,a2,a3],24
 mov FB_Q_PEAK,a2
 mov 2,d3
 clr d2
 call fs_diag_words,[d2,d3,a2,a3],24
 LGS fb_native_label
 mov FB_TH_STATS,a2
 mov 4,d3
 clr d2
 call fs_diag_words,[d2,d3,a2,a3],24
 LGS fb_lag_label
 mov FB_LAG,a2
 mov 3,d3
 clr d2
 call fs_diag_words,[d2,d3,a2,a3],24
 LGS fb_scroll_label
 mov FB_SCROLL_STATS,a2
 mov 5,d3
 clr d2
 call fs_diag_words,[d2,d3,a2,a3],24
 LGS fb_rest_label
 mov FB_SCROLL_STATS+20,a2
 mov 5,d3
 clr d2
 call fs_diag_words,[d2,d3,a2,a3],24
 mov cc_rec_sample+0x40000000,a2
 mov (a2),d0
 cmp 0,d0
 beq 8f
 LGS cc_rec_label
 mov 62,d3
 clr d2
 call fs_diag_words,[d2,d3,a2,a3],24
8:
 LGS fs_diag_state_label
 mov fs_diag_states,a2
 mov 8,d3
 mov 1,d2
 call fs_diag_words,[d2,d3,a2,a3],24
 mov (FS_ON),d0
 cmp 1,d0
 bne 9f
 LGS fs_diag_counts_label
 mov FS_D,a2
 mov 16,d3
 clr d2
 call fs_diag_words,[d2,d3,a2,a3],24
 LGS fs_diag_last_label
 mov FS_D_RAW,a2
 mov 13,d3
 clr d2
 call fs_diag_words,[d2,d3,a2,a3],24
 LGS fs_diag_tft_label
 mov 2,d0
 call fs_diag_display,[d2,d3,a2,a3],24
 LGS fs_diag_evf_label
 mov 1,d0
 call fs_diag_display,[d2,d3,a2,a3],24
 /* Compact EVF OSD1 diagnostic line (0x39c, 0x3b4, 0x40c, 0x62c, 0x450, 0x454, RIM_CH, HUD_ACTIVE_MODE) */
 LGS hud_evf_osd_label
 mov 0x9bb88000,a3
 mov hud_evf_osd_regs,a2
 mov 6,d3
11:
 mov (a2),d1
 mov a3,a0
 add d1,a0
 mov (a0),d0
 call lg_h,[],0
 LGS fs_diag_space
 add 4,a2
 add -1,d3
 bne 11b
 mov (RIM_CH),d0
 call lg_h,[],0
 LGS fs_diag_space
 mov (HUD_ACTIVE_MODE),d0
 call lg_h,[],0
 LGS fs_diag_space
 mov (HUD_PAINTED_CH),d0
 call lg_h,[],0
 LGS fs_diag_space
 mov (EYE_WORD),d0
 call lg_h,[],0
 LGN
 LGS fs_telem_label
 mov UI_TELEM,a2
 mov 4,d3
 clr d2
 call fs_diag_words,[d2,d3,a2,a3],24
 /* Take a consistent copy of all four last-active snapshots. Limit the lock
  * to the copy; CADLOG formatting runs outside the critical section. */
 clr d0
 call LOCK,[d2],8
 mov d0,(4,sp)
 mov FS_ACTIVE,a0
 mov FS_ACTIVE_COPY,a1
 mov 156,d2
1:
 mov (a0),d1
 mov d1,(a1)
 inc4 a0
 inc4 a1
 add -1,d2
 bne 1b
 mov FS_TH_SAMPLES,a0
 mov FS_TH_COPY,a1
 mov 22,d2
2:
 mov (a0),d1
 mov d1,(a1)
 inc4 a0
 inc4 a1
 add -1,d2
 bne 2b
 mov (4,sp),d0
 call UNLOCK,[d2],8
 .macro FS_ROW title, off
 LGS \title
 mov FS_ACTIVE_COPY+\off,a2
 mov 39,d3
 clr d2
 call fs_diag_words,[d2,d3,a2,a3],24
 .endm
 FS_ROW fs_pre_evf,0
 FS_ROW fs_post_evf,156
 FS_ROW fs_pre_tft,312
 FS_ROW fs_post_tft,468
 LGS fs_th_tft_label
 mov FS_TH_COPY,a2
 mov 11,d3
 clr d2
 call fs_diag_words,[d2,d3,a2,a3],24
 LGS fs_th_evf_label
 mov FS_TH_COPY+44,a2
 mov 11,d3
 clr d2
 call fs_diag_words,[d2,d3,a2,a3],24
 LGS fs_miss_label
 mov FS_EV_MISS,a2
 mov 3,d3
 clr d2
 call fs_diag_words,[d2,d3,a2,a3],24
 LGS fs_latched_label
 mov FS_EV_LATCHED,a2
 mov 1,d3
 clr d2
 call fs_diag_words,[d2,d3,a2,a3],24
 LGS fs_focus_label
 mov fs_focus_stats+0x40000000,a2
 mov 4,d3
 clr d2
 call fs_diag_words,[d2,d3,a2,a3],24
 LGS fs_held_label
 mov FS_HELD,a2
 mov 1,d3
 clr d2
 call fs_diag_words,[d2,d3,a2,a3],24
 LGS zaf_hook_label
 mov zaf_hook_fields,a2
 mov 8,d3
 mov 1,d2
 call fs_diag_words,[d2,d3,a2,a3],24
 LGS pdaf_live_label
 mov pdaf_live_fields,a2
 mov 8,d3
 mov 1,d2
 call fs_diag_words,[d2,d3,a2,a3],24
9:
 ret [d2,d3,a2,a3],24

fs_diag_words:                    /* a2 words/pointers, d3 count, d2 indirect */
1:
 mov (a2),d0
 cmp 0,d2
 beq 2f
 mov d0,a0
 mov (a0),d0
2:
 call lg_h,[],0
 LGS fs_diag_space
 add 4,a2
 add -1,d3
 bne 1b
 LGN
 ret [d2,d3,a2,a3],24

fs_diag_display:
 asl 15,d0
 add 0x9bb80000,d0
 mov d0,a3
 mov fs_diag_regs,a2
 mov 16,d3
1:
 mov (a2),d1
 mov a3,a0
 add d1,a0
 mov (a0),d0
 call lg_h,[],0
 LGS fs_diag_space
 add 4,a2
 add -1,d3
 bne 1b
 LGN
 ret [d2,d3,a2,a3],24
.balign 4
fs_diag_states:
 .long FS_ON,FS_CHECKED,FS_FRAMES,FS_OWNER,FS_OWNER+4,FS_EPOCH,FS_BUSY,FS_LAST
sb_diag_fields:
 .long sb_enabled+0x40000000,SB_JOBS,SB_DRIVE,sb_produced+0x40000000,SB_CONSUMED,SB_REFUSED,SB_RESULT,SB_WAV_PTR,SB_WAV_LEN,SB_WAV_HITS
sb_diag_label: .asciz "\r\nBEEP on jobs drive queued consumed refused lastResult wavPtr wavLen wavHits: "
.balign 4
zaf_hook_fields:
 .long PH_MODE,ZAF_LV_CNT,ZAF_ENG_CNT,ZAF_LLK1_CNT,ZAF_CAP_CNT,ZAF_DISP_CNT,ZAF_LPOS_CNT,ZAF_LUT_CNT
zaf_hook_label: .asciz "ZAF_UNLOCK ph_mode lv eng llk1 cap disp lpos lut: "
.balign 4
pdaf_live_fields:
 .long PD_VALID,PD_LAG_RAW,PD_LAG_EMA,PD_SCORE,PD_CNT,PD_SPLIT_S,FS_GREEN_TICKS,MF_BEEP_REQ
pdaf_live_label: .asciz "PDAF_LIVE valid lag_raw ema_q2 score cnt split green beep: "
.balign 4
fs_diag_regs:
 .long 0x60,0x390,0x3a8,0x3c0,0x3d8,0x400,0x42c,0x430
 .long 0x4f0,0x4f4,0x4f8,0x4fc,0x500,0x394,0x404,0x624
.pushsection .ext12,"ax"
.balign 4
fb_diag_fields: .long FB_KEY,FB_OPENS,FB_OPENED,FB_PAGES,FB_PAGE2,FB_PUBLISHED,FB_SLOT,FB_DOWN_OPENS,FB_MISSES,FB_MISS_REASON
fb_diag_label: .asciz "FILM trigger requests opened page1 page2 published slot down preview_misses last_reason: "
.popsection
.balign 4
fb_timing: .space 24
fb_scroll_stats: .space 40
.set FB_SCROLL_STATS,fb_scroll_stats+0x40000000
fb_queue_label: .asciz "FILM queue write/read, then peak-depth/dropped (hex): "
fb_native_label: .asciz "FILM native TFT requests / source WH / inset WH / XY (hex): "
fb_lag_label: .asciz "FILM wheel presented count last-us peak-us (hex): "
fb_scroll_label: .asciz "FILM moving frames sums32us(paint/copy/period) peak-us: "
fb_rest_label: .asciz "FILM settled frames sums32us(paint/copy/period) peak-us: "
.set FB_PAINT_START,fb_timing+0x40000000
.set FB_COPY_START,FB_PAINT_START+4
.set FB_PREV_TIME,FB_PAINT_START+8
.set FB_PAINT_US,FB_PAINT_START+12
.set FB_COPY_US,FB_PAINT_START+16
.set FB_PERIOD_US,FB_PAINT_START+20
fb_timing_label: .asciz "FILM us last paint preview publish_interval: "
fs_diag_title: .asciz "\r\nSCREEN VISUAL TEST 2 - diagnostics (hex words)\r\n"
cc_rec_label: .asciz "REC_DISP count type pre/post EVF TFT: "
fs_miss_label: .asciz "EVF_MISS address changed held: "
fs_latched_label: .asciz "EVF source changes while original stayed latched: "
fs_focus_label: .asciz "FOCUS fine coarse split samples: "
fs_held_label: .asciz "TILE all buffers in use: "
fs_diag_state_label: .asciz "SC on checked frames owner owner_ch epoch busy last: "
fs_diag_counts_label: .asciz "SD update tick stop th gate mask ch cap why pub capN pubN cancel busy gui psw: "
fs_diag_last_label: .asciz "SL last capture regs: "
fs_diag_tft_label: .asciz "STFT current regs: "
fs_diag_evf_label: .asciz "SEVF current regs: "
hud_evf_osd_label: .asciz "EVF_OSD1 39c 3b4 40c 62c 450 454 rim hud pch eye: "
.balign 4
hud_evf_osd_regs: .long 0x39c,0x3b4,0x40c,0x62c,0x450,0x454
fs_diag_space: .asciz " "

/* d0 = channel, d1 = 0 before capture / 1 after publish attempt. Caller
 * holds LOCK. Inactive IMG1 never replaces a useful snapshot. */
fs_diag_active:
 mov d0,d2
 asl 15,d2
 add 0x9bb80000,d2
 mov d2,a3
 mov (0x60,a3),d3
 and 32,d3
 beq fs_active_done
 add -1,d0
 asl 1,d0
 add d1,d0
 mov 156,d2
 mul d2,d0
 add FS_ACTIVE,d0
 mov d0,a1
 mov (a1),d0
 add 1,d0
 mov d0,(a1)
 inc4 a1
 mov fs_active_regs,a2
 mov 38,d3
1:
 mov (a2),d1
 mov a3,a0
 add d1,a0
 mov (a0),d0
 mov d0,(a1)
 inc4 a1
 inc4 a2
 add -1,d3
 bne 1b
fs_active_done:
 ret [d2,d3,a2,a3],20
.balign 4
fs_active_regs:
 .long 0x60,0x390,0x3a8,0x3c0,0x3d8,0x400,0x42c,0x430
 .long 0x4f0,0x4f4,0x4f8,0x4fc,0x500
 .long 0x394,0x3ac,0x3c4,0x404,0x438,0x43c
 .long 0x504,0x508,0x50c,0x510,0x514,0x518,0x624
 .long 0x420,0x424,0x2060,0x720,0x730,0x434,0x440
 .long 0x2394,0x23ac,0x2438,0x243c,0x2440
fs_pre_evf: .asciz "EVF_PRE active: "
fs_post_evf: .asciz "EVF_POST active: "
fs_pre_tft: .asciz "TFT_PRE active: "
fs_post_tft: .asciz "TFT_POST active: "
.balign 4
fs_active: .space 624,0
fs_active_copy: .space 624,0
.set FS_ACTIVE,fs_active+0x40000000
.set FS_ACTIVE_COPY,fs_active_copy+0x40000000

fs_th_tft_label: .asciz "TH_TFT mask fmt resize fromXY area src dst toXY fitXY size aspect: "
fs_th_evf_label: .asciz "TH_EVF mask fmt resize fromXY area src dst toXY fitXY size aspect: "
fs_telem_label:  .asciz "TELEM batt_bt_wifi foc_rem i39w0 i39w1: "
.balign 4
fs_th_copy: .space 88,0
.set FS_TH_COPY,fs_th_copy+0x40000000
