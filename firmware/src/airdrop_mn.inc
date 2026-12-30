.section .ext13,"ax"
/* ============================================================================
 * OM-3 Native Multi-Select AirDrop UI & Hardware Radio Power-Cycle Controller
 * Included in a53_bench.inc (.ext13). Zero boot-time impact!
 *
 * Pool-3 Shared Layout (44 MiB = 0x02c00000):
 *   +0x00000000 (2.5 MiB) : FB Pair 0 (TFT 800x600 pitch 1664 @+0, EVF 1024x768 pitch 2048 @+0x100000)
 *   +0x00280000 (2.5 MiB) : FB Pair 1 (double buffer)
 *   +0x00500000 (4 KiB)   : struct airdrop_ctrl ("ADUI")
 *   +0x00501000 (64 KiB)  : struct airdrop_photo_entry[512] (128 B each, newest first)
 *   +0x00520000 (128 KiB) : SD_THUMB_BUF (first 64 KiB of requested JPEG)
 *   +0x00540000 (256 KiB) : AIRDROP_DAT staging (C:\OM3MOD\AIRDROP.DAT)
 *   +0x00580000 (4 KiB)   : Port 14 command staging
 *   +0x00600000 (32 MiB)  : SD_FILE_BUF (full-resolution JPEG for /Upload)
 * ============================================================================ */

 .set AD_FB_PAIR_SZ,  0x00280000
 .set AD_CTRL_OFF,    0x00500000
 .set AD_LIST_OFF,    0x00501000
 .set AD_THUMB_OFF,   0x00520000
 .set AD_DAT_OFF,     0x00540000
 .set AD_CMD_OFF,     0x00580000
 .set AD_FILE_OFF,    0x00600000
 .set AD_DAT_MAX,     0x0003f000    /* up to 252 KiB AIRDROP.DAT */
 .set AD_CTRL_MAGIC,  0x49554441    /* "ADUI" */
 .set AD_MAX_SCAN,    72            /* newest 72 JPEGs (6 full 4x3 pages) */

 .set AD_REQ_UC,      ad_req + 0x40000000
 .set AD_ACTIVE_UC,   ad_active + 0x40000000
 .set AD_CTRL_PTR_UC, ad_ctrl_ptr + 0x40000000
 .set AD_LOADED_UC,   ad_loaded + 0x40000000
 .set AD_DAT_LEN_UC,  ad_dat_len + 0x40000000
 .set AD_POOL_RAW_UC, ad_pool_raw + 0x40000000
 .set AD_C1_DONE_UC,  ad_c1_done + 0x40000000
 .set AD_FORCE_EX_UC, ad_force_exit + 0x40000000
 .set AD_WIFI_BTN_UC, ad_wifi_btn + 0x40000000
 .set AD_BTN_INIT_UC, ad_btn_init + 0x40000000
 .set AD_BTN_DIRT_UC, ad_btn_dirty + 0x40000000
 .set AD_UI_SHOWN_UC, ad_ui_shown + 0x40000000
 .set AD_OVL_RET_UC,  ad_ovl_ret + 0x40000000
 .set AD_LAST_CH_UC,  ad_last_ch + 0x40000000
 .set AD_OVL_TR_UC,   ad_ovl_tr + 0x40000000
 .set AD_WIFI_MOD_UC, ad_wifi_mod_on + 0x40000000
 .set AD_RUNNING_UC,  ad_running + 0x40000000
 .set AD_C1_STEP_UC,  ad_c1_step + 0x40000000
 .set AD_C1_RET_UC,   ad_c1_ret + 0x40000000
 .set AD_C1_CHK_UC,   ad_c1_chunks + 0x40000000
 .set AD_REP_LEN_UC,  ad_rep_len + 0x40000000
 .set AD_PRES_CNT_UC, ad_pres_cnt + 0x40000000
 .set AD_SPLASH_FB_UC,ad_splash_fb + 0x40000000
 .set AD_DIAL_US_UC,  ad_dial_us + 0x40000000
 .set AD_FDIAL_US_UC, ad_fdial_us + 0x40000000
 .set AD_SLP_TK_UC,   ad_sleep_ticks + 0x40000000

/* ----------------------------------------------------------------------------
 * ad_rect_tft / ad_rect_evf: Fast 32-bit YC422 solid rectangle fill (pure reg args!).
 *   a0 = fb_base, a1 = yc_word, d0 = (y0 << 16) | x0_even, d1 = (h << 16) | w_even
 * ---------------------------------------------------------------------------- */
ad_rect_tft:
 mov 1664,d2
 bra 10f
ad_rect_evf:
 mov 2048,d2
10:
 mov d2,a3                          /* a3 = pitch */
 mov d0,d3
 lsr 8,d3
 lsr 8,d3                           /* d3 = y0 */
 mul d2,d3                          /* d3 = y0 * pitch */
 exthu d0                           /* d0 = x0 */
 add d0,d0                          /* x0 * 2 */
 add d0,d3
 add d3,a0                          /* row_ptr */
 mov d1,d3
 lsr 8,d3
 lsr 8,d3                           /* d3 = h */
 exthu d1
 lsr 1,d1                           /* d1 = word_count = w / 2 */
 cmp 0,d3
 ble 9f
 cmp 0,d1
 ble 9f
1:
 mov a0,a2
 mov d1,d2
 mov a1,d0
2:
 mov d0,(0,a2)
 add 4,a2
 add -1,d2
 bne 2b
 add a3,a0
 add -1,d3
 bne 1b
9:
 ret [d2,d3,a2,a3],20

/* ----------------------------------------------------------------------------
 * ad_show_splash: Instant (<50ms) authentic OM-3 Matte-Black + Amber-Gold (#EDA000)
 * boot dialog + 12px linear progress bar before A53 finishes booting!
 *   YC422 colors:
 *     #0A0A0A Matte Black : 0x800a800a
 *     #151515 Header/Bar  : 0x80158015
 *     #181818 Dialog Fill : 0x80188018
 *     #4E4E4E Hairline    : 0x804e804e
 *     #EDA000 OM Gold     : 0xb2a626a6
 *     #ECECEC Off-White   : 0x80ec80ec
 * ---------------------------------------------------------------------------- */
