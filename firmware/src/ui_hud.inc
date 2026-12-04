/* ============================================================================
 * Dual-Style Full Custom UI Renderer & Interactive Matrix Engine (`ui_hud.inc`)
 *
 * Implements pixel-faithful Rear TFT (`900 x 600`) & EVF (`800 x 600 -> 1024 x 768`)
 * hardware `OSD1` + `IMG1` + `IMG2` interfaces matching the 4 approved design sheets:
 *   Style 1 (`MF_CFG_THEME == 1`, Wetzlar Minimalist):
 *     - Screen 1A: Rear LCD `800x600` zero-overlay 4:3 view + `100x600` Right Telemetry Tower
 *     - Screen 1B: Rear LCD `2 x 4` Quick Status Matrix (`OK` toggle, front/rear dial live control)
 *     - Screen 1C: EVF 6% Rangefinder Brightline (or 65:24 XPan) + `#030305` OLED Prism Trough
 *   Style 2 (`MF_CFG_THEME == 2`, Tactile Mechanical Film):
 *     - Screen 2A: Rear LCD Film Back & Stainless `FILM MEMO HOLDER` (Torn Box Tab + Brass Loupe)
 *     - Screen 2B: Rear LCD `768x576` Brass Frame + `126x600` Rotating Mechanical Drums & Meter
 *     - Screen 2C: EVF 1972 OM-1 Left Match-Needle + 1-13 Microprism + 1984 OM-3 Multi-Spot Bar
 * ============================================================================ */

 .include "ui_hud_assets.inc"
 .include "ui_sdk.inc"

 .section .fb_runtime,"ax"
 .balign 4
ui_hud_state:
ui_matrix_open:   .long 0
ui_matrix_cur:    .long 3            /* default focus on Card 04: FILM LOOK (matches design spec!) */
ui_ok_down_us:    .long 0
ui_ok_consumed:   .long 0
ui_mat_touch_down:.long 0            /* M11 SCP touch-down hit code: 1..12 = tile 0..11, 13 = top close bar */
ui_mat_touch_cmd: .long 0            /* M11 SCP completed tap published by .hook_fb_touch, consumed on GUI task */
hud_active_mode:  .long 0            /* 0 = stock, 1 = Style 1 OSD1, 2 = Style 2 OSD1 */
hud_painted_ch:   .long 0            /* 0 = none, 1 = EVF, 2 = TFT (strict fb_rim_bind ownership guard!) */
hud_painted_key:  .long 0
hud_rim_pitch:    .long 1664
hud_busy:         .long 0            /* SDK Invariant 3: atomic DISPLAY/GUI single-owner lock */
hud_base_id:      .long 0            /* Static RLE screen identity (unpack RLE only when this changes!) */
hud_need_base:    .long 1            /* 1 = full RLE unpack needed, 0 = dirty-rect field update only */
hud_av_last:      .long 255          /* Mechanical drum previous Av index */
hud_av_anim:      .long 0            /* Signed vertical scroll offset (-12..+12 px, steps by 4/frame) */
hud_tv_last:      .long 255          /* Mechanical drum previous Tv index */
hud_tv_anim:      .long 0            /* Signed vertical scroll offset (-12..+12 px, steps by 4/frame) */
hud_prev_snap:    .space 20, 0xff    /* Previous painted UI_SNAP[0..19] for zero-flicker field diff */
hud_mat_prev:     .space 32, 0xff    /* SCP per-field dirty state: +0 cur,+4 fboff,+8 split,+12 shift,+16 wind,+20 card,+24 hud,+28 ev_x */

/* Uncached live telemetry snapshot (updated on GUI/Shooting task, read lock-free by DISPLAY): */
ui_snap_data:
 .byte 3                             /* +0:  mode_idx: 0=P, 1=A, 2=S, 3=M, 4=B, 5..9=C1..C5 */
 .byte 42                            /* +1:  tv_idx:   0..63 in lg_tvs (42 = 1/250), 0xff = "---" */
 .byte 9                             /* +2:  av_idx:   0..30 in lg_avs (9 = f/2.8),  0xff = "---" */
 .byte 0                             /* +3:  iso_idx:  0 = AUTO, 1..33 = 1+idx in lg_isot */
 .short 0                            /* +4:  ev_tenths: signed -50..+50 (e.g. -3 = -0.3 EV) */
 .short 284                          /* +6:  shots_rem: remaining still frames */
 .short 1                            /* +8:  shots_exp: frame counter 1..36 */
 .byte 0                             /* +10: film_slot: 0 = native/off, 1..20 = LOOKS.BIN slot */
 .byte 0                             /* +11: film_phf:  1 = 81-band .PHF present */
 .byte 0                             /* +12: af_mode:   sget(289) */
 .byte 0                             /* +13: metering:  sget(1) */
 .byte 0                             /* +14: wb_mode:   sget(1578) */
 .byte 52                            /* +15: wb_k100:   sget(107)/100 */
 .byte 1                             /* +16: is_mode:   sget(157) */
 .byte 0                             /* +17: drive:     sget(3265) */
 .byte 1                             /* +18: aspect:    sget(269) */
 .byte 0                             /* +19: pic_is_mono: 1 if MONO mode */
 .long 1                             /* +20: seq_hash */
ui_str_buf:
 .space 32, 0

 .set UI_MATRIX_OPEN,  ui_matrix_open  + 0x40000000
 .set UI_MATRIX_CUR,   ui_matrix_cur   + 0x40000000
 .set UI_OK_DOWN_US,   ui_ok_down_us   + 0x40000000
 .set UI_OK_CONSUMED,  ui_ok_consumed  + 0x40000000
 .set UI_MAT_TOUCH_DOWN, ui_mat_touch_down + 0x40000000
 .set UI_MAT_TOUCH_CMD,  ui_mat_touch_cmd  + 0x40000000
 .set HUD_ACTIVE_MODE, hud_active_mode + 0x40000000
 .set HUD_PAINTED_CH,  hud_painted_ch  + 0x40000000
 .set HUD_PAINTED_KEY, hud_painted_key + 0x40000000
 .set HUD_RIM_PITCH,   hud_rim_pitch   + 0x40000000
 .set HUD_BUSY,        hud_busy        + 0x40000000
 .set HUD_BASE_ID,     hud_base_id     + 0x40000000
 .set HUD_NEED_BASE,   hud_need_base   + 0x40000000
 .set HUD_AV_LAST,     hud_av_last     + 0x40000000
 .set HUD_AV_ANIM,     hud_av_anim     + 0x40000000
 .set HUD_TV_LAST,     hud_tv_last     + 0x40000000
 .set HUD_TV_ANIM,     hud_tv_anim     + 0x40000000
 .set HUD_PREV_SNAP,   hud_prev_snap   + 0x40000000
 .set HUD_MAT_PREV,    hud_mat_prev    + 0x40000000
 .set UI_SNAP,         ui_snap_data    + 0x40000000
 .set UI_STR_BUF,      ui_str_buf      + 0x40000000

 .section .ext13,"ax"

/* ----------------------------------------------------------------------------
 * ui_snap_from_si: `call ui_snap_from_si,[d2,d3,a2,a3],24`
 *   a0 = si_upd caller's stack frame pointer (`sp` inside `si_upd`, so `(SI_FR+8, a0)` is slot 8!)
 *   Captures remaining shots from slot 8 and refreshes live telemetry snapshot on GUI task.
 * ---------------------------------------------------------------------------- */
ui_snap_from_si:
 mov (SI_FR + 8,a0),a1
 cmp 0,a1
 beq 1f
 movhu (8,a1),d0
 mov UI_SNAP,a2
 movhu d0,(6,a2)
1:
 call ui_snap_update,[d2,d3,a2,a3],32
 /* Ensure FB_PAGES is ready as soon as FS_ON == 1 and custom theme is active */
 mov (FS_ON),d0
 cmp 1,d0
 bne 9f
 mov (MF_CFG_THEME),d0
 cmp 0,d0
 beq 9f
 mov (FB_PAGES),d0
 cmp 0,d0
 bne 9f
 call fb_pages_init,[d2,d3,a2,a3],24
9:
 ret [d2,d3,a2,a3],24

/* ----------------------------------------------------------------------------
 * ui_snap_update: `call ui_snap_update,[d2,d3,a2,a3],32`
 *   Runs ONLY on GUI / Shooting task (NEVER on DISPLAY). Updates `UI_SNAP`.
 * ---------------------------------------------------------------------------- */
ui_snap_update:
 mov UI_SNAP,a3

 /* 1. Shooting Mode: lg_mode -> d0 code (1=P,2=A,3=S,4=M,62=B,53..57=C1..C5), d1 dial (0..9) */
 call lg_mode,[],0
 mov 3,d2                            /* default M */
 cmp 1,d0
 bne 10f
 clr d2                              /* P */
 bra 19f
10:
 cmp 2,d0
 bne 11f
 mov 1,d2                            /* A */
 bra 19f
11:
 cmp 3,d0
 bne 12f
 mov 2,d2                            /* S */
 bra 19f
12:
 cmp 4,d0
 bne 13f
 mov 3,d2                            /* M */
 bra 19f
13:
 cmp 62,d0
 bne 14f
 mov 4,d2                            /* B */
 bra 19f
14:
 cmp 53,d0
 bcs 15f
 cmp 58,d0
 bcc 15f
 mov d0,d2
 add -48,d2                          /* 5..9 = C1..C5 */
 bra 19f
15:
 /* Fallback to physical mode dial (d1 & 15: 0=S,1=A,2=P,3..7=C5..C1,8=B,9=M) */
 and 15,d1
 mov ui_dial_to_mode,a0
 movbu (d1,a0),d2
19:
 movbu d2,(0,a3)

 /* 2. Shutter Speed: sget(4000), fallback sget(1699) */
 mov 4000,d0
 call sget,[],4
 exth d0
 mov d0,d2
 mov 4001,d0
 call sget,[],4
 exth d0
 mov d0,d3
 mov d2,d0
 or d3,d0
 cmp 0,d0
 bne 20f
 mov 1699,d0
 call sget,[],4
 exth d0
 mov d0,d2
 mov 1697,d0
 call sget,[],4
 exth d0
 mov d0,d3
20:
 mov 0xff,d1
 cmp -32768,d2
 beq 22f
 mov d2,d0
 add d2,d0
 add d2,d0
 add 128,d0
 asr 8,d0
 add 18,d0
 cmp 0,d0
 bge 21f
 clr d0
21:
 cmp 64,d0
 bcs 215f
 mov 63,d0
215:
 mov d0,d1
22:
 movbu d1,(1,a3)

 /* 3. Aperture: d3 from above */
 mov 0xff,d1
 cmp -32768,d3
 beq 25f
 mov d3,d0
 add d3,d0
 add d3,d0
 add 128,d0
 asr 8,d0
 cmp 0,d0
 bge 23f
 clr d0
23:
 cmp 31,d0
 bcs 24f
 mov 30,d0
24:
 mov d0,d1
25:
 movbu d1,(2,a3)

 /* 4. ISO: sget(6): 0 = AUTO, else ((Sv - 1280)*3 + 128)>>8 + 2 -> 1..33 */
 mov 6,d0
 call sget,[],4
 clr d1
 cmp 0,d0
 beq 32f
 add -1280,d0
 mov d0,d2
 add d2,d0
 add d2,d0
 add 128,d0
 asr 8,d0
 add 2,d0
 cmp 0,d0
 bge 30f
 clr d0
30:
 cmp 33,d0
 bcs 31f
 mov 32,d0
31:
 mov d0,d1
 inc d1                              /* 1..33 */
32:
 movbu d1,(3,a3)

 /* 5. Live Optical Light Meter & Exposure Compensation (verified OM-3 stock rule @ 0x60af9aab / 0x6043eb3b):
  *    - In M mode (sget(24) == 6) with fixed ISO (UI_SNAP[3] != 0): read sget(4004) (live meter deviation * 256).
  *    - In P/A/S or M Auto-ISO: read sget(2) (Exposure Compensation * 256); if 0, fallback to live sget(4004)
  *      so real-time over/underexposure deviation ALSO drives the needle & spot bar!
  *    - Signed EV * 256 clamped to [-1792, +1792] -> tenths = (ev * 10) / 256 in [-50, +50]. */
 mov 24,d0
 call sget,[],4
 cmp 6,d0
 bne 38f
 movbu (3,a3),d0                     /* 0 = Auto ISO, 1..33 = manual ISO */
 cmp 0,d0
 beq 38f
 mov 4004,d0
 call sget,[],4
 exth d0
 cmp -32768,d0
 beq 38f
 mov d0,d2
 bra 40f
38:
 mov 2,d0
 call sget,[],4
 exth d0
 mov d0,d2
 cmp 0,d2
 bne 40f
 mov 4004,d0
 call sget,[],4
 exth d0
 cmp -32768,d0
 beq 40f
 cmp 0,d0
 beq 40f
 mov d0,d2
40:
 cmp 1792,d2
 ble 401f
 mov 1792,d2
401:
 cmp -1792,d2
 bge 402f
 mov -1792,d2
402:
 /* Clean signed tenths: d2 signed -> abs in d0 */
 mov d2,d0
 cmp 0,d0
 bge 41f
 clr d0
 sub d2,d0
41:
 mov d0,d1
 asl 3,d0
 add d1,d0
 add d1,d0                           /* abs * 10 */
 add 128,d0
 lsr 8,d0
 cmp 50,d0
 bls 42f
 mov 50,d0
42:
 cmp 0,d2
 bge 43f
 mov d0,d1
 clr d0
 sub d1,d0
43:
 movhu d0,(4,a3)

 /* 6. Frame counter 1..36 from lg_np */
 mov (lg_np),d0
 clr d1
 mov d1,mdr
 mov 36,d1
 divu d1,d0
 mov mdr,d0
 inc d0
 movhu d0,(8,a3)

 /* 7. Active Film Slot (1..20) & MONO flag */
 clr d2                              /* film_slot = 0 */
 clr d3                              /* film_phf = 0 */
 mov 111,d0
 call sget,[],4
 clr d1
 cmp 2,d0                            /* Monotone / Monochrome picture modes */
 beq 50f
 cmp 15,d0
 bcs 51f
 cmp 19,d0
 bcc 51f
50:
 mov 1,d1
51:
 movbu d1,(19,a3)
 mov 901,d0
 call fb_setting,[],4
 call fl_k,[],0
 cmp 0,d0
 blt 55f
 mov d0,d2                           /* bank k = 0..3 */
 PVAL 55f
 mov a2,a0
 add d2,a0
 movbu (LIDX,a0),d1
 cmp 1,d1
 bcs 54f
 cmp 5,d1
 bhi 54f
 mov d2,d0
 asl2 d0
 add d2,d0
 add d1,d0                           /* slot 1..20 */
 mov d0,d2
 add -1,d0
 mov PH_HAS_PHF,a0
 movbu (d0,a0),d3
 bra 56f
54:
 clr d2
 bra 56f
55:
 clr d2
56:
 mov UI_SNAP,a3
 movbu d2,(10,a3)
 movbu d3,(11,a3)

 /* 8. Secondary Matrix/EVF settings (AF 289, Metering 1, WB 1578, IS 157, Drive 3265, Aspect 269) */
 mov 289,d0
 call sget,[],4
 movbu d0,(12,a3)
 mov 1,d0
 call sget,[],4
 movbu d0,(13,a3)
 mov 1578,d0
 call sget,[],4
 movbu d0,(14,a3)
 cmp 9,d0
 bne 60f
 mov 107,d0
 call sget,[],4
 clr d1
 mov d1,mdr
 mov 100,d1
 divu d1,d0
 movbu d0,(15,a3)
60:
 mov 157,d0
 call sget,[],4
 movbu d0,(16,a3)
 mov 3265,d0
 call sget,[],4
 movbu d0,(17,a3)
 mov 269,d0
 call sget,[],4
 movbu d0,(18,a3)

 /* 9. Compute compact change hash over UI_SNAP[0..19] + custom UI globals */
 mov 0x811c9dc5,d0
 mov a3,a0
 mov 5,d2
70:
 mov (a0),d1
 inc4 a0
 xor d1,d0
 asl 3,d1
 add d1,d0
 add -1,d2
 bne 70b
 mov (MF_CFG_THEME),d1
 asl 16,d1
 xor d1,d0
 mov (MF_CFG_HUD),d1
 asl 12,d1
 xor d1,d0
 mov (MF_CFG_SHIFT),d1
 asl 8,d1
 xor d1,d0
 mov (MF_CFG_SPLIT),d1
 asl 6,d1
 xor d1,d0
 mov (UI_MATRIX_OPEN),d1
 asl 4,d1
 xor d1,d0
 mov (UI_MATRIX_CUR),d1
 xor d1,d0
 mov (FB_OFF),d1
 xor d1,d0
 or 1,d0
 mov d0,(20,a3)
 ret [d2,d3,a2,a3],32

 .balign 4
ui_dial_to_mode:
 .byte 2, 1, 0, 9, 8, 7, 6, 5, 4, 3, 3, 3, 3, 3, 3, 3

/* ----------------------------------------------------------------------------
 * ui_hud_event: `call ui_hud_event,[d2,d3,a2,a3],32`
 *   Called from `fb_event` when `LG_GUI == 0x0801 && UI_PSW == 2 && FB_SLOT == 0 && WL_NEED == 0`.
 *   Input: d0 = event code, a0 = event struct.
 *   Returns: d0 = 1 (consumed), 0 (pass to stock).
 * ---------------------------------------------------------------------------- */
ui_hud_event:
 mov d0,d2
 mov a0,a2
 mov (MF_CFG_THEME),d0
 cmp 0,d0
 beq ui_ev_pass

 /* Let Shutter S1/S2 (0x1000000..0x1000007), MENU (0x100001e..21), and PLAY (0x1000022..23)
  * close the Super Control Panel immediately and pass cleanly to stock! */
 cmp 0x1000000,d2
 bcs 102f
 cmp 0x1000007,d2
 bls 103f
102:
 cmp 0x100001e,d2
 bcs 1f
 cmp 0x1000023,d2
 bhi 1f
103:
 clr d0
 mov d0,(UI_MATRIX_OPEN)
 mov d0,(UI_MAT_TOUCH_DOWN)
 mov d0,(UI_MAT_TOUCH_CMD)
 mov d0,(HUD_PAINTED_KEY)
 bra ui_ev_pass
1:
 /* COMPLETELY INTERCEPT INFO (0x100002e press / 0x100002f release — verified at 0x612f3448!)
  * Prevents stock OM-3 INFO cycler from EVER waking stock LV/EVF panels or flashing SCP!
  * Instead: closes Matrix if open, otherwise cycles our own custom HUD density (0..3). */
 cmp 0x100002e,d2
 bne 101f
 mov (UI_MATRIX_OPEN),d0
 cmp 0,d0
 beq 100f
 clr d0
 mov d0,(UI_MATRIX_OPEN)
 mov d0,(UI_MAT_TOUCH_DOWN)
 mov d0,(UI_MAT_TOUCH_CMD)
 mov d0,(HUD_BASE_ID)
 mov d0,(HUD_PAINTED_KEY)
 bra ui_ev_take
100:
 mov (MF_CFG_HUD),d0
 add 1,d0
 and 3,d0
 mov d0,(MF_CFG_HUD)
 mov d0,(mf_ram + 48)
 clr d0
 mov d0,(HUD_BASE_ID)
 mov d0,(HUD_PAINTED_KEY)
 bra ui_ev_take
