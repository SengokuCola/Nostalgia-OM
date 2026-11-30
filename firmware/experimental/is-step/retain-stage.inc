.ifdef OM3_IS_ENDPOINTS
.set IR_POSE_SERIES, 1
.endif
.ifdef OM3_IS_GUARDED_SERIES
.set IR_POSE_SERIES, 1
.endif
.include "travel-fault-macro.inc"
/* A2: one native retained full-size source per manual tripod shutter press.
 * The usual tripod lookup first runs AFTER slot 0. Interpose on the earlier
 * successful native HRS setup completion, then release the original barrier
 * only when a position request has completed. There is no wait in the bus
 * callback. No image buffers, camera storage APIs, or auxiliary shutter job.
 */
.section .hook_ir_prepare,"ax"
 jmp ir_gate
.section .fb_runtime,"ax"
ir_gate:
 mov (SEC_READY),d1
 btst 32,d1
 beq ir_original
 jmp ir_prepare
ir_original:
 movm [d2,a2],(sp)
 add -4,sp
 jmp ir_prepare_resume
ir_target:
 mov (SEC_READY),d0
 btst 32,d0
 beq ia_stock
 jmp ir_select_target
ir_feedback_gate:
 mov (SEC_READY),d0
 btst 32,d0
 beq ia_feedback_back
 jmp ir_feedback

.section .ext13,"ax"
.balign 4
/* Boot-local uncached state. Phase 0 ready, 1 pending, 2 holding,
 * 3 disabled, 4 holding a rejected burst until its last slot. */
ir_phase: .long 0
ir_round: .long 0
ir_next_slot: .long 0
ir_x: .long 0
.ifdef OM3_IS_SINGLE_SHOT
ir_y: .long 0
.endif
ir_owned: .long 0
ir_saved: .long 0,0
ir_request: .space 104
.ifdef IR_POSE_SERIES
/* Factory optical inspection tests offset the same two X positions by
 * ±3000 and ±4500. The native capture teardown returns home after each
 * burst. Separate request objects reject stale completions across presses. */
.ifdef OM3_IS_TRAVEL_TEST
.set IE_NOMINAL, 12500
.set IE_WINDOW, 64
.ifdef OM3_IS_TRAVEL_DIAGNOSTICS
.ifdef OM3_IS_TRAVEL_STAGED
.ifdef OM3_IS_CENTER_SHIFT
.set IE_ROUNDS, 5
.set IE_REQUESTS, 60
.set IE_TAG, 0xb200
.else
.ifdef OM3_IS_SINGLE_SHOT
.set IE_ROUNDS, 8
.set IE_REQUESTS, 28
.set IE_TAG, 0xb100
.else
.set IE_ROUNDS, 6
.set IE_REQUESTS, 10
.set IE_TAG, 0xa800
.endif
.endif
.else
.set IE_ROUNDS, 19
.ifdef OM3_IS_TRAVEL_ACK_TRACE
.set IE_TAG, 0xa700
.else
.set IE_TAG, 0xa600
.endif
.endif
.else
.set IE_ROUNDS, 21
.set IE_TAG, 0xa500
.endif
.ifdef OM3_IS_CENTER_SHIFT
.set IE_DWELL_MS, 50
.else
.set IE_DWELL_MS, 300
.endif
.set ie_native_timer, 0x60172481
.else
.ifdef OM3_IS_MOSAIC_TEST
.set IE_NOMINAL, 12500
.set IE_WINDOW, 64
.set IE_ROUNDS, 6
.set IE_TAG, 0xa400
.else
.set IE_INNER, 3000
.set IE_OUTER, 4500
.set IE_NOMINAL, 12500              /* factory position-bank default */
.set IE_WINDOW, 64                  /* test gate; this body's X2 trim is +8 */
.ifdef OM3_IS_CENTER_SHIFT
.set IE_DWELL_MS, 50
.else
.set IE_DWELL_MS, 300
.endif                /* optical assessment 0x6185ae4d */
.set ie_native_timer, 0x60172481
.set IE_ROUNDS, 4
.set IE_TAG, 0xa300
.endif
.endif
.ifdef OM3_IS_TRAVEL_STAGED
.space 104 * (IE_REQUESTS - 1)
.else
.space 104 * (IE_ROUNDS - 1)
.endif
ie_active: .long 0
ie_job: .long 0
ie_base: .long 0,0,0                /* first left-frame sample: Y, X1, X2 */
/* Six-byte native row and two padding bytes per press. */
.ifdef OM3_IS_GUARDED_SERIES
.ifdef OM3_IS_TRAVEL_TEST
a5_right_first: .long 0
a5_fault_latched: .long 0
.ifdef OM3_IS_TRAVEL_DIAGNOSTICS
a6_query_used: .long 0
.ifndef OM3_IS_TRAVEL_STAGED
ie_targets: .short 0,-100,-500,-900,-1000,-1100,-1200,-1300,-1400
            .short 0,100,500,900,1000,1100,1200,1300,1400,0
