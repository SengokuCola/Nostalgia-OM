/* ============================================================================
 * OM-3 Display, VSC & HUD Hardware SDK (`ui_sdk.inc`)
 *
 * Centralizes all low-level VSC channel safety guards, display priority
 * arbitration, interlaced/progressive stride adaptation and dirty-rect state.
 *
 * Architectural Invariants enforced at this SDK boundary:
 *   1. Active-Channel Gate (`sdk_vsc_active_ch` / `sdk_vsc_ch_active`):
 *      Never touch a powered-off or clock-gated VSC channel (prevents EVF<->TFT
 *      bus-hang reboots).
 *   2. Unified Surface Priority (`sdk_surface_priority`):
 *      Priority 1: Darkroom (`A53_PROG`) / Shift (`S2_DNG_PROG`) / Windlock (`WL_NEED`)
 *                  -> Yield cleanly WITHOUT restoring stock OSD; keep full 900x600 IMG1.
 *      Priority 2: Non-shooting GUI (`LG_GUI != 0x0801`) or Stock Theme (`MF_CFG_THEME == 0`)
 *                  -> Restore stock OSD1 + both hardware palette banks immediately.
 *      Priority 3: Active Custom UI (Live View / EVF / Matrix / Film Back).
 *   3. Progressive & Interlaced Stride Abstraction (`sdk_vsc_row_pitch`):
 *      Accepts any valid 8-aligned VSC `OSD1_DMALD` (`48..256`), mapping both
 *      progressive TFT (`104 -> 1664 B`) and real-hardware interlaced EVF
 *      (`208 -> 3328 B = 2 x 1664 B`) onto a unified 600-row canvas layout.
 * ============================================================================ */

 .section .ext13,"ax"

/* ----------------------------------------------------------------------------
 * sdk_surface_priority: `call sdk_surface_priority,[],0` (leaf, clobbers d0)
 *   Returns d0:
 *     0 = YIELD (A53 Darkroom / Shift / Windlock owns IMG2+OSD; never restore stock OSD!)
 *     1 = LEAVE (Non-shooting GUI / Movie mode / Stock theme -> restore stock OSD)
 *     2 = ACTIVE (Custom HUD / Film Back may render & own OSD1)
 * ---------------------------------------------------------------------------- */
sdk_surface_priority:
 /* First check whether we are in Stills Shooting (UI_PSW == 2) and Live View (LG_GUI == 0x0801)
  * or active RecView (CC_REVIEW != 0 && LG_GUI == CC_REVIEW - 1).
  * Entering MENU / PLAYBACK / SCP MUST ALWAYS return 1 (LEAVE) so darkroom IMG2 & OSD mask
  * release cleanly while Cortex-A53 continues developing film in the background! */
 movbu (UI_PSW),d0
 cmp 2,d0
 bne 2f
 movhu (LG_GUI),d0
 cmp 0x0801,d0
 beq 10f
 /* Non-0x0801 GUI: only yield during active A53 RecView takeover (LG_GUI == CC_REVIEW - 1) */
 .ifdef OM3_A53_BENCH
 mov (A53_PROG),d1
 cmp 0,d1
 beq 2f
 mov (CC_REVIEW),d1
 cmp 0,d1
 beq 2f
 add -1,d1
 cmp d1,d0
 beq 1f
 .endif
 bra 2f
10:
 mov (WL_NEED),d0
 cmp 0,d0
 bne 1f
 .ifdef OM3_A53_BENCH
 mov (A53_PROG),d0
 cmp 0,d0
 bne 1f
 .endif
 .ifdef OM3_IS_CENTER_SHIFT
 mov (S2_DNG_PROG),d0
 cmp 0,d0
 bne 1f
 .endif
 mov (MF_CFG_THEME),d0
 cmp 0,d0
 bne 15f
 mov (FB_SLOT),d0
 cmp 0,d0
 bne 15f                             /* Standard Mode + Film Box open -> ACTIVE so ui_ht_fb_stock unpacks clean Film Box surround! */
 bra 2f                              /* Standard Mode + normal Live View -> LEAVE (pure stock UI!) */
