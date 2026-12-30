/* ============================================================================
 * Full Custom UI Renderer & Interactive Matrix Engine (`ui_hud.inc`)
 *
 * Implements pixel-faithful Rear TFT (`900 x 600`) & EVF (`800 x 600 -> 1024 x 768`)
 * hardware `OSD1` + `IMG1` + `IMG2` interfaces:
 *   Style 1 (`MF_CFG_THEME == 1`, Wetzlar Minimalist):
 *     - Screen 1A: Rear LCD `800x600` zero-overlay 4:3 view + `100x600` Right Telemetry Tower
 *     - Screen 1B: Rear LCD `2 x 4` Quick Status Matrix (`OK` toggle, front/rear dial live control)
 *     - Screen 1C: EVF 6% Rangefinder Brightline (or 65:24 XPan) + `#030305` OLED Prism Trough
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
hud_active_mode:  .long 0            /* 0 = stock, 1 = Style 1 OSD1 */
hud_painted_ch:   .long 0            /* 0 = none, 1 = EVF, 2 = TFT (strict fb_rim_bind ownership guard!) */
hud_painted_key:  .long 0
hud_rim_pitch:    .long 1664
hud_busy:         .long 0            /* SDK Invariant 3: atomic DISPLAY/GUI single-owner lock */
hud_base_id:      .long 0            /* Static RLE screen identity (unpack RLE only when this changes!) */
hud_need_base:    .long 1            /* 1 = full RLE unpack needed, 0 = dirty-rect field update only */
hud_prev_snap:    .space 24, 0xff    /* Previous painted UI_SNAP[0..23] for zero-flicker field diff */
hud_mat_prev:     .space 40, 0xff    /* SCP per-field dirty state: +0 cur,+4 fboff,+8 split,+12 shift,+16 wind,+20 card,+24 hud,+28 ev_x,+32 esnd,+36 evol */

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
 .byte 0                             /* +17: drive:     bit7=1222(silent), low7=sget(3265) */
 .byte 1                             /* +18: aspect:    sget(269) */
 .byte 0                             /* +19: pic_is_mono: 1 if MONO mode */
 .byte 2                             /* +20: quality:   sget(861) */
 .byte 1                             /* +21: flash:     sget(17) */
 .byte 0                             /* +22: face_eye:  sget(1712) */
 .byte 0                             /* +23: pad */
 .long 1                             /* +24: seq_hash */
ui_str_buf:
 .space 32, 0
ui_telem_data:
 .byte 100                           /* +0: batt_lvl (0..100 or 0..3 from OlyApiPower::getBatteryLevel) */
 .byte 0                             /* +1: bt_state (ds_get Item 0 +41) */
 .byte 0                             /* +2: wifi_state (ds_get Item 0 +43) */
 .byte 0                             /* +3: pad */
 .short 0                            /* +4: focal_mm (ds_get Item 39, 0 = unknown) */
 .short 0                            /* +6: shots_rem mirror */
 .long 0                             /* +8: raw Item 39 word 0 (CADLOG probe) */
 .long 0                             /* +12: raw Item 39 word 1 (CADLOG probe) */
hud_prev_telem:
 .space 8, 0xff
ui_ds_scratch:
 .space 96, 0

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
 .set HUD_PREV_SNAP,   hud_prev_snap   + 0x40000000
 .set HUD_MAT_PREV,    hud_mat_prev    + 0x40000000
 .set UI_SNAP,         ui_snap_data    + 0x40000000
 .set UI_STR_BUF,      ui_str_buf      + 0x40000000
 .set UI_TELEM,        ui_telem_data   + 0x40000000
 .set HUD_PREV_TELEM,  hud_prev_telem  + 0x40000000
 .set UI_DS_SCRATCH,   ui_ds_scratch   + 0x40000000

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
 movhu d0,(6,a2)                     /* real SD remaining shots directly from si_upd stack (zero ds_get!) */
 mov UI_TELEM,a2
 movhu d0,(6,a2)
1:
 mov (SI_FR + 44,a0),a1
 cmp 0,a1
 beq 2f
 mov UI_TELEM,a2
 movhu (4,a1),d0                     /* 2-byte aligned safe halfword read (Item 39 is at +1154 = 4n+2!) */
 cmp 1,d0
 bcs 15f
 cmp 2001,d0
 bcs 16f
15:
 clr d0
16:
 movhu d0,(4,a2)                     /* real lens focal length directly from si_upd stack */
2:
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
 and 0x7f,d0
 mov d0,d2
 mov 1222,d0
 call sget,[],4
 cmp 0,d0
 beq 61f
 or 0x80,d2                          /* bit 7 = Silent Electronic Shutter ON (sid 1222 != 0) */
61:
 movbu d2,(17,a3)
 mov 269,d0
 call sget,[],4
 movbu d0,(18,a3)
 mov 861,d0
 call sget,[],4
 movbu d0,(20,a3)
 mov 17,d0
 call sget,[],4
 movbu d0,(21,a3)
 mov 1712,d0
 call sget,[],4
 movbu d0,(22,a3)

 /* 9. Compute compact change hash over UI_SNAP[0..23] + UI_TELEM[0..7] + custom UI globals */
 mov 0x811c9dc5,d0
 mov a3,a0
 mov 6,d2
70:
 mov (a0),d1
 inc4 a0
 xor d1,d0
 asl 3,d1
 add d1,d0
 add -1,d2
 bne 70b
 mov UI_TELEM,a0
 mov (0,a0),d1
 xor d1,d0
 mov (4,a0),d1
 asl 2,d1
 xor d1,d0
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
 mov (MF_CFG_ESND),d1
 asl 18,d1
 xor d1,d0
 mov (MF_CFG_EVOL),d1
 asl 20,d1
 xor d1,d0
 mov (UI_MATRIX_OPEN),d1
 asl 4,d1
 xor d1,d0
 mov (UI_MATRIX_CUR),d1
 xor d1,d0
 mov (FB_OFF),d1
 xor d1,d0
 or 1,d0
 mov d0,(24,a3)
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
 mov (FS_ON),d0                      /* INFO/OK still belong to the visible stock UI before arming */
 cmp 1,d0
 bne ui_ev_pass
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

 /* --- Classic Black-Red: OK opens 2x6 Super Control Panel! --- */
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
 /* Inside 2x6 Super Control Panel:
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
 add 18,d0
261:
 cmp 18,d0
 bcs 262f
 add -18,d0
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
 * ui_matrix_step_val: `call ui_matrix_step_val,[d2,d3,a2,a3],36`
 *   d0 = +1 or -1 step for focused 3x6 SCP tile `UI_MATRIX_CUR` (`0..17`):
 *     Row 0: 0=ISO,   1=WB,    2=AF,    3=FACE,  4=DRIVE, 5=IS
 *     Row 1: 6=METER, 7=QUAL,  8=RATIO, 9=FLASH, 10=E-SND, 11=FILM
 *     Row 2: 12=E-VOL,13=SPLIT,14=SHIFT,15=WIND, 16=CARD, 17=HUD
 * ---------------------------------------------------------------------------- */
ui_matrix_step_val:
 mov d0,d3                           /* step = +/-1 */
 mov (UI_MATRIX_CUR),d2
 cmp 10,d2
 beq ui_ms_esnd
 cmp 11,d2
 beq ui_ms_film
 cmp 12,d2
 beq ui_ms_evol
 cmp 13,d2
 beq ui_ms_assist
 cmp 14,d2
 beq ui_ms_shift
 cmp 15,d2
 beq ui_ms_wind
 cmp 16,d2
 beq ui_ms_card
 cmp 17,d2
 beq ui_ms_hud

 /* Native settings via sx_set(rc_in, 0, sid, new_val) */
 mov (rc_in),a0
 cmp 0,a0
 beq ui_ms_done
 cmp 0,d2
 bne 10f
 bra ui_ms_iso                       /* Tile 0: ISO (sid=6) */
10:
 cmp 1,d2
 bne 11f
 mov 1578,d0                         /* Tile 1: WB */
 mov ui_wb_cycle_tab,a1
 mov 6,a2
 bra ui_ms_tab_cycle
11:
 cmp 2,d2
 bne 12f
 mov 289,d0                          /* Tile 2: AF Mode (0..4) */
 mov 5,a2
 bra ui_ms_cycle
12:
 cmp 3,d2
 bne 13f
 mov 1712,d0                         /* Tile 3: Face/Eye Priority (0..4) */
 mov 5,a2
 bra ui_ms_cycle
13:
 cmp 4,d2
 bne 14f
 bra ui_ms_drive                     /* Tile 4: Drive (1222 + 3265) */
14:
 cmp 5,d2
 bne 15f
 mov 157,d0                          /* Tile 5: Stabilizer */
 mov ui_is_cycle_tab,a1
 mov 5,a2
 bra ui_ms_tab_cycle
15:
 cmp 6,d2
 bne 16f
 mov 1,d0                            /* Tile 6: Metering (0..4) */
 mov 5,a2
 bra ui_ms_cycle
16:
 cmp 7,d2
 bne 17f
 mov 861,d0                          /* Tile 7: Image Quality (0..4) */
 mov 5,a2
 bra ui_ms_cycle