.endif
.else
ie_targets: .short 0,-20,-100,-250,-500,-900,-1400,-1900,-2400,-2800
            .short 0,20,100,250,500,900,1400,1900,2400,2800,0
.endif
.balign 4
.else
/* The bias is added to BOTH X actuators of the factory 8-slot table.
 * The unbiased first and last bursts preserve the genuine HRS pattern. */
ie_targets: .short 0,-10,20,-10,20,0
.endif
im_native_request: .long 0
im_ack_slot: .long 0
im_row: .short 0,0,0
.else
ie_targets: .short -IE_INNER,-IE_INNER,0,0, IE_INNER,IE_INNER,0,0
            .short -IE_OUTER,-IE_OUTER,0,0, IE_OUTER,IE_OUTER,0,0
.endif
.endif
ir_zero: .short 0,0,0
ir_plus: .short 5,5,0

ir_prepare:
 .ifdef OM3_IS_CENTER_SHIFT
 mov (MF_CFG_SHIFT),d1
 cmp 0,d1
 beq ir_passthrough
 .else
 mov (it_armed+0x40000000),d1
 cmp 1,d1
 bne ir_passthrough
 .endif
 .ifndef IR_POSE_SERIES
 clr d1
 mov d1,(ir_closed_window+0x40000000)
 .endif
 cmp 0x629b10a4,a0
 bne ir_passthrough
 movhu (12,a0),d1
 cmp 8,d1
 bne ir_passthrough
 .ifdef OM3_IS_SINGLE_SHOT
 movhu (16,a0),d1
 cmp 0xfe01,d1
 bne ir_passthrough
 movbu (0x629b12a0),d1            /* normal still only: exclude HRS modes 3/4/7 */
 cmp 3,d1
 beq ir_passthrough
 cmp 4,d1
 beq ir_passthrough
 cmp 7,d1
 beq ir_passthrough
 .else
 movhu (16,a0),d1
 cmp 0xfe03,d1
 bne ir_passthrough
 movbu (0x629aefc2),d1            /* mode used by stock v11 tripod packer */
 cmp 4,d1
 bne ir_passthrough
 movbu (0x629b12a0),d1            /* the native 50-ms readiness path */
 cmp 4,d1
 bne ir_passthrough
 movhu (0x629b129e),d1
 cmp 0,d1
 bne ir_passthrough
 .endif
 .ifdef OM3_IS_RANGE_OPTION
 mov (ir_range_mode+0x40000000),d1
 cmp 1,d1
 bne 1f
 clr d1                            /* invalidate any aborted previous sweep */
 mov d1,(ir_state+0x40000000)
 jmp ir_original