101:
 cmp 0x100002f,d2
 beq ui_ev_take

 /* --- BOTH Style 1 (Classic Black-Red) & Style 2 (Skeuomorphic Film): OK opens 2x6 Super Control Panel! --- */
 mov (UI_MATRIX_OPEN),d0
 cmp 0,d0
 bne ui_ev_mat_open

 /* Matrix currently closed: intercept ALL 4 OK codes (0x100001a..0x100001d) so held OK never leaks to stock! */
 cmp 0x100001a,d2
 bne 10f
 mov 1,d0
 mov d0,(UI_OK_CONSUMED)
 bra ui_ev_take
10:
 cmp 0x100001c,d2
 beq 105f
 cmp 0x100001d,d2
 bne 11f
105:
 mov (UI_OK_CONSUMED),d0
 cmp 0,d0
 bne ui_ev_take
 bra ui_ev_pass
11:
 cmp 0x100001b,d2
 bne ui_ev_pass
 mov (UI_OK_CONSUMED),d0
 cmp 0,d0
 beq ui_ev_pass
 clr d0
 mov d0,(UI_OK_CONSUMED)
 mov d0,(UI_OK_DOWN_US)
 mov 1,d0
 mov d0,(UI_MATRIX_OPEN)
 clr d0
 mov d0,(HUD_PAINTED_KEY)
 call fb_pages_init,[d2,d3,a2,a3],24
 call ui_snap_update,[d2,d3,a2,a3],32
 bra ui_ev_take

ui_ev_mat_open:
 /* Inside 2x6 Super Control Panel (Style 1 & Style 2):
  * Swallow shooting-area touch events (0x03000072..0x03000078) so stock Touch-AF / Touch-Shutter
  * NEVER fires underneath our overlay (actual tile taps are handled via .hook_fb_touch -> UI_MAT_TOUCH_CMD). */
 cmp 0x03000072,d2
 bcs 19f
 cmp 0x03000078,d2
 bls ui_ev_take
19:
 cmp 0x100001a,d2
 bne 195f
 mov (USCLK),d0
 or 0x80000000,d0
 mov d0,(UI_OK_DOWN_US)
 bra ui_ev_take
195:
 /* Swallow OK repeat (0x100001c) & OK long-press (0x100001d) so stock SCP/direct bar NEVER fires underneath! */
 cmp 0x100001c,d2
 beq ui_ev_take
 cmp 0x100001d,d2
 beq ui_ev_take
20:
 cmp 0x100001b,d2
 bne 22f
 mov (UI_OK_DOWN_US),d0
 clr d1
 mov d1,(UI_OK_DOWN_US)
 cmp 0,d0
 beq ui_ev_take                      /* ignore stray OK release with no matching OK press! */
 mov (USCLK),d1
 sub d1,d0
 and 0x7fffffff,d0
 cmp 600000,d0
 bcs 21f
 /* Long-press OK (>= 0.6s): close Super Control Panel cleanly back to Live View! */
 clr d0
 mov d0,(UI_MATRIX_OPEN)
 mov d0,(UI_MAT_TOUCH_DOWN)
 mov d0,(UI_MAT_TOUCH_CMD)
 mov d0,(HUD_PAINTED_KEY)
 call ui_snap_update,[d2,d3,a2,a3],32
 bra ui_ev_take
21:
 /* Short-press OK: IMMEDIATELY MODIFY / CYCLE the currently focused tile (+1)! */
 mov 1,d0
 call ui_matrix_step_val,[d2,d3,a2,a3],36
 clr d0
 mov d0,(HUD_PAINTED_KEY)
 call ui_snap_update,[d2,d3,a2,a3],32
 bra ui_ev_take

22:
 /* Arrow keys (OM-3 v1.1 verified at 0x612f3308):
  *   0x100000a (0) = UP (-6), 0x100000e (1) = DOWN (+6),
  *   0x1000012 (2) = LEFT (-1), 0x1000016 (3) = RIGHT (+1), wrap 0..11 */
 mov d2,d1
 add -0x100000a,d1
 cmp 15,d1
 bhi 30f
 mov d1,d0
 and 3,d0
 bne ui_ev_take                      /* ignore release/hold */
 lsr 2,d1                            /* 0=Up, 1=Down, 2=Left, 3=Right */
 mov (UI_MATRIX_CUR),d0
 cmp 0,d1
 bne 23f
 add -6,d0                           /* UP */
 bra 26f
23:
 cmp 1,d1
 bne 24f
 add 6,d0                            /* DOWN */
 bra 26f
24:
 cmp 2,d1
 bne 25f
 add -1,d0                           /* LEFT */
 bra 26f
25:
 add 1,d0                            /* RIGHT */
26:
 cmp 0,d0
 bge 261f
 add 12,d0
261:
 cmp 12,d0
 bcs 262f
 add -12,d0
262:
 mov d0,(UI_MATRIX_CUR)
 clr d0
 mov d0,(HUD_PAINTED_KEY)
 call ui_snap_update,[d2,d3,a2,a3],32
 bra ui_ev_take

30:
 /* Dial events: BOTH Rear Dial (0x1010002) & Front Dial (0x1010003) modify the focused tile (+/-1)!
  * Unpack grouped reports (0x1010002 / 0x1010005 carrying real encoder ID in (4,a2)) exactly like fb_grouped_dial! */
 cmp 0x1010002,d2
 beq 305f
 cmp 0x1010005,d2
 bne 31f
305:
 mov (4,a2),d0
 cmp 0x1010002,d0
 bcs 31f
 cmp 0x1010003,d0
 bhi 31f
 mov d0,d2
31:
 cmp 0x1010002,d2
 beq 35f
 cmp 0x1010003,d2
 bne 38f
35:
 mov d2,d0
 call fb_dial_delta,[d2,a2],16
 cmp 0,d0
 beq ui_ev_take
 mov 1,d3
 cmp 0,d0
 bgt 36f
 mov -1,d3
36:
 mov d3,d0
 call ui_matrix_step_val,[d2,d3,a2,a3],36
 clr d0
 mov d0,(HUD_PAINTED_KEY)
 call ui_snap_update,[d2,d3,a2,a3],32
 bra ui_ev_take

38:
 /* Modal Shield while SCP is open: swallow ALL remaining physical key codes (0x1000008..0x10000ff)
  * & dial codes (0x1010000..0x1010006) so stock Drive/Self-timer/Fn/SCP can NEVER fire underneath!
  * (Shutter S1/S2, MENU, PLAY, INFO were already handled above.) */
 cmp 0x1000008,d2
 bcs 39f
 cmp 0x10000ff,d2
 bls ui_ev_take
39:
 cmp 0x1010000,d2
 bcs ui_ev_pass
 cmp 0x1010006,d2
 bls ui_ev_take
 bra ui_ev_pass

ui_ev_take:
 mov 1,d0
 ret [d2,d3,a2,a3],32
ui_ev_pass:
 clr d0
 ret [d2,d3,a2,a3],32

/* ----------------------------------------------------------------------------
 * ui_matrix_step_val: `call ui_matrix_step_val,[d2,d3,a2,a3],28`
 *   d0 = +1 or -1 step for focused Leica M11 tile `UI_MATRIX_CUR` (`0..11`):
 *     Row 0: 0=AF, 1=METER, 2=WB, 3=FILM, 4=DRIVE, 5=RATIO
 *     Row 1: 6=IS, 7=SPLIT, 8=SHIFT, 9=WIND, 10=CARD, 11=HUD
 * ---------------------------------------------------------------------------- */
ui_matrix_step_val:
 mov d0,d3                           /* step = +/-1 */
 mov (UI_MATRIX_CUR),d2
 cmp 3,d2
 beq ui_ms_film
 cmp 7,d2
 beq ui_ms_assist
 cmp 8,d2
 beq ui_ms_shift
 cmp 9,d2
 beq ui_ms_wind
 cmp 10,d2
 beq ui_ms_card
 cmp 11,d2
 beq ui_ms_hud

 /* Native settings (0=AF, 1=METER, 2=WB, 4=DRIVE, 5=RATIO, 6=IS) via sx_set(rc_in, 0, sid, new_val) */
 mov (rc_in),a0
 cmp 0,a0
 beq ui_ms_done
 cmp 0,d2
 bne 10f
 mov 289,d0                          /* Tile 0: AF Mode (0..4) */
 mov 5,a2
 bra ui_ms_cycle
10:
 cmp 1,d2
 bne 11f
 mov 1,d0                            /* Tile 1: Metering (0..4) */
 mov 5,a2
 bra ui_ms_cycle
11:
 cmp 2,d2
 bne 12f
 /* Tile 2: WB cycle across REAL OM-3 presets (0 Auto, 6 Sunny, 7 Cloudy, 8 Shade, 1 Tungsten, 3 Fluor) */
 mov 1578,d0
 mov ui_wb_cycle_tab,a1
 mov 6,a2
 bra ui_ms_tab_cycle
12:
 cmp 4,d2
 bne 13f
 /* Tile 4: Drive cycle across REAL OM-3 allowed values (0 S, 30 SEQ-L, 11 SEQ-H, 32 SIL, 5 2s, 4 12s) */
 mov 3265,d0
 mov ui_drv_cycle_tab,a1
 mov 7,a2
 bra ui_ms_tab_cycle
13:
 cmp 5,d2
 bne 14f
 /* Tile 5: Image Aspect (sid=269: 1=4:3, 2=3:2, 3=16:9, 4=1:1, 5=5:4, 6=65:24, 7=21:9) */
 mov 269,d0
 call sget,[],4
 add d3,d0
 cmp 1,d0
 bge 131f
 mov 7,d0
131:
 cmp 8,d0
 bcs 132f
 mov 1,d0
132:
 mov d0,d1
 mov 269,d0
 mov (rc_in),a0
 mov 0,a1
 call sx_set,[d2,d3,a2,a3],68
 bra ui_ms_done
14:
 /* Tile 6: Stabilizer (sid=157: real OM-3 allowed values 0=OFF, 4=AUTO, 1=IS 1, 2=IS 2, 3=IS 3) */
 mov 157,d0
 mov ui_is_cycle_tab,a1
 mov 5,a2

ui_ms_tab_cycle:
 /* Smart rule-aware allowed-value table stepper:
  *   d0=sid, a1=u8 table, a2=count, d3=+/-1.
  *   Tries next candidate in table; if OM-3 rule engine rejects it (e.g. lens/mode restriction),
  *   automatically skips to the following candidate (up to count tries) so OK/Dial NEVER gets stuck! */
 mov d0,(4,sp)                       /* sid */
 mov a1,(8,sp)                       /* table ptr */
 call sget,[],4
 mov d0,(12,sp)                      /* old_val */
 mov (8,sp),a1
 clr d1
111:
 movbu (d1,a1),d2
 cmp d2,d0
 beq 112f
 inc d1
 cmp a2,d1
 bcs 111b
 clr d1
112:
 /* d1 = current index in table, a3 = remaining tries (count - 1) */
 mov a2,a3
 add -1,a3
1120:
 add d3,d1
 cmp 0,d1
 bge 113f
 mov a2,d1
 add -1,d1
113:
 cmp a2,d1
 bcs 114f
 clr d1
114:
 mov d1,(16,sp)                      /* save candidate idx */
 mov (8,sp),a1
 movbu (d1,a1),d1                    /* candidate value */
 mov (rc_in),a0
 mov 0,a1
 mov (4,sp),d0
 call sx_set,[d2,d3,a2,a3],68
 mov (4,sp),d0
 call sget,[],4
 mov (12,sp),d2                      /* old_val */
 cmp d2,d0
 bne ui_ms_done                      /* camera accepted new value! */
 mov (16,sp),d1
 add -1,a3
 cmp 0,a3
 bne 1120b
 bra ui_ms_done

ui_ms_cycle:
 mov d0,(4,sp)                       /* save sid */
 call sget,[],4
 mov d0,(12,sp)                      /* old_val */
 mov a2,a3
 add -1,a3
200:
 add d3,d0
 cmp 0,d0
 bge 20f
 mov a2,d0
 add -1,d0
20:
 cmp a2,d0
 bcs 21f
 clr d0
21:
 mov d0,(16,sp)                      /* candidate value */
 mov d0,d1
 mov (4,sp),d0
 mov (rc_in),a0
 mov 0,a1
 call sx_set,[d2,d3,a2,a3],68
 mov (4,sp),d0
 call sget,[],4
 mov (12,sp),d2
 cmp d2,d0
 bne ui_ms_done                      /* camera accepted new value! */
 mov (16,sp),d0
 add -1,a3
 cmp 0,a3
 bne 200b
 bra ui_ms_done

ui_ms_film:
 /* Tile 3: Step through enabled LOOKS.BIN film rolls 1..20! */
 mov (rc_in),a0
 cmp 0,a0
 beq ui_ms_done
 mov 897,d0
 call ar_getv,[d2,a2],24
 cmp 901,d0
 beq 30f
 mov (rc_in),a0
 mov 0,a1
 mov 897,d0
 mov 901,d1
 call sx_set,[d2,d3,a2,a3],68
30:
 mov UI_SNAP,a0
 movbu (10,a0),d0                    /* current slot 1..20 or 0 */
 cmp 0,d0
 bne 31f
 mov (FB_LAST),d0
 cmp 1,d0
 bcs 305f
 cmp 20,d0
 bls 31f
305:
 mov 1,d0
31:
 mov d3,d2                           /* +/-1 */
 call fb_find,[d2,d3,a2,a3],24
 cmp 0,d0
 beq ui_ms_done
 clr d1
 mov d1,(FB_OFF)
 mov d0,(FB_LAST)
 mov d0,d1
 add FV0 - 1,d1
 mov (rc_in),a0
 mov 0,a1
 mov 901,d0
 call sx_set,[d2,d3,a2,a3],68
 bra ui_ms_done

ui_ms_assist:
 /* Tile 7: Toggle Split-Prism Focus Assist (MF_CFG_SPLIT 0 <-> 1) */
 mov (MF_CFG_SPLIT),d0
 xor 1,d0
 and 1,d0
 mov d0,(MF_CFG_SPLIT)
 mov d0,(mf_ram + 12)
 call mf_wr,[d2,d3,a2,a3],20
 bra ui_ms_done

ui_ms_shift:
 /* Tile 8: Multi-frame Shift / XPan (MF_CFG_SHIFT 0..2) */
 mov (MF_CFG_SHIFT),d0
 add d3,d0
 cmp 0,d0
 bge 40f
 mov 2,d0
40:
 cmp 3,d0
 bcs 41f
 clr d0
41:
 mov d0,(MF_CFG_SHIFT)
 mov d0,(mf_ram + 36)
 call mf_shift_apply,[d2,d3,a2,a3],20
 call mf_wr,[d2,d3,a2,a3],20
 bra ui_ms_done

ui_ms_wind:
 /* Tile 9: Manual Film Wind Lock (MF_CFG_WIND 0 <-> 1) */
 mov (MF_CFG_WIND),d0
 xor 1,d0
 and 1,d0
 mov d0,(MF_CFG_WIND)
 mov d0,(mf_ram + 40)
 cmp 0,d0
 bne 42f
 clr d1
 mov d1,(WL_NEED)
 mov d1,(WL_TICKS)
42:
 call mf_wr,[d2,d3,a2,a3],20
 bra ui_ms_done

ui_ms_card:
 /* Tile 10: Cyber Card Overlay (MF_CFG_CARD 0..5) */
 mov (MF_CFG_CARD),d0
 add d3,d0
 cmp 0,d0
 bge 43f
 mov 5,d0
43:
 cmp 6,d0
 bcs 44f
 clr d0
44:
 mov d0,(MF_CFG_CARD)
 mov d0,(mf_ram + 20)
 call mf_wr,[d2,d3,a2,a3],20
 bra ui_ms_done

ui_ms_hud:
 /* Tile 11: View Display Density (MF_CFG_HUD 0..3) */
 mov (MF_CFG_HUD),d0
 add d3,d0
 and 3,d0
 mov d0,(MF_CFG_HUD)
 mov d0,(mf_ram + 48)
 call mf_wr,[d2,d3,a2,a3],20

ui_ms_done:
 ret [d2,d3,a2,a3],36

 .balign 4
ui_wb_cycle_tab:
 .byte 0, 6, 7, 8, 1, 3, 0, 0        /* Auto, 5300K Sunny, 6000K Cloudy, 7500K Shade, 3000K Tungsten, 4000K Fluor */
ui_drv_cycle_tab:
 .byte 0, 30, 11, 32, 24, 5, 4, 0    /* S, SEQ-L, SEQ-H, SIL, 12S/C, 2S, 12S */
ui_is_cycle_tab:
 .byte 0, 4, 1, 2, 3, 0, 0, 0        /* OFF, AUTO, IS 1, IS 2, IS 3 */

/* ============================================================================
 * GUI-TASK PERIODIC POLL: `ui_hud_gui_poll`
 *   `call ui_hud_gui_poll,[d2,d3,a2,a3],28` from `fb_gui_clock` (GUI message 1).
 *   Ensures custom OSD1 HUD renders & updates smoothly even when stock live-view
 *   histogram is hidden (`fs_tick` not running), and cleanly restores stock OSD1
 *   the instant GUI leaves `0x0801` (e.g. MENU / Playback / SCP / RecView).
 * ============================================================================ */
ui_hud_gui_poll:
 mov (FS_ON),d0
 cmp 1,d0
 bne ui_hgp_done
 /* Single SDK Surface Priority Arbitrator: 0=Yield (A53/Shift/Windlock), 1=Leave, 2=Active */
 call sdk_surface_priority,[],0
 cmp 0,d0
 beq ui_hgp_yield
 cmp 1,d0
 beq ui_hgp_leave
 mov (FB_PAGES),d0
 cmp 0,d0
 beq ui_hgp_done

 /* Consume any M11 Super Control Panel touchscreen tap safely on the GUI task */
 mov (UI_MATRIX_OPEN),d0
 cmp 0,d0
 beq 10f
 mov (UI_MAT_TOUCH_CMD),d2
 cmp 0,d2
 beq 10f
 clr d0
 mov d0,(UI_MAT_TOUCH_CMD)
 cmp 13,d2
 bne 11f
 /* Tapped top jet-black bar (y < 64): close M11 SCP cleanly back to Live View */
 clr d0
 mov d0,(UI_MATRIX_OPEN)
 mov d0,(UI_MAT_TOUCH_DOWN)
 mov d0,(HUD_PAINTED_KEY)
 bra 10f
11:
 cmp 1,d2
 bcs 10f
 cmp 12,d2
 bhi 10f
 add -1,d2                           /* tapped tile index 0..11 */
 mov (UI_MATRIX_CUR),d0
 cmp d2,d0
 beq 12f
 /* First tap on an unfocused tile: move focus highlight to it */
 mov d2,(UI_MATRIX_CUR)
 clr d0
 mov d0,(HUD_PAINTED_KEY)
 bra 10f
12:
 /* Second tap on already-focused tile: step/toggle its live setting immediately! */
 mov 1,d0
 call ui_matrix_step_val,[d2,d3,a2,a3],36
 clr d0
 mov d0,(HUD_PAINTED_KEY)
10:

 /* Refresh live camera telemetry snapshot safely on GUI task */
 call ui_snap_update,[d2,d3,a2,a3],32

 /* Unified SDK Active Display Channel Detector (1=EVF, 2=TFT, 0=transitioning) */
 call sdk_vsc_active_ch,[],0
 cmp 0,d0
 beq ui_hgp_done
 call ui_hud_tick,[d2,d3,a2,a3],36
 bra ui_hgp_done

ui_hgp_yield:
 clr d0
 mov d0,(HUD_ACTIVE_MODE)
 mov d0,(HUD_PAINTED_CH)
 mov d0,(HUD_PAINTED_KEY)
 mov d0,(HUD_BASE_ID)
 mov d0,(UI_MATRIX_OPEN)
 mov d0,(UI_MAT_TOUCH_DOWN)
 mov d0,(UI_MAT_TOUCH_CMD)
 bra ui_hgp_done

