/* A8 uses the same one-shot timer and per-CPU deferral as the stock HRS
 * ready path. The timer handler returns to the CPU that received the previous
 * BodyIS reply. File I/O and the CADLOG task are outside the readiness gate. */
.balign 4
a8_leg: .long 0
a8_pending: .long 0               /* unique descriptor of the completed move */
a8_ack_clock: .long 0
a8_probe_owner: .long 0           /* immutable movement owner for this GET0 */
a8_read_ok: .long 0               /* completed GET0 owner; zero on failure */
.ifdef OM3_IS_CENTER_SHIFT
.set A8_DWELL_US, 500
.set A8_EXPIRE_US, 350000
.set A8_TIMER_MS, 2               /* V14 turbo 2 ms inter-step handoff (GET0 completes in ~0.37 ms) */
/* Mode 1 (3张XPan): Smooth Left -> Center -> Right + gentle 8-leg Return Center = 32 legs */
s2_xpan_targets:
 .short  8,0, -4100,     0          /* 0: Left   (0 -> -4100, 8 legs @ 515/step) */
 .short  8,0,     0,     0          /* 1: Center (-4100 -> 0, 8 legs @ 515/step) */
 .short  8,0,  4100,     0          /* 2: Right  (0 -> +4100, 8 legs @ 515/step) */
 .short  8,0,     0,     0          /* 3: Gentle 8-leg Return Center (515/step) */
/* Mode 2 (4张APS-C, +-4100 X / +-3800 Y -> 6048x4680 = 28.30 MP): 4 corners + gentle 8-leg Return = 60 legs
 * V18.2 Thermal-Safe Back-to-Back Profile (~15% gentler across Stages 0..3, only +70 ms total):
 *   - Stage 0 (0->corner): 7 legs @ 600 X / 560 Y
 *   - Stages 1..3 (outer edges): 15 legs @ 560 X / 520 Y
 *   - Stage 4 (return to 0,0): 8 legs @ 515 X / 475 Y (max slot index 64+7=71, within 72-slot pool!) */
a8_targets:
 .short  7,0, -4100, -3800          /* 0: Top-Left     (7 legs @ 600/560) */
 .short 15,0,  4100, -3800          /* 1: Top-Right    (15 legs @ 560) */
 .short 15,0,  4100,  3800          /* 2: Bottom-Right (15 legs @ 520) */
 .short 15,0, -4100,  3800          /* 3: Bottom-Left  (15 legs @ 560) */
 .short  8,0,     0,     0          /* 4: Gentle 8-leg Return Center (515/475) */
.balign 4
s2_active_mode: .long 0
s2_cur_x: .long 0
s2_cur_y: .long 0
s2_set_req: .space 104
s2_center_vals: .space 18
.balign 2
s2_center_ids: .byte 0x24,0x25,0x26, 0x3f,0x40,0x41, 0x54,0x55,0x56
.balign 4
.else
.set A8_DWELL_US, 100000
.set A8_EXPIRE_US, 350000
.set A8_TIMER_MS, 105             /* leave room for the hardware tick phase */
.ifdef OM3_IS_SINGLE_SHOT
/* count, axis (0=X, 1=Y), up to six signed targets (16 bytes/row) */
a8_targets:
 .short 1,0, 0,0,0,0,0,0
 .short 4,0, -500,-1000,-1500,-2000,0,0
 .short 4,0, 500,1000,1500,2000,0,0
 .short 4,1, -500,-1000,-1500,-2000,0,0
 .short 4,1, 500,1000,1500,2000,0,0
 .short 5,0, -600,-1200,-1800,-2400,-3000,0
 .short 5,1, -600,-1200,-1800,-2400,-3000,0
 .short 1,0, 0,0,0,0,0,0
.else
a8_targets:                       /* number of legs, three absolute X targets */
 .short 1,0,0,0
 .short 1,-1100,0,0
 .short 2,-600,-1200,0
 .short 2,-600,-1200,0
 .short 3,-500,-1000,-1400
 .short 1,-1200,0,0
.endif
.endif

a8_select_target:
 mov (ir_round+0x40000000),d0
 .ifdef OM3_IS_CENTER_SHIFT
 asl 3,d0
 mov a8_targets,a0
 mov (s2_active_mode+0x40000000),d1
 cmp 1,d1
 bne 7f
 mov s2_xpan_targets,a0
7:
 add d0,a0
 movhu (a0),d3                     /* legs */
 movhu (4,a0),d1                   /* target_x */
 exth d1
 mov (a5_right_first+0x40000000),d0
 cmp 1,d0
 bne 1f
 clr d0
 sub d1,d0
 mov d0,d1