1:
 .endif
 mov (ir_owned+0x40000000),d1
 cmp 0,d1
 bne ir_overlap
 mov (ir_phase+0x40000000),d1
 cmp 0,d1
 beq 10f
 .ifdef OM3_IS_CENTER_SHIFT
 /* In ♥L continuous burst, kind=4 fires only after the final frame, so ir_prepare
  * for frame N+1 arrives while ir_phase==2! Advance ir_round cleanly without clobbering d0! */
 cmp 2,d1
 bne ir_stop
 mov (ir_round+0x40000000),d1
 inc d1
 mov (s2_active_mode+0x40000000),a1
 cmp 1,a1
 bne 11f
 cmp 4,d1
 bcs 12f
 bra 13f
11:
 cmp 5,d1
 bcs 12f
13:
 clr d1
 mov d1,(ie_active+0x40000000)
 mov d1,(s2_cur_x+0x40000000)
 mov d1,(s2_cur_y+0x40000000)
12:
 mov d1,(ir_round+0x40000000)
 clr d1
 mov d1,(ir_phase+0x40000000)
 mov d1,(a5_fault_latched+0x40000000)
 bra 10f
 .else
 jmp ir_stop
 .endif
10:
 .ifdef OM3_IS_CENTER_SHIFT
 mov (MF_CFG_SHIFT),d1
 mov (s2_active_mode+0x40000000),a1
 cmp a1,d1
 beq 1f
 mov d1,(s2_active_mode+0x40000000)
 clr d1
 mov d1,(ir_round+0x40000000)
 mov d1,(s2_cur_x+0x40000000)
 mov d1,(s2_cur_y+0x40000000)
 mov d1,(ie_active+0x40000000)
1:
 mov (ir_round+0x40000000),d1
 mov (s2_active_mode+0x40000000),a1
 cmp 1,a1
 bne 2f
 cmp 4,d1
 bcc ir_passthrough
 bra 3f
2:
 cmp 5,d1
 bcc ir_passthrough
3:
 .else
 mov (ir_round+0x40000000),d1
 .ifdef IR_POSE_SERIES
 cmp IE_ROUNDS,d1
 .else
 cmp 3,d1
 .endif
 bcc ir_passthrough
 .endif
 cmp 0,d0                          /* a failed setup never queues a move */
 bne ir_stop
 bra ir_begin
ir_overlap:
 .ifdef OM3_IS_TRAVEL_TEST
 mov (ir_phase+0x40000000),d1
 A5_NOTE 12,d1,d0
 .endif
 mov 3,d1
 mov d1,(ir_phase+0x40000000)
 mov (ir_saved+4+0x40000000),d1
 mov (4,a0),a1
 cmp d1,a1
 bne ir_passthrough
 rets                               /* duplicate of the pending owner */
ir_stop:
 .ifdef OM3_IS_TRAVEL_TEST
 mov (ir_phase+0x40000000),d1
 A5_NOTE 2,d1,d0
 .endif
 mov 3,d1
 mov d1,(ir_phase+0x40000000)
ir_passthrough:
 jmp ir_original
ir_begin:
 movm [d2,a2],(sp)
 add -4,sp
 mov (4,a0),d0
 mov d0,(ir_saved+4+0x40000000)   /* stock completion consumes only +4 */
 .ifdef IR_POSE_SERIES
 .ifdef OM3_IS_TRAVEL_STAGED
 .ifdef OM3_IS_CENTER_SHIFT
 cmp 0,d1
 bne 1f
 call s2_dng_reset_seq,[],0
1:
 .endif
 clr d0
 mov d0,(a8_leg+0x40000000)
 call a8_select_target,[d2,d3,a2,a3],24
 .else
 .ifdef OM3_IS_GUARDED_SERIES
 asl 1,d1
 .else
 asl 3,d1
 .endif
 mov ie_targets,a0
 add d1,a0
 movhu (a0),d0
 exth d0
 .ifdef OM3_IS_TRAVEL_TEST
 mov (a5_right_first+0x40000000),d1
 cmp 1,d1
 bne 1f
 clr d1
 sub d0,d1
 mov d1,d0