17:
 cmp 8,d2
 bne 18f
 /* Tile 8: Image Aspect (sid=269: 1=4:3, 2=3:2, 3=16:9, 4=1:1, 5=5:4, 6=65:24, 7=21:9) */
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
18:
 /* Tile 9: Flash Mode (sid=17: 0..4) */
 mov 17,d0
 mov 5,a2
 bra ui_ms_cycle

ui_ms_iso:
 /* Tile 0: Step ISO (sid=6) across AUTO(0), 200(1280), 400(1536), 800(1792), 1600(2048), 3200(2304), 6400(2560) */
 mov 6,d0
 call sget,[],4
 mov ui_iso_cycle_tab,a1
 clr d1
191:
 mov d1,d2
 asl 1,d2
 movhu (d2,a1),d2
 cmp d2,d0
 beq 192f
 inc d1
 cmp 7,d1
 bcs 191b
 clr d1
192:
 add d3,d1
 cmp 0,d1
 bge 193f
 mov 6,d1
193:
 cmp 7,d1
 bcs 194f
 clr d1
194:
 asl 1,d1
 movhu (d1,a1),d1
 mov 6,d0
 mov (rc_in),a0
 mov 0,a1
 call sx_set,[d2,d3,a2,a3],68
 bra ui_ms_done

ui_ms_esnd:
 /* Tile 10: Custom E-Shutter Sound (MF_CFG_ESND 0..3) + instant preview */
 mov (MF_CFG_ESND),d0
 add d3,d0
 cmp 0,d0
 bge 195f
 mov 3,d0
195:
 cmp 4,d0
 bcs 196f
 clr d0
196:
 mov d0,(MF_CFG_ESND)
 mov d0,(mf_ram + 92)
 call mf_wr,[d2,d3,a2,a3],20
 bra ui_ms_done

ui_ms_evol:
 /* Tile 12: Custom E-Shutter Volume (MF_CFG_EVOL 0..5 -> 1..6) + preview */
 mov (MF_CFG_EVOL),d0
 add d3,d0
 cmp 0,d0
 bge 197f
 mov 5,d0
197:
 cmp 6,d0
 bcs 198f
 clr d0
198:
 mov d0,(MF_CFG_EVOL)
 mov d0,(mf_ram + 96)
 call mf_wr,[d2,d3,a2,a3],20
 bra ui_ms_done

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
 .byte 0x00, 0x80, 0x1e, 0xa0, 0x05, 0x04, 0, 0 /* bit7=1222(silent), bits0..6=3265: S, SIL, SEQ-L, SIL-L(32), 2S, 12S */
ui_is_cycle_tab:
 .byte 0, 4, 1, 2, 3, 0, 0, 0        /* OFF, AUTO, IS 1, IS 2, IS 3 */
 .balign 2
ui_iso_cycle_tab:
 .short 0, 1280, 1536, 1792, 2048, 2304, 2560, 0 /* AUTO, 200, 400, 800, 1600, 3200, 6400 */

ui_ms_drive:
 /* d3 = +/-1 step for Tile 4 (Drive): match current (1222<<7 | 3265) in ui_drv_cycle_tab[0..5],
  * step cleanly, and apply 1222 (Silent Mode) and 3265 (Drive Mode) via sx_set(rc_in, 0, sid, val)
  * (same direct SettingManager path used by every other native SCP tile). */
 mov 3265,d0
 call sget,[],4
 and 0x7f,d0
 mov d0,d2
 mov 1222,d0
 call sget,[],4
 cmp 0,d0
 beq 1f
 or 0x80,d2
1:
 mov d2,(4,sp)                       /* old packed (silent<<7 | drv) */
 mov ui_drv_cycle_tab,a1
 clr d1
2:
 movbu (d1,a1),d0
 cmp d2,d0
 beq 3f
 inc d1
 cmp 6,d1
 bcs 2b
 clr d1
3:
 add d3,d1
 cmp 0,d1
 bge 4f
 mov 5,d1
4:
 cmp 6,d1
 bcs 5f
 clr d1
5:
 movbu (d1,a1),d2                    /* target packed byte: bit7=silent, low7=3265 */
 /* Only write 1222 (Silent Mode) if bit7 actually changed! */
 mov (4,sp),d0
 xor d2,d0
 btst 0x80,d0
 beq 7f
 clr d1
 btst 0x80,d2
 beq 6f
 mov 1,d1
6:
 mov (rc_in),a0
 mov 0,a1
 mov 1222,d0
 call sx_set,[d2,d3,a2,a3],68
7:
 mov d2,d1
 and 0x7f,d1
 mov (rc_in),a0
 mov 0,a1
 mov 3265,d0
 call sx_set,[d2,d3,a2,a3],68
 bra ui_ms_done

/* ============================================================================
 * GUI-TASK PERIODIC POLL: `ui_hud_gui_poll`
 *   `call ui_hud_gui_poll,[d2,d3,a2,a3],28` from `fb_gui_clock` (GUI message 1).
 *   Ensures custom OSD1 HUD renders & updates smoothly even when stock live-view
 *   histogram is hidden (`fs_tick` not running), and cleanly restores stock OSD1
 *   the instant GUI leaves `0x0801` (e.g. MENU / Playback / SCP / RecView).
 * ============================================================================ */
ui_hud_gui_poll:
 .ifdef OM3_AIRDROP
 mov (AD_SPLASH_FB_UC),d0
 cmp 0,d0
 beq 1018f
 mov (0x9bb90060),d1
 mov (0x9bb88060),d0
 or d0,d1
 and 0x10,d1
 bne 1018f
 mov (AD_SPLASH_FB_UC),d0
 call ad_present_fb,[d2,d3,a2,a3],24
1018:
 mov (AD_REQ_UC),d0
 cmp 0,d0
 beq 1019f
 mov (lg_tid),d0
 cmp 0,d0
 bgt 1019f
 call lg_mkw,[d2,d3,a2,a3],32
1019:
 .endif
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
 cmp 19,d2
 bne 11f
 /* Tapped top jet-black bar (y < 56): close 3x6 SCP cleanly back to Live View */
 clr d0
 mov d0,(UI_MATRIX_OPEN)
 mov d0,(UI_MAT_TOUCH_DOWN)
 mov d0,(HUD_PAINTED_KEY)
 bra 10f
11:
 cmp 1,d2
 bcs 10f
 cmp 18,d2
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

 /* Refresh live camera telemetry snapshot safely on GUI task (skip when Film Box owns screen) */
 mov (FB_SLOT),d0
 cmp 0,d0
 bne 101f
 call ui_snap_update,[d2,d3,a2,a3],32
101:

 /* Unified SDK Active Display Channel Detector (1=EVF, 2=TFT, 0=transitioning) */
 call sdk_vsc_active_ch,[],0
 cmp 0,d0
 beq ui_hgp_done
 mov d0,d2
 call ui_hud_tick,[d2,d3,a2,a3],36
 mov (FB_SLOT),d0
 cmp 0,d0
 beq ui_hgp_done
 mov d2,d0
 call sdk_filmbox_tick,[d2,d3,a2,a3],28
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
 .ifdef OM3_A53_BENCH
 mov (A53_PROG),d0
 cmp 0,d0
 beq ui_hgp_done
 mov (A53_EVF_PAGE),d0
 cmp 0,d0
 beq ui_hgp_done
 call fs_darkroom_return,[d2,d3,a2,a3],24
 .endif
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
 mov (RIM_CH),d1                     /* stock may already own DMA while our canvas still needs release */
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
 mov (FB_PAGES),d1                   /* fb_retire_pages may have won the lock */
 cmp 0,d1
 beq ui_ht_busy_skip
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
 /* Build composite paint_key = (ch << 29) | (theme << 27) | ((hud & 3) << 25) | (seq_hash & 0x01ffffff) */
 mov UI_SNAP,a0
 mov (24,a0),d2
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
 /* Dispatch to one of the 3 live screens! */
 mov (4,sp),d0                       /* 1=EVF, 2=TFT */
 cmp 1,d0
 beq ui_ht_do_s1_evf
 mov (UI_MATRIX_OPEN),d0
 cmp 0,d0
 bne ui_ht_do_s1_mat
 mov (MF_CFG_HUD),d0
 cmp 0,d0
 bne 161f
 mov a2,a0
 call hud_paint_s1_lv_right,[d2,d3,a2,a3],48
 bra ui_ht_painted
161:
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

ui_ht_painted:
 call sdk_snap_commit,[],0
 mov (8,sp),d2
 mov d2,(HUD_PAINTED_KEY)

ui_ht_bind:
 /* A GUI change during painting invalidates the old HUD's right to bind. */
 call sdk_surface_priority,[],0
 cmp 2,d0
 bne ui_ht_unlock
 mov (FB_SLOT),d0
 cmp 0,d0
 bne ui_ht_unlock
 call sdk_vsc_active_ch,[],0
 mov (4,sp),d1
 cmp d1,d0
 bne ui_ht_unlock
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
 beq ui_ht_unlock
 clr d0
 mov d0,(HUD_ACTIVE_MODE)
 mov d0,(HUD_PAINTED_CH)
 mov d0,(HUD_PAINTED_KEY)
 mov d0,(HUD_BASE_ID)
 call fb_osd_restore,[d2,d3],12
ui_ht_unlock:
 clr d0
 mov d0,(HUD_BUSY)
 ret [d2,d3,a2,a3],36

