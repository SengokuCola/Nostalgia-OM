/* Experimental visual screen, opt-in FOCUS.TXT, first half-press only.
 * DISPLAY histogram updates provide a conditional cadence, NOT a new timer.
 * Histogram stop and changed TH geometry release our layer before stock.
 * Only ordinary shooting GUI 0x0801 + physical stills mode. No AF claims.
 */
.section .hook_fs_image,"ax"
 jmp fs_commit_image_entry
 nop
 nop
 nop
.section .hook_fs_level,"ax"
 jmp fs_commit_level_entry
.section .hook_fs_tick,"ax"
 call fs_update_entry,[d2,d3,a2],48
.section .hook_fs_stop,"ax"
 call fs_stop_entry,[],4
.section .hook_fs_th,"ax"
 jmp fs_th_entry
 nop
 nop
 nop
/* The switch is initialized by section one. Only a card-ready shutter event
 * may arm it, after all ten native sections have been copied.
 * The early paths reproduce the original calls / displaced instructions. */
.section .ext1,"ax"
 .macro FS_ARMED dst, tmp
 mov (FS_ON),\tmp
 cmp 1,\tmp
 bne 1f
 mov (SEC_READY),\tmp
 and 32,\tmp
 beq 1f
 jmp \dst
1:
 .endm
fs_update_entry:
 mov (SEC_READY),d2
 and 32,d2
 beq 1f
 jmp fs_update_ready
1:
 jmp fs_stock_update
.section .ext13,"ax"
fs_update_ready:
 mov d0,(FB_DISPLAY_MASK)
 mov (FB_RETIRE),d2
 cmp 0,d2
 beq 9f
 mov d0,(4,sp)
 mov d1,(8,sp)
 mov a0,(12,sp)
 mov a1,(16,sp)
 call fb_retire_pages,[d2,d3,a2,a3],20
 mov (16,sp),a1
 mov (12,sp),a0
 mov (8,sp),d1
 mov (4,sp),d0
9:
 mov (FS_ON),d2
 cmp 1,d2
 bne 1f
 jmp fs_update
1:
 jmp fs_stock_update
.section .ext1,"ax"
fs_stop_entry:
 /* Stock stop immediately clears d1. The unarmed path retains the native
  * frame, return address and original caller's arguments. */
 mov (SEC_READY),d1
 and 32,d1
 beq 1f
 jmp fs_stop_ready
1:
 jmp fs_stock_stop
.section .ext13,"ax"
fs_stop_ready:
 mov (FS_ON),d1
 cmp 1,d1
 bne 1f
 jmp fs_stop_armed
1:
 jmp fs_stock_stop
.section .ext1,"ax"
fs_th_entry:
 mov (SEC_READY),d0
 and 32,d0
 beq fs_th_entry_stock
 jmp fs_th_entry_ready
fs_th_entry_stock:
 mov a0,a3
 mov 2,d0
 call fs_th_check,[d2,a2,a3],16
 jmp fs_th_resume
.section .ext13,"ax"
fs_th_entry_ready:
 mov (FS_ON),d0
 cmp 1,d0
 bne fs_th_entry_stock
 jmp fs_th
.section .ext1,"ax"
fs_commit_image_entry:
 FS_ARMED fs_commit_image,d2
 mov (4,sp),a0
 inc4 a0
 mov (a0),d2
 cmp 0,d2
 beq 1f
 jmp fs_native_image
1:
 jmp fs_native_skip
fs_commit_level_entry:
 mov (SEC_READY),d3
 and 32,d3
 beq fs_commit_level_entry_stock
 jmp fs_commit_level_entry_ready
fs_commit_level_entry_stock:
 mov (4,a3),a0
 and d0,d2
 jmp fs_native_level
.section .ext13,"ax"
fs_commit_level_entry_ready:
 mov (FS_ON),d3
 cmp 1,d3
 bne fs_commit_level_entry_stock
 jmp fs_commit_level
.section .ext1,"ax"
.balign 4
fs_on: .long 0                    /* reset with section one; shutter or explicit overlay */
.section .ext13,"ax"
 .macro FS_INC off
 mov (FS_D+\off),d0
 add 1,d0
 mov d0,(FS_D+\off)
 .endm
fs_update:
 mov d0,(4,sp)
 call fs_stock_update,[d2,d3,a2],48
 mov d0,(20,sp)
 mov d1,(24,sp)
 mov a0,(28,sp)
 mov a1,(32,sp)
 mov (FS_ON),d0
 cmp 1,d0
 bne 1f
 FS_INC 0
1:
 mov (4,sp),d0
 call fs_tick,[d2,d3,a2,a3],48
 mov (20,sp),d0
 mov (24,sp),d1
 mov (28,sp),a0
 mov (32,sp),a1
 ret [d2,d3,a2],48
fs_stop_armed:
 call fs_stop,[d2,d3,a2,a3],64
 ret [],4
fs_stop:
 mov d0,(4,sp)
 mov d1,(8,sp)
 mov a0,(12,sp)
 mov a1,(16,sp)
 mov (FS_ON),d0
 cmp 1,d0
 bne 1f
 FS_INC 8
 mov (CC_REVIEW),d0
 cmp 0,d0
 beq 1f
 call fs_gate,[],0
 cmp 1,d0
 beq fs_stop_native               /* histogram may stop after the review submit */
1:
 .ifdef OM3_A53_BENCH
 mov (A53_PROG),d0
 mov (a53_armed+0x40000000),d1
 or d1,d0
 cmp 0,d0
 beq 11f
 /* Keep darkroom OSD mask ONLY while still in shooting Live View or RecView!
  * If user pressed MENU / PLAYBACK (fs_gate() == 0), MUST call fs_clear so MENU renders normally! */
 call fs_gate,[],0
 cmp 1,d0
 beq fs_stop_native
11:
 .endif
 /* If stock merely restarted histogram while STILL in shooting Live View (fs_gate() == 1)
  * with a custom UI theme active, DO NOT clear HUD_ACTIVE_MODE (prevents 1-frame stock UI flash!). */
 call fs_gate,[],0
 cmp 1,d0
 bne 12f
 mov (MF_CFG_THEME),d0
 cmp 0,d0
 bne 13f
12:
 clr d0
 mov d0,(HUD_ACTIVE_MODE)
 mov d0,(HUD_PAINTED_KEY)
 mov d0,(HUD_BASE_ID)
 mov d0,(UI_MATRIX_OPEN)
13:
 call fs_clear,[d2,d3,a2,a3],24
fs_stop_native:
 mov (4,sp),d0
 mov (8,sp),d1
 mov (12,sp),a0
 mov (16,sp),a1
 call fs_stock_stop,[],4
 ret [d2,d3,a2,a3],64
fs_th: /* original TH frame [d2,d3,a2,a3],76 */
 mov (FS_ON),d0
 cmp 1,d0
 bne fs_th_original
 FS_INC 12
 mov a0,(4,sp)
 mov a1,(8,sp)
 mov d1,(12,sp)
 call fs_th_geometry,[d2,d3,a2,a3],32
 mov (4,sp),a0
 mov (8,sp),a1
 mov (12,sp),d1
 /* Process a private request through the same stock handler. Its documented
  * inputs include colour settings, source coordinates and the live bank.
  * SDK Invariant 3: Darkroom / Shift / Windlock ALWAYS get full 900x600 IMG1! */
 .ifdef OM3_A53_BENCH
 mov (A53_PROG),d0
 cmp 0,d0
 bne fs_th_original
 .endif
 .ifdef OM3_IS_CENTER_SHIFT
 mov (S2_DNG_PROG),d0
 cmp 0,d0
 bne fs_th_original
 .endif
 mov (WL_NEED),d0
 cmp 0,d0
 bne fs_th_original
 mov (FB_SLOT),d0
 cmp 0,d0
 bne 196f
 mov (MF_CFG_THEME),d0
 cmp 0,d0
 beq fs_th_original
 movbu (UI_PSW),d0
 cmp 2,d0
 bne fs_th_original