ui_hgp_leave:
 /* When leaving shooting Live View (e.g., pressing MENU during A53 physical film rendering!),
  * release BOTH darkroom IMG2 (`FS_OWNER` via `fs_clear`) AND `FB_OSD_CHANNEL` (`fb_osd_restore`),
  * even if `HUD_ACTIVE_MODE` had already yielded to 0 — while Cortex-A53 continues developing in background!
  * When still in Live View (LG_GUI == 0x0801, e.g. Standard Mode MF_CFG_THEME == 0), only restore OSD
  * and NEVER kill Split-Prism / Cyber Card `FS_OWNER`! */
 movhu (LG_GUI),d2
 cmp 0x0801,d2
 beq 20f
 mov (FS_OWNER),d0
 cmp 0,d0
 beq 20f
 call fs_clear,[d2,d3,a2,a3],24
20:
 mov (HUD_ACTIVE_MODE),d0
 mov (FB_OSD_CHANNEL),d1
 or d1,d0
 cmp 0,d0
 beq ui_hgp_done
 clr d0
 mov d0,(HUD_ACTIVE_MODE)
 mov d0,(HUD_PAINTED_CH)
 mov d0,(HUD_PAINTED_KEY)
 mov d0,(HUD_BASE_ID)
 mov d0,(UI_MATRIX_OPEN)
 mov d0,(UI_MAT_TOUCH_DOWN)
 mov d0,(UI_MAT_TOUCH_CMD)
 call fb_osd_restore,[d2,d3],12
ui_hgp_done:
 ret [d2,d3,a2,a3],28

/* ============================================================================
 * UNIFIED SDK SURFACE TICK: `ui_hud_tick`
 *   `call ui_hud_tick,[d2,d3,a2,a3],36`
 *   d0 = active VSC channel (`1` = EVF `0x9bb88000`, `2` = Rear TFT `0x9bb90000`).
 *   Protected by `HUD_BUSY` under `LOCK`/`UNLOCK` so DISPLAY and GUI tasks NEVER race!
 * ============================================================================ */
ui_hud_tick:
 mov d0,(4,sp)                       /* channel: 1=EVF, 2=TFT */
 /* Single SDK Surface Priority Arbitrator */
 call sdk_surface_priority,[],0
 cmp 0,d0
 beq ui_ht_yield
 cmp 1,d0
 beq ui_ht_off
 mov (FB_PAGES),a2
 cmp 0,a2
 beq ui_ht_yield

 /* Acquire single-owner HUD_BUSY lock atomically */
 clr d0
 call LOCK,[d2],8
 mov d0,d2
 mov (HUD_BUSY),d1
 cmp 0,d1
 bne ui_ht_busy_skip
 mov 1,d1
 mov d1,(HUD_BUSY)
 mov d2,d0
 call UNLOCK,[d2],8

 mov (FB_SLOT),d0
 cmp 0,d0
 bne ui_ht_filmbox                   /* Priority 2: Film Box */
 mov (FB_PAGES),a2

 /* Auto-close Rear LCD Matrix if eye sensor switched to EVF (ch == 1) */
 mov (4,sp),d0
 cmp 1,d0
 bne 10f
 clr d2
 mov d2,(UI_MATRIX_OPEN)
10:
 /* SDK Detent Animator: trigger smooth 6-frame (±15 -> 0 px) wheel roll on Av / Tv change */
 mov UI_SNAP,a2
 movbu (2,a2),d0
 mov HUD_AV_LAST,a0
 mov HUD_AV_ANIM,a1
 call sdk_anim_trigger,[],0
 movbu (1,a2),d0
 mov HUD_TV_LAST,a0
 mov HUD_TV_ANIM,a1
 call sdk_anim_trigger,[],0
 mov (FB_PAGES),a2

 /* Build composite paint_key = (ch << 29) | (theme << 27) | ((hud & 3) << 25) | (seq_hash & 0x01ffffff) ^ anim */
 mov UI_SNAP,a0
 mov (20,a0),d2
 and 0x01ffffff,d2
 mov (HUD_AV_ANIM),d1
 asl 19,d1
 xor d1,d2
 mov (HUD_TV_ANIM),d1
 asl 13,d1
 xor d1,d2
 and 0x01ffffff,d2
 mov (MF_CFG_HUD),d1
 and 3,d1
 asl 25,d1
 or d1,d2
 mov (MF_CFG_THEME),d1
 asl 27,d1
 or d1,d2
 mov (4,sp),d0
 asl 29,d0
 or d0,d2

 /* If active display switched channels (TFT <-> EVF), release old channel BEFORE touching shared canvas! */
 mov (HUD_PAINTED_CH),d1
 cmp 0,d1
 beq 12f
 mov (4,sp),d0
 cmp d0,d1
 beq 12f
 mov d2,(8,sp)
 clr d0
 mov d0,(HUD_PAINTED_CH)
 mov d0,(HUD_PAINTED_KEY)
 mov d0,(HUD_BASE_ID)
 call fb_osd_restore,[d2,d3],12
 mov (8,sp),d2
 mov (FB_PAGES),a2
12:
 /* Only take the zero-repaint fast path if:
  *   1. Pixel canvas key matches (`HUD_PAINTED_KEY == d2`), AND
  *   2. Hardware is ALREADY bound to THIS channel (`RIM_CH == ch`), AND
  *   3. Hardware OSD1 stride `0x3b4` matches what we painted into `(-4, FB_RIM)`!
  * Otherwise (e.g., returning from MENU -> EVF where EVF 0x3b4/0x62c just finished setup),
  * re-resolve stride & repaint cleanly so EVF NEVER gets stuck on stock UI! */
 mov (HUD_PAINTED_KEY),d0
 cmp d2,d0
 bne 13f
 mov (RIM_CH),d0
 mov (4,sp),d1
 cmp d1,d0
 bne 13f
 mov (4,sp),d0
 call sdk_vsc_row_pitch,[],0
 mov (FB_PAGES),a0
 add FB_RIM_OFFSET,a0
 mov (-4,a0),d1
 cmp d1,d0
 beq ui_ht_bind                      /* bound, stride matched, and pixel canvas up-to-date! */
 clr d0
 mov d0,(HUD_BASE_ID)                /* hardware stride changed (e.g. MENU->EVF): force clean full repaint */
13:
 mov (FB_PAGES),a2
 mov d2,(8,sp)                       /* save paint_key */
 add FB_RIM_OFFSET,a2
 /* SDK Stride Resolver: handles both Progressive TFT (104) & Real Interlaced EVF (104/208)! */
 mov (4,sp),d0
 call sdk_vsc_row_pitch,[],0
 mov d0,(-4,a2)                      /* store EXACT hardware 0x3b4 for fb_rim_bind */
 mov d1,(HUD_RIM_PITCH)              /* effective progressive byte pitch (1664 B) */

 /* Compute static base_id = ((hud & 3) << 10) | (ch << 8) | (theme << 4) | (matrix << 2) | (shift & 1) | 0x1000 */
 mov (4,sp),d0
 asl 8,d0
 mov (MF_CFG_HUD),d1
 and 3,d1
 asl 10,d1
 or d1,d0
 mov (MF_CFG_THEME),d1
 asl 4,d1
 or d1,d0
 mov (UI_MATRIX_OPEN),d1
 asl 2,d1
 or d1,d0
 mov (MF_CFG_SHIFT),d1
 and 1,d1
 or d1,d0
 or 0x1000,d0
 mov (HUD_BASE_ID),d1
 cmp d1,d0
 beq 14f
 mov d0,(HUD_BASE_ID)
 mov 1,d1
 bra 15f
14:
 clr d1
15:
 mov d1,(HUD_NEED_BASE)

 /* Pure Optical Brightline mode (MF_CFG_HUD == 3, toggled via INFO key or Gear -> 4. Info) */
 mov (UI_MATRIX_OPEN),d0
 cmp 0,d0
 bne 16f
 mov (MF_CFG_HUD),d0
 cmp 3,d0
 bne 16f
 mov a2,a0
 mov (4,sp),d0
 call hud_paint_clean_opt,[d2,d3,a2,a3],32
 bra ui_ht_painted
16:
 /* Dispatch to one of the 5 live screens! */
 mov (4,sp),d0                       /* 1=EVF, 2=TFT */
 mov (MF_CFG_THEME),d1               /* 1=Leica, 2=Film */
 cmp 1,d1
 bne ui_ht_paint_s2
 cmp 1,d0
 beq ui_ht_do_s1_evf
 mov (UI_MATRIX_OPEN),d0
 cmp 0,d0
 bne ui_ht_do_s1_mat
 mov a2,a0
 call hud_paint_s1_lv,[d2,d3,a2,a3],48
 bra ui_ht_painted
ui_ht_do_s1_mat:
 mov a2,a0
 call hud_paint_s1_mat,[d2,d3,a2,a3],56
 bra ui_ht_painted
ui_ht_do_s1_evf:
 mov a2,a0
 call hud_paint_s1_evf,[d2,d3,a2,a3],48
 bra ui_ht_painted

ui_ht_paint_s2:
 cmp 1,d0
 beq ui_ht_do_s2_evf
 mov (UI_MATRIX_OPEN),d0
 cmp 0,d0
 bne ui_ht_do_s1_mat                 /* Style 2 Skeuomorphic Film Super Control Panel (uses hud_s2_mat_rle + p2!) */
 mov a2,a0
 call hud_paint_s2_lv,[d2,d3,a2,a3],48
 bra ui_ht_painted
ui_ht_do_s2_evf:
 mov a2,a0
 call hud_paint_s2_evf,[d2,d3,a2,a3],48

ui_ht_painted:
 call sdk_snap_commit,[],0
 mov HUD_AV_ANIM,a0
 call sdk_anim_step,[],0
 mov HUD_TV_ANIM,a0
 call sdk_anim_step,[],0
 mov (8,sp),d2
 mov d2,(HUD_PAINTED_KEY)

ui_ht_bind:
 mov (4,sp),d0
 mov d0,(HUD_PAINTED_CH)             /* publish exact channel tag BEFORE fb_osd_hide binds OSD1! */
 mov (MF_CFG_THEME),d0
 mov d0,(HUD_ACTIVE_MODE)
 mov (4,sp),d0
 call fb_osd_hide,[d2,d3],12
 /* If hardware channel wasn't ready yet (e.g. mid EVF->TFT or MENU->EVF VSC reconfiguration),
  * clear HUD state, restore stock OSD cleanly (exact parity with stable 7A840CAD), and retry next tick! */
 mov (RIM_CH),d0
 mov (4,sp),d1
 cmp d1,d0
 beq 88f
 clr d0
 mov d0,(HUD_ACTIVE_MODE)
 mov d0,(HUD_PAINTED_CH)
 mov d0,(HUD_PAINTED_KEY)
 mov d0,(HUD_BASE_ID)
 call fb_osd_restore,[d2,d3],12
88:
 clr d0
 mov d0,(HUD_BUSY)
 ret [d2,d3,a2,a3],36

ui_ht_filmbox:
 /* ALL themes (Standard, Style 1 Classic Black-Red, Style 2 Skeuomorphic Film) use the original Film Box scroll!
  * Runs under atomic HUD_BUSY AFTER FB_SLOT != 0 (zero race with Live View HUD paint!):
  * unpacks clean Film Box surround + right preview border into FB_RIM and immediately binds OSD1 + theme rim palette! */
ui_ht_fb_stock:
 clr d0
 mov d0,(HUD_PAINTED_CH)
 mov d0,(HUD_PAINTED_KEY)
 mov d0,(HUD_ACTIVE_MODE)
 mov (FB_PAGES),a0
 cmp 0,a0
 beq 95f
 mov (HUD_BASE_ID),d0
 cmp 0xfb00,d0
 beq 95f
 call fb_rim_unpack,[d2,d3,a2,a3],20
 mov 0xfb00,d0
 mov d0,(HUD_BASE_ID)
 mov 2,d0                            /* Rear TFT (ch=2): immediately bind FB_RIM & upload theme Film Box rim palette! */
 call fb_osd_hide,[d2,d3],12
95:
 clr d0
 mov d0,(HUD_BUSY)
 ret [d2,d3,a2,a3],36

ui_ht_busy_skip:
 mov d2,d0
 call UNLOCK,[d2],8
 ret [d2,d3,a2,a3],36

ui_ht_yield:
 clr d0
 mov d0,(HUD_ACTIVE_MODE)
 mov d0,(HUD_PAINTED_CH)
 mov d0,(HUD_PAINTED_KEY)
 mov d0,(HUD_BASE_ID)
 mov d0,(UI_MATRIX_OPEN)
 ret [d2,d3,a2,a3],36

ui_ht_off:
 mov (HUD_ACTIVE_MODE),d0
 cmp 0,d0
 beq 9f
 clr d0
 mov d0,(HUD_ACTIVE_MODE)
 mov d0,(HUD_PAINTED_CH)
 mov d0,(HUD_PAINTED_KEY)
 mov d0,(HUD_BASE_ID)
 call fb_osd_restore,[d2,d3],12
9:
 ret [d2,d3,a2,a3],36

/* hud_paint_clean_opt: `call hud_paint_clean_opt,[d2,d3,a2,a3],32`
 *   Pure optical brightline view (MF_CFG_HUD == 3, toggled via INFO key):
 *   a0 = rim_base, d0 = ch (1=EVF 800x600, 2=TFT 900x600). Zero text clutter, pure corner brightlines + center AF mark. */
hud_paint_clean_opt:
 mov a0,(4,sp)
 mov d0,(8,sp)
 mov (HUD_NEED_BASE),d1
 cmp 0,d1
 beq 9f
 /* Clear 600 rows x 900 px to transparent index 0 */
 mov (HUD_RIM_PITCH),d3
 mov a0,a2
 mov 600,d2
1:
 mov a2,a1
 mov 225,d1
 clr d0
2:
 mov d0,(a1)
 inc4 a1
 add -1,d1
 bne 2b
 add d3,a2
 add -1,d2
 bne 1b
 /* Draw crisp optical brightline corners (48 px inset on 800x600) + center optical AF bracket */
 mov (4,sp),a0
 mov 0x00240030,d0                   /* TL horiz (48, 36) 22x2 */
 mov 0x00020016,d1
 mov 52,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 mov (4,sp),a0
 mov 0x00240030,d0                   /* TL vert (48, 36) 2x22 */
 mov 0x00160002,d1
 mov 52,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 mov (4,sp),a0
 mov 0x002402da,d0                   /* TR horiz (730, 36) 22x2 */
 mov 0x00020016,d1
 mov 52,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 mov (4,sp),a0
 mov 0x002402ee,d0                   /* TR vert (750, 36) 2x22 */
 mov 0x00160002,d1
 mov 52,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 mov (4,sp),a0
 mov 0x02320030,d0                   /* BL horiz (48, 562) 22x2 */
 mov 0x00020016,d1
 mov 52,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 mov (4,sp),a0
 mov 0x021e0030,d0                   /* BL vert (48, 542) 2x22 */
 mov 0x00160002,d1
 mov 52,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 mov (4,sp),a0
 mov 0x023202da,d0                   /* BR horiz (730, 562) 22x2 */
 mov 0x00020016,d1
 mov 52,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 mov (4,sp),a0
 mov 0x021e02ee,d0                   /* BR vert (750, 542) 2x22 */
 mov 0x00160002,d1
 mov 52,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 mov (4,sp),a0
 mov 0x012c0190,d0                   /* (cy=300 << 16) | cx=400 */
 mov 52,d1
 call hud_draw_af_box,[d2,d3,a2,a3],32
9:
 ret [d2,d3,a2,a3],32

/* ============================================================================
 * GRAPHICS PRIMITIVES ON `FB_RIM` (`a0` = rim_base, pitch = `(HUD_RIM_PITCH)`)
 * ============================================================================ */

/* hud_unpack_rle: `call hud_unpack_rle,[d2,d3,a2,a3],32`
 *   a0 = dst rim_base, a1 = RLE stream, d0 = canvas width (`900` or `800`).
 *   SDK Invariant 4: Tear-free single-pass row overwrite (NO 600-row pre-clear blink!). */
hud_unpack_rle:
 mov a0,(4,sp)                       /* base */
 mov a1,(8,sp)                       /* rle */
 mov (HUD_RIM_PITCH),d3              /* pitch */
 mov a0,a2                           /* cur row start */
 mov a1,a0                           /* rle ptr */
 clr d2                              /* y = 0 */
hud_rle_row:
 cmp 600,d2
 bcc hud_rle_done
 mov a2,a1                           /* cur pixel x ptr */
hud_rle_tok:
 movbu (a0),d0
 inc a0
 cmp 0,d0
 beq hud_rle_eol
 cmp 0x80,d0
 beq hud_rle_rep_row
 cmp 0x7f,d0
 beq hud_rle_skip0
 cmp 0x80,d0
 bcc hud_rle_lit
 /* Run: repeat next byte d0 times (1..126) */
 movbu (a0),d1
 inc a0
3:
 movbu d1,(a1)
 inc a1
 add -1,d0
 bne 3b
 bra hud_rle_tok

hud_rle_skip0:
 /* Write 4*n transparent zero bytes inline without pre-clearing whole canvas */
 movbu (a0),d0
 inc a0
 cmp 0,d0
 beq hud_rle_tok
 asl2 d0
 clr d1
31:
 movbu d1,(a1)
 inc a1
 add -1,d0
 bne 31b
 bra hud_rle_tok

hud_rle_lit:
 and 0x7f,d0
4:
 movbu (a0),d1
 inc a0
 movbu d1,(a1)
 inc a1
 add -1,d0
 bne 4b
 bra hud_rle_tok

hud_rle_eol:
 /* Zero-fill only trailing bytes on this row up to column 900 */
 mov a2,a3
 add 900,a3
 clr d1
41:
 cmp a3,a1
 bcc 42f
 movbu d1,(a1)
 inc a1
 bra 41b
42:
 add d3,a2
 inc d2
 bra hud_rle_row

hud_rle_rep_row:
 /* Duplicate previous row (a2 - d3) `count` times */
 movbu (a0),d0
 inc a0
 cmp 0,d0
 beq hud_rle_row
 mov d0,(12,sp)                      /* count */
5:
 cmp 600,d2
 bcc hud_rle_done
 mov a2,a3
 sub d3,a3                           /* prev row */
 mov a2,a1                           /* dst row */
 mov 57,d1                           /* 912 bytes = 57 * 16 */
6:
 mov (0,a3),d0
 mov d0,(0,a1)
 mov (4,a3),d0
 mov d0,(4,a1)
 mov (8,a3),d0
 mov d0,(8,a1)
 mov (12,a3),d0
 mov d0,(12,a1)
 add 16,a3
 add 16,a1
 add -1,d1
 bne 6b
 add d3,a2
 inc d2
 mov (12,sp),d0
 add -1,d0
 mov d0,(12,sp)
 bne 5b
 bra hud_rle_row

hud_rle_done:
 ret [d2,d3,a2,a3],32

/* hud_fill_box: `call hud_fill_box,[d2,d3,a2,a3],28`
 *   a0 = rim_base, d0 = (y0 << 16) | x0, d1 = (h << 16) | w, a1 = color_idx */
hud_fill_box:
 mov d0,d2
 exthu d2                            /* x0 */
 lsr 16,d0                           /* y0 */
 mov (HUD_RIM_PITCH),d3
 mulu d3,d0
 add d0,a0
 add d2,a0                           /* top-left ptr */
 mov d1,d2
 exthu d2                            /* w */
 lsr 16,d1                           /* h */
 cmp 0,d1
 beq 9f
 cmp 0,d2
 beq 9f
 mov a1,d0                           /* color_idx */