ad_show_splash:
 mov a0,a2                          /* a2 = pool3_uc */
 mov d0,d2                          /* d2 = pct */
 cmp 0,d1
 beq .Lsp_bar

 /* 1) Fill Rear TFT (800x600) + EVF (1024x768) pure OM-3 matte black #0A0A0A */
 mov a2,a0; mov 0x800a800a,a1; mov 0,d0; mov 0x02580320,d1
 call ad_rect_tft,[d2,d3,a2,a3],20
 mov a2,a0; add 0x100000,a0; mov 0x800a800a,a1; mov 0,d0; mov 0x03000400,d1
 call ad_rect_evf,[d2,d3,a2,a3],20

 /* Top & Bottom OM-3 system bars on TFT (h=46 + 2px OM Gold underline, bottom h=46) */
 mov a2,a0; mov 0x80158015,a1; mov 0,d0; mov 0x002c0320,d1
 call ad_rect_tft,[d2,d3,a2,a3],20
 mov a2,a0; mov 0xb2a626a6,a1; mov 0x002c0000,d0; mov 0x00020320,d1
 call ad_rect_tft,[d2,d3,a2,a3],20
 mov a2,a0; mov 0x80158015,a1; mov 0x022a0000,d0; mov 0x002e0320,d1
 call ad_rect_tft,[d2,d3,a2,a3],20

 /* 2) TFT minimalist OM-3 boot bar (x=220..580 w=360, y=288..300 h=12: 1px #444444 border + 8px #EDA000 bar ONLY!) */
 mov a2,a0; mov 0x803c803c,a1; mov 0x012000dc,d0; mov 0x000c0168,d1
 call ad_rect_tft,[d2,d3,a2,a3],20
 mov a2,a0; mov 0x80088008,a1; mov 0x012100de,d0; mov 0x000a0164,d1
 call ad_rect_tft,[d2,d3,a2,a3],20

 /* 3) EVF minimalist OM-3 boot bar (x=312..712 w=400, y=376..390 h=14) */
 mov a2,a0; add 0x100000,a0; mov 0x803c803c,a1; mov 0x01780138,d0; mov 0x000e0190,d1
 call ad_rect_evf,[d2,d3,a2,a3],20
 mov a2,a0; add 0x100000,a0; mov 0x80088008,a1; mov 0x0179013a,d0; mov 0x000c018c,d1
 call ad_rect_evf,[d2,d3,a2,a3],20

.Lsp_bar:
 /* Fill razor-slim OM Amber-Gold bar proportional to pct (d2 = 0..100) */
 mov d2,d3
 mov 356,d0; mul d0,d3
 mov 100,d1; ext d3; div d1,d3
 and 0xfffffffe,d3
 cmp 4,d3
 bcs 1f
 mov a2,a0; mov 0xb2a626a6,a1; mov 0x012100de,d0; mov 0x000a0000,d1; or d3,d1
 call ad_rect_tft,[d2,d3,a2,a3],20

 mov d2,d3
 mov 396,d0; mul d0,d3
 mov 100,d1; ext d3; div d1,d3
 and 0xfffffffe,d3
 mov a2,a0; add 0x100000,a0; mov 0xb2a626a6,a1; mov 0x0179013a,d0; mov 0x000c0000,d1; or d3,d1
 call ad_rect_evf,[d2,d3,a2,a3],20
1:
 /* Immediately present splash FB0 on active panel! */
 mov (FB_PAGES),d0
 cmp 0,d0
 bne 2f
 call fb_pages_init,[d2,d3,a2,a3],24
2:
 mov 1,d0
 mov d0,(FS_ON)
 mov 50,d0
 mov d0,(A53_PROG)
 mov a2,d0
 mov d0,(AD_SPLASH_FB_UC)           /* Keep GUI task refreshing splash while lg_wk boots A53! */
 call ad_present_fb,[d2,d3,a2,a3],24
 ret [d2,d3,a2,a3],24

/* ----------------------------------------------------------------------------
 * ad_write_diag: Write clean human-readable C:\OM3MOD\ADDIAG.TXT using proven
 * lg_mw ("w") mode — includes MN103E counters + full A53 Port 47 log!
 * ---------------------------------------------------------------------------- */
ad_write_diag:
 mov A53_TXT_UC,a1
 mov ad_s_hdr,a0;  call a53_put_str,[],0
 mov (AD_C1_DONE_UC),d0; call a53_put_u32,[d2,d3],24
 mov ad_s_c1s,a0;  call a53_put_str,[],0
 mov (AD_C1_STEP_UC),d0; call a53_put_u32,[d2,d3],24
 mov ad_s_c1r,a0;  call a53_put_str,[],0
 mov (AD_C1_RET_UC),d0;  call a53_put_hex8,[d2,d3],16
 mov ad_s_chk,a0;  call a53_put_str,[],0
 mov (AD_C1_CHK_UC),d0;  call a53_put_u32,[d2,d3],24
 mov ad_s_dat,a0;  call a53_put_str,[],0
 mov (AD_DAT_LEN_UC),d0; call a53_put_u32,[d2,d3],24
 mov ad_s_pool,a0; call a53_put_str,[],0
 mov (AD_POOL_RAW_UC),d0; call a53_put_hex8,[d2,d3],16
 mov (AD_CTRL_PTR_UC),a2
 cmp 0,a2
 beq 1f
 mov ad_s_ph,a0;   call a53_put_str,[],0
 mov (8,a2),d0;    call a53_put_u32,[d2,d3],24
 mov ad_s_al,a0;   call a53_put_str,[],0
 mov (24,a2),d0;   call a53_put_u32,[d2,d3],24
 mov ad_s_fb,a0;   call a53_put_str,[],0
 mov (16,a2),d0;   call a53_put_u32,[d2,d3],24
1:
 mov ad_s_ovl,a0;  call a53_put_str,[],0
 mov (AD_OVL_RET_UC),d0; call a53_put_u32,[d2,d3],24
 mov ad_s_prs,a0;  call a53_put_str,[],0
 mov (AD_PRES_CNT_UC),d0; call a53_put_u32,[d2,d3],24
 mov ad_s_log,a0;  call a53_put_str,[],0
 mov (AD_REP_LEN_UC),d2
 cmp 0,d2
 beq 3f
 cmp 340,d2
 bls 2f
 mov 340,d2
2:
 mov A53_REP_UC,a0
21:
 movbu (0,a0),d0
 movbu d0,(0,a1)
 inc a0
 inc a1
 add -1,d2
 bne 21b
3:
 mov 10,d0
 movbu d0,(0,a1)
 inc a1
 mov a1,d2
 mov A53_TXT_UC,a0
 sub a0,d2
 mov ad_diag_path,a0
 mov lg_mw,a1
 call fopen,[],4
 cmp 0,a0
 beq 4f
 mov a0,a2
 mov A53_TXT_UC,a0
 mov 1,d0
 mov d2,d1
 mov a2,a1
 call fwrite,[d2,d3,a2,a3],24
 mov a2,a0
 call fclose,[d2,a2,a3],16
4:
 ret [d2,d3,a2,a3],24

/* ----------------------------------------------------------------------------
 * ad_present_fb: Directly present 800x600 TFT / 1024x768 EVF YC422 framebuffer
 * via hardware-proven overlay_native (ZERO Histogram dependency!).
 * d0 = fb_uc (uncached 0xa... base of FB Pair 0 or 1).
 * ---------------------------------------------------------------------------- */