15:
 mov 2,d0                            /* ACTIVE */
 ret [],0
1:
 clr d0                              /* YIELD (Priority 1 overlay owns display) */
 ret [],0
2:
 mov 1,d0                            /* LEAVE (restore stock OSD & release darkroom IMG2) */
 ret [],0

/* ----------------------------------------------------------------------------
 * sdk_vsc_active_ch: `call sdk_vsc_active_ch,[],0` (leaf, clobbers d0, d1)
 *   Unified active display channel detector:
 *     Returns d0 = 1 (EVF 0x9bb88000), 2 (Rear TFT 0x9bb90000), or 0 (transitioning).
 *   Hardware Ground Truth (verified on real OM-3 CADLOG):
 *     Inactive EVF keeps DMAEN=0x0F (OSD1 bit 0x04 stays 1!) while ONLY the active
 *     display has IMG1 through-image (bit 5 = 0x20) set (STFT=0x37 vs SEVF=0x0F).
 *     Therefore ALWAYS check IMG1 (0x20) FIRST; tie-break dual-0x20 via EYE_WORD;
 *     only fall back to DMAEN&7 + VIDEOAREA1 when neither has 0x20 (om-emu).
 * ---------------------------------------------------------------------------- */
sdk_vsc_active_ch:
 /* Hardware Ground Truth (verified on real OM-3 CADLOG + E147 disassembly):
  *   1. NEVER gate on CTRL3 (+0x08) bit 0 — E147 writes 0x0C00 / strobe values so bit 0 is 0 on real silicon!
  *   2. Inactive display may retain stale OSD1 DMAEN=0x0F while ONLY the active live display has IMG1 (0x20) set.
  *   3. EYE_WORD (0xa32c1c30) is a BYTE (1=TFT, 2=EVF; upper bytes hold 0x0300) — ALWAYS use movbu! */
 mov (0x9bb90060),d0                 /* TFT DMAEN */
 and 0x20,d0
 mov (0x9bb88060),d1                 /* EVF DMAEN */
 and 0x20,d1
 cmp 0,d0
 beq 1f
 cmp 0,d1
 bne 2f                              /* both have IMG1 -> tie-break via EYE_WORD byte */
8:
 mov 2,d0                            /* TFT */
 ret [],0
1:
 cmp 0,d1
 beq 3f                              /* neither has IMG1 -> fallback using EYE_WORD + active geometry */
9:
 mov 1,d0                            /* EVF */
 ret [],0
2:
 movbu (EYE_WORD),d0                 /* LOW BYTE: 1 = TFT, 2 = EVF */
 cmp 2,d0
 beq 9b
 bra 8b
3:
 /* Neither channel has IMG1 (0x20): MENU->LV transition or om-emu without IMG1.
  * Respect EYE_WORD strictly so TFT->EVF NEVER falls back to closing TFT (and vice versa). */
 movbu (EYE_WORD),d0
 cmp 2,d0
 beq 5f                              /* eye on EVF -> only accept EVF */
 cmp 1,d0
 beq 4f                              /* eye off EVF -> only accept TFT */
 /* EYE_WORD == 0 (om-emu cold start before first eye event): check TFT then EVF */
 mov (0x9bb90060),d0
 btst 7,d0
 beq 5f
 mov (0x9bb90420),d0
 exthu d0
 cmp 900,d0
 beq 8b
 bra 5f
4:
 mov (0x9bb90060),d0
 btst 7,d0
 beq 15f
 mov (0x9bb90420),d0
 exthu d0
 cmp 900,d0
 beq 8b
 bra 15f
5:
 mov (0x9bb88060),d0
 btst 7,d0
 beq 15f
 mov (0x9bb88420),d0
 exthu d0
 cmp 800,d0
 bcc 9b
15:
 clr d0                              /* transitioning / powered down */
 ret [],0

/* ----------------------------------------------------------------------------
 * sdk_vsc_row_pitch: `call sdk_vsc_row_pitch,[],0` (leaf, clobbers d0, d1, a0)
 *   Input:  d0 = channel (1=EVF, 2=TFT)
 *   Output: d0 = raw hardware 0x3b4 value (written to (-4, FB_RIM) for fb_rim_bind)
 *           d1 = effective progressive row pitch in bytes (1664 B for both 104 & 208!)
 * ---------------------------------------------------------------------------- */