1:
 movhu (6,a0),d2                   /* target_y */
 exth d2
 mov (a8_leg+0x40000000),d0
 inc d0
 cmp d3,d0
 bcc 4f                            /* final leg: land on exact target */
 /* V17.1 100%-Proven Step Clamp:
  * - Mode 2 Stage 0 (0 -> corner): proven 912 X / 845 Y (5 legs, 160 ms)
  * - Return-to-Center (target 0,0, round>=3): gentle 515 X / 475 Y (8 legs, zero 0xc/0xf!)
  * - Outer edges: proven 650 X / 585 Y (13 legs, zero 0xc!) */
 mov (s2_cur_x+0x40000000),d0
 mov 560,d3
 mov (ir_round+0x40000000),a0
 cmp 0,a0
 bne .Lchk_ret_x
 mov (s2_active_mode+0x40000000),a0
 cmp 2,a0
 bne .Lstep_x_clamp
 mov 600,d3
 bra .Lstep_x_clamp
.Lchk_ret_x:
 cmp 0,d1
 bne .Lstep_x_clamp
 mov 515,d3
.Lstep_x_clamp:
 mov d0,a0                         /* save cur_x */
 sub d0,d1                         /* d1 = target_x - cur_x */
 cmp d3,d1
 ble 2f
 mov d3,d1
2:
 clr d0
 sub d3,d0                         /* d0 = -max_dx */
 cmp d0,d1
 bge 3f
 mov d0,d1
3:
 mov a0,d0                         /* restore cur_x */
 add d0,d1                         /* new cur_x */
 mov (s2_cur_y+0x40000000),d0
 mov 520,d3
 mov (ir_round+0x40000000),a0
 cmp 0,a0
 bne .Lchk_ret_y
 mov (s2_active_mode+0x40000000),a0
 cmp 2,a0
 bne .Lstep_y_clamp
 mov 560,d3
 bra .Lstep_y_clamp
.Lchk_ret_y:
 cmp 0,d2
 bne .Lstep_y_clamp
 mov 475,d3
.Lstep_y_clamp:
 mov d0,a0                         /* save cur_y */
 sub d0,d2                         /* d2 = target_y - cur_y */
 cmp d3,d2
 ble 5f
 mov d3,d2
5:
 clr d0
 sub d3,d0                         /* d0 = -max_dy */
 cmp d0,d2
 bge 6f
 mov d0,d2
6:
 mov a0,d0                         /* restore cur_y */
 add d0,d2                         /* new cur_y */
4:
 mov d1,(s2_cur_x+0x40000000)
 mov d2,(s2_cur_y+0x40000000)
 mov d1,(ir_x+0x40000000)
 mov d2,(ir_y+0x40000000)
 .else
 .ifdef OM3_IS_SINGLE_SHOT
 asl 4,d0
 mov a8_targets+2,a0
 add d0,a0
 movhu (a0),d2                     /* axis: 0 = X, 1 = Y */
 mov a8_targets+4,a0
 add d0,a0
 mov (a8_leg+0x40000000),d0
 asl 1,d0
 add d0,a0
 movhu (a0),d0
 exth d0
 mov (a5_right_first+0x40000000),d1
 cmp 1,d1
 bne 1f
 clr d1
 sub d0,d1
 mov d1,d0
1:
 clr d1
 cmp 0,d2
 bne 2f
 mov d0,(ir_x+0x40000000)
 mov d1,(ir_y+0x40000000)
 bra 3f
2:
 mov d1,(ir_x+0x40000000)
 mov d0,(ir_y+0x40000000)
3:
 .else
 asl 3,d0
 mov a8_targets+2,a0
 add d0,a0
 mov (a8_leg+0x40000000),d0
 asl 1,d0
 add d0,a0
 movhu (a0),d0
 exth d0
 mov (a5_right_first+0x40000000),d1
 cmp 1,d1
 bne 1f
 clr d1
 sub d0,d1
 mov d1,d0
1:
 mov d0,(ir_x+0x40000000)
 .endif
 .endif
 ret [d2,d3,a2,a3],24

a8_after_ack:
 mov (ir_round+0x40000000),d0
 .ifdef OM3_IS_CENTER_SHIFT
 asl 3,d0
 mov a8_targets,a0
 mov (s2_active_mode+0x40000000),d1
 cmp 1,d1
 bne 7f
 mov s2_xpan_targets,a0
7:
 .else
 .ifdef OM3_IS_SINGLE_SHOT
 asl 4,d0
 .else
 asl 3,d0
 .endif
 mov a8_targets,a0
 .endif
 add d0,a0
 movhu (a0),d0
 mov (a8_leg+0x40000000),d1
 inc d1
 cmp d0,d1
 bcs 1f
 jmp ir_ready_final