ad_present_fb:
 mov d0,d2                          /* d2 = fb_uc */
 movhu (LG_GUI),d0
 cmp 0x0801,d0                      /* NEVER draw IMG2 over Menu/Playback! */
 bne .Ladp_ret
 call sdk_vsc_active_ch,[],0        /* d0 = 1 (EVF), 2 (TFT), or 0 */
 cmp 0,d0
 beq .Ladp_ret
 mov d0,d3                          /* d3 = ch */
 mov d3,(AD_LAST_CH_UC)
 clr d0
 call LOCK,[d2],8
 mov d0,(4,sp)

 /* If FS_OWNER is bound to the other panel, release it first */
 mov (FS_OWNER),d0
 cmp 0,d0
 beq 1f
 mov (FS_OWNER+4),d0
 cmp d3,d0
 beq 1f
 call fs_release,[d2,d3,a2,a3],20
1:
 clr d0
 mov d0,(FS_REQ+12)
 mov d0,(FS_REQ+24)
 mov d0,(FS_REQ+32)
 mov d0,(FS_REQ+40)
 mov d0,(FS_REQ+44)
 mov 4096,d0
 mov d0,(FS_REQ+28)
 mov d0,(FS_REQ+36)
 mov 0x100,d0
 mov d0,(FS_REQ+48)

 cmp 1,d3
 beq .Ladp_evf
 /* Rear TFT (ch = 2): 800x600 @ fb_uc + 0, pitch = 1664/16 */
 mov d2,d0
 lsr 4,d0
 mov d0,(FS_REQ)
 mov 1664/16,d0
 mov d0,(FS_REQ+4)
 mov d0,(FS_REQ+8)
 mov (0x9bb90420),d0
 mov d0,d1
 exthu d1
 and 0xffff0000,d0
 cmp 900,d1
 bne 2f
 add 50*65536,d0
2:
 add 800,d0
 mov d0,(FS_REQ+16)
 mov (0x9bb90424),d0
 and 0xffff0000,d0
 add 600,d0
 mov d0,(FS_REQ+20)
 bra .Ladp_go

.Ladp_evf:
 /* EVF (ch = 1): 1024x768 @ fb_uc + 0x100000, pitch = 2048/16 */
 mov d2,d0
 add 0x100000,d0
 lsr 4,d0
 mov d0,(FS_REQ)
 mov 2048/16,d0
 mov d0,(FS_REQ+4)
 mov d0,(FS_REQ+8)
 mov (0x9bb88420),d0
 and 0xffff0000,d0
 add 1024,d0
 mov d0,(FS_REQ+16)
 mov (0x9bb88424),d0
 and 0xffff0000,d0
 add 768,d0
 mov d0,(FS_REQ+20)

.Ladp_go:
 mov d3,d0
 mov FS_OWNER,a0
 mov FS_REQ,a1
 call overlay_native,[d2,d3,a2,a3],40
 cmp 2,d0
 bne 3f
 mov d3,d0
 mov FS_OWNER,a0
 mov FS_REQ,a1
 call overlay_native,[d2,d3,a2,a3],40
3:
 mov d0,(AD_OVL_RET_UC)
 cmp 0,d0
 bne 4f
 mov d3,d0
 call fb_osd_hide,[d2,d3],12
 mov 1,d0
 mov d0,(AD_UI_SHOWN_UC)
 mov (AD_PRES_CNT_UC),d0
 inc d0
 mov d0,(AD_PRES_CNT_UC)
4:
 mov (4,sp),d0
 call UNLOCK,[d2],8
.Ladp_ret:
 ret [d2,d3,a2,a3],24

/* ----------------------------------------------------------------------------
 * ad_btn_sync: Lazy-load & persist C:\OM3MOD\ADBTN.BIN (4 B: 0=AirDrop, 1=原版Wi-Fi)
 * Safe to call on lg_wk (a53_bg_poll). Zero impact on OM3CFG.BIN!
 * ---------------------------------------------------------------------------- */
ad_btn_sync:
 mov (AD_BTN_INIT_UC),d0
 cmp 0,d0
 bne .Ladb_chk_save
 mov 1,d0
 mov d0,(AD_BTN_INIT_UC)
 mov ad_btn_path,a0
 mov gd_mode,a1
 call fopen,[],4
 cmp 0,a0
 beq .Ladb_chk_save
 mov a0,a2
 clr d0
 mov d0,(4,sp)
 mov sp,a0
 add 4,a0
 mov 4,d0
 mov 1,d1
 mov a2,a1
 call fread,[d2,d3,a2,a3],24
 mov a2,a0
 call fclose,[d2,a2,a3],16
 mov (4,sp),d0
 cmp 2,d0
 bcc .Ladb_chk_save
 mov d0,(AD_WIFI_BTN_UC)
.Ladb_chk_save:
 mov (AD_BTN_DIRT_UC),d0
 cmp 0,d0
 beq .Ladb_done
 clr d0
 mov d0,(AD_BTN_DIRT_UC)
 mov ad_btn_path,a0
 mov ad_mode_wb,a1
 call fopen,[],4
 cmp 0,a0
 beq .Ladb_done
 mov a0,a2
 mov (AD_WIFI_BTN_UC),d0
 mov d0,(4,sp)
 mov sp,a0
 add 4,a0
 mov 4,d0
 mov 1,d1
 mov a2,a1
 call fwrite,[d2,d3,a2,a3],24
 mov a2,a0
 call fclose,[d2,a2,a3],16
.Ladb_done:
 ret [d2,d3,a2,a3],28

/* ----------------------------------------------------------------------------
 * ad_wifi_power_cycle: Safe CYW43439 hardware wake/cold-reset (ZERO PMIC crash!)
 *  - First time after boot: wifi_pw_module_on -> dv_on -> sdio_on (matches proven AIR16!)
 *  - Subsequent times: only cycle dv/sdio GPIOs (WL_REG_ON) -> fresh SDIO, ZERO battery pull!
 * ---------------------------------------------------------------------------- */
ad_wifi_power_cycle:
 mov (AD_WIFI_MOD_UC),d0
 cmp 0,d0
 bne 1f
 call wifi_pw_module_on,[],4
 mov 1,d0
 mov d0,(AD_WIFI_MOD_UC)
 bra 2f
1:
 call wifi_pw_sdio_off,[],4
 call wifi_pw_dv_off,[],4
 mov 200,d0
 call sdl_dly_tsk,[d2,a2,a3],16
2:
 call wifi_pw_dv_on,[],4
 call wifi_pw_sdio_on,[],4
 mov 120,d0
 call sdl_dly_tsk,[d2,a2,a3],16
 ret [d2,d3,a2,a3],24

ad_wifi_power_off:
 mov (AD_WIFI_MOD_UC),d0
 cmp 0,d0
 beq 1f
 call wifi_pw_sdio_off,[],4
 call wifi_pw_dv_off,[],4
1:
 ret [d2,d3,a2,a3],24

/* ----------------------------------------------------------------------------
 * ad_key_intercept: called from fb_event when AD_ACTIVE_UC == 1.
 * d2 = event code, (4,sp) = event struct a0.
 * Translates OM-3 keys/dials -> AD_KEY_* (1..12) into Pool-3 ctrl->keys[] ring,
 * swallows ALL events (including touch) so zero input leaks to Live View!
 * ---------------------------------------------------------------------------- */