ui_ht_filmbox:
 /* ALL themes (Standard, Style 1 Classic Black-Red) use the original Film Box scroll!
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
 call sdk_surface_priority,[],0
 cmp 2,d0
 bne ui_ht_unlock
 mov (FB_SLOT),d0
 cmp 0,d0
 beq ui_ht_unlock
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
 add -12,sp                          /* locals through +40, keep the four saved registers above them */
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
 add 12,sp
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
 add -12,sp                          /* locals through +56, keep the four saved registers above them */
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
 add 12,sp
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
 * SCREEN 1A: STYLE 1 REAR LCD (`900 x 600`) LEICA MINIMALIST 50px PILLARS + BOTTOM BAR
 *   Left 50px Pillar  (`x=0..49`,   idx 48): Mode, Film, Drive, AF, IS, WB, Metering, SD Shots
 *   Center 4:3 Frame  (`x=50..849`, clear):  Centered AF bracket (450, 288) + subtle horizon wings
 *   Bottom 38px Bar   (`x=50..849`, idx 73): S / F / ISO (DIN 22) + Horizontal EV Ruler + EV value
 *   Right 50px Pillar (`x=850..899`,idx 48): Battery %, Wi-Fi/BT Pill, Focal mm, E-SND, QUAL, RATIO, FACE, OK SCP
 * ============================================================================ */
hud_paint_s1_lv:
 mov a0,(4,sp)                       /* rim_base */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 beq 1001f
 mov hud_s1_lv_rle,a1
 mov 900,d0
 call hud_unpack_rle,[d2,d3,a2,a3],32
 /* Centered AF bracket at (450, 288) drawn ONCE with base */
 mov (4,sp),a0
 mov 0x012001c2,d0
 mov 58,d1
 call hud_draw_af_box,[d2,d3,a2,a3],32
1001:

 /* --- LEFT PILLAR 1: Mode letter [ M ] inside white badge at (25, 17) --- */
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
 mov 0x0012000e,d0                   /* clear white badge interior (14, 18, 22, 22) */
 mov 0x00160016,d1
 mov 58,a1
 call hud_fill_box,[d2,d3,a2,a3],28
1010:
 call hud_fmt_mode,[],0
 mov (4,sp),a0
 mov 0x00110019,d0                   /* cx=25, y=17 */
 mov 0x01004544,d1
 call hud_draw_str,[d2,d3,a2,a3],64
1011:

 /* --- LEFT PILLAR 2: Leica Red Dot (23, 56) + Film short name (25, 68) --- */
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
 mov 0x00360002,d0                   /* clear (2, 54, 46, 30) -> pure black 48 */
 mov 0x001e002e,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
1020:
 mov (4,sp),a0
 mov 0x00380017,d0                   /* red dot (23, 56, 5x5) */
 mov 0x00050005,d1
 mov 64,a1
 mov (FB_OFF),d2
 cmp 0,d2
 beq 10f
 mov 53,a1
10:
 call hud_fill_box,[d2,d3,a2,a3],28
 mov 1,d0
 call hud_fmt_film_name,[],0
 mov (4,sp),a0
 mov 0x00440019,d0                   /* cx=25, y=68 */
 mov 0x01023a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64
1021:

 /* --- LEFT PILLAR 3: DRIVE (25, 135, amber when Silent Electronic Shutter ON!) --- */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 1022f
 mov UI_SNAP,a0
 movbu (17,a0),d0
 mov HUD_PREV_SNAP,a1
 movbu (17,a1),d1
 cmp d1,d0
 beq 1023f
 mov (4,sp),a0
 mov 0x00860002,d0                   /* clear (2, 134, 46, 16) */
 mov 0x0010002e,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
1022:
 mov UI_SNAP,a2
 movbu (17,a2),d0
 mov 0x01023a38,d1                   /* center, Micro 11, white */
 btst 0x80,d0
 beq 11f
 mov 0x01024e4e,d1                   /* center, Micro 11, amber! */
 and 0x7f,d0
 mov hm_drv_sil,a1
 cmp 0,d0
 beq 12f
 mov hm_drv_seql,a1
 bra 12f
11:
 mov hm_drv_s,a1
 cmp 0,d0
 beq 12f
 mov hm_drv_seql,a1
 cmp 30,d0
 beq 12f
 mov hm_drv_seqh,a1
 cmp 11,d0
 beq 12f
 mov hm_drv_sil,a1
 cmp 32,d0
 bne 115f
 mov 0x01024e4e,d1
 bra 12f
115:
 mov hm_drv_2s,a1
 cmp 5,d0
 beq 12f
 mov hm_drv_12s,a1
 cmp 4,d0
 beq 12f
 mov hm_drv_seqh,a1
12:
 mov (4,sp),a0
 mov 0x00870019,d0                   /* cx=25, y=135 */
 call hud_draw_str,[d2,d3,a2,a3],64
1023:

 /* --- LEFT PILLAR 4: AF Mode (25, 197) --- */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 1026f
 mov UI_SNAP,a0
 movbu (12,a0),d0
 mov HUD_PREV_SNAP,a1
 movbu (12,a1),d1
 cmp d1,d0
 beq 1027f
 mov (4,sp),a0
 mov 0x00c40002,d0                   /* clear (2, 196, 46, 16) */
 mov 0x0010002e,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
1026:
 mov UI_SNAP,a2
 movbu (12,a2),d0
 cmp 5,d0
 bcs 15f
 clr d0
15:
 mov hm_af_strs,a0
 call lg_nth,[],0
 mov a0,a1
 mov (4,sp),a0
 mov 0x00c50019,d0                   /* cx=25, y=197 */
 mov 0x01023a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64
1027:

 /* --- LEFT PILLAR 5: IS Mode (25, 259) --- */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 1028f
 mov UI_SNAP,a0
 movbu (16,a0),d0
 mov HUD_PREV_SNAP,a1
 movbu (16,a1),d1
 cmp d1,d0
 beq 1029f
 mov (4,sp),a0
 mov 0x01020002,d0                   /* clear (2, 258, 46, 16) */
 mov 0x0010002e,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
1028:
 mov UI_SNAP,a2
 movbu (16,a2),d0
 cmp 5,d0
 bcs 16f
 clr d0
16:
 mov hm_is_strs,a0
 call lg_nth,[],0
 mov a0,a1
 mov (4,sp),a0
 mov 0x01030019,d0                   /* cx=25, y=259 */
 mov 0x01023a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64
1029:

 /* --- LEFT PILLAR 6: WB (25, 321) --- */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 1090f
 mov UI_SNAP,a0
 movbu (14,a0),d0
 mov HUD_PREV_SNAP,a1
 movbu (14,a1),d1
 cmp d1,d0
 beq 1091f
 mov (4,sp),a0
 mov 0x01400002,d0                   /* clear (2, 320, 46, 16) */
 mov 0x0010002e,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
1090:
 mov UI_SNAP,a2
 movbu (14,a2),d0
 mov hm_wb_auto,a1
 cmp 0,d0
 beq 17f
 mov hm_wb_5300,a1
 cmp 6,d0
 beq 17f
 mov hm_wb_6000,a1
 cmp 7,d0
 beq 17f
 mov hm_wb_7500,a1
 cmp 8,d0
 beq 17f
 mov hm_wb_3000,a1
 cmp 1,d0
 beq 17f
 mov hm_wb_4000,a1
 cmp 3,d0
 beq 17f
 mov hm_wb_cwb,a1
 cmp 9,d0
 beq 17f
 mov hm_wb_flsh,a1
17:
 mov (4,sp),a0
 mov 0x01410019,d0                   /* cx=25, y=321 */
 mov 0x01023a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64
1091:

 /* --- LEFT PILLAR 7: Metering (25, 387) --- */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 1096f
 mov UI_SNAP,a0
 movbu (13,a0),d0
 mov HUD_PREV_SNAP,a1
 movbu (13,a1),d1
 cmp d1,d0
 beq 1097f
 mov (4,sp),a0
 mov 0x01820002,d0                   /* clear (2, 386, 46, 16) */
 mov 0x0010002e,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
1096:
 mov UI_SNAP,a2
 movbu (13,a2),d0
 cmp 5,d0
 bcs 171f
 clr d0
171:
 mov hm_mtr_strs,a0
 call lg_nth,[],0
 mov a0,a1
 mov (4,sp),a0
 mov 0x01830019,d0                   /* cx=25, y=387 */
 mov 0x01023d3b,d1                   /* silver-grey */
 call hud_draw_str,[d2,d3,a2,a3],64
1097:

 /* --- LEFT PILLAR 8: Real SD Remaining Shots (25, 554) --- */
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
 mov 0x02280002,d0                   /* clear (2, 552, 46, 18) */
 mov 0x0012002e,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
1070:
 mov UI_SNAP,a2
 movhu (6,a2),d0
 mov UI_STR_BUF,a1
 call hud_fmt_uint,[],0
 mov (4,sp),a0
 mov UI_STR_BUF,a1
 mov 0x022a0019,d0                   /* cx=25, y=554 */
 mov 0x01023a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64
1071:

 /* --- RIGHT PILLAR 1: Dynamic Battery Bars (865..883, 21..25) + % (875, 31) --- */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 1100f
 mov UI_TELEM,a0
 movbu (0,a0),d0
 mov HUD_PREV_TELEM,a1
 movbu (0,a1),d1
 cmp d1,d0
 beq 1105f