196:
 mov (a0),d0
 cmp 1,d0
 bne fs_th_original
 movhu (LG_GUI),d0
 cmp 0x0801,d0
 bne fs_th_original
 mov (16,a0),d0
 cmp 0,d0
 bne fs_th_original
 mov (12,a0),d0
 cmp 1,d0
 beq 198f                            /* Live View TH request (layer_format == 1) */
 cmp 0,d0
 bne fs_th_original
 /* Post-shot 1s RecView request (`rec_misc`, layer_format == 0): align to exact same custom HUD framing! */
 mov (FB_SLOT),d0
 cmp 0,d0
 bne fs_th_original
 bra 199f
198:
 mov (FB_SLOT),d0
 cmp 0,d0
 beq 199f
 mov (CC_REVIEW),d0
 cmp 0,d0
 bne fs_th_original
199:
 jmp fb_inset_request
fs_th_original:
 mov a0,a3
 mov 2,d0
 call fs_th_check,[d2,a2,a3],16
 jmp fs_th_resume

/* Changes to the displayed channel invalidate its overlay and in-flight
 * capture. Other requests still update their own diagnostic snapshot.
 * Same pixels sent to a different set of outputs are not a geometry change.
 * LOCK covers both the samples and the overlay owner. */
fs_th_geometry:
 mov a0,a2
 clr d0
 call LOCK,[d2],8
 mov d0,(8,sp)
 mov (a2),d2
 clr d3
 btst 1,d2
 beq fs_th_evf
 mov a2,a0
 mov FS_TH_SAMPLES,a1
 call fs_th_record,[d2,d3,a2,a3],20
 mov d0,d3
fs_th_evf:
 btst 2,d2
 beq fs_th_check_active
 mov a2,a0
 mov FS_TH_SAMPLES+44,a1
 call fs_th_record,[d2,d3,a2,a3],20
 asl 1,d0
 or d0,d3
fs_th_check_active:
 mov (FS_DEVICE),d0
 and d3,d0
 beq fs_th_unlock
 mov (FS_EPOCH),d0
 inc d0
 mov d0,(FS_EPOCH)
 call fs_release,[d2,d3,a2,a3],20
fs_th_unlock:
 mov (8,sp),d0
 call UNLOCK,[d2],8
 ret [d2,d3,a2,a3],32

fs_th_record: /* a0 = native request, a1 = per-device sample */
 mov a0,a2
 mov a1,a3
 mov 1,d3
 mov (a3),d0
 cmp 0,d0
 beq 1f
 clr d3
1:
 mov (a2),d0
 mov d0,(a3)
 inc4 a3
 mov fs_th_offsets,a0
 mov 10,d2
fs_th_compare:
 mov (a0),d0
 mov a2,a1
 add d0,a1
 mov (a1),d1
 cmp 68,d0
 bne 2f
 and 0xffff,d1
2:
 mov (a3),d0
 cmp d0,d1
 beq 3f
 mov 1,d3
3:
 mov d1,(a3)
 inc4 a0
 inc4 a3
 sub 1,d2
 bne fs_th_compare
 mov d3,d0
 ret [d2,d3,a2,a3],20
.balign 4
fs_th_offsets: .long 12,16,40,44,48,52,56,60,64,68

fs_arm: /* first card-ready half press; no DEBUG.TXT dependency */
 mov (FS_CHECKED),d0
 cmp 0,d0
 bne fs_arm_out
 call hl_ok,[a2],16
 cmp 0,d0
 bne fs_arm_out
 mov 1,d0
 mov d0,(FS_CHECKED)
 mov fs_path,a0
 mov lg_mr,a1
 call fopen,[],4
 cmp 0,a0
 beq fs_arm_ready                  /* FOCUS.TXT is purely optional: always arm FS_ON for overlays & progress bars */
 mov a0,a2
 clr d0
 movbu d0,(4,sp)
 mov sp,a0
 inc4 a0
 mov a2,a1
 mov 1,d0
 mov 1,d1
 call fread,[d2,d3,a2,a3],24
 mov a2,a0
 call fclose,[d2,a2,a3],16
 clr d0
 movbu (4,sp),d1
 cmp 82,d1                         /* 'R' -> start in Rangefinder Yellow Patch */
 beq 10f
 cmp 114,d1                        /* 'r' */
 beq 10f
 cmp 89,d1                         /* 'Y' */
 beq 10f
 mov 1,d0
 mov d0,(PD_LOCK_ARMED)
 clr d0
 mov d0,(FS_GREEN_TICKS)
 mov d0,(PD_LOCK_COOLDOWN)
 mov fs_phase_path,a0
 mov lg_mr,a1
 call fopen,[],4
 cmp 0,a0
 beq fs_arm_ready
 mov a0,a2
 clr d0
 movbu d0,(4,sp)
 mov sp,a0
 inc4 a0
 mov a2,a1
 mov 1,d0
 mov 1,d1
 call fread,[d2,d3,a2,a3],24
 mov a2,a0
 call fclose,[d2,a2,a3],16
 mov 1,d0
 movbu (4,sp),d1
 cmp 50,d1
 bne 1f
 mov 2,d0
1:
 mov d0,(PH_MODE)
fs_arm_ready:
 call mf_ld,[d2,d3,a2,a3],20
 mov 1,d0
 mov d0,(FS_ON)
 mov (MF_CFG_THEME),d0
 cmp 0,d0
 beq fs_arm_out
 call fb_pages_init,[d2,d3,a2,a3],24
 call ui_snap_update,[d2,d3,a2,a3],32
fs_arm_out:
 ret [d2,d3,a2,a3],24

fs_gate: /* leaf, no settings/getter calls from DISPLAY */
 mov (FS_ON),d0
 cmp 1,d0
 bne fs_gate_no
 movhu (LG_GUI),d1
 mov d1,(FS_D+56)
 movbu (UI_PSW),d0
 mov d0,(FS_D+60)
 cmp 2,d0
 bne fs_gate_mode
 movhu (LG_GUI),d0
 mov (CC_REVIEW),d1
 cmp 0,d1
 beq 1f
 add -1,d1
 cmp d1,d0
 beq fs_gate_ready
 clr d1
 mov d1,(CC_REVIEW)
1:
 cmp 0x0801,d0
 bne fs_gate_gui
fs_gate_ready:
 clr d0
 mov d0,(FS_D+16)
 mov 1,d0
 ret [],0
fs_gate_mode:
 mov 2,d0
 bra fs_gate_record
fs_gate_gui:
 mov 3,d0
fs_gate_record:
 mov d0,(FS_D+16)
fs_gate_no:
 clr d0
 ret [],0

fs_clear: /* epoch invalidates a tile being captured by another context */
 mov (FS_ON),d0
 cmp 1,d0
 bne fs_clear_out
 clr d0
 call LOCK,[d2],8
 mov d0,(4,sp)
 mov (FS_EPOCH),d0
 add 1,d0
 mov d0,(FS_EPOCH)
 call fs_release,[d2,d3,a2,a3],20
 mov (4,sp),d0
 call UNLOCK,[d2],8
fs_clear_out:
 ret [d2,d3,a2,a3],24
fs_release: /* caller holds LOCK; no source reads */
 mov (FS_OWNER),d0
 cmp 0,d0
 beq fs_release_out
 mov (FS_OWNER+4),d0
 mov FS_OWNER,a0
 mov 0,a1
 call overlay_native,[d2,d3,a2,a3],40
fs_release_out:
 mov (HUD_ACTIVE_MODE),d0
 mov (FB_SLOT),d1
 or d1,d0
 cmp 0,d0
 bne 1f
 call fb_osd_restore,[d2,d3],12