ad_key_intercept:
 /* Only intercept touch + the 11 AirDrop buttons/dials! NEVER swallow Power-Off or system events! */
 mov d2,d0
 call sdk_touch_in_range,[],0
 cmp 0,d0
 bne .Ladk_take

 mov (AD_CTRL_PTR_UC),a2
 cmp 0,a2
 beq .Ladk_pass

 clr d3                              /* d3 = AD_KEY code */
 /* Hardware-verified D-pad range 0x100000a..0x1000019: accept ONLY press-down ((code-0x100000a)&3 == 0)! */
 mov d2,d1
 add -0x100000a,d1
 cmp 15,d1
 bhi 4f
 mov d1,d0
 and 3,d0
 bne .Ladk_take                      /* swallow release/repeat/bounce cleanly */
 lsr 2,d1                            /* 0=UP, 1=DOWN, 2=LEFT, 3=RIGHT -> AD_KEY 1..4 */
 add 1,d1
 mov d1,d3
 bra .Ladk_push
4:
 cmp 0x100001a,d2                    /* OK press */
 bne 5f
 mov 5,d3
 bra .Ladk_push
5:
 cmp 0x100001e,d2                    /* MENU press */
 bne 55f
 mov (24,a2),d0                      /* ctrl->a53_alive == 0 (still in boot splash)? */
 cmp 0,d0
 bne 51f
 mov 1,d0                            /* Still booting -> immediate force-exit! */
 mov d0,(AD_FORCE_EX_UC)
 clr d0
 mov d0,(AD_ACTIVE_UC)
 bra .Ladk_take
51:
 mov 6,d3
 bra .Ladk_push
55:
 cmp 0x1000020,d2                    /* MENU long-press: ALWAYS emergency force-exit! */
 bne 6f
 mov 1,d0
 mov d0,(AD_FORCE_EX_UC)
 clr d0
 mov d0,(AD_ACTIVE_UC)
 bra .Ladk_take
6:
 cmp 0x100002e,d2                    /* INFO press */
 bne 7f
 mov 7,d3
 bra .Ladk_push
7:
 cmp 0x1000022,d2                    /* PLAY press */
 bne 8f
 mov 8,d3
 bra .Ladk_push
8:
 cmp 0x1000026,d2                    /* DELETE press */
 bne 9f
 mov 9,d3
 bra .Ladk_push
9:
 cmp 0x1000004,d2                    /* S2 shutter press */
 bne 10f
 mov 10,d3
 bra .Ladk_push
10:
 cmp 0x1010002,d2                    /* Rear / grouped dial */
 beq 11f
 cmp 0x1010005,d2
 beq 11f
 cmp 0x1010003,d2                    /* Front dial */
 bne .Ladk_chk_rel
 mov (4,sp),a0                       /* CRITICAL: load event struct ptr a0 for Front Dial too! */
 cmp 0,a0
 beq .Ladk_take
 bra 12f
11:
 mov (4,sp),a0
 cmp 0,a0
 beq .Ladk_take
 mov (4,a0),d0
 cmp 0x1010002,d0
 bcs 12f
 cmp 0x1010003,d0
 bhi 12f
 mov d0,d2
12:
 mov d2,d0
 call fb_dial_delta,[d2,a2],16
 cmp 0,d0
 beq .Ladk_take
 /* Separate Rear Dial (0x1010002 -> Zoom 11/12) vs Front Dial (0x1010003 -> Scroll 13/14),
  * matching OM-3 native Playback Album behavior! */
 cmp 0x1010003,d2
 beq 125f
 mov 11,d3                           /* AD_KEY_RDIAL_NEXT (Zoom In) */
 cmp 0,d0
 bgt 13f
 mov 12,d3                           /* AD_KEY_RDIAL_PREV (Zoom Out) */
13:
 mov (USCLK),d1
 mov (AD_DIAL_US_UC),d0
 cmp 0,d0
 beq 14f
 sub d1,d0
 and 0x7fffffff,d0
 cmp 55000,d0
 bcs .Ladk_take
14:
 mov d1,(AD_DIAL_US_UC)
 bra .Ladk_push

125:
 mov 13,d3                           /* AD_KEY_FDIAL_NEXT (Scroll +1) */
 cmp 0,d0
 bgt 135f
 mov 14,d3                           /* AD_KEY_FDIAL_PREV (Scroll -1) */
135:
 mov (USCLK),d1
 mov (AD_FDIAL_US_UC),d0
 cmp 0,d0
 beq 145f
 sub d1,d0
 and 0x7fffffff,d0
 cmp 55000,d0
 bcs .Ladk_take
145:
 mov d1,(AD_FDIAL_US_UC)

.Ladk_push:
 cmp 0,d3
 beq .Ladk_take
 mov (AD_CTRL_PTR_UC),a2
 cmp 0,a2
 beq .Ladk_take
 mov (44,a2),d0                      /* ctrl->key_head */
 mov d0,d1
 and 31,d1
 asl2 d1
 mov a2,a0
 add 64,a0                           /* ctrl->keys[0] */
 add d1,a0
 mov d3,(0,a0)
 inc d0
 and 31,d0
 mov d0,(44,a2)

.Ladk_take:
 jmp fb_take

.Ladk_chk_rel:
 /* Swallow S1/S2/D-pad/OK/MENU/PLAY/DEL/INFO release & repeat codes (0x01000000..0x0100003f)
  * so button releases don't leak into Live View, while ALL system/power-off events PASS! */
 mov d2,d0
 add -0x01000000,d0
 cmp 0x3f,d0
 bls .Ladk_take

.Ladk_pass:
 mov d2,d0
 jmp fb_pass

/* ----------------------------------------------------------------------------
 * ad_cpu1_worker: runs on MN CPU 1 via a53_cpu_rpc.
 * Transfers C:\OM3MOD\AIRDROP.DAT (if cold) to /tmp/ad.s, extracts to /tmp/adui,
 * and launches `/tmp/adui/run_adui.sh <POOL3_HEX>` in background!
 * ---------------------------------------------------------------------------- */
ad_cpu1_worker:
 movm [d2,d3,a2,a3],(sp)
 add -48,sp

 clr d0
 mov d0,(AD_C1_CHK_UC)
 mov d0,(AD_C1_RET_UC)
 mov d0,(AD_REP_LEN_UC)
 mov 1,d0
 mov d0,(AD_C1_STEP_UC)

 /* 5x Port 32 Heartbeat to ensure A53 ISC is ready */
 mov 5,d3