1100:
 mov (4,sp),a0
 mov 0x00140360,d0                   /* clear battery interior (864, 20, 21, 7) */
 mov 0x00070015,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 mov (4,sp),a0
 mov 0x001e0354,d0                   /* clear % label (852, 30, 46, 16) */
 mov 0x0010002e,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 /* Normalize batt_lvl: if <= 4 treat as 0..4 bars (25% each), else 0..100% */
 mov UI_TELEM,a2
 movbu (0,a2),d2
 cmp 5,d2
 bcc 1101f
 mov 25,d0
 mulu d0,d2
1101:
 cmp 100,d2
 bls 1102f
 mov 100,d2
1102:
 /* Pick bar color: >=50% green (67), >=20% amber (78), else red (64) */
 mov 64,a1
 cmp 20,d2
 bcs 1103f
 mov 78,a1
 cmp 50,d2
 bcs 1103f
 mov 67,a1
1103:
 mov a1,(8,sp)                       /* save bar color */
 /* Bar 1 (>0%) */
 cmp 1,d2
 bcs 1104f
 mov (4,sp),a0
 mov 0x00150361,d0                   /* (865, 21, 5, 5) */
 mov 0x00050005,d1
 mov (8,sp),a1
 call hud_fill_box,[d2,d3,a2,a3],28
 /* Bar 2 (>=35%) */
 cmp 35,d2
 bcs 1104f
 mov (4,sp),a0
 mov 0x00150368,d0                   /* (872, 21, 5, 5) */
 mov 0x00050005,d1
 mov (8,sp),a1
 call hud_fill_box,[d2,d3,a2,a3],28
 /* Bar 3 (>=70%) */
 cmp 70,d2
 bcs 1104f
 mov (4,sp),a0
 mov 0x0015036f,d0                   /* (879, 21, 5, 5) */
 mov 0x00050005,d1
 mov (8,sp),a1
 call hud_fill_box,[d2,d3,a2,a3],28
1104:
 /* Draw percentage text "84%" */
 mov d2,d0
 mov UI_STR_BUF,a1
 call hud_fmt_uint,[],0
 mov '%',d0
 movbu d0,(0,a1)
 clr d0
 movbu d0,(1,a1)
 mov (4,sp),a0
 mov UI_STR_BUF,a1
 mov 0x001f036b,d0                   /* cx=875, y=31 */
 mov 0x01023d3b,d1
 call hud_draw_str,[d2,d3,a2,a3],64
1105:

 /* --- RIGHT PILLAR 2: Wi-Fi / BT active indicator dots inside touch pill (855..895, 48..76) --- */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 1106f
 mov UI_TELEM,a0
 movbu (1,a0),d0
 mov HUD_PREV_TELEM,a1
 movbu (1,a1),d1
 cmp d1,d0
 bne 1106f
 movbu (2,a0),d0
 movbu (2,a1),d1
 cmp d1,d0
 beq 1109f
1106:
 /* Wi-Fi dot at (866, 66, 3x3): green (67) if active, dim grey (61) if off */
 mov UI_TELEM,a2
 movbu (2,a2),d0
 mov 61,a1
 cmp 0,d0
 beq 1107f
 mov 67,a1
1107:
 mov (4,sp),a0
 mov 0x00420362,d0                   /* (866, 66, 3, 3) */
 mov 0x00030003,d1
 call hud_fill_box,[d2,d3,a2,a3],28
 /* BT status dot at (884, 70, 3x3): white (58) if active, slate (51) if off */
 mov UI_TELEM,a2
 movbu (1,a2),d0
 mov 51,a1
 cmp 0,d0
 beq 1108f
 mov 58,a1
1108:
 mov (4,sp),a0
 mov 0x00460374,d0                   /* (884, 70, 3, 3) */
 mov 0x00030003,d1
 call hud_fill_box,[d2,d3,a2,a3],28
1109:

 /* --- RIGHT PILLAR 3: Real Lens Focal Length (875, 108) "25mm" / "--mm" --- */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 1110f
 mov UI_TELEM,a0
 movhu (4,a0),d0
 mov HUD_PREV_TELEM,a1
 movhu (4,a1),d1
 cmp d1,d0
 beq 1113f
 mov (4,sp),a0
 mov 0x006a0354,d0                   /* clear (852, 106, 46, 18) */
 mov 0x0012002e,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
1110:
 mov UI_TELEM,a2
 movhu (4,a2),d0
 mov UI_STR_BUF,a1
 cmp 0,d0
 bne 1111f
 mov '-',d1
 movbu d1,(0,a1)
 movbu d1,(1,a1)
 add 2,a1
 bra 1112f
1111:
 call hud_fmt_uint,[],0
1112:
 mov 'm',d1
 movbu d1,(0,a1)
 movbu d1,(1,a1)
 clr d1
 movbu d1,(2,a1)
 mov (4,sp),a0
 mov UI_STR_BUF,a1
 mov 0x006c036b,d0                   /* cx=875, y=108 */
 mov 0x01023a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64
1113:

 /* --- RIGHT PILLAR 4: E-SND (875, 179, amber when SND 1..3) --- */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 1024f
 mov HUD_MAT_PREV,a0
 mov (32,a0),d1
 mov (MF_CFG_ESND),d0
 cmp d1,d0
 beq 1025f
 mov (4,sp),a0
 mov 0x00b20354,d0                   /* clear (852, 178, 46, 16) */
 mov 0x0010002e,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
1024:
 mov (MF_CFG_ESND),d0
 mov HUD_MAT_PREV,a0
 mov d0,(32,a0)
 cmp 4,d0
 bcs 13f
 clr d0
13:
 mov d0,d2
 mov hm_esnd_strs,a0
 call lg_nth,[],0
 mov a0,a1
 mov 0x01023d3b,d1                   /* muted grey when OFF */
 cmp 0,d2
 beq 14f
 mov 0x01024e4e,d1                   /* amber when SND 1..3 */
14:
 mov (4,sp),a0
 mov 0x00b3036b,d0                   /* cx=875, y=179 */
 call hud_draw_str,[d2,d3,a2,a3],64
1025:

 /* --- RIGHT PILLAR 5: Quality pure typography (875, 234) --- */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 1092f
 mov UI_SNAP,a0
 movbu (20,a0),d0
 mov HUD_PREV_SNAP,a1
 movbu (20,a1),d1
 cmp d1,d0
 beq 1093f
 mov (4,sp),a0
 mov 0x00e80354,d0                   /* clear (852, 232, 46, 18) */
 mov 0x0012002e,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
1092:
 mov UI_SNAP,a2
 movbu (20,a2),d0
 cmp 5,d0
 bcs 18f
 clr d0
18:
 mov hm_qual_strs,a0
 call lg_nth,[],0
 mov a0,a1
 mov (4,sp),a0
 mov 0x00ea036b,d0                   /* cx=875, y=234 */
 mov 0x01023a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64
1093:

 /* --- RIGHT PILLAR 6: Aspect Ratio pure typography (875, 292) --- */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 1094f
 mov UI_SNAP,a0
 movbu (18,a0),d0
 mov HUD_PREV_SNAP,a1
 movbu (18,a1),d1
 cmp d1,d0
 beq 1095f
 mov (4,sp),a0
 mov 0x01220354,d0                   /* clear (852, 290, 46, 18) */
 mov 0x0012002e,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
1094:
 mov UI_SNAP,a2
 movbu (18,a2),d0
 cmp 9,d0
 bne 191f
 mov hm_rat_34,a1
 bra 193f
191:
 cmp 1,d0
 bcs 192f
 cmp 8,d0
 bcc 192f
 add -1,d0
 bra 194f
192:
 clr d0
194:
 mov hm_rat_strs,a0
 call lg_nth,[],0
 mov a0,a1
193:
 mov (4,sp),a0
 mov 0x0124036b,d0                   /* cx=875, y=292 */
 mov 0x01023a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64
1095:

 /* --- RIGHT PILLAR 7: Face / Subject Detection (875, 371) --- */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 1098f
 mov UI_SNAP,a0
 movbu (22,a0),d0
 mov HUD_PREV_SNAP,a1
 movbu (22,a1),d1
 cmp d1,d0
 beq 1099f
 mov (4,sp),a0
 mov 0x01720354,d0                   /* clear (852, 370, 46, 16) */
 mov 0x0010002e,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
1098:
 mov UI_SNAP,a2
 movbu (22,a2),d0
 cmp 4,d0
 bcs 198f
 mov 1,d0
198:
 mov hm_face_strs,a0
 call lg_nth,[],0
 mov a0,a1
 mov (4,sp),a0
 mov 0x0173036b,d0                   /* cx=875, y=371 */
 mov 0x01023d3b,d1
 call hud_draw_str,[d2,d3,a2,a3],64
1099:

 /* --- BOTTOM BAR 1: SHUTTER (x=96, y=568, DIN 22) --- */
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
 mov 0x0236005e,d0                   /* clear (94, 566, 108, 28) -> scrim 73 */
 mov 0x001c006c,d1
 mov 73,a1
 call hud_fill_box,[d2,d3,a2,a3],28
1040:
 mov UI_SNAP,a2
 movbu (1,a2),d0
 clr d1
 call hud_fmt_tv,[d2,a2],12
 mov (4,sp),a0
 mov 0x02380060,d0                   /* x=96, y=568 (left-align, DIN 22) */
 mov 0x00003a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64