1:
 ret [d2,d3,a2,a3],20

 .ifdef OM3_A53_BENCH
 .set A53_HD_PAIR,    0x280000
 .set A53_HD_STEPS,   11
 .set A53_HD_SIZE,    (A53_HD_STEPS+1)*A53_HD_PAIR
 .set A53_HD_EVF,     0x100000     /* panel_preview.h: rear at +0, EVF at +1 MiB */
/* d1 = paired TFT address for the next publication, or zero for the
 * legacy animation. Pair 0 is the final still. Only advance after a
 * successful IMG2 submission, never on an aborted or gated tick. */
fs_print_pair:
 mov (A53_HD_BASE),d1
 cmp 0,d1
 beq 3f
 mov (A53_PREV_STAGE),d0
 cmp 2,d0
 bne 2f
 mov (A53_SWEEP),d0
 cmp 16,d0
 bcc 3f
 mov (A53_HD_SEQ),d1
 cmp 1,d1
 bne 2f
 cmp A53_HD_STEPS,d0
 bcc 1f
 inc d0
 mov A53_HD_PAIR,d1
 mulu d1,d0
 mov (A53_HD_BASE),d1
 add d0,d1
 ret [],0
1:
 mov (A53_HD_BASE),d1
 ret [],0
2:
 clr d1
3:
 ret [],0

/* The rear through-image may restart before the first histogram callback.
 * On that gap only, present the completed EVF page on the live 900x600 TFT.
 * Reuse the animation page or select its immutable native TFT counterpart.
 * DISPLAY owns FS_REQ while busy. Otherwise LOCK protects it and FS_OWNER. */
fs_darkroom_return:
 clr d0
 call LOCK,[d2],8
 mov d0,(4,sp)
 mov (FS_BUSY),d0
 mov (FB_RETIRE),d1
 or d1,d0
 mov (FB_SLOT),d1
 or d1,d0
 bne .Ldr_out
 mov (FS_LV_CARD),d0
 cmp 2,d0
 bne .Ldr_out
 mov (A53_PROG),d0
 cmp 0,d0
 beq .Ldr_out
 mov (A53_EVF_PAGE),d2
 cmp 0,d2
 beq .Ldr_out
 mov (A53_HD_BASE),d0
 cmp 0,d0
 beq .Ldr_anim
 cmp d0,d2
 bcs .Ldr_anim
 add A53_HD_SIZE,d0
 cmp d0,d2
 bcc .Ldr_anim
 sub A53_HD_EVF,d2                 /* preserve the displayed step, even mid-sweep */
 bra 1f
.Ldr_anim:
 mov (FB_FRONT_PAGE),d0
 cmp d2,d0
 bne .Ldr_out
 mov (FB_PAGES),d0
 cmp 0,d0
 beq .Ldr_out
 cmp d2,d0
 beq 1f
 mov (FB_PAGE2),d0
 cmp d2,d0
 bne .Ldr_out
1:
 call fs_gate,[],0
 cmp 1,d0
 bne .Ldr_out
 mov (0x9bb88060),d0
 btst 32,d0
 bne .Ldr_out
 mov (0x9bb90060),d0
 and 0x30,d0
 cmp 0x20,d0                      /* live IMG1, no stock IMG2 */
 bne .Ldr_out
 mov (0x9bb90420),d0
 exthu d0
 cmp 900,d0
 bne .Ldr_out
 mov (0x9bb90424),d0
 exthu d0
 cmp 600,d0
 bne .Ldr_out
 mov (FS_OWNER),d0
 cmp 0,d0
 beq 2f
 mov (FS_OWNER+4),d0
 cmp 1,d0
 bne .Ldr_out
 call fs_release,[d2,d3,a2,a3],20
2:
 /* Keep the current TFT origin, never the previous EVF field geometry. */
 lsr 4,d2
 mov d2,(FS_REQ)
 mov FB_PITCH/16,d0
 mov d0,(FS_REQ+4)
 mov d0,(FS_REQ+8)
 clr d0
 mov d0,(FS_REQ+12)
 mov d0,(FS_REQ+32)
 mov d0,(FS_REQ+40)
 mov d0,(FS_REQ+44)
 mov (0x9bb90420),d0
 and 0xffff0000,d0
 add 50*65536+800,d0
 mov d0,(FS_REQ+16)
 mov (0x9bb90424),d0
 mov d0,(FS_REQ+20)
 mov (A53_HD_BASE),d0
 cmp 0,d0
 beq .Ldr_scale
 lsr 4,d0
 mov d2,d1
 sub d0,d1
 cmp A53_HD_SIZE/16,d1
 bcc .Ldr_scale
 mov 1664/16,d0
 mov d0,(FS_REQ+4)
 mov d0,(FS_REQ+8)
 clr d0
 mov d0,(FS_REQ+24)
 mov 4096,d0
 mov d0,(FS_REQ+28)
 mov d0,(FS_REQ+36)
 bra .Ldr_present
.Ldr_scale:
 mov 0x11,d0
 mov d0,(FS_REQ+24)
 mov 319*4096/799,d0
 mov d0,(FS_REQ+28)
 mov 239*4096/599,d0
 mov d0,(FS_REQ+36)
.Ldr_present:
 mov 0x100,d0
 mov d0,(FS_REQ+48)
 mov 2,d0
 mov FS_OWNER,a0
 mov FS_REQ,a1
 call overlay_native,[d2,d3,a2,a3],40
 cmp 0,d0
 bne .Ldr_out
 clr d0
 mov d0,(A53_EVF_PAGE)
 mov 2,d0
 call fb_osd_hide,[d2,d3],12
.Ldr_out:
 mov (4,sp),d0
 call UNLOCK,[d2],8
 ret [d2,d3,a2,a3],24
 .endif

fs_tick:
 .ifdef OM3_AIRDROP
 mov (AD_RUNNING_UC),d1
 cmp 0,d1
 bne fs_tick_out
 .endif
 mov d0,(FB_DISPLAY_MASK)
 mov d0,(4,sp)
 cmp 2,d0
 bne 9f
 mov (FB_SLOT),d1
 cmp 0,d1
 beq 9f
 call fb_close,[d2,d3,a2,a3],24
9:
 mov (FS_ON),d0
 cmp 1,d0
 bne fs_tick_out
 FS_INC 4
 mov (4,sp),d0
 mov d0,(FS_D+20)
 call fs_gate,[],0
 cmp 1,d0
 bne fs_leave_shooting
 mov (FB_OPEN_GUI),d0
 cmp 0,d0
 beq 2f
 clr d0
 mov d0,(FB_OPEN_GUI)
2:
 mov (CC_REVIEW),d0
 cmp 0,d0
 bne 1f
 .ifdef OM3_IS_CENTER_SHIFT
 mov (S2_DNG_PROG),d0
 cmp 0,d0
 bne 1f                            /* V17.3: show progress bar immediately without waiting for FS_BLACKOUT */
 .endif
 .ifdef OM3_A53_BENCH
 mov (A53_PROG),d0
 cmp 0,d0
 bne 1f                            /* A53 Film: show progress bar immediately without waiting for FS_BLACKOUT */
 .endif
 mov (FS_BLACKOUT),d0
 cmp 0,d0
 ble 1f
 add -1,d0
 mov d0,(FS_BLACKOUT)
 bra fs_tick_clear
1:
 mov (4,sp),d0
 cmp 1,d0
 beq fs_tft
 cmp 2,d0
 bne fs_tick_clear
 mov 1,d0
 bra fs_channel
fs_tft:
 mov 2,d0