sdk_vsc_row_pitch:
 asl 15,d0
 add 0x9bb80000,d0
 mov d0,a0
 mov (0x3b4,a0),d0
 cmp 48,d0
 bcs 1f
 cmp 256,d0
 bhi 1f
 btst 7,d0
 beq 2f
1:
 mov 104,d0                          /* safe fallback (1664 B) */
2:
 mov d0,d1
 cmp 128,d1
 bls 3f
 lsr 1,d1                            /* interlaced EVF double-row stride (e.g. 208 -> 104) */
3:
 asl 4,d1                            /* byte pitch */
 ret [],0

/* ----------------------------------------------------------------------------
 * sdk_snap_commit: `call sdk_snap_commit,[],0` (leaf, clobbers d0, d1, a0, a1)
 *   Snapshots UI_SNAP[0..23] -> HUD_PREV_SNAP[0..23] after a frame paint.
 * ---------------------------------------------------------------------------- */
sdk_snap_commit:
 mov UI_SNAP,a0
 mov HUD_PREV_SNAP,a1
 mov 6,d1
1:
 mov (a0),d0
 mov d0,(a1)
 inc4 a0
 inc4 a1
 add -1,d1
 bne 1b
 mov UI_TELEM,a0
 mov HUD_PREV_TELEM,a1
 mov (0,a0),d0
 mov d0,(0,a1)
 mov (4,a0),d0
 mov d0,(4,a1)
 ret [],0

/* ----------------------------------------------------------------------------
 * sdk_draw_s1_evf_ticks: `call sdk_draw_s1_evf_ticks,[d2,d3,a2,a3],28`
 *   Restores the 9 crisp `| · | · |` ticks inside Style 1 EVF linear EV meter
 *   (x=376..496, y=574..582) after dirty-rect clearing.
 *   Input: a0 = rim_base
 * ---------------------------------------------------------------------------- */
sdk_draw_s1_evf_ticks:
 mov a0,(4,sp)
 mov 376,d2                          /* x = 376 + 15*k (k = 0..8) */
 clr d3
1:
 mov d3,d0
 and 1,d0
 bne 2f
 /* Major tick (tall 10px at y=573) */
 mov 0x023d0000,d0
 or d2,d0
 mov 0x000a0001,d1
 mov 53,a1                           /* cool silver */
 bra 3f
2:
 /* Minor tick (short 4px at y=576) */
 mov 0x02400000,d0
 or d2,d0
 mov 0x00040001,d1
 mov 51,a1                           /* muted slate */
3:
 mov (4,sp),a0
 call hud_fill_box,[d2,d3,a2,a3],28
 add 15,d2
 inc d3
 cmp 9,d3
 bcs 1b
 ret [d2,d3,a2,a3],28

/* ----------------------------------------------------------------------------
 * sdk_darkroom_busy: `call sdk_darkroom_busy,[],0` (leaf, clobbers d0, d1)
 *   Returns d0 != 0 when A53 physical film developing (`A53_PROG | a53_job_ready`)
 *   or Shift Mode DNG stitching (`S2_DNG_PROG`) holds Pool-3 / SD write pipeline.
 * ---------------------------------------------------------------------------- */
sdk_darkroom_busy:
 clr d0
 .ifdef OM3_A53_BENCH
 mov (A53_PROG),d1
 or d1,d0
 mov (a53_job_ready+0x40000000),d1
 or d1,d0
 .endif
 .ifdef OM3_IS_CENTER_SHIFT
 mov (S2_DNG_PROG),d1
 or d1,d0
 .endif
 ret [],0

/* ----------------------------------------------------------------------------
 * sdk_overlay_active: `call sdk_overlay_active,[],0` (leaf, clobbers d0, d1)
 *   Returns d0 != 0 when any modal Live View overlay owns input (Custom SCP,
 *   Film Box, or armed Manual Film Wind Lock) so Touch Shutter must be blocked.
 * ---------------------------------------------------------------------------- */