1041:

 /* --- BOTTOM BAR 2: APERTURE (x=218, y=568, DIN 22) --- */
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
 mov 0x023600d8,d0                   /* clear (216, 566, 98, 28) -> scrim 73 */
 mov 0x001c0062,d1
 mov 73,a1
 call hud_fill_box,[d2,d3,a2,a3],28
1030:
 mov UI_SNAP,a2
 movbu (2,a2),d0
 mov 1,d1
 call hud_fmt_av,[d2,a2],12
 mov (4,sp),a0
 mov 0x023800da,d0                   /* x=218, y=568 (left-align, DIN 22) */
 mov 0x00003a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64
1031:

 /* --- BOTTOM BAR 3: ISO (x=354, y=568, DIN 22) --- */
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
 mov 0x02360160,d0                   /* clear (352, 566, 110, 28) -> scrim 73 */
 mov 0x001c006e,d1
 mov 73,a1
 call hud_fill_box,[d2,d3,a2,a3],28
1050:
 mov UI_SNAP,a2
 movbu (3,a2),d0
 clr d1
 call hud_fmt_iso,[d2,a2],12
 mov (4,sp),a0
 mov 0x02380162,d0                   /* x=354, y=568 (left-align, DIN 22) */
 mov 0x00003a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64
1051:

 /* --- BOTTOM BAR 4: Horizontal EV Pointer (cx=626, 5px/0.1EV clamped +-96) + Numeric EV (786, 568) --- */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 1060f
 mov UI_SNAP,a0
 movhu (4,a0),d0
 mov HUD_PREV_SNAP,a1
 movhu (4,a1),d1
 cmp d1,d0
 beq 25f
 mov (4,sp),a0
 mov 0x0235020c,d0                   /* clear pointer strip (524, 565, 206, 9) -> scrim 73 */
 mov 0x000900ce,d1
 mov 73,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 mov (4,sp),a0
 mov 0x023602e8,d0                   /* clear EV numeric (744, 566, 86, 28) -> scrim 73 */
 mov 0x001c0056,d1
 mov 73,a1
 call hud_fill_box,[d2,d3,a2,a3],28
1060:
 mov UI_SNAP,a2
 movhu (4,a2),d0
 exth d0
 mov d0,d3                           /* ev_tenths */
 cmp -20,d0
 bge 20f
 mov -20,d0
20:
 cmp 20,d0
 ble 21f
 mov 20,d0
21:
 /* dx = d0 * 5 - (d0 / 5) approx 4.8px/0.1EV -> 48px/1EV, 96px/2EV! Use d0*5 clamped -96..96 */
 mov d0,d1
 asl2 d0
 add d1,d0                           /* d0 * 5 */
 cmp -96,d0
 bge 211f
 mov -96,d0
211:
 cmp 96,d0
 ble 212f
 mov 96,d0
212:
 add 624,d0                          /* needle_x = 626 + dx - 2 */
 or 0x02370000,d0                    /* y = 567 */
 mov 0x00050005,d1                   /* 5x5 crisp indicator */
 mov 64,a1                           /* #E2001A Leica red */
 cmp 0,d3
 bne 22f
 mov 58,a1                           /* crisp white at 0.0 EV */
22:
 mov (4,sp),a0
 call hud_fill_box,[d2,d3,a2,a3],28
 mov d3,d0
 call hud_fmt_ev,[],0
 mov (4,sp),a0
 mov 0x02380312,d0                   /* cx=786, y=568 (DIN 22) */
 mov 0x0100403e,d1                   /* Leica red */
 cmp 0,d3
 bne 23f
 mov 0x01003a38,d1                   /* white at 0.0 */
23:
 call hud_draw_str,[d2,d3,a2,a3],64
25:
 ret [d2,d3,a2,a3],48

/* ============================================================================
 * SCREEN 1A-R: STYLE 1 REAR LCD (`900 x 600`) CLASSIC LARGE-FONT RIGHT SIDEBAR
 *   Active when MF_CFG_HUD == 0 (`STD`). Toggle INFO / SCP `HUD` for 50px Dual-Pillar (`EXP+`)!
 *   Left Viewfinder (`x=0..795`, 100% clear) + Right 104px Sidebar (`x=796..899`, cx=848, idx 48).
 * ============================================================================ */
hud_paint_s1_lv_right:
 mov a0,(4,sp)                       /* rim_base */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 beq 2001f
 mov hud_s1_lv_right_rle,a1
 mov 900,d0
 call hud_unpack_rle,[d2,d3,a2,a3],32
 /* Centered AF bracket at (400, 300) drawn ONCE with base */
 mov (4,sp),a0
 mov 0x012c0190,d0
 mov 58,d1
 call hud_draw_af_box,[d2,d3,a2,a3],32
2001:

 /* 1. Mode letter [ M ] inside white badge at (825, 16) */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 2010f
 mov UI_SNAP,a0
 movbu (0,a0),d0
 mov HUD_PREV_SNAP,a1
 movbu (0,a1),d1
 cmp d1,d0
 beq 2011f
 mov (4,sp),a0
 mov 0x0010032b,d0                   /* clear (811, 16, 28, 24) */
 mov 0x0018001c,d1
 mov 58,a1
 call hud_fill_box,[d2,d3,a2,a3],28
2010:
 call hud_fmt_mode,[],0
 mov (4,sp),a0
 mov 0x00100339,d0                   /* cx=825, y=16 */
 mov 0x01004544,d1
 call hud_draw_str,[d2,d3,a2,a3],64
2011:

 /* 2. Dynamic Battery Bars (859..882, 21..26) + % (871, 32) */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 2012f
 mov UI_TELEM,a0
 movbu (0,a0),d0
 mov HUD_PREV_TELEM,a1
 movbu (0,a1),d1
 cmp d1,d0
 beq 2017f
2012:
 mov (4,sp),a0
 mov 0x0014035a,d0                   /* clear batt interior (858, 20, 26, 8) */
 mov 0x0008001a,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 mov (4,sp),a0
 mov 0x001f0356,d0                   /* clear % (854, 31, 42, 16) */
 mov 0x0010002a,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 mov UI_TELEM,a2
 movbu (0,a2),d2
 cmp 5,d2
 bcc 2013f
 mov 25,d0
 mulu d0,d2
2013:
 cmp 100,d2
 bls 2014f
 mov 100,d2
2014:
 mov 64,a1
 cmp 20,d2
 bcs 2015f
 mov 78,a1
 cmp 50,d2
 bcs 2015f
 mov 67,a1
2015:
 mov a1,(8,sp)
 cmp 1,d2
 bcs 2016f
 mov (4,sp),a0
 mov 0x0015035b,d0                   /* (859, 21, 6, 6) */
 mov 0x00060006,d1
 mov (8,sp),a1
 call hud_fill_box,[d2,d3,a2,a3],28
 cmp 35,d2
 bcs 2016f
 mov (4,sp),a0
 mov 0x00150363,d0                   /* (867, 21, 6, 6) */
 mov 0x00060006,d1
 mov (8,sp),a1
 call hud_fill_box,[d2,d3,a2,a3],28
 cmp 70,d2
 bcs 2016f
 mov (4,sp),a0
 mov 0x0015036b,d0                   /* (875, 21, 6, 6) */
 mov 0x00060006,d1
 mov (8,sp),a1
 call hud_fill_box,[d2,d3,a2,a3],28
2016:
 mov d2,d0
 mov UI_STR_BUF,a1
 call hud_fmt_uint,[],0
 mov '%',d0
 movbu d0,(0,a1)
 clr d0
 movbu d0,(1,a1)
 mov (4,sp),a0
 mov UI_STR_BUF,a1
 mov 0x00200367,d0                   /* cx=871, y=32 */
 mov 0x01023d3b,d1
 call hud_draw_str,[d2,d3,a2,a3],64
2017:

 /* 3. Red dot + Film short name at y=56 */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 2020f
 mov UI_SNAP,a0
 mov HUD_PREV_SNAP,a1
 movbu (10,a0),d0
 movbu (10,a1),d1
 cmp d1,d0
 bne 2019f
 movbu (19,a0),d0
 movbu (19,a1),d1
 cmp d1,d0
 beq 2021f
2019:
 mov (4,sp),a0
 mov 0x00360324,d0                   /* clear (804, 54, 90, 18) */
 mov 0x0012005a,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
2020:
 mov (4,sp),a0
 mov 0x003c032a,d0                   /* red dot (810, 60, 5x5) */
 mov 0x00050005,d1
 mov 64,a1
 mov (FB_OFF),d2
 cmp 0,d2
 beq 10f
 mov 53,a1
10:
 call hud_fill_box,[d2,d3,a2,a3],28
 mov 1,d0
 call hud_fmt_film_name,[],0
 mov (4,sp),a0
 mov 0x00380336,d0                   /* x=822, y=56 */
 mov 0x00023a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64
2021:

 /* 4. DRIVE (left x=824, y=82) + E-SND (right x=872, y=82) + Focal mm (cx=848, y=100) */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 2022f
 mov UI_SNAP,a0
 movbu (17,a0),d0
 mov HUD_PREV_SNAP,a1
 movbu (17,a1),d1
 cmp d1,d0
 bne 2022f
 mov HUD_MAT_PREV,a0
 mov (32,a0),d1
 mov (MF_CFG_ESND),d0
 cmp d1,d0
 bne 2022f
 mov UI_TELEM,a0
 movhu (4,a0),d0
 mov HUD_PREV_TELEM,a1
 movhu (4,a1),d1
 cmp d1,d0
 beq 2025f