fs_channel:
 mov d0,(4,sp)
 mov d0,(FS_D+24)
 /* A histogram callback may outlive the display that requested it. Drop the
  * entire tick before reading geometry or sampling pixels on the old panel. */
 call sdk_vsc_active_ch,[],0
 mov (4,sp),d1
 cmp d1,d0
 bne fs_tick_out
 call ui_hud_tick,[d2,d3,a2,a3],36
 /* The GUI can leave live view while a custom frame is being drawn. */
 call fs_gate,[],0
 cmp 1,d0
 bne fs_leave_shooting
 call sdk_vsc_active_ch,[],0
 mov (4,sp),d1
 cmp d1,d0
 bne fs_tick_out
 clr d0
 call LOCK,[d2],8
 mov d0,(20,sp)
 mov (FS_BUSY),d0
 cmp 0,d0
 bne fs_busy_skip
 mov 1,d0
 mov d0,(FS_BUSY)
 mov (FB_SLOT),d0
 mov (WL_NEED),d1
 or d1,d0
 .ifdef OM3_IS_CENTER_SHIFT
 mov (S2_DNG_PROG),d1
 or d1,d0                          /* V18.0: use hardware-proven FS_LV_CARD=2 (FB_PAGES YUV422)! */
 .endif
 .ifdef OM3_A53_BENCH
 mov (A53_PROG),d1
 or d1,d0
 .endif
 cmp 0,d0
 beq 99f
 mov 2,d0
 bra 100f
99:
 clr d0
 mov (MF_CFG_CARD),d1
 cmp 0,d1
 beq 100f
 mov (MF_CFG_PREV),d1
 cmp 0,d1
 beq 100f
 mov (CC_BUF_UC),d1
 cmp 0,d1
 beq 100f
 mov 1,d0
100:
 mov (FS_LV_CARD),d1
 cmp d1,d0
 beq fs_mode_ready
 mov d0,(FS_LV_CARD)
 clr d1
 mov d1,(FB_PAINTED)
 mov d1,(FB_MIRRORED)
 mov d1,(FB_FINE)
 mov d1,(FB_CACHE)
 mov d1,(FB_CACHE+12)
 mov d1,(CC_PAINTED)
 call fs_release,[d2,d3,a2,a3],20
fs_mode_ready:
 mov (4,sp),d0
 xor 3,d0
 mov d0,(FS_DEVICE)
 mov (FS_EPOCH),d0
 mov d0,(8,sp)
 mov (FS_OWNER),d0
 cmp 0,d0
 beq fs_claimed
 mov (FS_OWNER+4),d0
 mov (4,sp),d1
 cmp d1,d0
 beq fs_claimed
 call fs_release,[d2,d3,a2,a3],20
fs_claimed:
 clr d0
 mov d0,(PH_SEEN)
 movbu d0,(FS_MEASURED)
 mov 1,d0                         /* default trace outcome: rejected/held EVF frame */
 mov d0,(28,sp)
 mov (4,sp),d0
 clr d1
 call fs_diag_active,[d2,d3,a2,a3],20
 mov (20,sp),d0
 call UNLOCK,[d2],8
 FS_INC 40
 mov (4,sp),d0
 call fs_diag_capture,[d2,d3,a2,a3],20
 /* Focus and card share their original scratch tiles. Picker has its own pair. */
 mov (FS_LV_CARD),d0
 cmp 2,d0
 beq fs_capture_geometry
 mov FS_SRC,d0
 call fs_address_in_use,[],0
 cmp 0,d0
 bne fs_failed
 mov FS_MAP,d0
 call fs_address_in_use,[],0
 cmp 0,d0
 bne fs_failed
fs_capture_geometry:
 mov (FS_LV_CARD),d0
 cmp 2,d0
 bne 1f
 .ifdef OM3_A53_BENCH
 mov (A53_PROG),d0
 cmp 0,d0
 beq 10f
 /* Exact 4:3 darkroom developing canvas (800x600 centered on 900x600 3:2 LCD -> ZERO stretching!) */
 mov (4,sp),d0
 asl 15,d0
 add 0x9bb80000,d0
 mov d0,a0
 mov (0x420,a0),d2                  /* panel_w (900 on LCD, 1024 on EVF) */
 exthu d2
 mov (0x424,a0),d1                  /* panel_h (600 on LCD, 768 on EVF) */
 exthu d1
 mov (4,sp),d0
 call cap_scan,[],0
 cmp 1,d0
 bhi fs_failed
 mov d0,(12,sp)
 asl d0,d1                          /* use the complete frame for 4:3 geometry */
 mov d1,(FS_LV_H)
 mov d1,d0
 asl2 d0                            /* panel_h * 4 */
 clr d3
 mov d3,mdr
 mov 3,d3
 divu d3,d0                         /* target_w = (panel_h * 4) / 3 (800 on LCD, 1024 on EVF) */
 and -2,d0                          /* keep even pixel width */
 clr d3                             /* x0 = 0 */
 cmp d0,d2
 bls 101f                           /* panel_w <= target_w -> full width */
 mov d2,d3
 sub d0,d3
 lsr 1,d3                           /* x0 = (panel_w - target_w) / 2 (50 on 900x600 LCD!) */
 and -2,d3
 mov d0,d2
101:
 mov d2,(FS_LV_W)
 mov (12,sp),d0
 asl 15,d0
 or d0,d3
 mov d3,(12,sp)                     /* bit 15 = EVF field, low 15 bits = x0 */
 jmp fs_captured_tile
10:
 .endif
 .ifdef OM3_IS_CENTER_SHIFT
 mov (S2_DNG_PROG),d0
 cmp 0,d0
 beq 105f
 /* V18.0: compact 240x36 YUV422 floating bar at lower-left ABOVE bottom OSD (x=24, y=282+140=422..458!) */
 mov 240,d0
 mov d0,(FS_LV_W)
 mov 36,d0
 mov d0,(FS_LV_H)
 mov 0x008c0018,d0                 /* (140 << 16) + 24 -> centered_y(282)+140 = 422, well above y=520 OSD! */
 mov d0,(12,sp)
 jmp fs_captured_tile
105:
 .endif
 /* The sidebar has no sensor-pixel dependency. TFT progressive, 1:1. */
 mov FB_WIDTH,d0
 mov d0,(FS_LV_W)
 mov 600,d0
 mov d0,(FS_LV_H)
 clr d0
 mov d0,(12,sp)
 jmp fs_captured_tile
1:
 mov (4,sp),d0
 mov FS_SRC,a0
 call capture_native,[d2,d3,a2,a3],160
 mov (FS_D+28),d2
 mov d0,(FS_LAST)
 mov d0,(FS_D+28)
 mov d1,(FS_D+32)
 cmp 0,d0
 beq fs_captured
 mov (4,sp),d0
 cmp 1,d0
 bne fs_failed
 /* Discard a torn tile. One isolated EVF source swap can leave the preceding
  * tile in place. Repeated misses and mode/geometry changes release it. */
 cmp 14,d1
 beq fs_address_miss
 cmp 13,d1
 bne fs_failed
 mov (FS_EV_MISS+4),d0
 inc d0
 mov d0,(FS_EV_MISS+4)
 bra fs_failed
fs_address_miss:
 mov (FS_EV_MISS),d0
 inc d0
 mov d0,(FS_EV_MISS)
 cmp 0,d2
 bne fs_failed
 clr d0
 call LOCK,[d2],8
 mov d0,(20,sp)
 mov (FS_OWNER),d0
 cmp 1,d0
 bne fs_publish_skip
 mov (FS_OWNER+8),d0
 and 1,d0
 beq fs_release_miss
 mov (8,sp),d1
 mov (FS_EPOCH),d0
 cmp d1,d0
 bne fs_release_miss
 call fs_gate,[],0
 cmp 1,d0
 bne fs_release_miss
 mov (FS_EV_MISS+8),d0
 inc d0
 mov d0,(FS_EV_MISS+8)
 bra fs_publish_skip