1:
 .endif
 mov d0,(ir_x+0x40000000)
 .endif
 clr d0
 mov d0,(ir_next_slot+0x40000000)
 .ifdef OM3_IS_TRAVEL_DIAGNOSTICS
 mov d0,(a6_query_used+0x40000000)
 .endif
 .ifdef OM3_IS_GUARDED_SERIES
 mov d0,(im_native_request+0x40000000)
 mov d0,(im_ack_slot+0x40000000)
 .endif
 mov 1,d0
 mov d0,(ir_owned+0x40000000)
 mov d0,(ir_phase+0x40000000)
 .ifdef OM3_IS_CENTER_SHIFT
 call s2_issue_step,[d2,d3,a2,a3],24
 .else
 call ie_issue,[d2,d3,a2,a3],24
 .endif
 ret [d2,a2],12
 .else
 mov d1,d2                         /* finite test: center, +5, center */
 clr d0
 cmp 1,d2
 bne 1f
 mov 5,d0
1:
 mov d0,(ir_x+0x40000000)
 mov ir_request+0x40000000,a2
 movhu d0,(16,a2)
 clr d0
 movhu d0,(18,a2)
 mov d0,(8,a2)
 mov d0,(ir_next_slot+0x40000000)
 mov 12,d0
 movhu d0,(12,a2)
 mov 255,d0                         /* result must be written by the parser */
 movbu d0,(14,a2)
 mov ir_done,d0
 mov d0,(a2)
 mov 1,d0
 mov d0,(ir_owned+0x40000000)
 mov d0,(ir_phase+0x40000000)
 mov a2,a0
 mov d2,d0
 add 0xa200,d0                     /* identifiable in native kind-11 log */
 call ir_async_submit,[d2,d3,a2,a3],20
 exthu d0
 cmp 0,d0
 beq 2f
 mov a2,a0
 mov ir_done,a1
 calls (a1)                        /* immediate submission rejection */
2:
 ret [d2,a2],12
 .endif

.ifdef IR_POSE_SERIES
/* One absolute position request after the native drive-mode ack. The
 * controller's response releases the native first-exposure readiness gate. */
ie_issue:
 mov (ie_active+0x40000000),a2
 cmp 0,a2
 bne 1f
 mov ir_request+0x40000000,a2
 bra 2f
1:
 add 104,a2
2:
 mov a2,(ie_active+0x40000000)
 .ifdef OM3_IS_TRAVEL_STAGED
 clr d0
 mov d0,(a8_pending+0x40000000)
 mov d0,(a8_read_ok+0x40000000)
 .endif
 .ifdef OM3_IS_CENTER_SHIFT
 clr d0
 movhu d0,(16,a2)
 movhu d0,(18,a2)
 .else
 mov (ir_x+0x40000000),d0
 movhu d0,(16,a2)
 .ifdef OM3_IS_SINGLE_SHOT
 mov (ir_y+0x40000000),d0
 .else
 clr d0
 .endif
 movhu d0,(18,a2)
 .endif
 clr d0
 mov d0,(8,a2)
 mov 12,d0
 movhu d0,(12,a2)
 mov 255,d0
 movbu d0,(14,a2)
 mov ir_done,d0
 mov d0,(a2)
 mov (ir_round+0x40000000),d0
 .ifdef OM3_IS_TRAVEL_STAGED
 .ifdef OM3_IS_CENTER_SHIFT
 asl 4,d0
 .else
 .ifdef OM3_IS_SINGLE_SHOT
 asl 3,d0
 .else
 asl 2,d0
 .endif
 .endif
 mov (a8_leg+0x40000000),d1
 add d1,d0
 .endif
 add IE_TAG,d0
 mov a2,a0
 call ir_async_submit,[d2,d3,a2,a3],20
 exthu d0
 cmp 0,d0
 beq 6f
 mov a2,a0
 mov ir_done,a1
 calls (a1)
6:
 ret [d2,d3,a2,a3],24
.endif