10:
 clr d0
 mov d0,(4,sp)
 mov 4,d0
 mov 32,d1
 mov 0,a0
 mov 0,a1
 call a53_isc_send,[d2],12
 cmp 0,d0
 blt 89f
 mov 32,d0
 mov 0,a0
 clr d1
 call a53_isc_recv,[],4
 cmp 0,d0
 blt 89f
 add -1,d3
 bne 10b

 mov 2,d0
 mov d0,(AD_C1_STEP_UC)

 /* Warm fast-path: if /tmp/adui/airdrop_ui already unpacked on warm A53, skip transfer! */
 mov (AD_LOADED_UC),d0
 cmp 1,d0
 beq 28f

 mov (AD_DAT_LEN_UC),d0
 cmp 0,d0
 beq 90f

 clr d0
 mov d0,(12,sp)                      /* offset */
 mov (AD_DAT_LEN_UC),d0
 mov d0,(16,sp)                      /* remaining */
20:
 mov (16,sp),d3
 cmp 3400,d3
 bls 21f
 mov 3400,d3
21:
 mov (a53_cmd_buf+0x40000000),a1
 mov a53_hdr_echo,a0
 call a53_put_str,[],0
 mov (AD_POOL_RAW_UC),a0
 cmp 0x80000000,a0
 bcc 22f
 add 0x40000000,a0
22:
 add AD_DAT_OFF,a0
 mov (12,sp),d0
 add d0,a0
 mov d3,d2
25:
 movbu (0,a0),d0
 movbu d0,(0,a1)
 inc a0
 inc a1
 add -1,d2
 bne 25b
 mov (12,sp),d0
 cmp 0,d0
 bne 26f
 mov ad_ftr_first,a0
 bra 27f
26:
 mov ad_ftr_app,a0
27:
 call a53_put_str,[],0
 clr d0
 movbu d0,(0,a1)

 mov a1,d0
 mov (a53_cmd_buf+0x40000000),a0
 sub a0,d0
 call a53_c1_run_cmd,[d2,d3,a2,a3],64
 cmp 0,d0
 blt 89f

 mov (AD_C1_CHK_UC),d0
 inc d0
 mov d0,(AD_C1_CHK_UC)
 mov (12,sp),d0
 add d3,d0
 mov d0,(12,sp)
 mov (16,sp),d0
 sub d3,d0
 mov d0,(16,sp)
 cmp 0,d0
 bne 20b

 mov (a53_cmd_buf+0x40000000),a1
 mov ad_exec_pre,a0
 bra 285f
28:
 mov (a53_cmd_buf+0x40000000),a1
 mov ad_exec_warm,a0
285:
 mov 3,d0
 mov d0,(AD_C1_STEP_UC)
 call a53_put_str,[],0
 mov (AD_POOL_RAW_UC),d0
 call a53_put_hex8,[d2,d3],16
 mov ad_exec_post,a0
 call a53_put_str,[],0
 clr d0
 movbu d0,(0,a1)

 mov a1,d0
 mov (a53_cmd_buf+0x40000000),a0
 sub a0,d0
 call a53_c1_run_cmd,[d2,d3,a2,a3],64
 mov d0,(AD_C1_RET_UC)
 cmp 0,d0
 blt 90f
 mov 1,d0
 mov d0,(AD_LOADED_UC)

 /* Poll Port 47 for /tmp/ad_boot.log sent by a53send (up to 300ms) */
 mov 4,d0
 mov d0,(AD_C1_STEP_UC)
 mov 30,d3
30:
 mov 47,d0
 mov sp,a0
 add 20,a0
 mov 24,d1
 call a53_isc_poll,[d2],24
 cmp 0,d0
 bge 32f
 mov 10,d0
 call sdl_dly_tsk,[d2,a2,a3],16
 add -1,d3
 bne 30b
 bra 39f
32:
 mov sp,a0
 add 20,a0
 call a53_isc_attach,[],4
 cmp 0,a0
 bge 33f
 cmp -7,a0
 bge 38f
33:
 mov a0,d0
 cmp 0x80000000,d0
 bcc 335f
 add 0x40000000,d0
335:
 mov d0,a2
 mov (0,a2),d0
 cmp 0x52333541,d0                  /* "A53R" */
 bne 37f
 mov (4,a2),d2
 cmp A53_REP_MAX,d2
 bls 34f
 mov A53_REP_MAX,d2
34:
 mov d2,(AD_REP_LEN_UC)
 cmp 0,d2
 beq 37f
 mov a2,a0
 add 16,a0
 mov A53_REP_UC,a1
 mov d2,d3
35:
 movbu (0,a0),d0
 movbu d0,(0,a1)
 inc a0
 inc a1
 add -1,d3
 bne 35b
37:
 mov sp,a0
 add 20,a0
 call a53_isc_detach,[],4
38:
 mov sp,a0
 add 20,a0
 call a53_isc_free,[],4
39:
 mov 5,d0
 mov d0,(AD_C1_STEP_UC)
 bra 90f
89:
 mov d0,(AD_C1_RET_UC)
90:
 mov 1,d0
 mov d0,(AD_C1_DONE_UC)
 ret [d2,d3,a2,a3],64

/* ----------------------------------------------------------------------------
 * ad_scan_photos: scans newest <= AD_MAX_SCAN JPEG photos via dcffnode_get
 * into pool3_uc + AD_LIST_OFF (128 B per entry).
 * a0 = pool3_uc -> d0 = valid JPEG count.
 * Frame = 48: (4) list_cur, (8) total_nodes, (12) cur_idx, (16) found, (20) tmp_dir.
 * ---------------------------------------------------------------------------- */
ad_scan_photos:
 add AD_LIST_OFF,a0
 mov a0,(4,sp)                       /* list_cur */
 clr d0
 mov d0,(16,sp)                      /* found = 0 */
 call dcffnode_count,[d2,d3,a2],24
 cmp 0,d0
 ble .Lsc_done
 mov d0,(12,sp)                      /* cur_idx = count (newest first!) */

.Lsc_loop:
 mov (16,sp),d0
 cmp AD_MAX_SCAN,d0
 bcc .Lsc_done
 mov (12,sp),d1
 cmp 0,d1
 ble .Lsc_done
 clr d0
 call dcffnode_get,[d2,d3,a2,a3],36
 cmp 0,a0
 beq .Lsc_next
 mov a0,a2                           /* fnode */
 mov (8,a2),a1                       /* dnode */
 cmp 0,a1
 beq .Lsc_next
 movhu (22,a1),d0                    /* dir_num 100..999 */
 cmp 100,d0
 bcs .Lsc_next
 cmp 1000,d0
 bcc .Lsc_next
 mov d0,(20,sp)

 /* Zero 128-byte entry */
 mov (4,sp),a3
 clr d0
 mov 32,d1
1:
 mov d0,(0,a3)
 add 4,a3
 add -1,d1
 bne 1b

 /* Format entry.path = "C:\DCIM\{dir3}{suf5}\{stem8}.JPG" */
 mov (4,sp),a0
 mov ad_path_tpl,a3
 mov 29,d1                           /* copy 29 bytes incl NUL */