fs_release_miss:
 call fs_release,[d2,d3,a2,a3],20
 bra fs_publish_skip
fs_captured:
 mov d0,(FS_D+32)                 /* success d1 is centre, not a rejection reason */
 mov d1,(12,sp)
 btst 0x4000,d1
 beq fs_captured_tile
 and 0xffffbfff,d1
 mov d1,(12,sp)
 mov (FS_EV_LATCHED),d0
 inc d0
 mov d0,(FS_EV_LATCHED)
fs_captured_tile:
 mov (FS_LV_CARD),d0
 cmp 1,d0
 beq fs_card_tile
 cmp 2,d0
 bne fs_small_buffers
 mov (FB_PAGES),d3
 cmp 0,d3
 beq fs_failed
 clr d0
 mov d0,(16,sp)
 mov (FB_SLOT),d2
 cmp 0,d2
 bne 640f
 .ifdef OM3_A53_BENCH
 mov (A53_PROG),d0
 cmp 0,d0
 beq 636f
 /* Only the developer bath and legacy engines use film-box pages.
  * The slit and the final still share the same native geometry.
  * (16,sp) is normally a 0/1 flip index. A larger value is a read-only
  * plane's pitch in 16-byte units, never a film-box bank index. */
 call fs_print_pair,[],0
 cmp 0,d1
 beq .Ldr_draw
 mov (4,sp),d0
 cmp 1,d0
 beq .Ldr_evf
 cmp 2,d0
 bne .Ldr_draw
 mov (FS_LV_W),d0
 cmp 800,d0
 bne .Ldr_draw
 mov (FS_LV_H),d0
 cmp 600,d0
 bne .Ldr_draw
 mov 1664/16,d0
 bra .Ldr_native
.Ldr_evf:
 mov (FS_LV_W),d0
 cmp 1024,d0
 bne .Ldr_draw
 mov (FS_LV_H),d0
 cmp 768,d0
 bne .Ldr_draw
 add A53_HD_EVF,d1
 mov 2048/16,d0
.Ldr_native:
 mov d1,(24,sp)
 mov d0,(16,sp)
 jmp fs_mapped
.Ldr_draw:
 mov (FB_FRONT_PAGE),d0
 cmp d3,d0
 bne 635f
 mov (FB_PAGE2),d3
635:
 mov d3,d0
 call fs_address_in_use,[],0
 cmp 0,d0
 bne fs_wait_picker
 mov d3,(24,sp)
 mov d3,a1
 clr d0
 mov d0,(FB_CACHE)
 mov d0,(FB_CACHE+12)               /* invalidate Filmbox page cache overwritten by 320x240 darkroom preview! */
 mov (A53_PROG),d0
 call a53_prog_draw,[d2,d3,a2,a3],96
 jmp fs_mapped
636:
 .endif
 .ifdef OM3_IS_CENTER_SHIFT
 mov (S2_DNG_PROG),d0
 cmp 0,d0
 beq 637f
 /* V18.0: Shift Mode DNG stitch/write progress bar on proven double-buffered FB_PAGES */
 mov (FB_FRONT_PAGE),d0
 cmp d3,d0
 bne 638f
 mov (FB_PAGE2),d3
638:
 mov d3,d0
 call fs_address_in_use,[],0
 cmp 0,d0
 bne fs_wait_picker
 mov d3,(24,sp)
 mov d3,a1
 mov (S2_DNG_PROG),d0
 call s2_prog_draw_yuv,[d2,d3,a2,a3],32
 jmp fs_mapped
637:
 .endif
 mov (WL_NEED),d0
 cmp 0,d0
 beq fs_failed
 /* Wind-lock full-screen black + "请过片" overlay */
 mov (FB_FRONT_PAGE),d0
 cmp d3,d0
 bne 639f
 mov (FB_PAGE2),d3
639:
 mov d3,d0
 call fs_address_in_use,[],0
 cmp 0,d0
 bne fs_wait_picker
 mov d3,(24,sp)
 mov d3,a1
 mov (WL_TICKS),d0
 call wl_draw,[d2,d3,a2,a3],32
 jmp fs_mapped
640:
 cmp 1,d2
 bcs fs_failed
 cmp NF,d2
 bhi fs_failed
 clr d0
 call LOCK,[d2],8
 mov d0,(20,sp)
 mov (FB_Q_REV),d1
 mov d1,(FB_RENDER_REV)
 mov (FB_OFF),d0
 or d0,d2
 mov d2,(FB_TARGET)
 clr d0
 mov d0,(FB_Q_ACTIVE)
 mov (FB_Q_WRITE),d0
 mov (FB_Q_READ),d1
 sub d1,d0
 beq 8f
 mov 1,d2
 mov d2,(FB_Q_ACTIVE)
 and 1023,d1
 mov fb_queue_slots+0x40000000,a0
 add d1,a0
 movbu (a0),d2
 mov d2,d1
 and 31,d2
 mov d2,(FB_TARGET)
 btst 128,d1
 mov 1,d1
 beq 7f
 mov 5,d1
7:
 inc d1                         /* first published pose already shows travel */
 cmp 1,d0
 beq 6f
 inc d1
6:
 asl 6,d1
 or d2,d1
 mov d1,d0
 bra 9f
8:
 mov (FB_PAINTED),d0
 call fb_next_page,[],0
9:
 mov d0,(FB_NEXT_KEY)
 mov d0,d2
 mov (20,sp),d0
 call UNLOCK,[d2],8
 /* Always paint the other page. EVF can temporarily report no active
  * reader during a field change while the preceding page is still queued. */
 mov (FB_FRONT_PAGE),d0
 cmp d3,d0
 bne 1f
 mov (FB_PAGE2),d3
1:
 mov d3,d0
 call fs_address_in_use,[],0
 cmp 0,d0
 bne fs_wait_picker
 mov d3,(24,sp)
 mov (USCLK),d0
 mov d0,(FB_PAINT_START)
 .ifdef OM3_A53_BENCH
 /* Snapshot the hint into the cache key. A toggle during a draw will
  * invalidate that page on reuse without racing DISPLAY's cache writes. */
 mov d2,d0
 and 31,d0
 call fb_date_state,[],0
 asl FB_DATE_SHIFT,d0
 or d0,d2
 .endif
 mov FB_CACHE,a2
 mov (FB_PAGES),d0
 cmp d0,d3
 beq 1f
 add 12,a2
1:
 mov (4,a2),d0
 mov (FB_VIEW_W),d1
 cmp d1,d0
 bne 6f
 mov (8,a2),d0
 mov (FB_VIEW_H),d1
 cmp d1,d0
 bne 6f
 mov (a2),d1
 cmp d2,d1
 beq 3f
 bra 7f
6:
 clr d1
 mov d1,(FB_MIRRORED)
 mov d1,(FB_FINE)
7:
 mov d3,a1
 mov d2,d0
 call fb_draw,[d2,d3,a2,a3],40
 mov d2,(a2)
 mov (FB_VIEW_W),d0
 mov d0,(4,a2)
 mov (FB_VIEW_H),d0
 mov d0,(8,a2)
3:
 mov (USCLK),d0
 mov d0,(FB_COPY_START)
 mov (FB_PAINT_START),d1
 sub d0,d1
 and 0x7fffffff,d1
 mov d1,(FB_PAINT_US)
 clr d0
 mov d0,(FB_COPY_US)
 jmp fs_mapped
fs_wait_picker:
 clr d0
 call LOCK,[d2],8
 mov d0,(20,sp)
 jmp fs_hold_done
fs_small_buffers:
 mov (FS_FLIP),d0
 cmp 0,d0
 beq fs_try_one
 clr d0
 bra fs_try_buffer
fs_try_one:
 mov 1,d0