ir_done:
 .ifdef IR_POSE_SERIES
 mov (ie_active+0x40000000),d1
 cmp d1,a0
 .else
 cmp ir_request+0x40000000,a0
 .endif
 bne ir_spurious
 mov (ir_owned+0x40000000),d1
 cmp 1,d1
 bne ir_spurious
 .ifdef OM3_IS_TRAVEL_STAGED
 mov (a8_pending+0x40000000),d1
 cmp 0,d1
 bne ir_spurious
 .endif
 .ifdef OM3_IS_TRAVEL_ACK_TRACE
 add -12,sp
 mov d1,(4,sp)
 mov mdr,d1
 mov d1,(8,sp)
 call a7_setup_read,[d2,d3,a2,a3],24
 mov (8,sp),d1
 mov d1,mdr
 mov (4,sp),d1
 add 12,sp
 .endif
 .ifndef IR_POSE_SERIES
 clr d1
 mov d1,(ir_owned+0x40000000)
 .endif
 exthu d0
 .ifdef OM3_IS_TRAVEL_TEST
 cmp 0,d0
 beq 1f
 mov 255,d1
 A5_NOTE 1,d0,d1
 jmp ir_rejected
1:
 movbu (14,a0),d1
 cmp 0,d1
 beq 2f
 A5_NOTE 1,d0,d1
 jmp ir_rejected
2:
 .else
 cmp 0,d0
 bne ir_rejected
 movbu (14,a0),d1
 cmp 0,d1
 bne ir_rejected
 .endif
 mov (ir_phase+0x40000000),d1
 cmp 1,d1
 bne ir_rejected
 .ifdef IR_POSE_SERIES
 /* The mode can change while the request is pending. Only the same
  * unmodified native setup gets the diagnostic dwell. */
 .ifdef OM3_IS_SINGLE_SHOT
 movbu (0x629b12a0),d1
 cmp 3,d1
 beq ir_rejected
 cmp 4,d1
 beq ir_rejected
 cmp 7,d1
 beq ir_rejected
 .else
 movbu (0x629aefc2),d1
 cmp 4,d1
 bne ir_rejected
 movbu (0x629b12a0),d1
 cmp 4,d1
 bne ir_rejected
 movhu (0x629b129e),d1
 cmp 0,d1
 bne ir_rejected
 .endif
 .ifdef OM3_IS_TRAVEL_STAGED
 jmp a8_after_ack
ir_ready_final:
 .endif
 clr d0
 mov d0,(ir_owned+0x40000000)
 mov 2,d1
 mov d1,(ir_phase+0x40000000)
 .ifdef OM3_IS_MOSAIC_TEST
 mov ir_saved+0x40000000,a0
 jmp ir_original                    /* small poses use the stock readiness delay */
 .else
 /* Match the 0x6017245d stock frame, OK status, and owner, then use its
  * native nonblocking timer and continuation with the factory dwell. */
 movm [d2,a2],(sp)
 add -4,sp
 mov (ir_saved+4+0x40000000),a2
 movhu d0,(0x629b13f4)
 mov IE_DWELL_MS,d2
 mov ie_native_timer,a1
 jmp (a1)
 .endif
 .else
 mov 2,d1
 bra ir_release
 .endif
ir_rejected:
 .ifdef OM3_IS_TRAVEL_TEST
 mov (ir_phase+0x40000000),d1
 movbu (0x629aefc2),d0
 A5_NOTE 11,d1,d0
 .endif
 .ifdef IR_POSE_SERIES
 mov 4,d1                            /* remaining in-burst targets go home */
 .else
 mov 3,d1
 .endif
ir_release:
 .ifdef IR_POSE_SERIES
 clr d0
 mov d0,(ir_owned+0x40000000)
 .endif
 mov d1,(ir_phase+0x40000000)
 mov ir_saved+0x40000000,a0
 clr d0                            /* original #8 succeeded */
 jmp ir_original
ir_spurious:
 rets

.ifdef OM3_IS_TRAVEL_STAGED
.include "travel-staged.inc"
.endif