2022:
 mov (4,sp),a0
 mov 0x00500322,d0                   /* clear (802, 80, 94, 36) */
 mov 0x0024005e,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 /* DRIVE */
 mov UI_SNAP,a2
 movbu (17,a2),d0
 mov 0x01023a38,d1
 btst 0x80,d0
 beq 2023f
 mov 0x01024e4e,d1
 mov hm_drv_sil,a1
 bra 2024f
2023:
 mov hm_drv_s,a1
 cmp 0,d0
 beq 2024f
 mov hm_drv_seqh,a1
2024:
 mov (4,sp),a0
 mov 0x00520338,d0                   /* cx=824, y=82 */
 call hud_draw_str,[d2,d3,a2,a3],64
 /* E-SND */
 mov (MF_CFG_ESND),d0
 mov HUD_MAT_PREV,a0
 mov d0,(32,a0)
 cmp 4,d0
 bcs 20241f
 clr d0
20241:
 mov d0,d2
 mov hm_esnd_strs,a0
 call lg_nth,[],0
 mov a0,a1
 mov 0x01023d3b,d1
 cmp 0,d2
 beq 20242f
 mov 0x01024e4e,d1
20242:
 mov (4,sp),a0
 mov 0x00520368,d0                   /* cx=872, y=82 */
 call hud_draw_str,[d2,d3,a2,a3],64
 /* Focal length (848, 100) */
 mov UI_TELEM,a2
 movhu (4,a2),d0
 mov UI_STR_BUF,a1
 cmp 0,d0
 bne 20243f
 mov '-',d1
 movbu d1,(0,a1)
 movbu d1,(1,a1)
 add 2,a1
 bra 20244f
20243:
 call hud_fmt_uint,[],0
20244:
 mov 'm',d1
 movbu d1,(0,a1)
 movbu d1,(1,a1)
 clr d1
 movbu d1,(2,a1)
 mov (4,sp),a0
 mov UI_STR_BUF,a1
 mov 0x00640350,d0                   /* cx=848, y=100 */
 mov 0x01023d3b,d1
 call hud_draw_str,[d2,d3,a2,a3],64
2025:

 /* 5. BIG APERTURE (f/2.8 at cx=848, y=144, DIN 22) */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 2030f
 mov UI_SNAP,a0
 movbu (2,a0),d0
 mov HUD_PREV_SNAP,a1
 movbu (2,a1),d1
 cmp d1,d0
 beq 2031f
 mov (4,sp),a0
 mov 0x008e0322,d0                   /* clear (802, 142, 94, 28) */
 mov 0x001c005e,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
2030:
 mov UI_SNAP,a2
 movbu (2,a2),d0
 mov 1,d1
 call hud_fmt_av,[d2,a2],12
 mov (4,sp),a0
 mov 0x00900350,d0                   /* cx=848, y=144 */
 mov 0x01003a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64
2031:

 /* 6. BIG SHUTTER (1/250 at cx=848, y=206, DIN 22) */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 2040f
 mov UI_SNAP,a0
 movbu (1,a0),d0
 mov HUD_PREV_SNAP,a1
 movbu (1,a1),d1
 cmp d1,d0
 beq 2041f
 mov (4,sp),a0
 mov 0x00cc0322,d0                   /* clear (802, 204, 94, 28) */
 mov 0x001c005e,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
2040:
 mov UI_SNAP,a2
 movbu (1,a2),d0
 clr d1
 call hud_fmt_tv,[d2,a2],12
 mov (4,sp),a0
 mov 0x00ce0350,d0                   /* cx=848, y=206 */
 mov 0x01003a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64
2041:

 /* 7. BIG ISO (AUTO / 1600 at cx=848, y=268, DIN 22) */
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
 mov 0x010a0322,d0                   /* clear (802, 266, 94, 28) */
 mov 0x001c005e,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
2050:
 mov UI_SNAP,a2
 movbu (3,a2),d0
 clr d1
 call hud_fmt_iso,[d2,a2],12
 mov (4,sp),a0
 mov 0x010c0350,d0                   /* cx=848, y=268 */
 mov 0x01003a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64
2051:

 /* 8. Vertical EV Ruler (y=366 center) + BIG DIN-22 EV readout */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 2060f
 mov UI_SNAP,a0
 movhu (4,a0),d0
 mov HUD_PREV_SNAP,a1
 movhu (4,a1),d1
 cmp d1,d0
 beq 2065f
 mov (4,sp),a0
 mov 0x01440326,d0                   /* clear (806, 324, 90, 88) */
 mov 0x0058005a,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 mov -18,d2
2058:
 mov 366,d0
 add d2,d0
 add d2,d0
 asl 16,d0
 or 812,d0
 mov 0x00010008,d1
 mov 53,a1
 mov (4,sp),a0
 call hud_fill_box,[d2,d3,a2,a3],28
 add 3,d2
 cmp 18,d2
 ble 2058b
2060:
 mov UI_SNAP,a2
 movhu (4,a2),d0
 exth d0
 mov d0,d3
 cmp -18,d0
 bge 2061f
 mov -18,d0
2061:
 cmp 18,d0
 ble 2062f
 mov 18,d0
2062:
 add d0,d0
 mov 366,d2
 sub d0,d2
 mov (4,sp),a0
 mov d2,d0
 asl 16,d0
 or 812,d0
 mov 0x0002000d,d1
 mov 64,a1
 cmp 0,d3
 bne 2063f
 mov 58,a1
2063:
 call hud_fill_box,[d2,d3,a2,a3],28
 mov d3,d0
 call hud_fmt_ev,[],0
 mov (4,sp),a0
 mov 0x01610360,d0                   /* cx=864, y=353 (DIN 22!) */
 mov 0x0100403e,d1
 cmp 0,d3
 bne 2064f
 mov 0x01003a38,d1
2064:
 call hud_draw_str,[d2,d3,a2,a3],64
2065:

 /* 9. Compact 2-column secondary status (y=432..498): AF/IS, WB/QUAL, RATIO/MTR */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 2070f
 mov UI_SNAP,a0
 mov HUD_PREV_SNAP,a1
 mov (12,a0),d0
 mov (12,a1),d1
 cmp d1,d0
 bne 2070f
 mov (16,a0),d0
 mov (16,a1),d1
 cmp d1,d0
 bne 2070f
 mov (20,a0),d0
 mov (20,a1),d1
 cmp d1,d0
 beq 2075f
2070:
 mov (4,sp),a0
 mov 0x01ae0322,d0                   /* clear (802, 430, 94, 78) */
 mov 0x004e005e,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
 /* Row 1: AF (824, 434) | IS (872, 434) */
 mov UI_SNAP,a2
 movbu (12,a2),d0
 cmp 5,d0
 bcs 2071f
 clr d0
2071:
 mov hm_af_strs,a0
 call lg_nth,[],0
 mov a0,a1
 mov (4,sp),a0
 mov 0x01b20338,d0
 mov 0x01023a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64
 mov UI_SNAP,a2
 movbu (16,a2),d0
 cmp 5,d0
 bcs 2072f
 clr d0
2072:
 mov hm_is_strs,a0
 call lg_nth,[],0
 mov a0,a1
 mov (4,sp),a0
 mov 0x01b20368,d0
 mov 0x01023a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64
 /* Row 2: WB (824, 460) | QUAL (872, 460) */
 mov UI_SNAP,a2
 movbu (14,a2),d0
 mov hm_wb_auto,a1
 cmp 0,d0
 beq 2073f
 mov hm_wb_5300,a1
 cmp 6,d0
 beq 2073f
 mov hm_wb_cwb,a1
2073:
 mov (4,sp),a0
 mov 0x01cc0338,d0
 mov 0x01023a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64
 mov UI_SNAP,a2
 movbu (20,a2),d0
 cmp 5,d0
 bcs 2074f
 clr d0
2074:
 mov hm_qual_strs,a0
 call lg_nth,[],0
 mov a0,a1
 mov (4,sp),a0
 mov 0x01cc0368,d0
 mov 0x01023a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64
 /* Row 3: RATIO (824, 486) | MTR (872, 486) */
 mov UI_SNAP,a2
 movbu (18,a2),d0
 cmp 9,d0
 bne 20741f
 mov hm_rat_34,a1
 bra 20743f
20741:
 cmp 1,d0
 bcs 20742f
 cmp 8,d0
 bcc 20742f
 add -1,d0
 bra 207421f
20742:
 clr d0
207421:
 mov hm_rat_strs,a0
 call lg_nth,[],0
 mov a0,a1
20743:
 mov (4,sp),a0
 mov 0x01e60338,d0
 mov 0x01023d3b,d1
 call hud_draw_str,[d2,d3,a2,a3],64
 mov UI_SNAP,a2
 movbu (13,a2),d0
 cmp 5,d0
 bcs 20744f
 clr d0
20744:
 mov hm_mtr_strs,a0
 call lg_nth,[],0
 mov a0,a1
 mov (4,sp),a0
 mov 0x01e60368,d0
 mov 0x01023d3b,d1
 call hud_draw_str,[d2,d3,a2,a3],64