fs_try_buffer:
 mov d0,(16,sp)
 call fs_tile_in_use,[],0
 cmp 0,d0
 beq fs_buffer_ok
 mov (16,sp),d0
 xor 1,d0
 mov d0,(16,sp)
 call fs_tile_in_use,[],0
 cmp 0,d0
 beq fs_buffer_ok
 mov (FS_HELD),d0
 inc d0
 mov d0,(FS_HELD)
 clr d0
 call LOCK,[d2],8
 mov d0,(20,sp)
 mov (FS_OWNER),d0
 cmp 1,d0
 bne fs_hold_done
 mov (FS_OWNER+4),d0
 asl 15,d0
 add 0x9bb80000,d0
 mov d0,a3
 mov ov_offsets,a2
 mov FS_OWNER+68,a1
 mov 13,d3
fs_hold_owner:
 mov (a2),d0
 mov a3,a0
 add d0,a0
 mov (a0),d0
 mov (a1),d1
 cmp d0,d1
 bne fs_hold_lost
 inc4 a1
 inc4 a2
 add -1,d3
 bne fs_hold_owner
 bra fs_hold_done
fs_hold_lost:
 clr d0
 mov d0,(FS_OWNER)
fs_hold_done:
 mov 2,d0
 mov d0,(28,sp)
 jmp fs_publish_skip
fs_buffer_ok:
 bra fs_focus_tile
fs_card_tile:
 mov FS_DST,d0
 mov d0,(24,sp)
 clr d0
 mov d0,(16,sp)
 mov (MF_CFG_CARD),d2
 asl 2,d2
 mov (MF_CFG_POS),d1
 add d1,d2
 mov (CC_PAINTED),d0
 cmp d2,d0
 beq fs_mapped
 /* The ARGB surface spans both old 32 KiB focus tiles. */
 clr d0
 call fs_tile_in_use,[],0
 cmp 0,d0
 bne fs_mapped                     /* V17.9: keep showing current bar if DMA busy — NEVER call fs_failed/fs_clear! */
 mov 1,d0
 call fs_tile_in_use,[],0
 cmp 0,d0
 bne fs_mapped
 call cc_sprite,[d2,d3,a2,a3],84
 mov d2,(CC_PAINTED)
 jmp fs_mapped
fs_focus_tile:
 mov (PH_MODE),d0
 cmp 2,d0
 bne fs_check_manual_pdaf
 call fs_phase_read,[d2,d3,a2,a3],24
 cmp 99,d0
 bne fs_apply_shift
 mov 7,d0
 mov d0,(28,sp)
 jmp fs_failed
fs_check_manual_pdaf:
 cmp 1,d0
 bne fs_use_contrast
 movbu (0xa32d3d32),d0
 cmp 0,d0
 bne fs_use_contrast
 /* Dumb manual lens + ZAF.TXT: always run contrast stats + real Layer 0 PDAF
  * so focus-confirm beep works even when Split-Image overlay is turned Off in menu! */
 call fs_measure,[d2,d3,a2,a3],48
 mov 1,d1
 movbu d1,(FS_MEASURED)
 call fs_pdaf_live,[d2,d3,a2,a3],28
 /* Split-Image + Microprism driven by signed optical PDAF (-6..+6).
  * Once optical PDAF has seeded (PD_SEEDED == 1), hold last optical shift on brief
  * low-confidence frames; before seeding (e.g. contrast-only test), fall back to contrast. */
 cmp 0,d0
 bne 1f
 mov (PD_SEEDED),d1
 cmp 0,d1
 beq fs_pdaf_contrast_fb
1:
 mov (PD_SPLIT_S),d0
 bra fs_apply_shift
fs_pdaf_contrast_fb:
 mov (fs_focus_stats+8+0x40000000),d0
 mov (4,sp),d1
 call fs_filter_band,[d2,d3,a2,a3],20
 bra fs_apply_shift
fs_use_contrast:
 call fs_measure,[d2,d3,a2,a3],48
 mov 1,d1
 movbu d1,(FS_MEASURED)
 mov (4,sp),d1
 call fs_filter_band,[d2,d3,a2,a3],20
fs_apply_shift:
 /* Check custom MF Assist menu setting "分像对焦" (MF_CFG_SPLIT: 0=关, 1=准星, 2=分像).
  * Applied here so EVERY overlay path respects it, while fs_pdaf_live + beep already ran. */
 mov d0,a2                         /* preserve signed shift d0 for fs_set_strength! */
 mov (MF_CFG_SPLIT),d1
 cmp 0,d1
 bne 10f
 mov 7,d0
 mov d0,(28,sp)
 jmp fs_failed
10:
 call fs_blank_tile,[d2,d3],12
 cmp 0,d0
 bne fs_failed
 mov a2,d0                         /* restore signed shift d0 for fs_set_strength */
 call fs_set_strength,[d2,d3,a2,a3],32
 mov (16,sp),d0
 asl 15,d0
 add FS_DST,d0
 mov d0,(24,sp)
 mov d0,a1
 mov FS_SRC,a0
 mov FS_MAP,d0
 mov 8192,d1
 call screen_map,[d2,d3,a2,a3],40
 cmp 0,d0
 beq fs_mapped
 mov 6,d0
 mov d0,(28,sp)
 jmp fs_failed
fs_mapped:
 /* Construct fully bounded unscaled 128-square IMG2 request. */
 mov fs_template,a0
 mov FS_REQ,a1
 mov 13,d2
fs_request_copy:
 mov (a0),d0
 mov d0,(a1)
 add 4,a0
 add 4,a1
 add -1,d2
 bne fs_request_copy
 mov (24,sp),d0
 lsr 4,d0
 mov d0,(FS_REQ)
 mov (4,sp),d0
 asl 15,d0
 add 0x9bb80000,d0
 mov d0,a0
 mov (12,sp),d1
 and 0x7fff,d1
 asl 16,d1
 mov (FS_LV_CARD),d0
 cmp 2,d0
 mov (0x42c,a0),d0
 bne 1f
 mov (0x420,a0),d0
1:
 and 0xffff0000,d0
 add d1,d0
 mov (FS_LV_W),d2
 or d2,d0
 mov d0,(FS_REQ+16)
 mov (12,sp),d1
 mov d1,d2
 and 0x8000,d2
 and 0xffff0000,d1
 mov (FS_LV_H),d3
 cmp 0,d2
 beq fs_tile_area
 lsr 1,d1
 and 0xffff0000,d1
 lsr 1,d3                         /* EVF field mode halves vertical display lines */
 /* Whole-frame pitch stays at 256 bytes. Field scanning steps alternate rows. */
fs_tile_area:
 mov (FS_LV_CARD),d0
 cmp 2,d0
 mov (0x430,a0),d0
 bne 1f
 mov (0x424,a0),d0
 mov d0,a1
 exthu d0
 sub d3,d0
 lsr 1,d0
 asl 16,d0
 add d0,d1
 mov a1,d0
1:
 and 0xffff0000,d0
 add d1,d0
 or d3,d0
 mov d0,(FS_REQ+20)
 /* Test 33: program IMG2 hardware H/V scaler when FS_LV_CARD == 1 and dst > 128! */
 mov (FS_LV_CARD),d0
 cmp 0,d0
 beq fs_scale_done
 mov (FS_LV_W),d1
 cmp 2,d0
 bne fs_scale_small
 .ifdef OM3_A53_BENCH
 mov (16,sp),d3
 cmp 1,d3
 bls .Ldr_small
 mov d3,(FS_REQ+4)
 mov d3,(FS_REQ+8)
 bra fs_scale_done