1:
 mov a0,a2
 mov d2,a3
2:
 movbu d0,(a2)
 inc a2
 add -1,a3
 cmp 0,a3
 bne 2b
 add d3,a0
 add -1,d1
 bne 1b
9:
 ret [d2,d3,a2,a3],28

/* hud_draw_line: `call hud_draw_line,[d2,d3,a2,a3],48`
 *   2px-thick integer Bresenham line for Galvanometer & OM-1 Match-Needle!
 *   a0 = rim_base, d0 = (y0 << 16) | x0, d1 = (y1 << 16) | x1, a1 = color_idx */
hud_draw_line:
 mov a0,(4,sp)
 mov a1,(8,sp)
 mov d0,d2
 exthu d2
 mov d2,(12,sp)                      /* x0 */
 asr 16,d0
 mov d0,(16,sp)                      /* y0 */
 mov d1,d3
 exthu d3
 mov d3,(20,sp)                      /* x1 */
 asr 16,d1
 mov d1,(24,sp)                      /* y1 */

 /* dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1 */
 mov d3,d0
 sub d2,d0
 mov 1,d1
 cmp 0,d0
 bge 1f
 clr d0
 sub d3,d0
 add d2,d0
 mov -1,d1
1:
 mov d0,(28,sp)                      /* dx */
 mov d1,(32,sp)                      /* sx */

 /* dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1 */
 mov (24,sp),d0
 mov (16,sp),d2
 sub d2,d0
 mov 1,d1
 cmp 0,d0
 bge 2f
 mov d2,d0
 sub d3,d0                           /* wait: reload y1 cleanly */
 mov (24,sp),d3
 mov d2,d0
 sub d3,d0
 mov -1,d1
2:
 clr d2
 sub d0,d2                           /* dy = -abs */
 mov d2,(36,sp)                      /* dy <= 0 */
 mov d1,(40,sp)                      /* sy */
 mov (28,sp),d0
 add d2,d0                           /* err = dx + dy */
 mov d0,d3                           /* d3 = err */

hud_dl_loop:
 mov (12,sp),d0                      /* x */
 mov (16,sp),d1                      /* y */
 cmp 599,d1
 bcc 3f
 cmp 898,d0
 bcc 3f
 mov (HUD_RIM_PITCH),d2
 mulu d2,d1
 mov (4,sp),a2
 add d1,a2
 add d0,a2
 mov (8,sp),d2
 movbu d2,(0,a2)
 movbu d2,(1,a2)
3:
 mov (12,sp),d0
 mov (20,sp),d1
 cmp d1,d0
 bne 4f
 mov (16,sp),d0
 mov (24,sp),d1
 cmp d1,d0
 beq hud_dl_done
4:
 mov d3,d2
 add d2,d2                           /* e2 = 2 * err */
 mov (36,sp),d1                      /* dy */
 cmp d1,d2
 blt 5f
 add d1,d3                           /* err += dy */
 mov (12,sp),d0
 mov (32,sp),d1
 add d1,d0
 mov d0,(12,sp)
5:
 mov (28,sp),d1                      /* dx */
 cmp d2,d1
 blt hud_dl_loop
 add d1,d3                           /* err += dx */
 mov (16,sp),d0
 mov (40,sp),d1
 add d1,d0
 mov d0,(16,sp)
 bra hud_dl_loop

hud_dl_done:
 ret [d2,d3,a2,a3],48

/* ----------------------------------------------------------------------------
 * 2-Bit Anti-Aliased Font Engine (`hud_draw_str`)
 *   Font IDs: 0 = DIN 22 (`h=26`), 1 = Serif 22 (`h=26`), 2 = Micro 11 (`h=14`).
 *   `call hud_draw_str,[d2,d3,a2,a3],64`
 *     a0 = rim_base
 *     a1 = NUL-terminated ASCII string
 *     d0 = (y << 16) | x
 *     d1 = (align << 24) | (font_id << 16) | (c3 << 8) | c1
 *          (align: 0=left, 1=center, 2=right; c2 is automatically `c1 + 1`, except when c3==c1!)
 * ---------------------------------------------------------------------------- */
hud_font_resolve:
 /* d0 = font_id (0,1,2) -> a2 = map, a3 = meta, (44,sp of caller) not touched; returns d0 = cell_h, a0 = data */
 cmp 1,d0
 beq 1f
 cmp 2,d0
 beq 2f
 mov hud_din22_map,a2
 mov hud_din22_meta,a3
 mov hud_din22_data,a0
 mov 26,d0
 ret [],0
1:
 mov hud_serif22_map,a2
 mov hud_serif22_meta,a3
 mov hud_serif22_data,a0
 mov 26,d0
 ret [],0
2:
 mov hud_micro11_map,a2
 mov hud_micro11_meta,a3
 mov hud_micro11_data,a0
 mov 14,d0
 ret [],0

hud_draw_str:
 mov a0,(4,sp)                       /* rim_base */
 mov a1,(8,sp)                       /* str */
 mov d0,d2
 exthu d2
 mov d2,(12,sp)                      /* x */
 lsr 16,d0
 mov d0,(16,sp)                      /* y */
 mov d1,d0
 and 0xff,d0
 mov d0,(20,sp)                      /* c1 */
 mov d1,d2
 lsr 8,d2
 and 0xff,d2
 mov d2,(28,sp)                      /* c3 */
 inc d0
 cmp d2,d0
 bls 1f
 mov d2,d0
1:
 mov d0,(24,sp)                      /* c2 */
 mov d1,d0
 lsr 16,d0
 and 0xff,d0
 mov d0,(32,sp)                      /* font_id */
 lsr 24,d1
 mov d1,(36,sp)                      /* align: 0=L, 1=C, 2=R */

 mov (32,sp),d0
 call hud_font_resolve,[],0
 mov a0,(40,sp)                      /* font_data */
 mov d0,(44,sp)                      /* cell_h */

 /* Measure string total advance if align != 0 */
 mov (36,sp),d0
 cmp 0,d0
 beq hud_ds_pos_ok
 mov (8,sp),a1
 clr d3                              /* total_w */
2:
 movbu (a1),d0
 cmp 0,d0
 beq 3f
 inc a1
 cmp 0xc2,d0                         /* UTF-8 '·' (0xc2 0xb7) -> '*' */
 bne 21f
 movbu (a1),d1
 cmp 0xb7,d1
 bne 21f
 inc a1
 mov 42,d0
21:
 and 0x7f,d0
 movbu (d0,a2),d0
 asl2 d0
 add d0,a3
 movbu (1,a3),d1                     /* advance */
 sub d0,a3
 add d1,d3
 bra 2b
3:
 mov (36,sp),d0
 cmp 1,d0
 bne 31f
 lsr 1,d3                            /* center: x -= total_w / 2 */
31:
 mov (12,sp),d0
 sub d3,d0
 mov d0,(12,sp)

hud_ds_pos_ok:
 /* Render each glyph */
hud_ds_char:
 mov (8,sp),a1
 movbu (a1),d0
 cmp 0,d0
 beq hud_ds_done
 inc a1
 cmp 0xc2,d0
 bne 40f
 movbu (a1),d1
 cmp 0xb7,d1
 bne 40f
 inc a1
 mov 42,d0
40:
 mov a1,(8,sp)
 and 0x7f,d0
 movbu (d0,a2),d0
 asl2 d0
 mov a3,a1
 add d0,a1
 movbu (0,a1),d2                     /* w_px */
 movbu (1,a1),d3                     /* advance */
 movhu (2,a1),d0                     /* data_off */
 mov d3,(48,sp)                      /* save advance */
 cmp 0,d2
 beq hud_ds_adv

 mov (40,sp),a0
 add d0,a0                           /* glyph bitmap ptr */
 mov d2,d0
 add 3,d0
 lsr 2,d0
 mov d0,(52,sp)                      /* row_bytes */

 mov (16,sp),d0                      /* y */
 mov (HUD_RIM_PITCH),d1
 mulu d1,d0
 mov (4,sp),a1
 add d0,a1
 mov (12,sp),d0                      /* cur_x */
 add d0,a1                           /* glyph top-left dst */
 mov (44,sp),d3                      /* rows_rem = cell_h */

hud_ds_grow:
 mov a1,(56,sp)                      /* save dst row start */
 mov (52,sp),d2                      /* bytes_rem */
hud_ds_gbyte:
 movbu (a0),d0
 inc a0
 cmp 0,d0
 beq 49f
 /* Unpack 4 x 2-bit pixels (MSB to LSB) */
 .irp sh,6,4,2,0
 mov d0,d1
 .if \sh > 0
 lsr \sh,d1
 .endif
 and 3,d1
 beq 48f
 cmp 3,d1
 beq 46f
 cmp 2,d1
 beq 45f
 mov (20,sp),d1
 bra 47f
45:
 mov (24,sp),d1
 bra 47f
46:
 mov (28,sp),d1
47:
 movbu d1,(a1)
48:
 inc a1
 .endr
 bra 50f
49:
 add 4,a1
50:
 add -1,d2
 bne hud_ds_gbyte
 mov (56,sp),a1
 mov (HUD_RIM_PITCH),d0
 add d0,a1
 add -1,d3
 bne hud_ds_grow

 /* Reload font map/meta into a2/a3 */
 mov (32,sp),d0
 call hud_font_resolve,[],0

hud_ds_adv:
 mov (12,sp),d0
 mov (48,sp),d1
 add d1,d0
 mov d0,(12,sp)
 bra hud_ds_char

hud_ds_done:
 mov (12,sp),d0                      /* return ending X in d0! */
 ret [d2,d3,a2,a3],64

/* hud_blit_1bit: `call hud_blit_1bit,[d2,d3,a2,a3],28`
 *   a0 = dst rim_base + y*pitch + x, a1 = 1-bit MSB stamp, d0 = (h << 16) | row_bytes, d1 = color_idx */
hud_blit_1bit:
 mov d0,d2
 exthu d2                            /* row_bytes */
 mov d2,(4,sp)
 lsr 16,d0                           /* h */
 mov d1,d3                           /* ink */
1:
 mov a0,a2
 mov (4,sp),d2
2:
 movbu (a1),d1
 inc a1
 cmp 0,d1
 beq 4f
 mov 8,a3
3:
 btst 0x80,d1
 beq 31f
 movbu d3,(a2)
31:
 inc a2
 add d1,d1
 add -1,a3
 cmp 0,a3
 bne 3b
 bra 5f
4:
 add 8,a2
5:
 add -1,d2
 bne 2b
 mov (HUD_RIM_PITCH),d1
 add d1,a0
 add -1,d0
 bne 1b
 ret [d2,d3,a2,a3],28

/* ============================================================================
 * STRING FORMATTING HELPERS INTO `UI_STR_BUF` (zero `sget`, DISPLAY-safe!)
 * ============================================================================ */

/* hud_fmt_uint: write unsigned integer d0 into a1, NUL-terminated. Returns end a1. Clobbers d0,d1,d2,a0,mdr. */
hud_fmt_uint:
 mov a1,a0
 add 10,a0
 clr d1
 movbu d1,(a0)
 mov 10,d2
1:
 clr d1
 mov d1,mdr
 divu d2,d0
 mov mdr,d1
 add '0',d1
 add -1,a0
 movbu d1,(a0)
 cmp 0,d0
 bne 1b
2:
 movbu (a0),d1
 movbu d1,(a1)
 inc a0
 inc a1
 cmp 0,d1
 bne 2b
 add -1,a1
 ret [],0

/* hud_fmt_2dig: write zero-padded 2-digit integer d0 (`00..99`) into a1. */
hud_fmt_2dig:
 clr d1
 mov d1,mdr
 mov 10,d2
 divu d2,d0
 mov mdr,d1
 add '0',d0
 add '0',d1
 movbu d0,(0,a1)
 movbu d1,(1,a1)
 clr d0
 movbu d0,(2,a1)
 add 2,a1
 ret [],0

/* hud_fmt_mode: write mode string (`P`,`A`,`S`,`M`,`B`,`C1`..`C5`) into `UI_STR_BUF`, return a1 = `UI_STR_BUF`. */
hud_fmt_mode:
 mov UI_SNAP,a0
 movbu (0,a0),d0
 mov UI_STR_BUF,a1
 cmp 5,d0
 bcc 1f
 mov hud_mode_chars,a0
 movbu (d0,a0),d1
 movbu d1,(0,a1)
 clr d1
 movbu d1,(1,a1)
 ret [],0
1:
 mov 'C',d1
 movbu d1,(0,a1)
 add -4,d0
 add '0',d0
 movbu d0,(1,a1)
 clr d1
 movbu d1,(2,a1)
 ret [],0
 .balign 4
hud_mode_chars: .ascii "PASMB\0\0\0"

/* hud_fmt_av: d0 = av_idx (0..30 or 0xff), d1 = 1 to prepend "f/" -> returns a1 = `UI_STR_BUF` */
hud_fmt_av:
 mov UI_STR_BUF,a1
 mov a1,a2
 cmp 0,d1
 beq 1f
 mov 'f',d1
 movbu d1,(0,a2)
 mov '/',d1
 movbu d1,(1,a2)
 add 2,a2
1:
 cmp 31,d0
 bcs 2f
 mov '-',d1
 movbu d1,(0,a2)
 movbu d1,(1,a2)
 clr d1
 movbu d1,(2,a2)
 ret [d2,a2],12
2:
 mov lg_avs,a0
 call lg_nth,[],0
3:
 movbu (a0),d1
 movbu d1,(a2)
 inc a0
 inc a2
 cmp 0,d1
 bne 3b
 ret [d2,a2],12

/* hud_fmt_tv: d0 = tv_idx (0..63 or 0xff), d1 = 1 to strip "1/" for mechanical drum -> returns a1 = `UI_STR_BUF` */
hud_fmt_tv:
 mov d1,d2                           /* strip_frac */
 mov UI_STR_BUF,a1
 cmp 64,d0
 bcs 1f
 mov '-',d1
 movbu d1,(0,a1)
 movbu d1,(1,a1)
 clr d1
 movbu d1,(2,a1)
 ret [d2,a2],12
1:
 mov lg_tvs,a0
 call lg_nth,[],0
 cmp 0,d2
 beq 2f
 movbu (0,a0),d0
 cmp '1',d0
 bne 2f
 movbu (1,a0),d0
 cmp '/',d0
 bne 2f
 add 2,a0                            /* "1/500" -> "500" on mechanical drum! */
2:
 mov a1,a2
3:
 movbu (a0),d1
 movbu d1,(a2)
 inc a0
 inc a2
 cmp 0,d1
 bne 3b
 ret [d2,a2],12

/* hud_fmt_iso: d0 = iso_idx (0=AUTO, 1..33), d1 = 1 to prepend "ISO " -> returns a1 = `UI_STR_BUF` */
hud_fmt_iso:
 mov UI_STR_BUF,a1
 mov a1,a2
 cmp 0,d1
 beq 1f
 mov 'I',d1
 movbu d1,(0,a2)
 mov 'S',d1
 movbu d1,(1,a2)
 mov 'O',d1
 movbu d1,(2,a2)
 mov ' ',d1
 movbu d1,(3,a2)
 add 4,a2
1:
 cmp 0,d0
 bne 2f
 mov 'A',d1
 movbu d1,(0,a2)
 mov 'U',d1
 movbu d1,(1,a2)
 mov 'T',d1
 movbu d1,(2,a2)
 mov 'O',d1
 movbu d1,(3,a2)
 clr d1
 movbu d1,(4,a2)
 mov UI_STR_BUF,a1
 ret [d2,a2],12
2:
 add -1,d0
 asl2 d0
 mov lg_isot,a0
 add d0,a0
 mov (a0),d0
 mov a2,a1
 call hud_fmt_uint,[],0
 mov UI_STR_BUF,a1
 ret [d2,a2],12

/* hud_fmt_ev: signed d0 = ev_tenths (-50..+50) -> "+0.7", "-0.3", "0.0" in `UI_STR_BUF` */
hud_fmt_ev:
 mov UI_STR_BUF,a1
 mov a1,a2
 cmp 0,d0
 beq 2f
 bgt 1f
 mov '-',d1
 movbu d1,(a2)
 inc a2
 mov d0,d1
 clr d0
 sub d1,d0
 bra 2f
1:
 mov '+',d1
 movbu d1,(a2)
 inc a2
2:
 clr d1
 mov d1,mdr
 mov 10,d2
 divu d2,d0
 mov mdr,d1
 add '0',d0
 add '0',d1
 movbu d0,(0,a2)
 mov '.',d0
 movbu d0,(1,a2)
 movbu d1,(2,a2)
 clr d0
 movbu d0,(3,a2)
 ret [],0

/* hud_fmt_film_name: d0 = 0 (full 14-char name) or 1 (short 5-char badge) -> `UI_STR_BUF` */
hud_fmt_film_name:
 mov d0,d3                           /* 1 = short */
 mov UI_SNAP,a0
 movbu (19,a0),d1                    /* pic_is_mono */
 cmp 0,d1
 beq 1f
 mov hud_str_mono_full,a0
 cmp 0,d3
 beq 8f
 mov hud_str_mono_short,a0
 bra 8f
1:
 movbu (10,a0),d0                    /* film_slot 1..20 */
 cmp 0,d0
 beq 7f
 add -1,d0
 asl 4,d0
 PVAL 7f
 mov (LPTR,a2),a0
 cmp 0,a0
 beq 7f
 add 1312,a0
 add d0,a0
 movbu (a0),d1
 cmp 0,d1
 beq 7f
 mov UI_STR_BUF,a1
 mov 14,d2
 cmp 0,d3
 beq 2f
 mov 6,d2
2:
 movbu (a0),d1
 cmp 0,d1
 beq 3f
 cmp 32,d1
 bcs 25f
 cmp 127,d1
 bcc 25f
 /* Uppercase in short mode */
 cmp 0,d3
 beq 24f
 cmp 'a',d1
 bcs 24f
 cmp 'z',d1
 bhi 24f
 add -32,d1
24:
 movbu d1,(a1)
 inc a1
 add -1,d2
 beq 3f
25:
 inc a0
 bra 2b
3:
 clr d1
 movbu d1,(a1)
 mov UI_STR_BUF,a1
 ret [],0
7:
 mov hud_str_std_full,a0
 cmp 0,d3
 beq 8f
 mov hud_str_std_short,a0
8:
 mov UI_STR_BUF,a1
 mov a1,a2
9:
 movbu (a0),d1
 movbu d1,(a2)
 inc a0
 inc a2
 cmp 0,d1
 bne 9b
 ret [],0

 .balign 4
hud_str_mono_full:  .asciz "M-Monochrom"
hud_str_mono_short: .asciz "MONO"
hud_str_std_full:   .asciz "OM-3 Color"
hud_str_std_short:  .asciz "STD"

/* ============================================================================
 * SCREEN 1A: STYLE 1 REAR LCD (`900 x 600`) WETZLAR MINIMALIST LIVE VIEW
 *   SDK Dirty-Rect Architecture: RLE unpacked ONCE on screen entry (`HUD_NEED_BASE`),
 *   subsequent ticks ONLY touch the specific dynamic number box that changed (<20 us!).
 * ============================================================================ */
hud_paint_s1_lv:
 mov a0,(4,sp)                       /* rim_base */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 beq 1001f
 mov hud_s1_lv_rle,a1
 mov 900,d0
 call hud_unpack_rle,[d2,d3,a2,a3],32
 /* Static center AF bracket drawn ONCE with base */
 mov (4,sp),a0
 mov 0x012c0190,d0
 mov 58,d1
 call hud_draw_af_box,[d2,d3,a2,a3],32