ir_select_target:
 .ifdef OM3_IS_SINGLE_SHOT
 jmp ir_stock
 .endif
 mov (it_armed+0x40000000),d0
 cmp 1,d0
 bne ir_stock
 movbu (0x629aefc2),d0
 cmp 4,d0
 bne ir_stock
 mov (ir_phase+0x40000000),d0
 cmp 2,d0
 beq 1f
 cmp 4,d0
 bne ir_stock
 .ifdef IR_POSE_SERIES
 mov ir_zero,a1                     /* wrong/missing readback: no later rise */
 jmp ia_target_resume
 .endif
1:
 .ifdef OM3_IS_TRAVEL_TEST
 /* Only the independent retained first exposure is taken at the
  * test target. Every following native transition is a home request. */
 mov ir_zero,a1
 jmp ia_target_resume
 .else
 .ifdef OM3_IS_MOSAIC_TEST
 cmp 7,d2
 bhi im_invalid_row
 mov (ir_x+0x40000000),d3
 cmp 0,d3
 beq ir_stock
 add 0x6023f3e0,a1
 movhu (a1),d0
 add d3,d0
 movhu d0,(im_row+0x40000000)
 movhu (2,a1),d0
 add d3,d0
 movhu d0,(im_row+2+0x40000000)
 movhu (4,a1),d0
 movhu d0,(im_row+4+0x40000000)
 mov im_row+0x40000000,a1
 jmp ia_target_resume
im_invalid_row:
 mov 4,d0
 mov d0,(ir_phase+0x40000000)
 mov ir_zero,a1
 jmp ia_target_resume
 .else
 .ifdef IR_POSE_SERIES
 mov (ir_round+0x40000000),d0
 asl 3,d0
 mov ie_targets,a1
 add d0,a1
 jmp ia_target_resume
 .else
 mov (ir_x+0x40000000),d0
 cmp 5,d0
 beq 2f
 mov ir_zero,a1
 jmp ia_target_resume
2:
 mov ir_plus,a1
 jmp ia_target_resume
 .endif
 .endif
 .endif
ir_stock:
 jmp ia_stock

ir_feedback:
 .ifdef OM3_IS_SINGLE_SHOT
 jmp ir_feedback_skip
 .endif
 mov (it_armed+0x40000000),d0
 cmp 1,d0
 bne ir_feedback_skip
 mov (ir_phase+0x40000000),d0
 cmp 2,d0
 beq ir_check_slot
 cmp 4,d0
 bne ir_feedback_skip
ir_check_slot:
 /* Match the existing packer tap: the slot index comes from the destination.
  * Preserve both scratch inputs used by the original packer continuation. */
 .ifdef IR_POSE_SERIES
 add -16,sp
 mov a1,(12,sp)
 .else
 add -8,sp
 .endif
 mov d1,(4,sp)
 mov (12,a3),a0
 mov a0,d1
 add 18262,d1
 mov d2,d0
 sub d1,d0
 lsr 4,d0
 mov (ir_next_slot+0x40000000),d1
 cmp d1,d0
 bne ir_bad_slot
 mov (ir_phase+0x40000000),d1
 cmp 2,d1
 bne ir_bad_slot
 .ifdef IR_POSE_SERIES
 mov d0,(8,sp)
 call ie_validate,[d2,d3,a2,a3],24
 cmp 1,d0
 beq 1f
 mov (8,sp),d0
 bra ir_bad_slot
1:
 mov (8,sp),d0
 .endif
 cmp 7,d0
 beq ir_complete_round
 inc d0
 mov d0,(ir_next_slot+0x40000000)
 bra ir_feedback_restore
ir_complete_round:
 .ifdef OM3_IS_GUARDED_SERIES
 mov 5,d0                           /* require the stock #9 home completion */
 mov d0,(ir_phase+0x40000000)
 bra ir_feedback_restore
 .else
 mov (ir_round+0x40000000),d0
 inc d0
 mov d0,(ir_round+0x40000000)
 .ifndef IR_POSE_SERIES
 mov d0,(ir_closed_window+0x40000000)
 .endif
 clr d0
 mov d0,(ir_phase+0x40000000)
 bra ir_feedback_restore
 .endif