.Ldr_small:
 .endif
 mov FB_PITCH/16,d3
 mov d3,(FS_REQ+4)
 mov d3,(FS_REQ+8)
 .ifdef OM3_IS_CENTER_SHIFT
 mov (S2_DNG_PROG),d0
 cmp 0,d0
 bne fs_scale_done                 /* V18.0: 1:1 progressive 240x36 crop from FB_PAGES (zero scaling!) */
 .endif
 cmp FB_WIDTH,d1
 bne fs_scaled
 mov (FS_LV_H),d0
 cmp FB_ROWS,d0
 bne fs_scaled
 /* A native-size field takes alternate rows; the DMA already does this
  * without interpolation. A native-size progressive plane is also 1:1. */
 bra fs_scale_done
fs_scale_small:
 mov 32,d3
 mov d3,(FS_REQ+4)
 mov d3,(FS_REQ+8)
 mov 3,d3
 mov d3,(FS_REQ+12)
 mov 0x1100,d3
 mov d3,(FS_REQ+48)
 cmp 129,d1
 bcs fs_scale_done
fs_scaled:
 mov 0x11,d0                      /* enable H-scale (bit 0) + V-scale (bit 4) */
 mov d0,(FS_REQ+24)
 /* Interpolate between texel centers 0 and 127. IMG2 uses Q12 on both panels. */
 mov 520192,d0
 mov (FS_LV_CARD),d3
 cmp 2,d3
 bne 1f
 mov FB_WIDTH*4096-4096,d0
 .ifdef OM3_A53_BENCH
 mov (A53_PROG),d3
 cmp 0,d3
 beq 1f
 mov 320*4096-4096,d0              /* Animation width */
 .endif
1:
 add -1,d1
 clr d3
 mov d3,mdr
 divu d1,d0
 mov d0,(FS_REQ+28)
 mov (FS_REQ+20),d1
 exthu d1
 mov 520192,d0
 cmp 0,d2
 beq fs_vertical_step
 mov 258048,d0                    /* 64 alternating source rows per field */
fs_vertical_step:
 mov (FS_LV_CARD),d3
 cmp 2,d3
 bne 1f
 mov FB_ROWS*4096-4096,d0
 .ifdef OM3_A53_BENCH
 mov (A53_PROG),d3
 cmp 0,d3
 beq 12f
 mov 240*4096-4096,d0              /* Animation is 240 lines, 120 per EVF field. */
 cmp 0,d2
 beq 1f
 mov 120*4096-4096,d0
 bra 1f
12:
 .endif
 cmp 0,d2
 beq 1f
 mov FB_ROWS*2048-4096,d0
1:
 add -1,d1
 clr d3
 mov d3,mdr
 divu d1,d0
 mov d0,(FS_REQ+36)
fs_scale_done:
 clr d0
 call LOCK,[d2],8
 mov d0,(20,sp)
 mov (FS_EPOCH),d0
 mov (8,sp),d1
 cmp d1,d0
 bne fs_cancel
 call fs_gate,[],0
 cmp 1,d0
 bne fs_cancel
 /* A panel can stop while the darkroom frame is being rendered. */
 call sdk_vsc_active_ch,[],0
 mov (4,sp),d1
 cmp d1,d0
 bne fs_cancel
 mov (FS_LV_CARD),d0
 cmp 2,d0
 bne 1f
 mov (FB_Q_ACTIVE),d0
 cmp 0,d0
 beq 8f
 mov (FB_Q_REV),d0
 mov (FB_RENDER_REV),d1
 cmp d1,d0
 bne fs_cancel
8:
 mov (FB_SLOT),d0
 mov (WL_NEED),d1
 or d1,d0
 .ifdef OM3_IS_CENTER_SHIFT
 mov (S2_DNG_PROG),d1
 or d1,d0
 .endif
 .ifdef OM3_A53_BENCH
 mov (A53_PROG),d1
 or d1,d0
 mov (16,sp),d2
 cmp 1,d2
 bls .Ldr_validated
 cmp 0,d1
 beq fs_cancel
 call fs_print_pair,[],0
 cmp 0,d1
 beq fs_cancel
 cmp 2048/16,d2
 bne .Ldr_recheck
 add A53_HD_EVF,d1
.Ldr_recheck:
 mov (24,sp),d2
 cmp d1,d2
 bne fs_cancel
 mov 1,d0
.Ldr_validated:
 .endif
 cmp 0,d0
 beq fs_cancel
1:
 mov (4,sp),d0
 call cap_scan,[],0
 mov (12,sp),d1
 lsr 15,d1
 and 1,d1
 cmp d1,d0
 bne fs_cancel
 FS_INC 44
 mov (4,sp),d0
 mov FS_OWNER,a0
 mov FS_REQ,a1
 call overlay_native,[d2,d3,a2,a3],40
 cmp 2,d0
 bne fs_publish_result
 /* Stock TH/update may disable IMG2. Retry idle acquisition under this same
  * lock; an enabled layer belonging to stock is still refused. */
 mov (4,sp),d0
 mov FS_OWNER,a0
 mov FS_REQ,a1
 call overlay_native,[d2,d3,a2,a3],40
fs_publish_result:
 mov d0,(FS_LAST)
 mov d0,(FS_D+36)
 cmp 0,d0
 beq fs_published
 mov 5,d0
 mov d0,(28,sp)
 bra fs_publish_skip
fs_published:
 mov (FS_LV_CARD),d0
 cmp 2,d0
 bne 1f
 mov (FB_PUBLISHED),d0
 inc d0
 mov d0,(FB_PUBLISHED)
 mov (USCLK),d1
 mov (FB_PREV_TIME),d0
 mov d1,(FB_PREV_TIME)
 cmp 0,d0
 beq 6f
 sub d1,d0
 and 0x7fffffff,d0
 mov d0,(FB_PERIOD_US)
 mov FB_SCROLL_STATS,a0
 mov (FB_NEXT_KEY),d1
 lsr 6,d1
 bne 7f
 add 20,a0
7:
 mov (a0),d1
 inc d1
 mov d1,(a0)
 .irp item,0,1,2
 mov (FB_PAINT_US+4*\item),d0
 lsr 5,d0
 mov (4+4*\item,a0),d1
 add d1,d0
 mov d0,(4+4*\item,a0)
 .endr
 mov (FB_PERIOD_US),d0
 mov (16,a0),d1
 cmp d1,d0
 bls 6f
 mov d0,(16,a0)
6:
 mov (24,sp),d0
 .ifdef OM3_A53_BENCH
 mov (16,sp),d1
 cmp 1,d1
 bls .Ldr_bank
 mov (A53_SWEEP),d1
 cmp A53_HD_STEPS,d1
 bcc .Ldr_finished
 inc d1
 bra .Ldr_step
.Ldr_finished:
 mov 16,d1
.Ldr_step:
 mov d1,(A53_SWEEP)
 bra .Ldr_still
.Ldr_bank:
 .endif
 mov d0,(FB_FRONT_PAGE)
 .ifdef OM3_A53_BENCH
.Ldr_still:
 clr d1
 mov d1,(16,sp)
 mov d1,(A53_EVF_PAGE)
 mov (4,sp),d1
 cmp 1,d1
 bne 91f
 mov (A53_PROG),d1
 cmp 0,d1
 beq 91f
 mov d0,(A53_EVF_PAGE)
91:
 .endif
 mov (FB_NEXT_KEY),d0
 mov d0,(FB_PAINTED)
 mov (FB_Q_ACTIVE),d0
 cmp 0,d0
 beq 8f
 mov (FB_Q_READ),d0
 mov d0,d1
 and 1023,d1
 asl2 d1
 mov fb_queue_time+0x40000000,a0
 mov (d1,a0),d1
 mov (USCLK),d2
 sub d2,d1
 and 0x7fffffff,d1
 mov d1,(FB_LAG+4)
 mov (FB_LAG+8),d2
 cmp d2,d1
 bls 7f
 mov d1,(FB_LAG+8)