sdk_overlay_active:
 mov (UI_MATRIX_OPEN),d0
 mov (FB_SLOT),d1
 or d1,d0
 cmp 0,d0
 bne 9f
 mov (MF_CFG_WIND),d1
 cmp 0,d1
 beq 9f
 mov (WL_NEED),d0
9:
 ret [],0

/* ----------------------------------------------------------------------------
 * sdk_touch_in_range: `call sdk_touch_in_range,[],0` (leaf, clobbers d0)
 *   Input:  d0 = Task 165 event ID
 *   Output: d0 = 1 if event is in Live View touch range `0x03000070..0x0300007f`, else 0.
 * ---------------------------------------------------------------------------- */
sdk_touch_in_range:
 add -0x03000070,d0
 cmp 15,d0
 bhi 1f
 mov 1,d0
 ret [],0
1:
 clr d0
 ret [],0

/* ----------------------------------------------------------------------------
 * sdk_dial_unpack: `call sdk_dial_unpack,[],0` (leaf, clobbers d0, d1)
 *   Input:  d0 = raw Task 165 event ID, a0 = event struct pointer (may be 0)
 *   Output: d0 = physical encoder ID (`0x1010002` rear / `0x1010003` front), or 0 if not a dial.
 *   Handles BOTH `0x1010002` and `0x1010005` grouped reports where *(u32*)(4, a0) carries the encoder ID.
 * ---------------------------------------------------------------------------- */
sdk_dial_unpack:
 cmp 0x1010003,d0
 beq 9f
 cmp 0x1010002,d0
 beq 1f
 cmp 0x1010005,d0
 bne 8f
1:
 cmp 0,a0
 beq 2f
 mov (4,a0),d1
 cmp 0x1010002,d1
 bcs 2f
 cmp 0x1010003,d1
 bhi 2f
 mov d1,d0
 ret [],0
2:
 cmp 0x1010002,d0
 beq 9f
8:
 clr d0
9:
 ret [],0

/* ----------------------------------------------------------------------------
 * sdk_filmbox_tick: `call sdk_filmbox_tick,[d2,d3,a2,a3],28`
 *   Decouples Film Box left-panel IMG2 rendering from the stock DISPLAY
 *   histogram callback (`fs_tick`): drives `fs_tick(1)` on Rear TFT (ch=2)
 *   whenever Film Box is open (`FB_SLOT != 0`) and IMG2 is not yet live or
 *   settled (first open, scroll queue pending, filter/date toggled, or stock
 *   disabled IMG2), and cleanly closes Film Box if the active channel moved
 *   to EVF (ch=1). No-op when IMG2 is already live and settled (zero conflict
 *   with DISPLAY histogram updates when histogram is on).
 *   Input: d0 = active VSC channel from `sdk_vsc_active_ch` (1=EVF, 2=TFT).
 * ---------------------------------------------------------------------------- */
sdk_filmbox_tick:
 mov (FB_SLOT),d1
 cmp 0,d1
 beq 9f
 cmp 1,d0
 bne 1f
 call fb_close,[d2,d3,a2,a3],24
 bra 9f
1:
 cmp 2,d0
 bne 9f
 mov (FS_BUSY),d0
 cmp 0,d0
 bne 9f
 /* Fast skip when IMG2 is already live on TFT, settled at phase 0, and queue is empty. */
 mov (FS_OWNER),d0
 cmp 1,d0
 bne 5f
 mov (FS_OWNER+4),d0
 cmp 2,d0
 bne 5f
 mov (0x9bb90060),d0
 and 0x10,d0
 beq 5f
 mov (FB_Q_WRITE),d0
 mov (FB_Q_READ),d2
 cmp d2,d0
 bne 5f
 mov (FB_OFF),d0
 or d1,d0
 mov (FB_PAINTED),d2
 cmp d2,d0
 beq 9f
5:
 mov 1,d0                            /* fs_tick(1) -> Rear TFT (ch=2) */
 call fs_tick,[d2,d3,a2,a3],48
9:
 ret [d2,d3,a2,a3],28