2:
 movbu (0,a3),d0
 movbu d0,(0,a0)
 inc a3
 inc a0
 add -1,d1
 bne 2b

 mov (4,sp),a0
 mov (20,sp),d0
 mov 100,d1; ext d0; div d1,d0; mov mdr,d2; add 48,d0
 movbu d0,(8,a0)
 mov d2,d0
 mov 10,d1; ext d0; div d1,d0; mov mdr,d2; add 48,d0
 movbu d0,(9,a0)
 add 48,d2
 movbu d2,(10,a0)

 /* Copy 5-char folder suffix from dnode+11 */
 mov (4,sp),a0
 add 11,a0
 mov (8,a2),a3
 add 11,a3
 mov 5,d1
3:
 movbu (0,a3),d0
 movbu d0,(0,a0)
 inc a3
 inc a0
 add -1,d1
 bne 3b

 /* Copy 8-char file stem from fnode+12 into path+17 AND name+0 (entry+64) */
 mov (4,sp),a0
 add 17,a0
 mov (4,sp),a1
 add 64,a1                           /* entry.name */
 mov a2,a3
 add 12,a3
 mov 8,d1
4:
 movbu (0,a3),d0
 movbu d0,(0,a0)
 movbu d0,(0,a1)
 inc a3
 inc a0
 inc a1
 add -1,d1
 bne 4b
 mov '.',d0; movbu d0,(0,a1)
 mov 'J',d0; movbu d0,(1,a1)
 mov 'P',d0; movbu d0,(2,a1)
 mov 'G',d0; movbu d0,(3,a1)
 clr d0;     movbu d0,(4,a1)

 /* Verify the .JPG actually exists on SD (skips RAW-only / MOV entries cleanly!) */
 mov (4,sp),a0
 mov gd_mode,a1
 call fopen,[],4
 cmp 0,a0
 beq .Lsc_next
 call fclose,[d2,a2,a3],16

 /* Accept entry! */
 mov (4,sp),d0
 add 128,d0
 mov d0,(4,sp)
 mov (16,sp),d0
 inc d0
 mov d0,(16,sp)

.Lsc_next:
 mov (12,sp),d0
 add -1,d0
 mov d0,(12,sp)
 bra .Lsc_loop

.Lsc_done:
 mov (16,sp),d0
 ret [d2,d3,a2,a3],48

/* ----------------------------------------------------------------------------
 * ad_session_run: Full interactive Multi-Select AirDrop session on lg_wk!
 * Triggered when AD_REQ_UC != 0 and LG_GUI == 0x0801.
 * Frame = 64: (4)/(8)=outgoing args, (12)=reserved, (16)=pool3_cached,
 *   (20)=pool3_uc, (24)=ctrl_uc, (28)=last_fb_seq, (32)=fp, (36)=rd_tot, (40)=rd_dst.
 * ---------------------------------------------------------------------------- */
ad_session_run:
 /* Re-entrancy guard: ignore duplicate triggers while already starting/running */
 mov (AD_RUNNING_UC),d0
 cmp 0,d0
 bne .Lad_already
 mov 1,d0
 mov d0,(AD_RUNNING_UC)
 clr d0
 mov d0,(AD_REQ_UC)
 mov d0,(AD_FORCE_EX_UC)
 mov d0,(AD_UI_SHOWN_UC)
 mov d0,(AD_LAST_CH_UC)
 mov d0,(AD_OVL_TR_UC)
 mov d0,(AD_PRES_CNT_UC)
 mov d0,(AD_SPLASH_FB_UC)
 mov d0,(AD_DIAL_US_UC)
 mov d0,(AD_FDIAL_US_UC)
 mov d0,(AD_SLP_TK_UC)
 mov 99,d0
 mov d0,(AD_OVL_RET_UC)
 clr d0
 mov d0,(AD_ACTIVE_UC)              /* Keep keys/power UNLOCKED until launch completes! */

 /* 1) Allocate 44 MiB Pool-3 shared buffer */
 mov 1,d0
 mov d0,(4,sp)
 mov 1433,d0
 mov d0,(8,sp)
 mov A53_POOL3_SZ,d0
 mov 2,d1
 mov a53_pool_name,a0
 mov 3,a1
 call s2_pool_alloc,[d2,d3,a2,a3],52
 cmp 0,d0
 beq .Lad_fail_nopool
 mov d0,(AD_POOL_RAW_UC)

 /* Cached (0x6...) & uncached (0xa...) aliases */
 mov d0,d1
 cmp 0xa0000000,d1
 bcs 1f
 cmp 0xc0000000,d1
 bcc 1f
 add -0x40000000,d1
1:
 mov d1,(16,sp)                      /* pool3_cached */
 mov d1,d2
 add AD_CMD_OFF,d2
 mov d2,(a53_cmd_buf+0x40000000)

 cmp 0x80000000,d0
 bcc 2f
 add 0x40000000,d0
2:
 mov d0,(20,sp)                      /* pool3_uc */
 add AD_CTRL_OFF,d0
 mov d0,(24,sp)                      /* ctrl_uc */
 mov d0,(AD_CTRL_PTR_UC)

 /* 2) Zero ctrl page (256 B) and initialize header */
 mov d0,a0
 clr d1
 mov 64,d2
3:
 mov d1,(0,a0)
 add 4,a0
 add -1,d2
 bne 3b
 mov (24,sp),a0
 mov AD_CTRL_MAGIC,d0
 mov d0,(0,a0)                       /* ctrl->magic = "ADUI" */
 mov 1,d0
 mov d0,(4,a0)                       /* D35 ABI: always open gallery */

 /* 2.5) INSTANT (<50ms) dark AirDrop splash + 15% progress bar so user gets IMMEDIATE feedback! */
 mov (20,sp),a0
 mov 15,d0
 mov 1,d1
 call ad_show_splash,[d2,d3,a2,a3],24
 mov 1,d0
 mov d0,(AD_ACTIVE_UC)              /* Lock shutter/keys right away (MENU cancels cleanly!) */

 /* 3) Scan SD card DCF photos -> AD_LIST_OFF */
 mov (20,sp),a0
 call ad_scan_photos,[d2,d3,a2,a3],48
 mov (24,sp),a0
 mov d0,(8,a0)                       /* ctrl->photo_count */
 mov (AD_FORCE_EX_UC),d0
 cmp 0,d0
 bne .Lad_cleanup

 mov (20,sp),a0
 mov 35,d0
 clr d1
 call ad_show_splash,[d2,d3,a2,a3],24

 /* 4) Load C:\OM3MOD\AIRDROP.DAT into pool3_cached + AD_DAT_OFF if cold */
 mov (AD_LOADED_UC),d0
 cmp 1,d0
 beq 5f
 mov ad_dat_path,a0
 mov gd_mode,a1
 call fopen,[],4
 cmp 0,a0
 beq .Lad_cleanup
 mov a0,a2
 mov (16,sp),a0
 add AD_DAT_OFF,a0
 mov 1,d0
 mov AD_DAT_MAX,d1
 mov a2,a1
 call fread,[d2,d3,a2,a3],24
 mov d0,(AD_DAT_LEN_UC)
 mov a2,a0
 call fclose,[d2,a2,a3],16
 call FLUSH,[d2,d3],16
 mov (AD_DAT_LEN_UC),d0
 cmp 0,d0
 beq .Lad_cleanup