1001:

 /* 1. Mode letter [ M ] centered inside white badge at (850, 25) */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 1010f
 mov UI_SNAP,a0
 movbu (0,a0),d0
 mov HUD_PREV_SNAP,a1
 movbu (0,a1),d1
 cmp d1,d0
 beq 1011f
 mov (4,sp),a0
 mov 0x00150342,d0                   /* clear white badge interior (834, 21, 32, 26) */
 mov 0x001a0020,d1
 mov 58,a1
 call hud_fill_box,[d2,d3,a2,a3],28
1010:
 call hud_fmt_mode,[],0
 mov (4,sp),a0
 mov 0x00190352,d0
 mov 0x01004544,d1
 call hud_draw_str,[d2,d3,a2,a3],64
1011:

 /* 2. Red dot + Film short badge at y=64 */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 1020f
 mov UI_SNAP,a0
 mov HUD_PREV_SNAP,a1
 movbu (10,a0),d0
 movbu (10,a1),d1
 cmp d1,d0
 bne 1019f
 movbu (19,a0),d0
 movbu (19,a1),d1
 cmp d1,d0
 beq 1021f
1019:
 mov (4,sp),a0
 mov 0x003e0336,d0                   /* clear (822, 62, 72, 18) -> #0A0A0C (idx 49) */
 mov 0x00120048,d1
 mov 49,a1
 call hud_fill_box,[d2,d3,a2,a3],28
1020:
 mov (4,sp),a0
 mov 0x0044033a,d0
 mov 0x00050005,d1
 mov 64,a1                           /* #E2001A red dot */
 mov (FB_OFF),d2
 cmp 0,d2
 beq 10f
 mov 53,a1                           /* muted dot when filter bypassed */
10:
 call hud_fill_box,[d2,d3,a2,a3],28
 mov 1,d0
 call hud_fmt_film_name,[],0
 mov (4,sp),a0
 mov 0x00400344,d0
 mov 0x00023a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64
1021:

 /* 3a. APERTURE (f/2.0 at y=178) — dirty-rect gated on UI_SNAP[2] */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 1030f
 mov UI_SNAP,a0
 movbu (2,a0),d0
 mov HUD_PREV_SNAP,a1
 movbu (2,a1),d1
 cmp d1,d0
 beq 1031f
 mov (4,sp),a0
 mov 0x00b00326,d0                   /* clear (806, 176, 88, 28) -> #0A0A0C (idx 49) */
 mov 0x001c0058,d1
 mov 49,a1
 call hud_fill_box,[d2,d3,a2,a3],28
1030:
 mov UI_SNAP,a2
 movbu (2,a2),d0
 mov 1,d1
 call hud_fmt_av,[d2,a2],12
 mov (4,sp),a0
 mov 0x00b20352,d0
 mov 0x01003a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64
1031:

 /* 3b. SHUTTER (1/250 at y=260) — dirty-rect gated on UI_SNAP[1] */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 1040f
 mov UI_SNAP,a0
 movbu (1,a0),d0
 mov HUD_PREV_SNAP,a1
 movbu (1,a1),d1
 cmp d1,d0
 beq 1041f
 mov (4,sp),a0
 mov 0x01020326,d0                   /* clear (806, 258, 88, 28) -> #0A0A0C (idx 49) */
 mov 0x001c0058,d1
 mov 49,a1
 call hud_fill_box,[d2,d3,a2,a3],28
1040:
 mov UI_SNAP,a2
 movbu (1,a2),d0
 clr d1
 call hud_fmt_tv,[d2,a2],12
 mov (4,sp),a0
 mov 0x01040352,d0
 mov 0x01003a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64
1041:

 /* 3c. ISO (AUTO / 400 at y=342) — dirty-rect gated on UI_SNAP[3] */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 1050f
 mov UI_SNAP,a0
 movbu (3,a0),d0
 mov HUD_PREV_SNAP,a1
 movbu (3,a1),d1
 cmp d1,d0
 beq 1051f
 mov (4,sp),a0
 mov 0x01540326,d0                   /* clear (806, 340, 88, 28) -> #0A0A0C (idx 49) */
 mov 0x001c0058,d1
 mov 49,a1
 call hud_fill_box,[d2,d3,a2,a3],28
1050:
 mov UI_SNAP,a2
 movbu (3,a2),d0
 clr d1
 call hud_fmt_iso,[d2,a2],12
 mov (4,sp),a0
 mov 0x01560352,d0
 mov 0x01003a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64
1051:

 /* 4. Vertical EV Ruler active #E2001A tick & readout (y=450 center, 2px per 0.1 EV) */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 1060f
 mov UI_SNAP,a0
 movhu (4,a0),d0
 mov HUD_PREV_SNAP,a1
 movhu (4,a1),d1
 cmp d1,d0
 beq 25f
 /* Clear EV indicator & readout strip (823, 408, 72, 86) -> #0A0A0C (idx 49) and redraw ruler ticks */
 mov (4,sp),a0
 mov 0x01980337,d0
 mov 0x00560048,d1
 mov 49,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 mov -18,d2
1058:
 mov 450,d0
 add d2,d0
 add d2,d0
 asl 16,d0
 or 823,d0
 mov 0x00010008,d1
 mov 52,a1
 mov (4,sp),a0
 call hud_fill_box,[d2,d3,a2,a3],28
 add 3,d2
 cmp 18,d2
 ble 1058b
1060:
 mov UI_SNAP,a2
 movhu (4,a2),d0
 exth d0
 mov d0,d3                           /* ev_tenths */
 cmp -18,d0
 bge 20f
 mov -18,d0
20:
 cmp 18,d0
 ble 21f
 mov 18,d0
21:
 add d0,d0                           /* 2px per 0.1 EV */
 mov 450,d2
 sub d0,d2                           /* tick_y */
 mov d2,(8,sp)                       /* preserve tick_y across hud_fmt_ev! */
 mov (4,sp),a0
 mov d2,d0
 asl 16,d0
 or 823,d0
 mov 0x0002000d,d1
 mov 64,a1                           /* #E2001A red bar */
 cmp 0,d3
 bne 22f
 mov 58,a1                           /* crisp white at 0.0 EV */
22:
 call hud_fill_box,[d2,d3,a2,a3],28
 cmp 0,d3
 beq 25f
 mov d3,d0
 call hud_fmt_ev,[],0
 mov (4,sp),a0
 mov (8,sp),d0                       /* restore tick_y */
 add -6,d0
 asl 16,d0
 or 842,d0
 mov 0x0002403e,d1
 call hud_draw_str,[d2,d3,a2,a3],64
25:

 /* 5. Remaining Still Shots at (850, 528) — dirty-rect gated on UI_SNAP[6..7] */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 1070f
 mov UI_SNAP,a0
 movhu (6,a0),d0
 mov HUD_PREV_SNAP,a1
 movhu (6,a1),d1
 cmp d1,d0
 beq 1071f
 mov (4,sp),a0
 mov 0x020e032e,d0                   /* clear (814, 526, 72, 18) -> #0A0A0C (idx 49) */
 mov 0x00120048,d1
 mov 49,a1
 call hud_fill_box,[d2,d3,a2,a3],28
1070:
 mov UI_SNAP,a2
 movhu (6,a2),d0
 mov UI_STR_BUF,a1
 call hud_fmt_uint,[],0
 mov (4,sp),a0
 mov UI_STR_BUF,a1
 mov 0x02100352,d0
 mov 0x01023a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64
1071:

 /* 6. Live Micro-Histogram (only redraw when base or EV changed!) */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 1080f
 mov UI_SNAP,a0
 movhu (4,a0),d0
 mov HUD_PREV_SNAP,a1
 movhu (4,a1),d1
 cmp d1,d0
 beq 1081f
 mov (4,sp),a0
 mov 0x0226001c,d0                   /* clear histogram box (28, 550, 76, 26) -> translucent dark 49 */
 mov 0x001a004c,d1
 mov 49,a1
 call hud_fill_box,[d2,d3,a2,a3],28
1080:
 mov 24,d3
 clr d2                              /* i = 0..23 */
30:
 mov hud_hist_curve,a0
 movbu (d2,a0),d1
 mov UI_SNAP,a0
 movhu (4,a0),d0
 exth d0
 asr 2,d0
 add d0,d1
 cmp 2,d1
 bge 33f
 mov 2,d1
33:
 cmp 22,d1
 bls 34f
 mov 22,d1
34:
 mov d1,d0
 mov 574,d1
 sub d0,d1                           /* y0 */
 asl 16,d1
 mov d2,a1
 mov a1,d0
 add d2,d0
 add d2,d0                           /* 3*i */
 add 30,d0
 or d1,d0                            /* (y0 << 16) | x0 */
 mov d0,d1
 lsr 16,d1
 mov 574,a1
 sub d1,a1
 mov a1,d1
 asl 16,d1
 or 2,d1                             /* (h << 16) | 2 */
 mov (4,sp),a0
 mov 58,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 inc d2
 cmp d3,d2
 bcs 30b
1081:
 ret [d2,d3,a2,a3],48

/* hud_draw_af_box: `call hud_draw_af_box,[d2,d3,a2,a3],32`
 *   a0 = rim_base, d0 = (cy << 16) | cx, d1 = color_idx
 *   Draws crisp optical 44x36 corner AF brackets (10px arms, 2px stroke) + 2x2 center dot. */
hud_draw_af_box:
 mov a0,(4,sp)
 mov d1,(8,sp)                       /* color */
 mov d0,d2
 exthu d2                            /* cx */
 lsr 16,d0
 mov d0,d3                           /* cy */

 /* Top-left H (cx-22, cy-18, 10x2) & V (cx-22, cy-18, 2x10) */
 mov d3,d0
 add -18,d0
 asl 16,d0
 mov d2,d1
 add -22,d1
 or d1,d0
 mov 0x0002000a,d1
 mov (4,sp),a0
 mov (8,sp),a1
 call hud_fill_box,[d2,d3,a2,a3],28

 mov d3,d0
 add -18,d0
 asl 16,d0
 mov d2,d1
 add -22,d1
 or d1,d0
 mov 0x000a0002,d1
 mov (4,sp),a0
 mov (8,sp),a1
 call hud_fill_box,[d2,d3,a2,a3],28

 /* Top-right H (cx+12, cy-18, 10x2) & V (cx+20, cy-18, 2x10) */
 mov d3,d0
 add -18,d0
 asl 16,d0
 mov d2,d1
 add 12,d1
 or d1,d0
 mov 0x0002000a,d1
 mov (4,sp),a0
 mov (8,sp),a1
 call hud_fill_box,[d2,d3,a2,a3],28

 mov d3,d0
 add -18,d0
 asl 16,d0
 mov d2,d1
 add 20,d1
 or d1,d0
 mov 0x000a0002,d1
 mov (4,sp),a0
 mov (8,sp),a1
 call hud_fill_box,[d2,d3,a2,a3],28

 /* Bottom-left H (cx-22, cy+16, 10x2) & V (cx-22, cy+8, 2x10) */
 mov d3,d0
 add 16,d0
 asl 16,d0
 mov d2,d1
 add -22,d1
 or d1,d0
 mov 0x0002000a,d1
 mov (4,sp),a0
 mov (8,sp),a1
 call hud_fill_box,[d2,d3,a2,a3],28

 mov d3,d0
 add 8,d0
 asl 16,d0
 mov d2,d1
 add -22,d1
 or d1,d0
 mov 0x000a0002,d1
 mov (4,sp),a0
 mov (8,sp),a1
 call hud_fill_box,[d2,d3,a2,a3],28

 /* Bottom-right H (cx+12, cy+16, 10x2) & V (cx+20, cy+8, 2x10) */
 mov d3,d0
 add 16,d0
 asl 16,d0
 mov d2,d1
 add 12,d1
 or d1,d0
 mov 0x0002000a,d1
 mov (4,sp),a0
 mov (8,sp),a1
 call hud_fill_box,[d2,d3,a2,a3],28

 mov d3,d0
 add 8,d0
 asl 16,d0
 mov d2,d1
 add 20,d1
 or d1,d0
 mov 0x000a0002,d1
 mov (4,sp),a0
 mov (8,sp),a1
 call hud_fill_box,[d2,d3,a2,a3],28

 /* Center 2x2 aiming dot (cx-1, cy-1) */
 mov d3,d0
 add -1,d0
 asl 16,d0
 mov d2,d1
 add -1,d1
 or d1,d0
 mov 0x00020002,d1
 mov (4,sp),a0
 mov (8,sp),a1
 call hud_fill_box,[d2,d3,a2,a3],28
 ret [d2,d3,a2,a3],32

 .balign 4
hud_hist_curve:
 .byte 3,5,8,12,16,19,17,13,10,12,15,18,21,19,15,11,9,11,13,10,7,5,3,2

/* ============================================================================
 * SCREEN 1B: STYLE 1 REAR LCD (`900 x 600`) LEICA M11 STATUS SCREEN (2 x 6 SCP)
 *   Zone 1 (y=0..62):   Jet-black top bar (SD shots free + Film badge + Amber battery)
 *   Zone 2 (y=64..348): Frosted-slate card (-3..0..+3 EV scale + Amber needle + MODE/F/S/ISO/[EV])
 *   Zone 3 (y=370..556): 2 x 6 rounded-outline quick tiles (12 live-interactive controls)
 * ============================================================================ */
/* ============================================================================
 * SCREEN 1B / 2M: ZERO-FLICKER DUAL-THEME 2x6 SUPER CONTROL PANEL (`900 x 600`)
 *   - Style 1 (`MF_CFG_THEME == 1`): Leica M11 Black-Red (`hud_s1_mat_rle`, `hud_pal_leica`)
 *   - Style 2 (`MF_CFG_THEME == 2`): Skeuomorphic Mechanical Film (`hud_s2_mat_rle`, `hud_pal_film`)
 *   ZERO-FLICKER INVARIANT:
 *     - Unpacks base RLE ONLY when `HUD_NEED_BASE != 0` (opening SCP or switching theme).
 *     - Every subsequent frame compares each field individually against `HUD_PREV_SNAP` & `HUD_MAT_PREV`
 *       and ONLY repaints the exact field/tile/needle that actually changed!
 * ============================================================================ */
hud_paint_s1_mat:
 mov a0,(4,sp)                       /* (4,sp) = rim_base */
 mov hud_mat_pal_s1,a1
 mov (MF_CFG_THEME),d0
 cmp 2,d0
 bne 100f
 mov hud_mat_pal_s2,a1
100:
 mov a1,(8,sp)                       /* (8,sp) = theme color table ptr */
 mov (HUD_NEED_BASE),d0
 mov d0,(12,sp)                      /* (12,sp) = need_base (0 or 1) */
 cmp 0,d0
 beq 102f

 /* Full base RLE unpack ONCE on SCP entry / theme change */
 mov hud_s1_mat_rle,a1
 mov (MF_CFG_THEME),d0
 cmp 2,d0
 bne 101f
 mov hud_s2_mat_rle,a1
101:
 mov (4,sp),a0
 mov 900,d0
 call hud_unpack_rle,[d2,d3,a2,a3],32

 /* Static top-right "OM-3" label drawn ONCE */
 mov (8,sp),a2
 movhu (12,a2),d1                    /* ink_white */
 or 0x02020000,d1                    /* right, Micro 11 */
 mov hm_lbl_om3,a1
 mov (4,sp),a0
 mov 0x001a0320,d0                   /* x=800, y=26 */
 call hud_draw_str,[d2,d3,a2,a3],64

 /* Reset prev_cur = -1 and prev_ev_x = -1 so full initial draw stamps every field once */
 mov HUD_MAT_PREV,a0
 mov -1,d0
 mov d0,(0,a0)                       /* prev_cur = -1 */
 mov d0,(28,a0)                      /* prev_ev_x = -1 */
102:

 /* --- ZONE 1A: Top-left "NNN FREE" (redraw ONLY if need_base || shots_rem changed) --- */
 mov (12,sp),d0
 cmp 0,d0
 bne 110f
 mov UI_SNAP,a0
 mov HUD_PREV_SNAP,a1
 movhu (6,a0),d0
 movhu (6,a1),d1
 cmp d1,d0
 beq 115f
110:
 mov (8,sp),a2
 movbu (0,a2),d0                     /* bar_bg */
 mov d0,a1
 mov (4,sp),a0
 mov 0x00160044,d0                   /* x=68, y=22 */
 mov 0x00160076,d1                   /* 118 x 22 */
 call hud_fill_box,[d2,d3,a2,a3],28
 mov UI_SNAP,a2
 movhu (6,a2),d0
 mov UI_STR_BUF,a1
 call hud_fmt_uint,[],0
 mov UI_STR_BUF,a1
1:
 movbu (a1),d0
 cmp 0,d0
 beq 2f
 inc a1
 bra 1b
2:
 mov ' ',d0
 movbu d0,(0,a1)
 mov 'F',d0
 movbu d0,(1,a1)
 mov 'R',d0
 movbu d0,(2,a1)
 mov 'E',d0
 movbu d0,(3,a1)
 mov 'E',d0
 movbu d0,(4,a1)
 clr d0
 movbu d0,(5,a1)
 mov (8,sp),a2
 movhu (12,a2),d1                    /* ink_white */
 or 0x00020000,d1                    /* left, Micro 11 */
 mov UI_STR_BUF,a1
 mov (4,sp),a0
 mov 0x001a0046,d0                   /* x=70, y=26 */
 call hud_draw_str,[d2,d3,a2,a3],64
115:

 /* --- ZONE 1B: Top-left Active Film Roll tag (redraw ONLY if need_base || film_slot || FB_OFF changed) --- */
 mov (12,sp),d0
 cmp 0,d0
 bne 120f
 mov UI_SNAP,a0
 mov HUD_PREV_SNAP,a1
 movbu (10,a0),d0
 movbu (10,a1),d1
 cmp d1,d0
 bne 120f
 mov HUD_MAT_PREV,a0
 mov (4,a0),d0
 mov (FB_OFF),d1
 cmp d1,d0
 beq 125f
120:
 mov (8,sp),a2
 movbu (0,a2),d0                     /* bar_bg */
 mov d0,a1
 mov (4,sp),a0
 mov 0x001600c2,d0                   /* x=194, y=22 */
 mov 0x00160154,d1                   /* 340 x 22 */
 call hud_fill_box,[d2,d3,a2,a3],28
 clr d0
 call hud_fmt_film_name,[],0
 mov (8,sp),a2
 movhu (14,a2),d1                    /* ink_amber */
 mov (FB_OFF),d2
 cmp 0,d2
 beq 3f
 movhu (16,a2),d1                    /* ink_muted when film bypassed */
3:
 or 0x00020000,d1                    /* left, Micro 11 */
 mov (4,sp),a0
 mov 0x001a00c4,d0                   /* x=196, y=26 */
 call hud_draw_str,[d2,d3,a2,a3],64
125:

 /* --- ZONE 2A: Live EV Needle on -3..0..+3 Scale (redraw ONLY if need_base || ev_tenths changed!) --- */
 mov (12,sp),d0
 cmp 0,d0
 bne 130f
 mov UI_SNAP,a0
 mov HUD_PREV_SNAP,a1
 movhu (4,a0),d0
 movhu (4,a1),d1
 cmp d1,d0
 beq 139f