2075:

 /* 10. Real SD Remaining Shots (860, 528) */
 mov (HUD_NEED_BASE),d0
 cmp 0,d0
 bne 2080f
 mov UI_SNAP,a0
 movhu (6,a0),d0
 mov HUD_PREV_SNAP,a1
 movhu (6,a1),d1
 cmp d1,d0
 beq 2081f
 mov (4,sp),a0
 mov 0x020c033e,d0                   /* clear (830, 524, 66, 20) */
 mov 0x00140042,d1
 mov 48,a1
 call hud_fill_box,[d2,d3,a2,a3],28
2080:
 mov UI_SNAP,a2
 movhu (6,a2),d0
 mov UI_STR_BUF,a1
 call hud_fmt_uint,[],0
 mov (4,sp),a0
 mov UI_STR_BUF,a1
 mov 0x0210035c,d0                   /* cx=860, y=528 */
 mov 0x01023a38,d1
 call hud_draw_str,[d2,d3,a2,a3],64
2081:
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
 * SCREEN 1B: CLASSIC 2x6 SUPER CONTROL PANEL (`900 x 600`)
 *   - Style 1 (`MF_CFG_THEME == 1`): Leica M11 Black-Red (`hud_s1_mat_rle`, `hud_pal_leica`)
 *   ZERO-FLICKER INVARIANT:
 *     - Unpacks base RLE ONLY when `HUD_NEED_BASE != 0` (opening SCP or switching theme).
 *     - Every subsequent frame compares each field individually against `HUD_PREV_SNAP` & `HUD_MAT_PREV`
 *       and ONLY repaints the exact field/tile/needle that actually changed!
 * ============================================================================ */
hud_paint_s1_mat:
 mov a0,(4,sp)                       /* (4,sp) = rim_base */
 mov hud_mat_pal_s1,a1
 mov a1,(8,sp)                       /* (8,sp) = theme color table ptr */
 mov (HUD_NEED_BASE),d0
 mov d0,(12,sp)                      /* (12,sp) = need_base (0 or 1) */
 cmp 0,d0
 beq 102f

 /* Full base RLE unpack ONCE on SCP entry / theme change */
 mov hud_s1_mat_rle,a1
 mov (4,sp),a0
 mov 900,d0
 call hud_unpack_rle,[d2,d3,a2,a3],32

 /* Static top-right "OM-3" label drawn ONCE */
 mov (8,sp),a2
 movhu (12,a2),d1                    /* ink_white */
 or 0x02020000,d1                    /* right, Micro 11 */
 mov hm_lbl_om3,a1
 mov (4,sp),a0
 mov 0x00160320,d0                   /* x=800, y=22 */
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
 mov 0x00120044,d0                   /* x=68, y=18 */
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
 mov 0x00160046,d0                   /* x=70, y=22 */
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
 mov 0x001200c2,d0                   /* x=194, y=18 */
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
 mov 0x001600c4,d0                   /* x=196, y=22 */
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
 mov 0x00480000,d0                   /* y=72 */
 or d2,d0
 mov 0x001e0004,d1                   /* 4 x 30 */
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
 /* Major tick: (tx-1, 76, 2x19) tick_maj + (tx-1, 98, 2x5) tick_min */
 mov (8,sp),a2
 movbu (7,a2),d0                     /* tick_maj */
 mov d0,a1
 mov (4,sp),a0
 mov (28,sp),d0
 add -1,d0
 or 0x004c0000,d0                    /* y=76 */
 mov 0x00130002,d1                   /* 2 x 19 */
 call hud_fill_box,[d2,d3,a2,a3],28
 mov (8,sp),a2
 movbu (8,a2),d0                     /* tick_min */
 mov d0,a1
 mov (4,sp),a0
 mov (28,sp),d0
 add -1,d0
 or 0x00620000,d0                    /* y=98 */
 mov 0x00050002,d1                   /* 2 x 5 */
 call hud_fill_box,[d2,d3,a2,a3],28
 bra 134f
132:
 /* Minor tick: (tx-1, 84, 2x11) tick_min */
 mov (8,sp),a2
 movbu (8,a2),d0                     /* tick_min */
 mov d0,a1
 mov (4,sp),a0
 mov (28,sp),d0
 add -1,d0
 or 0x00540000,d0                    /* y=84 */
 mov 0x000b0002,d1                   /* 2 x 11 */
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
 or 0x00480000,d0                    /* y0 = 72 */
 mov 0x001e0004,d1                   /* 4 x 30 px glowing needle */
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
 mov 0x00a40038,d0                   /* x=56, y=164 */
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
 mov 0x00aa006c,d0                   /* cx=108, y=170 */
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
 mov 0x00a400b8,d0                   /* x=184, y=164 */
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
 mov 0x00aa00fa,d0                   /* cx=250, y=170 */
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
 mov 0x00a40158,d0                   /* x=344, y=164 */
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
 mov 0x00aa01a2,d0                   /* cx=418, y=170 */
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
 mov 0x00a40206,d0                   /* x=518, y=164 */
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
 mov 0x00aa024e,d0                   /* cx=590, y=170 */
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
 mov 0x00a402ca,d0                   /* x=714, y=164 */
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
 mov 0x00aa0302,d0                   /* cx=770, y=170 */
 call hud_draw_str,[d2,d3,a2,a3],64
149:

 /* --- ZONE 3: Per-Tile Dirty Redraw across all 18 Tiles (3x6: 0..17) --- */
 mov (UI_MATRIX_CUR),d0
 cmp 18,d0
 bcs 150f
 clr d0
150:
 mov d0,(24,sp)                      /* (24,sp) = cur (0..17) */
 mov HUD_MAT_PREV,a0
 mov (0,a0),d1
 mov d1,(20,sp)                      /* (20,sp) = prev_cur (-1 or 0..17) */

 clr d2
hud_mat_tile_loop:
 mov d2,(16,sp)                      /* tile_idx 0..17 */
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
 movbu (3,a0),d0; movbu (3,a1),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
161:
 cmp 1,d2
 bne 162f
 movbu (14,a0),d0; movbu (14,a1),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
162:
 cmp 2,d2
 bne 163f
 movbu (12,a0),d0; movbu (12,a1),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
163:
 cmp 3,d2
 bne 164f
 movbu (22,a0),d0; movbu (22,a1),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
164:
 cmp 4,d2
 bne 165f
 movbu (17,a0),d0; movbu (17,a1),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
165:
 cmp 5,d2
 bne 166f
 movbu (16,a0),d0; movbu (16,a1),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
166:
 cmp 6,d2
 bne 167f
 movbu (13,a0),d0; movbu (13,a1),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
167:
 cmp 7,d2
 bne 168f
 movbu (20,a0),d0; movbu (20,a1),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
168:
 cmp 8,d2
 bne 169f
 movbu (18,a0),d0; movbu (18,a1),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
169:
 cmp 9,d2
 bne 170f
 movbu (21,a0),d0; movbu (21,a1),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
170:
 cmp 10,d2
 bne 171f
 mov (MF_CFG_ESND),d0; mov (32,a2),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
171:
 cmp 11,d2
 bne 172f
 movbu (10,a0),d0; movbu (10,a1),d1; cmp d1,d0; bne hud_mt_do_paint
 mov (FB_OFF),d0; mov (4,a2),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
172:
 cmp 12,d2
 bne 173f
 mov (MF_CFG_EVOL),d0; mov (36,a2),d1; cmp d1,d0; bne hud_mt_do_paint
 mov (MF_CFG_ESND),d0; mov (32,a2),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
173:
 cmp 13,d2
 bne 174f
 mov (MF_CFG_SPLIT),d0; mov (8,a2),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
174:
 cmp 14,d2
 bne 175f
 mov (MF_CFG_SHIFT),d0; mov (12,a2),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
175:
 cmp 15,d2
 bne 176f
 mov (MF_CFG_WIND),d0; mov (16,a2),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
176:
 cmp 16,d2
 bne 177f
 mov (MF_CFG_CARD),d0; mov (20,a2),d1; cmp d1,d0; bne hud_mt_do_paint; bra hud_mt_next
177:
 mov (MF_CFG_HUD),d0; mov (24,a2),d1; cmp d1,d0; beq hud_mt_next

hud_mt_do_paint:
 mov (16,sp),d2
 mov d2,d0
 mov 282,d1                          /* row 0: y=282 */
 cmp 6,d2
 bcs 20f
 add -6,d0
 mov 376,d1                          /* row 1: y=376 */
 cmp 12,d2
 bcs 20f
 add -6,d0
 mov 470,d1                          /* row 2: y=470 */
20:
 asl 1,d0
 mov hud_mat_col_x,a0
 movhu (d0,a0),d3                    /* tx0 */
 mov d3,(28,sp)                      /* tx0 */
 mov d1,(32,sp)                      /* ty0 */

 /* Draw tile background + border cleanly (focused vs normal, 128 x 82) */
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
 add 80,d0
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
 mov 0x004a0002,d1                   /* left 2 x 74 */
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
 mov 0x004a0002,d1                   /* right 2 x 74 */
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
 mov 0x004c007a,d1                   /* 122 x 76 interior */
 call hud_fill_box,[d2,d3,a2,a3],28
 bra 25f