1:
 mov (USCLK),d0
 mov d0,(a8_ack_clock+0x40000000)
 mov (ie_active+0x40000000),d0
 mov d0,(a8_pending+0x40000000)
 add -8,sp
 mov mdr,d1
 mov d1,(4,sp)
 clr d0                           /* dwell starts after the accepted move */
 clr d1
 call a8_dwell_note,[d2,d3,a2,a3],24
 mov (a8_pending+0x40000000),a1
 mov a8_alarm,a0
 clr d0
 mov A8_TIMER_MS,d1
 call a8_native_one_shot,[d2],8
 exthu d0
 cmp 0,d0
 bne 2f                           /* the stock timer returns a nonzero handle */
 mov (a8_pending+0x40000000),a0
 mov 2,d0
 call a8_poll,[d2,d3,a2,a3],24
2:
 mov (4,sp),d1
 mov d1,mdr
 add 8,sp
 rets

a8_alarm:
 mov (a8_pending+0x40000000),d0
 cmp 0,d0
 beq 2f
 cmp d0,a0
 bne 2f
 add -8,sp
 mov a0,(4,sp)
 mov a0,a1
 mov a8_resume,a0
 clr d0
 call a8_native_defer,[d2,a2,a3],24
 exthu d0
 cmp 0,d0
 beq 1f
 mov (4,sp),a0
 mov 2,d0
 call a8_poll,[d2,d3,a2,a3],24    /* only stock fallback if the queue is full */
1:
 ret [],8
2:
 rets

a8_resume:
 add -4,sp
 clr d0
 call a8_poll,[d2,d3,a2,a3],24
 ret [],4

/* a0 = movement descriptor, d0 = 2 on native scheduling failure. */
a8_poll:
 mov d0,d3
 mov (a8_pending+0x40000000),a2
 cmp 0,a2
 beq .La8_poll_exit
 cmp a2,a0
 bne .La8_poll_exit
 mov (a8_ack_clock+0x40000000),d2
 mov (USCLK),d0
 sub d0,d2
 and 0x7fffffff,d2
 mov (ie_active+0x40000000),d0
 cmp d0,a2
 bne .La8_stale
 mov (ir_owned+0x40000000),d0
 cmp 1,d0
 bne .La8_stale
 mov 2,d0
 cmp 0,d3
 bne .La8_abort
 cmp A8_DWELL_US,d2
 bcs .La8_abort
 cmp A8_EXPIRE_US,d2
 bhi .La8_abort
 mov 3,d0
 .ifdef OM3_IS_CENTER_SHIFT
 mov (MF_CFG_SHIFT),d1
 cmp 0,d1
 beq .La8_abort
 .else
 mov (it_armed+0x40000000),d1
 cmp 1,d1
 bne .La8_abort
 .endif
 mov (ir_phase+0x40000000),d1
 cmp 1,d1
 bne .La8_abort
 mov (a5_fault_latched+0x40000000),d1
 cmp 0,d1
 bne .La8_abort
 .ifdef OM3_IS_SINGLE_SHOT
 movbu (0x629b12a0),d1
 cmp 3,d1
 beq .La8_abort
 cmp 4,d1
 beq .La8_abort
 cmp 7,d1
 beq .La8_abort
 .else
 movbu (0x629aefc2),d1
 cmp 4,d1
 bne .La8_abort
 movbu (0x629b12a0),d1
 cmp 4,d1
 bne .La8_abort
 movhu (0x629b129e),d1
 cmp 0,d1
 bne .La8_abort
 .endif
 mov (a8_read_ok+0x40000000),d1
 cmp d1,a2
 bne .La8_abort
 mov (a7_read_busy+0x40000000),d1
 cmp 0,d1
 bne .La8_abort
 mov 1,d0
 mov d2,d1
 call a8_dwell_note,[d2,d3,a2,a3],24
 mov (a8_leg+0x40000000),d0
 inc d0
 mov d0,(a8_leg+0x40000000)
 call a8_select_target,[d2,d3,a2,a3],24
 .ifdef OM3_IS_CENTER_SHIFT
 call s2_issue_step,[d2,d3,a2,a3],24
 .else
 call ie_issue,[d2,d3,a2,a3],24
 .endif
.La8_poll_exit:
 ret [d2,d3,a2,a3],24
.La8_stale:
 clr d0
 mov d0,(a8_pending+0x40000000)
 bra .La8_poll_exit
.La8_abort:
 mov d2,d1
 call a8_dwell_note,[d2,d3,a2,a3],24
 mov a2,a0
 mov ir_rejected,a1
 calls (a1)                       /* release the same owner through stock fallback */
 bra .La8_stale