130:
 /* Erase ONLY old 4x34 needle rect & restore any tick marks inside it! */
 mov HUD_MAT_PREV,a0
 mov (28,a0),d2                      /* prev_ev_x */
 cmp 0,d2
 blt 135f
 mov (8,sp),a2
 movbu (1,a2),d0                     /* card_bg */
 mov d0,a1
 mov (4,sp),a0
 mov 0x00600000,d0                   /* y=96 */
 or d2,d0
 mov 0x00220004,d1                   /* 4 x 34 */
 call hud_fill_box,[d2,d3,a2,a3],28
 /* Restore any of the 19 ticks (-9..+9, tx = 450 + i*26) overlapping [prev_ev_x .. prev_ev_x+3] */
 mov -9,d3
131:
 mov d3,d0
 mov 26,d1
 mul d1,d0
 add 450,d0                          /* tx */
 mov d0,d1
 sub d2,d1                           /* tx - prev_ev_x */
 cmp -1,d1
 blt 134f
 cmp 5,d1
 bgt 134f
 /* Tick i overlaps erased needle strip -> restore it! */
 mov d0,(28,sp)                      /* save tx */
 mov d3,d0
 add 9,d0                            /* 0..18 */
 clr d1
 mov d1,mdr
 mov 3,d1
 divu d1,d0
 mov mdr,d0                          /* 0 = major tick */
 cmp 0,d0
 bne 132f
 /* Major tick: (tx-1, 102, 2x21) tick_maj + (tx-1, 126, 2x5) tick_min */
 mov (8,sp),a2
 movbu (7,a2),d0                     /* tick_maj */
 mov d0,a1
 mov (4,sp),a0
 mov (28,sp),d0
 add -1,d0
 or 0x00660000,d0                    /* y=102 */
 mov 0x00150002,d1                   /* 2 x 21 */
 call hud_fill_box,[d2,d3,a2,a3],28
 mov (8,sp),a2
 movbu (8,a2),d0                     /* tick_min */
 mov d0,a1
 mov (4,sp),a0
 mov (28,sp),d0
 add -1,d0
 or 0x007e0000,d0                    /* y=126 */
 mov 0x00050002,d1                   /* 2 x 5 */
 call hud_fill_box,[d2,d3,a2,a3],28
 bra 134f
132:
 /* Minor tick: (tx-1, 110, 2x13) tick_min */
 mov (8,sp),a2
 movbu (8,a2),d0                     /* tick_min */
 mov d0,a1
 mov (4,sp),a0
 mov (28,sp),d0
 add -1,d0
 or 0x006e0000,d0                    /* y=110 */
 mov 0x000d0002,d1                   /* 2 x 13 */
 call hud_fill_box,[d2,d3,a2,a3],28
134:
 inc d3
 cmp 10,d3
 blt 131b
135:
 /* Draw new glowing 4x34 needle at x0 = 448 + (ev_clamped * 78) / 10 */
 mov UI_SNAP,a2
 movhu (4,a2),d0
 exth d0
 mov d0,d3
 cmp -30,d0
 bge 4f
 mov -30,d0
4:
 cmp 30,d0
 ble 5f
 mov 30,d0
5:
 mov 78,d1
 mul d1,d0
 mov 10,d1
 ext d0
 div d1,d0
 add 448,d0                          /* new_ev_x */
 mov HUD_MAT_PREV,a0
 mov d0,(28,a0)                      /* record prev_ev_x */
 or 0x00600000,d0                    /* y0 = 96 */
 mov 0x00220004,d1                   /* 4 x 34 px glowing needle */
 mov (8,sp),a2
 movbu (9,a2),d2                     /* needle normal */
 cmp -20,d3
 blt 6f
 cmp 20,d3
 ble 7f
6:
 movbu (10,a2),d2                    /* needle_hi (|EV| >= 2.0) */
7:
 mov d2,a1
 mov (4,sp),a0
 call hud_fill_box,[d2,d3,a2,a3],28
139:

 /* --- ZONE 2B: 5 Big Centered Exposure Readouts (each individually dirty-checked!) --- */
 /* Col 1 (cx=108): MODE — UI_SNAP[0] */
 mov (12,sp),d0
 cmp 0,d0
 bne 140f
 mov UI_SNAP,a0
 mov HUD_PREV_SNAP,a1
 movbu (0,a0),d0
 movbu (0,a1),d1
 cmp d1,d0
 beq 141f
140:
 mov (8,sp),a2
 movbu (1,a2),d0                     /* card_bg */
 mov d0,a1
 mov (4,sp),a0
 mov 0x00dc0038,d0                   /* x=56, y=220 */
 mov 0x00220068,d1                   /* 104 x 34 */
 call hud_fill_box,[d2,d3,a2,a3],28
 call hud_fmt_mode,[],0
 mov (8,sp),a2
 movhu (12,a2),d1                    /* ink_white */
 movbu (11,a2),d2                    /* big_font (0=DIN22, 1=Serif22) */
 asl 16,d2
 or d2,d1
 or 0x01000000,d1                    /* center */
 mov (4,sp),a0
 mov 0x00e2006c,d0                   /* cx=108, y=226 */
 call hud_draw_str,[d2,d3,a2,a3],64
141:

 /* Col 2 (cx=250): Aperture F — UI_SNAP[2] */
 mov (12,sp),d0
 cmp 0,d0
 bne 142f
 mov UI_SNAP,a0
 mov HUD_PREV_SNAP,a1
 movbu (2,a0),d0
 movbu (2,a1),d1
 cmp d1,d0
 beq 143f
142:
 mov (8,sp),a2
 movbu (1,a2),d0
 mov d0,a1
 mov (4,sp),a0
 mov 0x00dc00b8,d0                   /* x=184, y=220 */
 mov 0x00220084,d1                   /* 132 x 34 */
 call hud_fill_box,[d2,d3,a2,a3],28
 mov UI_SNAP,a2
 movbu (2,a2),d0
 mov 1,d1
 call hud_fmt_av,[d2,a2],12
 mov (8,sp),a2
 movhu (12,a2),d1
 movbu (11,a2),d2
 asl 16,d2
 or d2,d1
 or 0x01000000,d1
 mov (4,sp),a0
 mov 0x00e200fa,d0                   /* cx=250, y=226 */
 call hud_draw_str,[d2,d3,a2,a3],64
143:

 /* Col 3 (cx=418): Shutter S — UI_SNAP[1] */
 mov (12,sp),d0
 cmp 0,d0
 bne 144f
 mov UI_SNAP,a0
 mov HUD_PREV_SNAP,a1
 movbu (1,a0),d0
 movbu (1,a1),d1
 cmp d1,d0
 beq 145f
144:
 mov (8,sp),a2
 movbu (1,a2),d0
 mov d0,a1
 mov (4,sp),a0
 mov 0x00dc0158,d0                   /* x=344, y=220 */
 mov 0x00220094,d1                   /* 148 x 34 */
 call hud_fill_box,[d2,d3,a2,a3],28
 mov UI_SNAP,a2
 movbu (1,a2),d0
 clr d1
 call hud_fmt_tv,[d2,a2],12
 mov (8,sp),a2
 movhu (12,a2),d1
 movbu (11,a2),d2
 asl 16,d2
 or d2,d1
 or 0x01000000,d1
 mov (4,sp),a0
 mov 0x00e201a2,d0                   /* cx=418, y=226 */
 call hud_draw_str,[d2,d3,a2,a3],64
145:

 /* Col 4 (cx=590): ISO — UI_SNAP[3] */
 mov (12,sp),d0
 cmp 0,d0
 bne 146f
 mov UI_SNAP,a0
 mov HUD_PREV_SNAP,a1
 movbu (3,a0),d0
 movbu (3,a1),d1
 cmp d1,d0
 beq 147f
146:
 mov (8,sp),a2
 movbu (1,a2),d0
 mov d0,a1
 mov (4,sp),a0
 mov 0x00dc0206,d0                   /* x=518, y=220 */
 mov 0x00220090,d1                   /* 144 x 34 */
 call hud_fill_box,[d2,d3,a2,a3],28
 mov UI_SNAP,a2
 movbu (3,a2),d0
 clr d1
 call hud_fmt_iso,[d2,a2],12
 mov (8,sp),a2
 movhu (12,a2),d1
 movbu (11,a2),d2
 asl 16,d2
 or d2,d1
 or 0x01000000,d1
 mov (4,sp),a0
 mov 0x00e2024e,d0                   /* cx=590, y=226 */
 call hud_draw_str,[d2,d3,a2,a3],64
147:

 /* Col 5 (cx=770): Rounded [ EV ] Box Value — UI_SNAP[4..5] */
 mov (12,sp),d0
 cmp 0,d0
 bne 148f
 mov UI_SNAP,a0
 mov HUD_PREV_SNAP,a1
 movhu (4,a0),d0
 movhu (4,a1),d1
 cmp d1,d0
 beq 149f
148:
 mov (8,sp),a2
 movbu (2,a2),d0                     /* ev_box_bg */
 mov d0,a1
 mov (4,sp),a0
 mov 0x00dc02ca,d0                   /* x=714, y=220 */
 mov 0x00220070,d1                   /* 112 x 34 */
 call hud_fill_box,[d2,d3,a2,a3],28
 mov UI_SNAP,a2
 movhu (4,a2),d0
 exth d0
 mov d0,d3
 call hud_fmt_ev,[],0
 mov (8,sp),a2
 movhu (12,a2),d1                    /* ink_white when 0.0 */
 cmp 0,d3
 beq 10f
 movhu (14,a2),d1                    /* ink_amber when EV != 0 */
10:
 movbu (11,a2),d2
 asl 16,d2
 or d2,d1
 or 0x01000000,d1
 mov (4,sp),a0
 mov 0x00e20302,d0                   /* cx=770, y=226 */
 call hud_draw_str,[d2,d3,a2,a3],64
149:

 /* --- ZONE 3: Per-Tile Dirty Redraw across all 12 Tiles (0..11) --- */
 mov (UI_MATRIX_CUR),d0
 cmp 12,d0
 bcs 150f
 clr d0
150:
 mov d0,(24,sp)                      /* (24,sp) = cur (0..11) */
 mov HUD_MAT_PREV,a0
 mov (0,a0),d1
 mov d1,(20,sp)                      /* (20,sp) = prev_cur (-1 or 0..11) */

 clr d2
hud_mat_tile_loop:
 mov d2,(16,sp)                      /* tile_idx 0..11 */
 /* Repaint tile d2 ONLY IF:
  *   1. need_base != 0, OR
  *   2. focus changed AND (d2 == cur || d2 == prev_cur), OR
  *   3. tile d2's own backing value changed! */
 mov (12,sp),d0
 cmp 0,d0
 bne hud_mt_do_paint
 mov (24,sp),d0                      /* cur */
 mov (20,sp),d1                      /* prev_cur */
 cmp d1,d0
 beq 160f
 cmp d0,d2
 beq hud_mt_do_paint
 cmp d1,d2
 beq hud_mt_do_paint
160:
 /* Check tile d2's specific backing value for change */
 mov UI_SNAP,a0
 mov HUD_PREV_SNAP,a1
 mov HUD_MAT_PREV,a2
 cmp 0,d2
 bne 161f
 movbu (12,a0),d0; movbu (12,a1),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
161:
 cmp 1,d2
 bne 162f
 movbu (13,a0),d0; movbu (13,a1),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
162:
 cmp 2,d2
 bne 163f
 movbu (14,a0),d0; movbu (14,a1),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
163:
 cmp 3,d2
 bne 164f
 movbu (10,a0),d0; movbu (10,a1),d1; cmp d1,d0; bne hud_mt_do_paint
 mov (FB_OFF),d0; mov (4,a2),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
164:
 cmp 4,d2
 bne 165f
 movbu (17,a0),d0; movbu (17,a1),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
165:
 cmp 5,d2
 bne 166f
 movbu (18,a0),d0; movbu (18,a1),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
166:
 cmp 6,d2
 bne 167f
 movbu (16,a0),d0; movbu (16,a1),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
167:
 cmp 7,d2
 bne 168f
 mov (MF_CFG_SPLIT),d0; mov (8,a2),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
168:
 cmp 8,d2
 bne 169f
 mov (MF_CFG_SHIFT),d0; mov (12,a2),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
169:
 cmp 9,d2
 bne 170f
 mov (MF_CFG_WIND),d0; mov (16,a2),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
170:
 cmp 10,d2
 bne 171f
 mov (MF_CFG_CARD),d0; mov (20,a2),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
171:
 mov (MF_CFG_HUD),d0; mov (24,a2),d1; cmp d1,d0; beq hud_mt_next

hud_mt_do_paint:
 mov (16,sp),d2
 mov d2,d0
 mov 370,d1
 cmp 6,d2
 bcs 20f
 add -6,d0
 mov 470,d1
20:
 asl 1,d0
 mov hud_mat_col_x,a0
 movhu (d0,a0),d3                    /* tx0 */
 mov d3,(28,sp)                      /* tx0 */
 mov d1,(32,sp)                      /* ty0 */

 /* Draw tile background + border cleanly (focused vs normal) */
 mov (8,sp),a2                       /* theme_tab */
 mov (16,sp),d0
 mov (24,sp),d1                      /* cur */
 cmp d1,d0
 bne 22f

 /* FOCUSED TILE: 2px bright frame (foc_bdr) + interior fill (foc_bg) */
 movbu (6,a2),d0                     /* foc_bdr */
 mov d0,a1
 mov (4,sp),a0
 mov (32,sp),d0
 asl 16,d0
 mov (28,sp),d1
 add 4,d1
 or d1,d0
 mov 0x00020078,d1                   /* top 120 x 2 */
 call hud_fill_box,[d2,d3,a2,a3],28

 mov (8,sp),a2
 movbu (6,a2),d0
 mov d0,a1
 mov (4,sp),a0
 mov (32,sp),d0
 add 84,d0
 asl 16,d0
 mov (28,sp),d1
 add 4,d1
 or d1,d0
 mov 0x00020078,d1                   /* bottom 120 x 2 */
 call hud_fill_box,[d2,d3,a2,a3],28

 mov (8,sp),a2
 movbu (6,a2),d0
 mov d0,a1
 mov (4,sp),a0
 mov (32,sp),d0
 add 4,d0
 asl 16,d0
 mov (28,sp),d1
 or d1,d0
 mov 0x004e0002,d1                   /* left 2 x 78 */
 call hud_fill_box,[d2,d3,a2,a3],28

 mov (8,sp),a2
 movbu (6,a2),d0
 mov d0,a1
 mov (4,sp),a0
 mov (32,sp),d0
 add 4,d0
 asl 16,d0
 mov (28,sp),d1
 add 126,d1
 or d1,d0
 mov 0x004e0002,d1                   /* right 2 x 78 */
 call hud_fill_box,[d2,d3,a2,a3],28

 mov (8,sp),a2
 movbu (5,a2),d0                     /* foc_bg */
 mov d0,a1
 mov (4,sp),a0
 mov (32,sp),d0
 add 3,d0
 asl 16,d0
 mov (28,sp),d1
 add 3,d1
 or d1,d0
 mov 0x0050007a,d1                   /* 122 x 80 interior (preserves rounded corners!) */
 call hud_fill_box,[d2,d3,a2,a3],28
 bra 25f

22:
 /* NORMAL (UNFOCUSED) TILE: restore 1px outer border (tile_bdr) + clear old 2nd-px edge (tile_bg) */
 /* Skip border redraw on initial base RLE paint (need_base==1 already drew crisp rounded borders!) */
 mov (12,sp),d0
 cmp 0,d0
 bne 25f
 /* Restore top/bottom/left/right 1px outer border in tile_bdr + 124x82 interior in tile_bg */
 movbu (4,a2),d0                     /* tile_bdr */
 mov d0,a1
 mov (4,sp),a0
 mov (32,sp),d0
 asl 16,d0
 mov (28,sp),d1
 add 4,d1
 or d1,d0
 mov 0x00010078,d1                   /* top 120 x 1 */
 call hud_fill_box,[d2,d3,a2,a3],28

 mov (8,sp),a2
 movbu (4,a2),d0
 mov d0,a1
 mov (4,sp),a0
 mov (32,sp),d0
 add 85,d0
 asl 16,d0
 mov (28,sp),d1
 add 4,d1
 or d1,d0
 mov 0x00010078,d1                   /* bottom 120 x 1 */
 call hud_fill_box,[d2,d3,a2,a3],28

 mov (8,sp),a2
 movbu (4,a2),d0
 mov d0,a1
 mov (4,sp),a0
 mov (32,sp),d0
 add 4,d0
 asl 16,d0
 mov (28,sp),d1
 or d1,d0
 mov 0x004e0001,d1                   /* left 1 x 78 */
 call hud_fill_box,[d2,d3,a2,a3],28

 mov (8,sp),a2
 movbu (4,a2),d0
 mov d0,a1
 mov (4,sp),a0
 mov (32,sp),d0
 add 4,d0
 asl 16,d0
 mov (28,sp),d1
 add 127,d1
 or d1,d0
 mov 0x004e0001,d1                   /* right 1 x 78 */
 call hud_fill_box,[d2,d3,a2,a3],28

 /* Clear inner 2nd-pixel border ring (preserving original crisp rounded corners!) & 122x80 interior in tile_bg */
 mov (8,sp),a2
 movbu (3,a2),d0                     /* tile_bg */
 mov d0,a1
 mov (4,sp),a0
 mov (32,sp),d0
 add 1,d0
 asl 16,d0
 mov (28,sp),d1
 add 4,d1
 or d1,d0
 mov 0x00010078,d1                   /* inner top 120 x 1 */
 call hud_fill_box,[d2,d3,a2,a3],28

 mov (8,sp),a2
 movbu (3,a2),d0
 mov d0,a1
 mov (4,sp),a0
 mov (32,sp),d0
 add 84,d0
 asl 16,d0
 mov (28,sp),d1
 add 4,d1
 or d1,d0
 mov 0x00010078,d1                   /* inner bottom 120 x 1 */
 call hud_fill_box,[d2,d3,a2,a3],28

 mov (8,sp),a2
 movbu (3,a2),d0
 mov d0,a1
 mov (4,sp),a0
 mov (32,sp),d0
 add 4,d0
 asl 16,d0
 mov (28,sp),d1
 add 1,d1
 or d1,d0
 mov 0x004e0001,d1                   /* inner left 1 x 78 */
 call hud_fill_box,[d2,d3,a2,a3],28

 mov (8,sp),a2
 movbu (3,a2),d0
 mov d0,a1
 mov (4,sp),a0
 mov (32,sp),d0
 add 4,d0
 asl 16,d0
 mov (28,sp),d1
 add 126,d1
 or d1,d0
 mov 0x004e0001,d1                   /* inner right 1 x 78 */
 call hud_fill_box,[d2,d3,a2,a3],28

 mov (8,sp),a2
 movbu (3,a2),d0
 mov d0,a1
 mov (4,sp),a0
 mov (32,sp),d0
 add 3,d0
 asl 16,d0
 mov (28,sp),d1
 add 3,d1
 or d1,d0
 mov 0x0050007a,d1                   /* 122 x 80 interior */
 call hud_fill_box,[d2,d3,a2,a3],28

25:
 /* Stamp micro-header + live value string onto tile (16,sp) */
 mov (16,sp),d0                      /* tile_idx */
 mov (28,sp),d1                      /* tx0 */
 mov (32,sp),d2                      /* ty0 */
 mov (8,sp),a0                       /* theme_tab */
 call hud_paint_m11_tile,[d2,d3,a2,a3],40