7:
 mov (FB_LAG),d1
 inc d1
 mov d1,(FB_LAG)
 inc d0
 mov d0,(FB_Q_READ)
8:
 mov (4,sp),d0
 call fb_osd_hide,[d2,d3],12
1:
 clr d0
 mov d0,(28,sp)
 mov (16,sp),d0
 mov d0,(FS_FLIP)
 mov (FS_FRAMES),d0
 add 1,d0
 mov d0,(FS_FRAMES)
 mov (4,sp),d0
 mov 1,d1
 call fs_diag_active,[d2,d3,a2,a3],20
 bra fs_publish_skip
fs_cancel:
 FS_INC 48
 mov 3,d0
 mov d0,(28,sp)
fs_publish_skip:
 mov (28,sp),d0
 mov (4,sp),d1
 call fs_trace_record,[d2,d3,a2,a3],20
 clr d0
 mov d0,(FS_BUSY)
 mov (20,sp),d0
 call UNLOCK,[d2],8
 mov (FB_SLOT),d0
 cmp 0,d0
 bne fs_tick_out
 mov (PH_MODE),d0
 cmp 0,d0
 beq fs_tick_out
 call zr_sample,[d2,d3,a2,a3],32
 ret [d2,d3,a2,a3],48
fs_unlock_out:
 mov (20,sp),d0
 call UNLOCK,[d2],8
 ret [d2,d3,a2,a3],48
fs_busy_skip:
 FS_INC 52
 bra fs_unlock_out
fs_failed:
 call fs_clear,[d2,d3,a2,a3],24
 clr d0
 call LOCK,[d2],8
 mov d0,(20,sp)
 mov (28,sp),d0
 cmp 6,d0
 bcc fs_failure_traced
 mov 4,d0
 mov d0,(28,sp)
fs_failure_traced:
 jmp fs_publish_skip
fs_leave_shooting:
 /* gx_map runs before the native GUI commits its new state. A display
  * tick in that gap must leave the pending selection for the first live frame. */
 movbu (UI_PSW),d0
 cmp 2,d0
 bne 1f
 mov (FB_OPEN_GUI),d0
 cmp 0x1804,d0
 beq 2f
 cmp 0x0401,d0
 bne 1f
2:
 movhu (LG_GUI),d1
 cmp d0,d1
 beq fs_tick_clear
 cmp 0x0401,d1
 beq fs_tick_clear
1:
 call fb_close,[d2,d3,a2,a3],24
fs_tick_clear:
 clr d0
 mov d0,(HUD_ACTIVE_MODE)
 mov d0,(HUD_PAINTED_KEY)
 mov d0,(UI_MATRIX_OPEN)
 call fs_clear,[d2,d3,a2,a3],24
fs_tick_out:
 ret [d2,d3,a2,a3],48

/* A panel can still scan the previous address after a new descriptor was
 * submitted. Avoid writing either a pending or a latched active tile. */
fs_blank_tile:
 mov FS_SRC,a0
 clr d2                            /* bad_cnt */
 mov 16,d3
11:
 mov (a0),d0
 mov d0,a1
 and 0xff,d0                       /* Y0 */
 cmp 24,d0
 bcc 13f
 mov a1,d0
 lsr 8,d0
 and 0xff,d0                       /* Cb */
 cmp 224,d0
 bhi 12f
 mov a1,d0
 lsr 24,d0                         /* Cr */
 cmp 224,d0
 bls 13f
12:
 inc d2
13:
 add 2048,a0
 add -1,d3
 bne 11b
 clr d0
 cmp 6,d2
 bcs 1f
 mov 1,d0
1:
 ret [d2,d3],12

fs_tile_in_use:
 asl 15,d0
 add FS_DST,d0
fs_address_in_use:
 lsr 4,d0
 mov 0x9bb88000,a0
 mov 0x9bb90000,a1
 .macro FS_TEST_DMA offset
 mov (0x60+\offset,a0),d1
 btst 16,d1
 beq 2f
 mov (0x394+\offset,a0),d1
 cmp d1,d0
 beq fs_tile_busy
 /* The 64 KiB RGBA card also owns the second 32 KiB tile. */
 add 2048,d1
 cmp d1,d0
 bne 2f
 mov (0x404+\offset,a0),d1
 cmp 3,d1
 beq fs_tile_busy
2:
 .endm
fs_tile_panel:
 mov (0x60,a0),d1
 cmp 0,d1
 beq fs_tile_next                    /* channel stopped/clock-gated: NEVER read +0x2060 latched regs! */
 FS_TEST_DMA 0
 FS_TEST_DMA 0x2000
fs_tile_next:
 cmp a1,a0
 beq fs_tile_free
 mov a1,a0
 bra fs_tile_panel
fs_tile_busy:
 mov 1,d0
 ret [],0
fs_tile_free:
 clr d0
 ret [],0

 .include "focus_contrast.inc"
 .include "focus_phase.inc"
 .include "focus_pdaf_live.inc"
 .include "focus_trace.inc"
 .include "focus_commit.inc"
 .include "focus_capture.inc"
 .include "focus_render.inc"
 .include "focus_overlay.inc"
 .include "focus_screen_diag.inc"
.balign 4
fb_front_page: .long 0
.set FB_FRONT_PAGE,fb_front_page+0x40000000
fb_painted: .long 0
.set FB_PAINTED,fb_painted+0x40000000
fs_path: .asciz "C:\\OM3MOD\\FOCUS.TXT"
.balign 4
fs_template:
 .long 0,16,16,0,128,128,0,4096,0,4096,0,0,0x100
fs_checked: .long 0
fs_busy: .long 0
fs_epoch: .long 0
fs_flip: .long 0
fs_frames: .long 0
fs_last: .long 0
fs_diag: .space 64,0
fs_diag_raw: .space 52,0
fs_ev_miss: .space 12,0
fs_held: .long 0
fs_device: .long 0
fs_ev_latched: .long 0
fs_measured: .long 0
fs_blackout: .long 0
fs_lv_card:  .long 0
fs_lv_w:     .long 128
fs_lv_h:     .long 128
fs_th_samples: .space 88,0
.set FS_TH_SAMPLES,fs_th_samples+0x40000000
.set FS_MEASURED,fs_measured+0x40000000
.set FS_BLACKOUT,fs_blackout+0x40000000
.set FS_LV_CARD,fs_lv_card+0x40000000
.set FS_LV_W,fs_lv_w+0x40000000
.set FS_LV_H,fs_lv_h+0x40000000
fs_owner: .space 120,0
fs_req: .space 52,0
.balign 128
fs_src: .space 32768,0
fs_dst: .space 65536,0
fs_shape: .space 4096
fs_shape_leica: .space 4096
fs_map_dirty: .long 1
fs_strength: .long 4
 .balign 128
fs_map:
 .include "focus_screen_map.inc"
.set FS_ON,fs_on+0x40000000
.set FS_CHECKED,fs_checked+0x40000000
.set FS_BUSY,fs_busy+0x40000000
.set FS_EPOCH,fs_epoch+0x40000000
.set FS_FLIP,fs_flip+0x40000000
.set FS_FRAMES,fs_frames+0x40000000
.set FS_LAST,fs_last+0x40000000
.set FS_D,fs_diag+0x40000000
.set FS_D_RAW,fs_diag_raw+0x40000000
.set FS_EV_MISS,fs_ev_miss+0x40000000
.set FS_HELD,fs_held+0x40000000
.set FS_DEVICE,fs_device+0x40000000
.set FS_EV_LATCHED,fs_ev_latched+0x40000000
.set FS_OWNER,fs_owner+0x40000000
.set FS_REQ,fs_req+0x40000000
.set FS_SRC,fs_src+0x40000000
.set FS_DST,fs_dst+0x40000000
.set FS_MAP,fs_map+0x40000000