5:

 /* 5) Boot Cortex-A53 FIRST if not already warm (a53_pwr_sync cmd=1 resets Wi-Fi rails on cold boot!) */
 movbu (0xa32a8749),d0
 cmp 0,d0
 bne 6f
 clr d0
 mov d0,(AD_LOADED_UC)
 mov d0,(AD_WIFI_MOD_UC)
 mov d0,(a53_film_loaded+0x40000000)
 movhu (a53_pwr_qid),d0
 exth d0
 mov 1,d1
 mov 0,a0
 call a53_pwr_sync,[d2,d3,a2,a3],72
 movbu (0xa32a8749),d0
 cmp 0,d0
 beq .Lad_cleanup
6:
 mov (20,sp),a0
 mov 65,d0
 clr d1
 call ad_show_splash,[d2,d3,a2,a3],24

 /* 6) Safe CYW43439 hardware wake / cold-reset AFTER A53 boot (matches proven AIR16 timing!) */
 call ad_wifi_power_cycle,[d2,d3,a2,a3],24

 /* 7) Dispatch ad_cpu1_worker onto MN CPU 1 to launch /tmp/adui/airdrop_ui --daemon */
 clr d0
 mov d0,(AD_C1_DONE_UC)
 mov d0,(28,sp)                      /* last_fb_seq = 0 */
 call FLUSH,[d2,d3],16
 mov 1,d0
 mov ad_cpu1_worker,a0
 mov 0,a1
 call a53_cpu_rpc,[d2,d3,a2,a3],56
 cmp 0,d0
 bne .Lad_cleanup

 /* Wait up to 8s for CPU 1 launcher + Port 47 log to return (keep splash bar solid!) */
 mov 400,d2
7:
 mov (AD_C1_DONE_UC),d0
 cmp 0,d0
 bne 8f
 mov (AD_FORCE_EX_UC),d0
 cmp 0,d0
 bne .Lad_cleanup
 mov (AD_SPLASH_FB_UC),d0
 cmp 0,d0
 beq 71f
 call ad_present_fb,[d2,d3,a2,a3],24
71:
 mov 20,d0
 call sdl_dly_tsk,[d2,a2,a3],16
 add -1,d2
 bne 7b
8:
 mov (20,sp),a0
 mov 90,d0
 clr d1
 call ad_show_splash,[d2,d3,a2,a3],24

 /* 8) Live MN103E UI + SD RPC Service Loop (with 8s startup watchdog & MENU force-exit!) */
 clr d0
 mov d0,(44,sp)                      /* watchdog ticks waiting for first a53_alive heartbeat */
.Lad_loop:
 mov (AD_FORCE_EX_UC),d0
 cmp 0,d0
 bne .Lad_cleanup
 mov (24,sp),a3                      /* ctrl_uc */
 mov (20,a3),d0                      /* ctrl->exit_flag */
 cmp 0,d0
 bne .Lad_cleanup
 /* Startup watchdog: if A53 hasn't pulsed a53_alive within 8s (800 x 10ms), auto-exit cleanly! */
 mov (24,a3),d0                      /* ctrl->a53_alive */
 cmp 0,d0
 bne 82f
 mov (44,sp),d1
 inc d1
 mov d1,(44,sp)
 cmp 800,d1
 bcc .Lad_wdog
82:

 /* Check if A53 published a new frame, EVF/TFT switched, OR stock VSC dropped IMG2! */
 mov (16,a3),d0                      /* ctrl->fb_seq */
 cmp 0,d0
 beq .Lad_chk_sd
 mov (28,sp),d1
 cmp d1,d0
 bne .Lad_do_pres
 call sdk_vsc_active_ch,[],0
 cmp 0,d0
 beq .Lad_chk_sd
 mov (AD_LAST_CH_UC),d1
 cmp d1,d0
 bne .Lad_do_pres_cur
 /* Also check if FS_OWNER == 0 OR active panel's IMG2 enable bit (0x10) was cleared by stock VSC! */
 mov (FS_OWNER),d1
 cmp 0,d1
 beq .Lad_do_pres_cur
 cmp 1,d0
 beq 88f
 mov (0x9bb90060),d1                 /* TFT DMAEN */
 bra 89f
88:
 mov (0x9bb88060),d1                 /* EVF DMAEN */
89:
 and 0x10,d1
 bne .Lad_chk_sd
.Lad_do_pres_cur:
 mov (16,a3),d0
.Lad_do_pres:
 clr d1
 mov d1,(AD_SPLASH_FB_UC)            /* A53 gallery took over -> retire boot splash keepalive! */
 mov d0,(28,sp)
 mov (12,a3),d1                      /* ctrl->active_fb (0 or 1) */
 mov (20,sp),d0                      /* pool3_uc */
 cmp 0,d1
 beq 9f
 add AD_FB_PAIR_SZ,d0
9:
 /* Sync A53_HD_BASE/PROG AND directly present via overlay_native (NO Histogram needed!) */
 mov d0,(A53_HD_BASE)
 mov 2,d1
 mov d1,(A53_PREV_STAGE)
 mov 20,d1
 mov d1,(A53_SWEEP)
 mov 50,d1
 mov d1,(A53_PROG)
 call ad_present_fb,[d2,d3,a2,a3],24

.Lad_chk_sd:
 /* Service A53 SD read requests (1=thumb 64K, 2=full file <=32MB, 3=stat size) */
 mov (24,sp),a3
 mov (28,a3),d2                      /* ctrl->sd_cmd */
 cmp 0,d2
 beq .Lad_sleep

 mov (32,a3),d0                      /* ctrl->sd_idx */
 mov (8,a3),d1                       /* ctrl->photo_count */
 cmp d1,d0
 bcc .Lad_sd_err
 asl 7,d0                            /* * 128 B per entry */
 mov (20,sp),a0
 add AD_LIST_OFF,a0
 add d0,a0                           /* entry->path */
 mov gd_mode,a1
 call fopen,[],4
 cmp 0,a0
 beq .Lad_sd_err
 mov a0,(32,sp)                      /* FILE* */

 cmp 1,d2
 bne .Lad_sd_full
 /* sd_cmd == 1: fast 64 KiB EXIF thumbnail read into AD_THUMB_OFF */
 mov (16,sp),a0
 add AD_THUMB_OFF,a0
 mov 1,d0
 mov 65536,d1
 mov (32,sp),a1
 call fread,[d2,d3,a2,a3],24
 mov d0,(36,sp)
 bra .Lad_sd_close

.Lad_sd_full:
 /* sd_cmd == 2 (full file into AD_FILE_OFF) or 3 (stat size by fast 64 KiB read) */
 clr d0
 mov d0,(36,sp)                      /* rd_tot = 0 */
 mov (16,sp),d0
 add AD_FILE_OFF,d0
 mov d0,(40,sp)                      /* rd_dst */