hud_mt_next:
 mov (16,sp),d2
 inc d2
 cmp 12,d2
 bcs hud_mat_tile_loop

 /* Commit HUD_MAT_PREV state for next frame's zero-flicker diff */
 mov HUD_MAT_PREV,a0
 mov (24,sp),d0; mov d0,(0,a0)
 mov (FB_OFF),d0; mov d0,(4,a0)
 mov (MF_CFG_SPLIT),d0; mov d0,(8,a0)
 mov (MF_CFG_SHIFT),d0; mov d0,(12,a0)
 mov (MF_CFG_WIND),d0; mov d0,(16,a0)
 mov (MF_CFG_CARD),d0; mov d0,(20,a0)
 mov (MF_CFG_HUD),d0; mov d0,(24,a0)

 ret [d2,d3,a2,a3],56

 .balign 4
/* Theme palette tables for Dual-Theme SCP (24 B each):
 * +0 bar_bg, +1 card_bg, +2 ev_box_bg, +3 tile_bg, +4 tile_bdr, +5 foc_bg, +6 foc_bdr,
 * +7 tick_maj, +8 tick_min, +9 needle, +10 needle_hi, +11 big_font,
 * +12 ink_white(u16), +14 ink_amber(u16), +16 ink_muted(u16), +18 ink_hdr(u16), +20 ink_foc_hdr(u16), +22 canvas_bg, +23 pad */
hud_mat_pal_s1:
 .byte 48, 50, 51, 49, 79, 54, 64, 58, 79, 78, 64, 0
 .short 0x3a38, 0x4e4e, 0x3d3b, 0x4f4f, 0x4c4b
 .byte 48, 0
hud_mat_pal_s2:
 .byte 48, 51, 48, 49, 53, 69, 68, 60, 79, 72, 68, 1
 .short 0x3c3a, 0x4746, 0x3e3d, 0x4f4f, 0x4746
 .byte 50, 0

 .balign 2
hud_mat_col_x: .short 36, 176, 316, 456, 596, 736
 .balign 4
hm_lbl_om3:   .asciz "OM-3"
hm_tile_hdrs: .ascii "AF\0METER\0WB\0FILM\0DRIVE\0RATIO\0IS\0SPLIT\0SHIFT\0WIND\0CARD\0HUD\0"

/* hud_paint_m11_tile: `call hud_paint_m11_tile,[d2,d3,a2,a3],40`
 *   d0 = tile_idx (0..11), d1 = tx0, d2 = ty0, a0 = theme_tab.
 *   Draws centered top micro-header (y0+14) + centered live value (y0+42). */
hud_paint_m11_tile:
 mov d0,(4,sp)                       /* tile_idx */
 mov d1,(8,sp)                       /* tx0 */
 mov d2,(12,sp)                      /* ty0 */
 mov a0,(20,sp)                      /* theme_tab */
 mov (FB_PAGES),a0
 add FB_RIM_OFFSET,a0
 mov a0,(16,sp)                      /* rim_base */

 /* 1. Centered micro-header (tx0 + 64, ty0 + 14) */
 mov hm_tile_hdrs,a0
 call lg_nth,[],0
 mov a0,a1                           /* header C-str */
 mov (12,sp),d0
 add 14,d0
 asl 16,d0
 mov (8,sp),d1
 add 64,d1
 or d1,d0
 mov (20,sp),a2                      /* theme_tab */
 movhu (18,a2),d1                    /* ink_hdr */
 mov (4,sp),d2
 mov (UI_MATRIX_CUR),d3
 cmp d3,d2
 bne 1f
 movhu (20,a2),d1                    /* ink_foc_hdr on active tile! */
1:
 or 0x01020000,d1                    /* center, Micro 11 */
 mov (16,sp),a0
 call hud_draw_str,[d2,d3,a2,a3],64

 /* 2. Resolve live value string (a1) for tile 0..11 */
 mov UI_SNAP,a2
 mov (4,sp),d0
 cmp 0,d0
 beq hmt_0
 cmp 1,d0
 beq hmt_1
 cmp 2,d0
 beq hmt_2
 cmp 3,d0
 beq hmt_3
 cmp 4,d0
 beq hmt_4
 cmp 5,d0
 beq hmt_5
 cmp 6,d0
 beq hmt_6
 cmp 7,d0
 beq hmt_7
 cmp 8,d0
 beq hmt_8
 cmp 9,d0
 beq hmt_9
 cmp 10,d0
 beq hmt_10
 bra hmt_11

hmt_0: /* AF Mode (289) */
 movbu (12,a2),d0
 cmp 5,d0
 bcs 1f
 clr d0
1:
 mov hm_af_strs,a0
 call lg_nth,[],0
 mov a0,a1
 bra hmt_draw_din

hmt_1: /* Metering (1) */
 movbu (13,a2),d0
 cmp 5,d0
 bcs 1f
 clr d0
1:
 mov hm_mtr_strs,a0
 call lg_nth,[],0
 mov a0,a1
 bra hmt_draw_din

hmt_2: /* White Balance (1578: real OM-3 codes 0=Auto, 6=5300K, 7=6000K, 8=7500K, 1=3000K, 3=4000K, 9=CWB, 17=Flash) */
 movbu (14,a2),d0
 mov hm_wb_auto,a1
 cmp 0,d0
 beq hmt_draw_din
 mov hm_wb_5300,a1
 cmp 6,d0
 beq hmt_draw_din
 mov hm_wb_6000,a1
 cmp 7,d0
 beq hmt_draw_din
 mov hm_wb_7500,a1
 cmp 8,d0
 beq hmt_draw_din
 mov hm_wb_3000,a1
 cmp 1,d0
 beq hmt_draw_din
 mov hm_wb_4000,a1
 cmp 3,d0
 beq hmt_draw_din
 mov hm_wb_cwb,a1
 cmp 9,d0
 beq hmt_draw_din
 mov hm_wb_flsh,a1
 cmp 17,d0
 beq hmt_draw_din
 mov hm_wb_1tch,a1
 bra hmt_draw_din

hmt_3: /* Film Look (compact: "F01".."F20" or "STD" / "OFF") */
 mov (FB_OFF),d0
 cmp 0,d0
 beq 1f
 mov hm_s_off,a1
 bra hmt_draw_din
1:
 movbu (10,a2),d0                    /* film_slot 0..20 */
 cmp 0,d0
 bne 2f
 mov hm_s_std,a1
 bra hmt_draw_din
2:
 mov UI_STR_BUF,a1
 mov 'F',d1
 movbu d1,(0,a1)
 mov 10,d2
 ext d0
 div d2,d0                           /* d0 = tens, mdr = ones */
 mov mdr,d1
 add '0',d0
 movbu d0,(1,a1)
 add '0',d1
 movbu d1,(2,a1)
 clr d0
 movbu d0,(3,a1)
 mov UI_STR_BUF,a1
 bra hmt_draw_amber

hmt_4: /* Drive (3265: real OM-3 codes 0=S, 30=SEQ-L, 11=SEQ-H, 32=SIL, 5=2S, 4=12S) */
 movbu (17,a2),d0
 mov hm_drv_s,a1
 cmp 0,d0
 beq hmt_draw_din
 mov hm_drv_seql,a1
 cmp 30,d0
 beq hmt_draw_din
 mov hm_drv_seqh,a1
 cmp 11,d0
 beq hmt_draw_din
 mov hm_drv_sil,a1
 cmp 32,d0
 beq hmt_draw_din
 mov hm_drv_2s,a1
 cmp 5,d0
 beq hmt_draw_din
 mov hm_drv_12s,a1
 cmp 4,d0
 beq hmt_draw_din
 mov hm_drv_seqh,a1
 bra hmt_draw_din

hmt_5: /* Aspect Ratio (269: 1=4:3, 2=3:2, 3=16:9, 4=1:1, 5=5:4, 6=65:24, 7=21:9, 9=3:4) */
 movbu (18,a2),d0
 cmp 9,d0
 bne 15f
 mov hm_rat_34,a1
 bra hmt_draw_din
15:
 cmp 1,d0
 bcs 1f
 cmp 8,d0
 bcc 1f
 add -1,d0
 bra 2f
1:
 clr d0
2:
 mov hm_rat_strs,a0
 call lg_nth,[],0
 mov a0,a1
 bra hmt_draw_din

hmt_6: /* Stabilizer (157: real OM-3 codes 0=OFF, 4=AUTO, 1=IS 1, 2=IS 2, 3=IS 3) */
 movbu (16,a2),d0
 mov hm_s_off,a1
 cmp 0,d0
 beq hmt_draw_din
 mov hm_is_auto,a1
 cmp 4,d0
 beq hmt_draw_din
 mov hm_is_1,a1
 cmp 1,d0
 beq hmt_draw_din
 mov hm_is_2,a1
 cmp 2,d0
 beq hmt_draw_din
 mov hm_is_3,a1
 bra hmt_draw_din

hmt_7: /* Split-Prism Focus Assist (MF_CFG_SPLIT) */
 mov (MF_CFG_SPLIT),d0
 mov hm_s_off,a1
 cmp 0,d0
 beq hmt_draw_din
 mov hm_s_on,a1
 bra hmt_draw_amber

hmt_8: /* Multi-frame Shift (MF_CFG_SHIFT: 0=OFF, 1=XPAN, 2=APSC) */
 mov (MF_CFG_SHIFT),d0
 cmp 3,d0
 bcs 1f
 clr d0
1:
 mov d0,d3
 mov hm_shf_strs,a0
 call lg_nth,[],0
 mov a0,a1
 cmp 0,d3
 bne hmt_draw_amber
 bra hmt_draw_din

hmt_9: /* Manual Film Wind Lock (MF_CFG_WIND) */
 mov (MF_CFG_WIND),d0
 mov hm_s_off,a1
 cmp 0,d0
 beq hmt_draw_din
 mov hm_s_lock,a1
 bra hmt_draw_amber

hmt_10: /* Cyber Card (MF_CFG_CARD: 0=OFF, 1..5=C1..C5) */
 mov (MF_CFG_CARD),d0
 cmp 6,d0
 bcs 1f
 clr d0
1:
 mov d0,d3
 mov hm_crd_strs,a0
 call lg_nth,[],0
 mov a0,a1
 cmp 0,d3
 bne hmt_draw_amber
 bra hmt_draw_din

hmt_11: /* View HUD Density (MF_CFG_HUD: 0..3) */
 mov (MF_CFG_HUD),d0
 and 3,d0
 mov hm_hud_strs,a0
 call lg_nth,[],0
 mov a0,a1

hmt_draw_din:
 mov (20,sp),a2                      /* theme_tab */
 movhu (12,a2),d1                    /* ink_white */
 or 0x01000000,d1                    /* center, DIN 22 */
 bra hmt_commit
hmt_draw_amber:
 mov (20,sp),a2                      /* theme_tab */
 movhu (14,a2),d1                    /* ink_amber */
 or 0x01000000,d1                    /* center, DIN 22 */
hmt_commit:
 mov (12,sp),d0
 add 42,d0                           /* y0 + 42 */
 asl 16,d0
 mov (8,sp),d2
 add 64,d2                           /* cx = x0 + 64 */
 or d2,d0
 mov (16,sp),a0
 call hud_draw_str,[d2,d3,a2,a3],64
 ret [d2,d3,a2,a3],40

 .balign 4
hm_af_strs:  .ascii "S-AF\0C-AF\0MF\0S+MF\0TRK\0"
hm_mtr_strs: .ascii "ESP\0CTR\0SPOT\0HI\0SHD\0"
hm_drv_s:    .asciz "S"
hm_drv_seql: .asciz "SEQ-L"
hm_drv_seqh: .asciz "SEQ-H"
hm_drv_sil:  .asciz "SIL"
hm_drv_2s:   .asciz "2S"
hm_drv_12s:  .asciz "12S"
hm_rat_strs:
 .asciz "4:3"
 .asciz "3:2"
 .asciz "16:9"
 .asciz "1:1"
 .asciz "5:4"
 .asciz "65:24"
 .asciz "21:9"
hm_rat_34:   .asciz "3:4"
hm_is_auto:  .asciz "AUTO"
hm_is_1:     .asciz "IS 1"
hm_is_2:     .asciz "IS 2"
hm_is_3:     .asciz "IS 3"
hm_shf_strs: .ascii "OFF\0XPAN\0APSC\0"
hm_crd_strs: .ascii "OFF\0C1\0C2\0C3\0C4\0C5\0"
hm_hud_strs: .ascii "STD\0EXP+\0EXP\0OPT\0"
hm_wb_auto:  .asciz "AUTO"
hm_wb_5300:  .asciz "5300K"
hm_wb_7500:  .asciz "7500K"
hm_wb_6000:  .asciz "6000K"
hm_wb_3000:  .asciz "3000K"
hm_wb_4000:  .asciz "4000K"
hm_wb_cwb:   .asciz "CWB"
hm_wb_flsh:  .asciz "FLASH"
hm_wb_1tch:  .asciz "1-TCH"
hm_s_off:    .asciz "OFF"
hm_s_on:     .asciz "ON"
hm_s_std:    .asciz "STD"
hm_s_lock:   .asciz "LOCK"

/* ============================================================================
 * SCREEN 1C: STYLE 1 EVF (`800 x 600 -> 1024 x 768`) OPTICAL BRIGHTLINE FINDER
 * ============================================================================ */
hud_paint_s1_evf:
 mov a0,(4,sp)                       /* rim_base */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 beq 1001f
 mov hud_s1_evf_rle,a1
 mov (MF_CFG_SHIFT),d0
 cmp 1,d0
 bne 1f
 mov hud_s1_evf_xpan_rle,a1
1:
 mov 800,d0
 call hud_unpack_rle,[d2,d3,a2,a3],32

 /* If MF_CFG_HUD == 2 (Tier 2: Exposure Triad Only), clear upper brightline area y=0..555 */
 mov (MF_CFG_HUD),d0
 cmp 2,d0
 bne 5f
 mov (4,sp),a0
 clr d0
 mov 0x022c0320,d1
 mov 0,a1
 call hud_fill_box,[d2,d3,a2,a3],28
5:
 /* Static center AF bracket drawn ONCE with base */
 mov (4,sp),a0
 mov 0x01180190,d0
 mov 58,d1
 call hud_draw_af_box,[d2,d3,a2,a3],32
 bra 1002f
1001:
 /* Fast dirty-rect clear of dynamic bottom trough fields (preserves brightline + mode box + -2/+2 ticks!) */
 mov (4,sp),a0
 mov 0x023a004c,d0                   /* mode interior (76, 570, 18, 18) -> #030305 (idx 48) */
 mov 0x00120012,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 mov (4,sp),a0
 mov 0x0236006c,d0                   /* exposure triad (108, 566, 240, 28) -> #030305 */
 mov 0x001c00f0,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 mov (4,sp),a0
 mov 0x023a0178,d0                   /* linear EV needle zone (376, 570, 122, 16) -> #030305 */
 mov 0x0010007a,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 /* Restore the 9 crisp -2 | · | · | +2 scale ticks after dirty-rect clear! */
 mov (4,sp),a0
 call sdk_draw_s1_evf_ticks,[d2,d3,a2,a3],28
 mov (4,sp),a0
 mov 0x0238023c,d0                   /* film tag + shots (572, 568, 224, 24) -> #030305 */
 mov 0x001800e0,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
1002:

 /* Bottom OLED #030305 Prism Trough Readouts (y=556..599): */
 /* 1. Emerald focus confirmation dot at (46, 575) */
 mov (4,sp),a0
 mov 0x023f002c,d0
 mov 0x00060006,d1
 mov 67,a1                           /* #28CD56 Signal Emerald */
 call hud_fill_box,[d2,d3,a2,a3],28

 /* 2. Mode letter inside [ ] box at (85, 565) */
 call hud_fmt_mode,[],0
 mov (4,sp),a0
 mov 0x023b0055,d0
 mov 0x01023a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64

 /* 3. f/2.0, 1/250, ISO 400 */
 mov UI_SNAP,a2
 movbu (2,a2),d0
 mov 1,d1
 call hud_fmt_av,[d2,a2],12
 mov (4,sp),a0
 mov 0x02350076,d0
 mov 0x00003a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64

 mov UI_SNAP,a2
 movbu (1,a2),d0
 clr d1
 call hud_fmt_tv,[d2,a2],12
 mov (4,sp),a0
 mov 0x023500c6,d0
 mov 0x00003a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64

 mov UI_SNAP,a2
 movbu (3,a2),d0
 mov 1,d1
 call hud_fmt_iso,[d2,a2],12
 mov (4,sp),a0
 mov 0x023b011c,d0
 mov 0x00023a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64

 /* 4. Linear EV meter active #E2001A needle (center x=436, 3px per 0.1 EV) */
 mov UI_SNAP,a2
 movhu (4,a2),d0
 exth d0
 cmp -20,d0
 bge 10f
 mov -20,d0
10:
 cmp 20,d0
 ble 11f
 mov 20,d0
11:
 mov d0,d1
 add d1,d0
 add d1,d0                           /* * 3 px */
 add 436,d0
 mov d0,d2
 mov (4,sp),a0
 mov 0x023b0000,d0
 or d2,d0
 mov 0x000e0003,d1
 mov 64,a1                           /* #E2001A red needle */
 call hud_fill_box,[d2,d3,a2,a3],28

 /* 5. Red film dot + film short code + [ 803 ] */
 mov (4,sp),a0
 mov 0x02400240,d0
 mov 0x00050005,d1
 mov 64,a1
 call hud_fill_box,[d2,d3,a2,a3],28

 mov 1,d0
 call hud_fmt_film_name,[],0
 mov (4,sp),a0
 mov 0x023b024a,d0
 mov 0x0002403e,d1
 call hud_draw_str,[d2,d3,a2,a3],64

 /* "[ 803 ]" at right (x=766) */
 mov UI_STR_BUF,a1
 mov '[',d0
 movbu d0,(0,a1)
 mov ' ',d0
 movbu d0,(1,a1)
 add 2,a1
 mov UI_SNAP,a2
 movhu (6,a2),d0
 call hud_fmt_uint,[],0
 mov ' ',d0
 movbu d0,(0,a1)
 mov ']',d0
 movbu d0,(1,a1)
 clr d0
 movbu d0,(2,a1)
 mov UI_STR_BUF,a1
 mov (4,sp),a0
 mov 0x023b0304,d0
 mov 0x02023a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64

 ret [d2,d3,a2,a3],48

/* ============================================================================
 * SCREEN 2B: STYLE 2 REAR LCD (`900 x 600`) MECHANICAL DRUM LIVE VIEW
 *   SDK Dirty-Rect Architecture + 4-Frame Physical Mechanical Drum Roll Animation!
 * ============================================================================ */
hud_paint_s2_lv:
 mov a0,(4,sp)                       /* rim_base */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 beq 2001f
 mov hud_s2_lv_rle,a1
 mov 900,d0
 call hud_unpack_rle,[d2,d3,a2,a3],32
 /* Static center AF bracket drawn ONCE with base */
 mov (4,sp),a0
 mov 0x012c0184,d0
 mov 60,d1
 call hud_draw_af_box,[d2,d3,a2,a3],32
2001:

 /* 1. Bottom-Left Frosted Darkroom Film Pill (x=28, y=556) */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 2010f
 mov UI_SNAP,a0
 mov HUD_PREV_SNAP,a1
 movbu (10,a0),d0
 movbu (10,a1),d1
 cmp d1,d0
 bne 2009f
 movbu (19,a0),d0
 movbu (19,a1),d1
 cmp d1,d0
 beq 2011f
2009:
 mov (4,sp),a0
 mov 0x02280016,d0                   /* clear pill interior (22, 552, 198, 22) -> frosted pill 74 */
 mov 0x001600c6,d1
 mov 74,a1
 call hud_fill_box,[d2,d3,a2,a3],28
2010:
 clr d0
 call hud_fmt_film_name,[],0
 mov (4,sp),a0
 mov 0x022c001c,d0
 mov 0x0002474e,d1
 call hud_draw_str,[d2,d3,a2,a3],64