/* d0 = dwell outcome, d1 = microseconds since successful move reply. */
a8_dwell_note:
 add -28,sp
 mov d0,(16,sp)
 mov d1,(20,sp)
 mov (ir_round+0x40000000),d0
 mov d0,(4,sp)
 mov (a8_leg+0x40000000),d0
 mov d0,(8,sp)
 mov (ir_x+0x40000000),d0
 .ifdef OM3_IS_SINGLE_SHOT
 mov (ir_y+0x40000000),d1
 add d1,d0
 .endif
 mov d0,(12,sp)
 clr d0
 mov d0,(24,sp)
 mov sp,a0
 add 4,a0
 mov (ie_active+0x40000000),d1
 mov 19,d0
 call it_tap,[d2,d3,a2,a3],24
 add 28,sp
 ret [d2,d3,a2,a3],24

.ifdef OM3_IS_CENTER_SHIFT
/* Write all three mode banks' Y/X1/X2 center registers via SET0 (opcode 41, count=9),
 * then issue #12(0,0) in s2_set_done so the drive moves to the new center. */
s2_issue_step:
 clr d0
 mov d0,(a8_pending+0x40000000)
 mov (ir_y+0x40000000),d0
 mov 12500,d3
 add d0,d3
 mov (ir_x+0x40000000),d0
 mov 12500,d1
 add d0,d1
 mov 12508,d2
 add d0,d2
 mov s2_center_vals+0x40000000,a0
 movhu d3,(a0)
 movhu d1,(2,a0)
 movhu d2,(4,a0)
 movhu d3,(6,a0)
 movhu d1,(8,a0)
 movhu d2,(10,a0)
 movhu d3,(12,a0)
 movhu d1,(14,a0)
 movhu d2,(16,a0)
 mov s2_set_req+0x40000000,a2
 clr d0
 mov d0,(8,a2)
 mov s2_set_done,d0
 mov d0,(a2)
 mov 41,d0
 movhu d0,(12,a2)
 mov 255,d0
 movbu d0,(14,a2)
 mov 9,d0
 movhu d0,(16,a2)
 mov s2_center_ids,d0
 mov d0,(20,a2)
 mov s2_center_vals+0x40000000,d0
 mov d0,(24,a2)
 mov a2,a0
 mov 0xb380,d0
 call ir_async_submit,[d2,d3,a2,a3],20
 exthu d0
 cmp 0,d0
 beq 1f
 mov a2,a0
 mov s2_set_done,a1
 calls (a1)
1:
 ret [d2,d3,a2,a3],24

s2_set_done:
 cmp s2_set_req+0x40000000,a0
 bne 2f
 mov (ir_owned+0x40000000),d1
 cmp 1,d1
 bne 2f
 exthu d0
 cmp 0,d0
 bne 1f
 add -4,sp
 call ie_issue,[d2,d3,a2,a3],24
 ret [],4
1:
 jmp ir_rejected
2:
 rets

/* In-camera BAYER12 DNG stitcher hook at 0x6055e5bc (rec_raw_cic_start -> 0x6054f8d2).
 * Logs kind=20: [bayer_lo, bayer_hi, fmt|(pitch<<16), actW|(actH<<16), cropW|(cropH<<16), raw_handle],
 * then dispatches s2_dng_on_frame to incrementally DMA-pull and feather the 16-bit Bayer DNG canvas. */
.section .hook_s2_bayer,"ax"
 call s2_bayer_probe,[d2,d3,a2,a3],80

.section .ext13,"ax"
.balign 4
s2_pool_name: .asciz "S2DNG"
.balign 4
s2_bayer_probe:
 mov a0,a2
 call s2_cic_set,[d2,d3,a2,a3],80
 mov d0,d2
 mov (180,a2),a0
 cmp 0,a0
 beq 9f
 mov (a0),d0
 call s2_cic_param,[],0
 cmp 0,a0
 beq 9f
 mov a0,(56,sp)                    /* save cic_param across it_tap */
 mov (a0),d1
 mov d1,(32,sp)
 mov (4,a0),d1
 mov d1,(36,sp)
 mov (16,a0),d1
 mov d1,(40,sp)
 mov (20,a0),d1
 mov d1,(44,sp)
 mov (24,a0),d1
 mov d1,(48,sp)
 mov (100,a2),d1
 mov d1,(52,sp)
 mov 20,d0
 movhu (186,a2),d1
 mov sp,a0
 add 32,a0
 call it_tap,[d2,d3,a2,a3],24
 mov (56,sp),a0                    /* cic_param */
 call s2_dng_on_frame,[d2,d3,a2,a3],64
 .ifdef OM3_A53_BENCH
 mov (MF_CFG_SHIFT),d0
 cmp 0,d0
 bne 9f
 mov a2,a0
 call a53_bayer_capture,[d2,d3,a2,a3],80
 .endif
9:
 mov d2,d0
 ret [d2,d3,a2,a3],80

.include "dng-stitch.inc"
.endif