22:
 /* NORMAL (UNFOCUSED) TILE: restore 1px outer border (tile_bdr) + clear old 2nd-px edge (tile_bg) */
 mov (12,sp),d0
 cmp 0,d0
 bne 25f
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
 add 81,d0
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
 mov 0x004a0001,d1                   /* left 1 x 74 */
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
 mov 0x004a0001,d1                   /* right 1 x 74 */
 call hud_fill_box,[d2,d3,a2,a3],28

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
 add 80,d0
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
 mov 0x004a0001,d1                   /* inner left 1 x 74 */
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
 mov 0x004a0001,d1                   /* inner right 1 x 74 */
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
 mov 0x004c007a,d1                   /* 122 x 76 interior */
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
 cmp 18,d2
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
 mov (MF_CFG_ESND),d0; mov d0,(32,a0)
 mov (MF_CFG_EVOL),d0; mov d0,(36,a0)

 ret [d2,d3,a2,a3],56

 .balign 4
/* Classic SCP palette (24 B):
 * +0 bar_bg, +1 card_bg, +2 ev_box_bg, +3 tile_bg, +4 tile_bdr, +5 foc_bg, +6 foc_bdr,
 * +7 tick_maj, +8 tick_min, +9 needle, +10 needle_hi, +11 big_font,
 * +12 ink_white(u16), +14 ink_amber(u16), +16 ink_muted(u16), +18 ink_hdr(u16), +20 ink_foc_hdr(u16), +22 canvas_bg, +23 pad */
hud_mat_pal_s1:
 .byte 48, 50, 51, 49, 79, 54, 64, 58, 79, 78, 64, 0
 .short 0x3a38, 0x4e4e, 0x3d3b, 0x4f4f, 0x4c4b
 .byte 48, 0
 .balign 2
hud_mat_col_x: .short 36, 176, 316, 456, 596, 736
 .balign 4
hm_lbl_om3:   .asciz "OM-3"
hm_tile_hdrs: .ascii "ISO\0WB\0AF\0FACE\0DRIVE\0IS\0METER\0QUAL\0RATIO\0FLASH\0E-SND\0FILM\0E-VOL\0SPLIT\0SHIFT\0WIND\0CARD\0HUD\0"

/* hud_paint_m11_tile: `call hud_paint_m11_tile,[d2,d3,a2,a3],40`
 *   d0 = tile_idx (0..17), d1 = tx0, d2 = ty0, a0 = theme_tab.
 *   Draws centered top micro-header (y0+12) + centered live value (y0+38). */
hud_paint_m11_tile:
 mov d0,(4,sp)                       /* tile_idx */
 mov d1,(8,sp)                       /* tx0 */
 mov d2,(12,sp)                      /* ty0 */
 mov a0,(20,sp)                      /* theme_tab */
 mov (FB_PAGES),a0
 add FB_RIM_OFFSET,a0
 mov a0,(16,sp)                      /* rim_base */

 /* 1. Centered micro-header (tx0 + 64, ty0 + 12) */
 mov hm_tile_hdrs,a0
 call lg_nth,[],0
 mov a0,a1                           /* header C-str */
 mov (12,sp),d0
 add 12,d0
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

 /* 2. Resolve live value string (a1) for tile 0..17 */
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
 cmp 11,d0
 beq hmt_11
 cmp 12,d0
 beq hmt_12
 cmp 13,d0
 beq hmt_13
 cmp 14,d0
 beq hmt_14
 cmp 15,d0
 beq hmt_15
 cmp 16,d0
 beq hmt_16
 bra hmt_17

hmt_0: /* ISO (sid=6, UI_SNAP[3]) */
 movbu (3,a2),d0
 clr d1
 call hud_fmt_iso,[d2,a2],12
 bra hmt_draw_din

hmt_1: /* White Balance (1578) */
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

hmt_2: /* AF Mode (289) */
 movbu (12,a2),d0
 cmp 5,d0
 bcs 1f
 clr d0
1:
 mov hm_af_strs,a0
 call lg_nth,[],0
 mov a0,a1
 bra hmt_draw_din

hmt_3: /* Face/Eye Priority (1712) */
 movbu (22,a2),d0
 cmp 5,d0
 bcs 1f
 clr d0
1:
 mov d0,d3
 mov hm_face_strs,a0
 call lg_nth,[],0
 mov a0,a1
 cmp 0,d3
 bne hmt_draw_amber
 bra hmt_draw_din

hmt_4: /* Drive (bit7=Silent 1222, low7=3265) */
 movbu (17,a2),d0
 btst 0x80,d0
 beq 1f
 and 0x7f,d0
 mov hm_drv_sil,a1
 cmp 0,d0
 beq hmt_draw_amber
 mov hm_drv_seql,a1
 bra hmt_draw_amber
1:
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
 beq hmt_draw_amber
 mov hm_drv_2s,a1
 cmp 5,d0
 beq hmt_draw_din
 mov hm_drv_12s,a1
 cmp 4,d0
 beq hmt_draw_din
 mov hm_drv_seqh,a1
 bra hmt_draw_din

hmt_5: /* Stabilizer (157) */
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

hmt_6: /* Metering (1) */
 movbu (13,a2),d0
 cmp 5,d0
 bcs 1f
 clr d0
1:
 mov hm_mtr_strs,a0
 call lg_nth,[],0
 mov a0,a1
 bra hmt_draw_din

hmt_7: /* Image Quality (861) */
 movbu (20,a2),d0
 cmp 5,d0
 bcs 1f
 clr d0
1:
 mov hm_qual_strs,a0
 call lg_nth,[],0
 mov a0,a1
 bra hmt_draw_din

hmt_8: /* Aspect Ratio (269) */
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

hmt_9: /* Flash Mode (17) */
 movbu (21,a2),d0
 cmp 5,d0
 bcs 1f
 clr d0
1:
 mov hm_flash_strs,a0
 call lg_nth,[],0
 mov a0,a1
 bra hmt_draw_din

hmt_10: /* Custom E-Shutter Sound (MF_CFG_ESND 0..3) */
 mov (MF_CFG_ESND),d0
 cmp 4,d0
 bcs 1f
 clr d0
1:
 mov d0,d3
 mov hm_esnd_strs,a0
 call lg_nth,[],0
 mov a0,a1
 cmp 0,d3
 bne hmt_draw_amber
 bra hmt_draw_din

hmt_11: /* Film Look (F01..F20 / STD / OFF) */
 mov (FB_OFF),d0
 cmp 0,d0
 beq 1f
 mov hm_s_off,a1
 bra hmt_draw_din
1:
 movbu (10,a2),d0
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
 div d2,d0
 mov mdr,d1
 add '0',d0
 movbu d0,(1,a1)
 add '0',d1
 movbu d1,(2,a1)
 clr d0
 movbu d0,(3,a1)
 mov UI_STR_BUF,a1
 bra hmt_draw_amber

hmt_12: /* Custom E-Shutter Volume (MF_CFG_EVOL 0..5 -> 1..6) */
 mov (MF_CFG_EVOL),d0
 cmp 6,d0
 bcs 1f
 mov 3,d0
1:
 mov hm_evol_strs,a0
 call lg_nth,[],0
 mov a0,a1
 mov (MF_CFG_ESND),d0
 cmp 0,d0
 bne hmt_draw_amber
 bra hmt_draw_din

hmt_13: /* Split-Prism Focus Assist (MF_CFG_SPLIT) */
 mov (MF_CFG_SPLIT),d0
 mov hm_s_off,a1
 cmp 0,d0
 beq hmt_draw_din
 mov hm_s_on,a1
 bra hmt_draw_amber

hmt_14: /* Multi-frame Shift (MF_CFG_SHIFT: 0=OFF, 1=XPAN, 2=APSC) */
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

hmt_15: /* Manual Film Wind Lock (MF_CFG_WIND) */
 mov (MF_CFG_WIND),d0
 mov hm_s_off,a1
 cmp 0,d0
 beq hmt_draw_din
 mov hm_s_lock,a1
 bra hmt_draw_amber

hmt_16: /* Cyber Card (MF_CFG_CARD: 0=OFF, 1..5=C1..C5) */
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

hmt_17: /* View HUD Density (MF_CFG_HUD: 0..3) */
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
 add 38,d0                           /* y0 + 38 */
 asl 16,d0
 mov (8,sp),d2
 add 64,d2                           /* cx = x0 + 64 */
 or d2,d0
 mov (16,sp),a0
 call hud_draw_str,[d2,d3,a2,a3],64
 ret [d2,d3,a2,a3],40

 .balign 4
hm_af_strs:    .ascii "S-AF\0C-AF\0MF\0S+MF\0TRK\0"
hm_mtr_strs:   .ascii "ESP\0CTR\0SPOT\0HI\0SHD\0"
hm_is_strs:    .ascii "OFF\0IS 1\0IS 2\0IS 3\0AUTO\0"
hm_qual_strs:  .ascii "LF\0LN\0RAW+F\0RAW+N\0RAW\0"
hm_flash_strs: .ascii "AUTO\0FILL\0OFF\0SLOW\0SLW2\0"
hm_face_strs:  .ascii "OFF\0FACE\0EYE-A\0EYE-R\0EYE-L\0"
hm_esnd_strs:  .ascii "OFF\0SND 1\0SND 2\0SND 3\0"
hm_evol_strs:  .ascii "VOL 1\0VOL 2\0VOL 3\0VOL 4\0VOL 5\0VOL 6\0"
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