ir_bad_slot:
 .ifdef OM3_IS_TRAVEL_TEST
 mov (ir_next_slot+0x40000000),d1
 A5_NOTE 3,d1,d0
 .endif
 mov 4,d1
 cmp 7,d0
 bne 1f
 mov 3,d1
1:
 mov d1,(ir_phase+0x40000000)
ir_feedback_restore:
 mov (4,sp),d1
 .ifdef IR_POSE_SERIES
 mov (12,sp),a1
 add 16,sp
 .else
 add 8,sp
 .endif
ir_feedback_skip:
 jmp ia_feedback

.ifdef IR_POSE_SERIES
/* Slot index in d0, sensor sample pointer in d3, job in a3. The first
 * first left position must be compatible with the ±3000 move from this
 * camera's calibrated home, then supplies the relative reference for all
 * later samples. These exposure records are no substitute for optical RAWs. */
ie_validate:
 .ifdef OM3_IS_TRAVEL_TEST
 .include "travel-validate.inc"
 .else
 .ifdef OM3_IS_MOSAIC_TEST
 mov (im_ack_slot+0x40000000),d1
 cmp d0,d1
 beq 1f
 jmp .Lie_invalid
1:
 .endif
 mov d3,a2
 mov ie_base+0x40000000,a1
 cmp 0,d0
 bne .Lie_job
 mov a3,(ie_job+0x40000000)
 mov (ir_round+0x40000000),d0
 cmp 0,d0
 bne .Lie_axes
 mov IE_NOMINAL,d2
 .irp ix,0,1,2
 .if \ix == 1
 .ifndef OM3_IS_MOSAIC_TEST
 sub IE_INNER,d2
 .endif
 .endif
 movhu (6+2*\ix,a2),d0
 mov d0,d1
 sub d2,d1
 add IE_WINDOW,d1
 cmp 2*IE_WINDOW,d1
 bhi .Lie_invalid
 mov d0,(4*\ix,a1)
 .endr
 bra .Lie_valid
.Lie_job:
 mov (ie_job+0x40000000),d0
 cmp d0,a3
 bne .Lie_invalid
.Lie_axes:
 .ifdef OM3_IS_MOSAIC_TEST
 mov (ir_next_slot+0x40000000),d0    /* previously range- and order-checked */
 asl 1,d0
 mov d0,d1
 asl 1,d0
 add d1,d0
 mov 0x6023f3e0,a3
 add d0,a3
 movhu (4,a3),d2
 exth d2                            /* factory Y for this specific slot */
 .else
 clr d2                             /* fixed endpoints have no Y dither */
 .endif
 .irp ix,0,1,2
 .if \ix == 1
 mov (ir_x+0x40000000),d2
 .ifdef OM3_IS_MOSAIC_TEST
 movhu (a3),d1
 exth d1
 add d1,d2                          /* native X plus this press's signed bias */
 .else
 add IE_INNER,d2
 .endif
 .endif
 movhu (6+2*\ix,a2),d0
 exth d0
 mov (4*\ix,a1),d1
 sub d1,d0
 sub d2,d0
 add 1,d0
 cmp 2,d0
 bhi .Lie_invalid
 .endr
 .endif
.Lie_valid:
 mov 1,d0
 ret [d2,d3,a2,a3],24
.Lie_invalid:
 clr d0
 ret [d2,d3,a2,a3],24
.endif

.ifdef OM3_IS_TRAVEL_TEST
.include "travel-fault.inc"
.endif
.ifdef OM3_IS_TRAVEL_ACK_TRACE
.include "travel-ack-trace.inc"
.endif
.ifdef OM3_IS_GUARDED_SERIES
.include "mosaic-guard.inc"
.endif