.Lad_rdf_lp:
 mov (36,sp),d0
 cmp 0x01ff0000,d0                   /* 32 MiB cap */
 bcc .Lad_sd_close
 mov (40,sp),a0
 mov 1,d0
 mov 65536,d1
 mov (32,sp),a1
 call fread,[d2,d3,a2,a3],24
 cmp 0,d0
 ble .Lad_sd_close
 mov (36,sp),d1
 add d0,d1
 mov d1,(36,sp)
 cmp 2,d2
 bne .Lad_rdf_lp                     /* for stat(3), reuse same 64K buffer */
 mov (40,sp),d1
 add d0,d1
 mov d1,(40,sp)
 bra .Lad_rdf_lp

.Lad_sd_close:
 mov (32,sp),a0
 call fclose,[d2,a2,a3],16
 call FLUSH,[d2,d3],16
 mov (24,sp),a3
 mov (36,sp),d0
 mov d0,(36,a3)                      /* ctrl->sd_bytes */
 clr d0
 mov d0,(40,a3)                      /* ctrl->sd_err = 0 */
 mov d0,(28,a3)                      /* ctrl->sd_cmd = 0 (done!) */
 bra .Lad_sleep

.Lad_sd_err:
 mov (24,sp),a3
 mov 1,d0
 mov d0,(40,a3)                      /* ctrl->sd_err = 1 */
 clr d0
 mov d0,(36,a3)
 mov d0,(28,a3)

.Lad_sleep:
 /* Prevent OM-3 1-minute Auto-Sleep shutdown during transfers: harmless S1_UP every 15s (1500 ticks) */
 mov (AD_SLP_TK_UC),d0
 inc d0
 cmp 1500,d0
 bcs 95f
 clr d0
 mov d0,(AD_SLP_TK_UC)
 mov 0x02010100,d0                   /* S1_UP (release-only: resets camera sleep timer, 0 AF/shutter effect!) */
 clr d1
 mov 0,a0
 call s2_post_event,[d2,d3,a2,a3],36
 bra 96f
95:
 mov d0,(AD_SLP_TK_UC)
96:
 mov 10,d0
 call sdl_dly_tsk,[d2,a2,a3],16
 bra .Lad_loop

.Lad_wdog:
.Lad_cleanup:
 clr d0
 mov d0,(AD_SPLASH_FB_UC)
 /* Write complete diagnostic snapshot (MN counters + A53 Port 47 log) to C:\OM3MOD\ADDIAG.TXT */
 call ad_write_diag,[d2,d3,a2,a3],24
 /* Reset A53_HD_BASE to pool3_uc base so a53_screen_retire matches BOTH FB Pair 0 & Pair 1! */
 mov (20,sp),d0
 mov d0,(A53_HD_BASE)
 /* Retire IMG2 & restore stock OSD1 cleanly (even when Histogram is OFF!) */
 call a53_screen_retire,[d2,d3],12
 call fs_clear,[d2,d3,a2,a3],24
 mov 100,d0
 call sdl_dly_tsk,[d2,a2,a3],16
 /* Cut CYW43439 power completely so radio is cold & battery-saving */
 call ad_wifi_power_off,[d2,d3,a2,a3],24
 /* Free Pool-3 */
 mov 1,d0
 mov d0,(4,sp)
 mov 1454,d0
 mov d0,(8,sp)
 mov (AD_POOL_RAW_UC),d0
 mov 2,d1
 mov a53_pool_name,a0
 mov 3,a1
 call s2_pool_free,[d2,d3,a2,a3],36

.Lad_fail_nopool:
 clr d0
 mov d0,(AD_CTRL_PTR_UC)
 mov d0,(AD_ACTIVE_UC)
 mov d0,(AD_RUNNING_UC)
 mov d0,(A53_PROG)
 /* Guarantee physical film stays armed after AirDrop exits! */
 movbu (a53_done),d0
 cmp 0,d0
 beq .Lad_already
 mov (a53_job_ready+0x40000000),d0
 cmp 0,d0
 bne .Lad_already
 mov 1,d0
 mov d0,(a53_armed+0x40000000)
.Lad_already:
 ret [d2,d3,a2,a3],72

 .balign 4
/* Keep the a16 shared words stable across UI changes. D35 reads the
 * report length at 0xa103a4bc. .ext13 starts at 0x60fac000. */
 .org 0x6103a46c - 0x60fac000
ad_req:       .long 0
ad_active:    .long 0
ad_ctrl_ptr:  .long 0
ad_loaded:    .long 0
ad_dat_len:   .long 0
ad_pool_raw:  .long 0
ad_c1_done:   .long 0
ad_force_exit:.long 0
ad_wifi_btn:  .long 0               /* 0=AirDrop (default), 1=原版Wi-Fi */
ad_btn_init:  .long 0
ad_btn_dirty: .long 0
ad_ui_shown:  .long 0
ad_ovl_ret:   .long 0
ad_last_ch:   .long 0
ad_ovl_tr:    .long 0
ad_wifi_mod_on:.long 0
ad_running:   .long 0
ad_c1_step:   .long 0
ad_c1_ret:    .long 0
ad_c1_chunks: .long 0
ad_rep_len:   .long 0
ad_pres_cnt:  .long 0
ad_splash_fb: .long 0
ad_dial_us:   .long 0
ad_fdial_us:  .long 0
ad_sleep_ticks:.long 0
ad_diag_path: .asciz "C:\\OM3MOD\\ADDIAG.TXT"
ad_s_hdr:     .asciz "C1_DONE="
ad_s_c1s:     .asciz " C1_STEP="
ad_s_c1r:     .asciz " C1_RET=0x"
ad_s_chk:     .asciz " CHUNKS="
ad_s_dat:     .asciz " DAT="
ad_s_pool:    .asciz " POOL=0x"
ad_s_ph:      .asciz "\nPHOTOS="
ad_s_al:      .asciz " ALIVE="
ad_s_fb:      .asciz " FBSEQ="
ad_s_ovl:     .asciz " OVL="
ad_s_prs:     .asciz " PRES="
ad_s_log:     .asciz "\n--- A53 ---\n"
ad_btn_path:  .asciz "C:\\OM3MOD\\ADBTN.BIN"
ad_mode_wb:   .asciz "wb"
ad_dat_path:  .asciz "C:\\OM3MOD\\AIRDROP.DAT"
ad_path_tpl:  .asciz "C:\\DCIM\\100OLYMP\\P0000001.JPG"
ad_ftr_first: .asciz "' >/tmp/ad.s"
ad_ftr_app:   .asciz "' >>/tmp/ad.s"
ad_exec_pre:  .asciz ":cc rm -rf /tmp/adui && mkdir /tmp/adui && tr jkvw '\\045\\047\\012\\134' </tmp/ad.s >/tmp/ad.uu && uudecode /tmp/ad.uu && zcat /tmp/ad.gz | tar -xf - -C /tmp/adui && /tmp/adui/run_adui.sh "
ad_exec_warm: .asciz ":cc /tmp/adui/run_adui.sh "
ad_exec_post: .asciz ""
 .balign 4