2011:

 /* 2. Window 1: Knurled Mode Drum [ M ] at (837, 32) */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 2020f
 mov UI_SNAP,a0
 movbu (0,a0),d0
 mov HUD_PREV_SNAP,a1
 movbu (0,a1),d1
 cmp d1,d0
 beq 2021f
 mov (4,sp),a0
 mov 0x001a032a,d0                   /* clear mode window interior (810, 26, 54, 34) -> #0C0B0A */
 mov 0x00220036,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
2020:
 call hud_fmt_mode,[],0
 mov (4,sp),a0
 mov 0x00200345,d0
 mov 0x01013c3a,d1
 call hud_draw_str,[d2,d3,a2,a3],64
2021:

 /* 3. Window 2: Rotating APERTURE f/ Drum (dirty-rect + 4-frame vertical roll animation!) */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 2030f
 mov (HUD_AV_ANIM),d0
 cmp 0,d0
 bne 2029f
 mov UI_SNAP,a0
 movbu (2,a0),d0
 mov HUD_PREV_SNAP,a1
 movbu (2,a1),d1
 cmp d1,d0
 beq 2031f
2029:
 mov (4,sp),a0
 mov 0x00740314,d0                   /* clear Aperture drum interior (788, 116, 86, 92) -> #0C0B0A (keeps red pointer!) */
 mov 0x005c0056,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
2030:
 mov (HUD_AV_ANIM),d3                /* signed scroll offset dy = -12..+12 px */
 mov d3,(8,sp)
 mov UI_SNAP,a2
 movbu (2,a2),d2                     /* av_idx */
 cmp 31,d2
 bcc 25f
 /* Prev full stop (av_idx - 3) at y = 120 + dy */
 cmp 3,d2
 bcs 21f
 mov d2,d0
 add -3,d0
 clr d1
 call hud_fmt_av,[d2,a2],12
 mov 120,d0
 mov (8,sp),d1
 add d1,d0
 cmp 116,d0
 bge 2032f
 mov 116,d0
2032:
 asl 16,d0
 or 835,d0
 mov (4,sp),a0
 mov 0x01023e3d,d1
 call hud_draw_str,[d2,d3,a2,a3],64
21:
 /* Next full stop (av_idx + 3) at y = 188 + dy */
 mov UI_SNAP,a2
 movbu (2,a2),d2
 cmp 28,d2
 bcc 25f
 mov d2,d0
 add 3,d0
 clr d1
 call hud_fmt_av,[d2,a2],12
 mov 188,d0
 mov (8,sp),d1
 add d1,d0
 cmp 194,d0
 ble 2033f
 mov 194,d0
2033:
 asl 16,d0
 or 835,d0
 mov (4,sp),a0
 mov 0x01023e3d,d1
 call hud_draw_str,[d2,d3,a2,a3],64
25:
 /* Current f-stop in Classic Zuiko Emerald Green (#85E085) at y = 147 + dy! */
 mov UI_SNAP,a2
 movbu (2,a2),d0
 clr d1
 call hud_fmt_av,[d2,a2],12
 mov 147,d0
 mov (8,sp),d1
 add d1,d0
 asl 16,d0
 or 835,d0
 mov (4,sp),a0
 mov 0x0101413f,d1
 call hud_draw_str,[d2,d3,a2,a3],64
2031:

 /* 4. Window 3: Rotating SHUTTER SEC Drum (dirty-rect + 4-frame vertical roll animation!) */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 2040f
 mov (HUD_TV_ANIM),d0
 cmp 0,d0
 bne 2039f
 mov UI_SNAP,a0
 movbu (1,a0),d0
 mov HUD_PREV_SNAP,a1
 movbu (1,a1),d1
 cmp d1,d0
 beq 2041f
2039:
 mov (4,sp),a0
 mov 0x00f40314,d0                   /* clear Shutter drum interior (788, 244, 86, 92) -> #0C0B0A (keeps red pointer!) */
 mov 0x005c0056,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
2040:
 mov (HUD_TV_ANIM),d3
 mov d3,(8,sp)
 mov UI_SNAP,a2
 movbu (1,a2),d2                     /* tv_idx */
 cmp 64,d2
 bcc 35f
 cmp 3,d2
 bcs 31f
 mov d2,d0
 add -3,d0
 mov 1,d1
 call hud_fmt_tv,[d2,a2],12
 mov 248,d0
 mov (8,sp),d1
 add d1,d0
 cmp 244,d0
 bge 2042f
 mov 244,d0
2042:
 asl 16,d0
 or 835,d0
 mov (4,sp),a0
 mov 0x01023e3d,d1
 call hud_draw_str,[d2,d3,a2,a3],64
31:
 mov UI_SNAP,a2
 movbu (1,a2),d2
 cmp 61,d2
 bcc 35f
 mov d2,d0
 add 3,d0
 mov 1,d1
 call hud_fmt_tv,[d2,a2],12
 mov 316,d0
 mov (8,sp),d1
 add d1,d0
 cmp 322,d0
 ble 2043f
 mov 322,d0
2043:
 asl 16,d0
 or 835,d0
 mov (4,sp),a0
 mov 0x01023e3d,d1
 call hud_draw_str,[d2,d3,a2,a3],64
35:
 mov UI_SNAP,a2
 movbu (1,a2),d0
 mov d0,d3
 mov 1,d1
 call hud_fmt_tv,[d2,a2],12
 mov 275,d0
 mov (8,sp),d1
 add d1,d0
 asl 16,d0
 or 835,d0
 mov (4,sp),a0
 mov 0x01003c3a,d1
 cmp 36,d3                           /* 1/60s classic flash-sync orange-red! */
 bne 36f
 mov 0x01004442,d1
36:
 call hud_draw_str,[d2,d3,a2,a3],64
2041:

 /* 5. Window 4: ASA / ISO Pull-Window at (834, 386) */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 2050f
 mov UI_SNAP,a0
 movbu (3,a0),d0
 mov HUD_PREV_SNAP,a1
 movbu (3,a1),d1
 cmp d1,d0
 beq 2051f
 mov (4,sp),a0
 mov 0x017c0314,d0                   /* clear ISO interior (788, 380, 86, 32) -> #0C0B0A */
 mov 0x00200056,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
2050:
 mov UI_SNAP,a2
 movbu (3,a2),d0
 clr d1
 call hud_fmt_iso,[d2,a2],12
 mov (4,sp),a0
 mov 0x01820342,d0
 mov 0x01003c3a,d1
 call hud_draw_str,[d2,d3,a2,a3],64
2051:

 /* 6. Window 5: Live Swinging Galvanometer Needle from (837, 529) -> (tip_x, 492) */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 2060f
 mov UI_SNAP,a0
 movhu (4,a0),d0
 mov HUD_PREV_SNAP,a1
 movhu (4,a1),d1
 cmp d1,d0
 beq 2061f
 mov (4,sp),a0
 mov 0x01ea0326,d0                   /* clear needle swing zone (806, 490, 62, 36) -> #0C0B0A */
 mov 0x0024003e,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 /* Restore the 13 curved galvanometer arc ticks before drawing ivory needle! */
 mov (4,sp),a0
 call sdk_draw_s2_meter_ticks,[d2,d3,a2,a3],28
2060:
 mov UI_SNAP,a2
 movhu (4,a2),d0
 exth d0
 cmp -14,d0
 bge 40f
 mov -14,d0
40:
 cmp 14,d0
 ble 41f
 mov 14,d0
41:
 add d0,d0                           /* 2px horizontal deflection per 0.1 EV (+ is left!) */
 mov 837,d1
 sub d0,d1                           /* tip_x */
 mov 492,d0
 asl 16,d0
 or d1,d0
 mov d0,d1                           /* d1 = (492 << 16) | tip_x */
 mov 0x02110345,d0                   /* d0 = (529 << 16) | 837 */
 mov (4,sp),a0
 mov 60,a1                           /* Ivory physical needle */
 call hud_draw_line,[d2,d3,a2,a3],48
 /* Re-stamp seasoned brass pivot cap (834, 526, 6x6) on top of needle base */
 mov (4,sp),a0
 mov 0x020e0342,d0
 mov 0x00060006,d1
 mov 57,a1                           /* seasoned brass specular crest */
 call hud_fill_box,[d2,d3,a2,a3],28
2061:

 /* 7. Bottom EXP Brass Counter at (860, 565) */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 2070f
 mov UI_SNAP,a0
 movhu (8,a0),d0
 mov HUD_PREV_SNAP,a1
 movhu (8,a1),d1
 cmp d1,d0
 beq 2071f
 mov (4,sp),a0
 mov 0x02310346,d0                   /* clear EXP interior (838, 561, 46, 20) -> #0C0B0A */
 mov 0x0014002e,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
2070:
 mov UI_SNAP,a2
 movhu (8,a2),d0
 mov UI_STR_BUF,a1
 call hud_fmt_2dig,[],0
 mov UI_STR_BUF,a1
 mov (4,sp),a0
 mov 0x0235035c,d0
 mov 0x0102474e,d1
 call hud_draw_str,[d2,d3,a2,a3],64
2071:
 ret [d2,d3,a2,a3],48

/* ============================================================================
 * SCREEN 2C: STYLE 2 EVF (`800 x 600 -> 1024 x 768`) CLASSIC OM OPTICAL SLR FINDER
 * ============================================================================ */
hud_paint_s2_evf:
 mov a0,(4,sp)                       /* rim_base */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 beq 2001f
 mov hud_s2_evf_rle,a1
 mov 800,d0
 call hud_unpack_rle,[d2,d3,a2,a3],32
 /* 1. Procedural OM 1-13 Dual-Ring + 45-deg Diamond Microprism Collar drawn ONCE! */
 mov (4,sp),a0
 call hud_draw_1_13_reticle,[d2,d3,a2,a3],28
 bra 2002f
2001:
 /* Fast dirty-rect clear of left match-needle interior + bottom tungsten readout interiors */
 mov (4,sp),a0
 mov 0x00b40016,d0                   /* left needle cutout (22, 180, 35, 188) -> frosted OM-1 cutout 73 */
 mov 0x00bc0023,d1
 mov 73,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 /* Re-stamp fixed =[ ]= center claw markers at y=268 and y=280 */
 mov (4,sp),a0
 mov 0x010c0014,d0
 mov 0x00020010,d1
 mov 60,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 mov (4,sp),a0
 mov 0x01180014,d0
 mov 0x00020010,d1
 mov 60,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 /* Clear bottom tungsten window interiors (Av, Tv, ASA, EXP) using warm tungsten dark idx 69! */
 mov (4,sp),a0
 mov 0x02320014,d0                   /* f/ window interior (20, 562, 68, 28) -> warm tungsten 69 */
 mov 0x001c0044,d1
 mov 69,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 mov (4,sp),a0
 mov 0x02320064,d0                   /* Tv window interior (100, 562, 68, 28) -> warm tungsten 69 */
 mov 0x001c0044,d1
 mov 69,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 mov (4,sp),a0
 mov 0x023800cc,d0                   /* ASA value (204, 568, 52, 18) -> #090A08 48 */
 mov 0x00120034,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 mov (4,sp),a0
 mov 0x023202d8,d0                   /* EXP value (728, 562, 52, 28) -> warm tungsten 69 */
 mov 0x001c0034,d1
 mov 69,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 /* Reset all 19 cells in the 1984 OM-3 -3..0..+3 Multi-Spot bar so no ghost segment trails! */
 mov (4,sp),a0
 call sdk_clear_s2_evf_spotbar,[d2,d3,a2,a3],28
2002:

 /* 2. Left 1972 OM-1 Live Swinging Match-Needle (rests inside =[ ]= claw at y=274 for 0.0 EV!) */
 mov UI_SNAP,a2
 movhu (4,a2),d0
 exth d0
 cmp -30,d0
 bge 10f
 mov -30,d0
10:
 cmp 30,d0
 ble 11f
 mov 30,d0
11:
 mov d0,d1
 add d1,d0
 add d1,d0                           /* 3px per 0.1 EV */
 mov 274,d2
 sub d0,d2                           /* tip_y = 274 - 3*ev_tenths */
 mov d2,d1
 asl 16,d1
 or 23,d1                            /* needle tip (23, tip_y) inside claw */
 mov d2,d0
 asr 1,d0
 add 137,d0                          /* right pivot slope (55, 137 + tip_y/2) */
 asl 16,d0
 or 55,d0
 mov d0,(8,sp)
 mov d1,(12,sp)
 mov (4,sp),a0
 mov 60,a1                           /* crisp ivory match-needle (even row) */
 call hud_draw_line,[d2,d3,a2,a3],48
 /* Second 1px offset stroke so needle stays razor-solid on BOTH fields of interlaced EVF! */
 mov (8,sp),d0
 add 0x00010000,d0
 mov (12,sp),d1
 add 0x00010000,d1
 mov (4,sp),a0
 mov 60,a1
 call hud_draw_line,[d2,d3,a2,a3],48

 /* 3. Top-Right Frosted Optical Tag: active film name beside [MF 裂像] */
 clr d0
 call hud_fmt_film_name,[],0
 mov (4,sp),a0
 mov 0x0016025a,d0
 mov 0x0002474e,d1
 call hud_draw_str,[d2,d3,a2,a3],64

 /* 4. Bottom 2700K Warm Tungsten Prism Windows: f/2.8 (x=54), 500s (x=134), ASA 400 (x=212) */
 mov UI_SNAP,a2
 movbu (2,a2),d0
 mov 1,d1
 call hud_fmt_av,[d2,a2],12
 mov (4,sp),a0
 mov 0x02300036,d0
 mov 0x0101474e,d1
 call hud_draw_str,[d2,d3,a2,a3],64

 mov UI_SNAP,a2
 movbu (1,a2),d0
 mov 1,d1
 call hud_fmt_tv,[d2,a2],12
 mov (4,sp),a0
 mov 0x02300086,d0
 mov 0x0100474e,d1
 call hud_draw_str,[d2,d3,a2,a3],64

 mov UI_SNAP,a2
 movbu (3,a2),d0
 clr d1
 call hud_fmt_iso,[d2,a2],12
 mov (4,sp),a0
 mov 0x023600d4,d0
 mov 0x00023c3a,d1
 call hud_draw_str,[d2,d3,a2,a3],64

 /* 5. Center 1984 OM-3 -3..0..+3 Segmented LCD Bar (center pillar + live illuminated segments) */
 mov (4,sp),a0
 mov 0x023a018e,d0
 mov 0x00100005,d1
 mov 60,a1                           /* crisp white center '0' pillar */
 call hud_fill_box,[d2,d3,a2,a3],28

 mov UI_SNAP,a2
 movhu (4,a2),d0
 exth d0
 /* Convert tenths to 1/3-EV segment index (-9..+9): seg = tenths / 3 */
 mov d0,d3
 cmp 0,d3
 beq 45f
 bgt 30f
 /* Negative segments: -1 .. seg */
 clr d0
 sub d3,d0
 add 1,d0                            /* round 0.2..0.3 EV cleanly to segment 1 */
 clr d1
 mov d1,mdr
 mov 3,d1
 divu d1,d0
 cmp 9,d0
 bls 22f
 mov 9,d0
22:
 mov d0,d2                           /* count 1..9 */
 cmp 0,d2
 beq 45f
23:
 mov d2,d0
 mov 12,d1
 mulu d1,d0
 mov 400,d1
 sub d0,d1
 add -3,d1                           /* sx - 3 */
 mov 0x023d0000,d0
 or d1,d0
 mov 0x000a0007,d1
 mov (4,sp),a0
 mov 71,a1                           /* 2700K warm amber segment */
 call hud_fill_box,[d2,d3,a2,a3],28
 add -1,d2
 bne 23b
 bra 45f

30:
 add 1,d0                            /* round 0.2..0.3 EV cleanly to segment 1 */
 clr d1
 mov d1,mdr
 mov 3,d1
 divu d1,d0
 cmp 9,d0
 bls 32f
 mov 9,d0
32:
 mov d0,d2
 cmp 0,d2
 beq 45f
33:
 mov d2,d0
 mov 12,d1
 mulu d1,d0
 add 397,d0
 mov 0x023d0000,d1
 or d0,d1
 mov d1,d0
 mov 0x000a0007,d1
 mov (4,sp),a0
 mov 71,a1
 cmp 6,d2
 bls 34f
 mov 68,a1                           /* cinnabar highlight past +2 EV */
34:
 call hud_fill_box,[d2,d3,a2,a3],28
 add -1,d2
 bne 33b
45:

 /* 6. Right [EXP 24] 2700K Prism Counter at (754, 560) */
 mov UI_SNAP,a2
 movhu (8,a2),d0
 mov UI_STR_BUF,a1
 call hud_fmt_2dig,[],0
 mov UI_STR_BUF,a1
 mov (4,sp),a0
 mov 0x023002f2,d0
 mov 0x0101474e,d1
 call hud_draw_str,[d2,d3,a2,a3],64

 ret [d2,d3,a2,a3],48

/* hud_draw_1_13_reticle: procedural OM 1-13 dual-ring (r=42, r=76) + 45-deg microprism collar */
hud_draw_1_13_reticle:
 mov a0,(4,sp)
 mov (HUD_RIM_PITCH),a3
 mov -78,d3                          /* dy = -78..78 */
1:
 mov 272,d0
 add d3,d0                           /* y = 272 + dy */
 mov a3,d1
 mulu d1,d0
 mov (4,sp),a2
 add d0,a2                           /* row ptr */
 mov d3,d0
 mul d0,d0
 mov d0,(8,sp)                       /* dy^2 */
 mov -78,d2                          /* dx = -78..78 */
2:
 mov d2,d0
 mul d0,d0
 mov (8,sp),d1
 add d1,d0                           /* d2 = dx^2 + dy^2 */
 cmp 6041,d0
 bcc 7f
 mov 400,d1
 add d2,d1                           /* x = 400 + dx */
 cmp 5896,d0
 bcs 3f
 mov 76,d0                           /* outer shadow rim */
 movbu d0,(d1,a2)
 bra 7f
3:
 cmp 5660,d0
 bcc 5f
 cmp 1700,d0
 bcs 7f
 cmp 1831,d0
 bcs 5f
 cmp 1920,d0
 bls 7f
 cmp 5520,d0
 bcc 7f
 /* Annulus: 45-deg diamond microprism grid ((x+y)&7)==0 or ((x-y)&7)==0 */
 mov 272,a0
 add d3,a0
 mov a0,d0
 add d1,d0                           /* x + y */
 mov d0,a1
 and 7,d0
 beq 4f
 mov d1,d0
 mov a0,a1
 sub a1,d0                           /* x - y */
 and 7,d0
 bne 7f
 mov 76,d0
 movbu d0,(d1,a2)
 bra 7f
4:
 mov a1,d0
 and 15,d0
 mov 76,d0
 bne 41f
 mov 75,d0
41:
 movbu d0,(d1,a2)
 bra 7f
5:
 mov 75,d0                           /* inner/outer optical ring */
 movbu d0,(d1,a2)
7:
 inc d2
 cmp 79,d2
 blt 2b
 inc d3
 cmp 79,d3
 blt 1b

 /* Horizontal split-image bisector & cardinal ticks */
 mov (4,sp),a0
 mov 0x01100168,d0
 mov 0x00010051,d1
 mov 75,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 mov (4,sp),a0
 mov 0x01110168,d0
 mov 0x00010051,d1
 mov 76,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 mov (4,sp),a0
 mov 0x00ba0190,d0
 mov 0x00080001,d1
 mov 75,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 mov (4,sp),a0
 mov 0x015e0190,d0
 mov 0x00080001,d1
 mov 75,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 ret [d2,d3,a2,a3],28

