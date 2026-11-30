/* Substitute three stock tripod pixel-shift table entries. The native caller
 * already checked its subframe index and keeps ownership of dispatch, waits,
 * retries, capture, and cleanup. No normal-shot or independent motor calls.
 * The stock selector copies three signed halfwords. Every stock row mirrors
 * X into both of its first two words. Packet #12 transmits the first and last.
 */
.section .hook_ia_target,"ax"
 jmp ia_target
 nop
.section .fb_runtime,"ax"
ia_target:
 .ifdef OM3_IS_RETAIN_STAGE
 .ifdef OM3_IS_RANGE_OPTION
 mov (SEC_READY),d0
 btst 32,d0
 beq ia_stock
 mov (ir_range_mode+0x40000000),d0
 cmp 1,d0
 bne 1f
 mov (it_armed+0x40000000),d0
 cmp 1,d0
 bne ia_stock
 jmp ir_pick
1:
 .endif
 jmp ir_target
 .endif
 mov (SEC_READY),d0
 btst 32,d0
 beq ia_stock
 mov (it_armed+0x40000000),d0
 cmp 1,d0
 bne ia_stock
 .ifdef OM3_IS_ACTIVE_RANGE
 jmp ir_pick
 .endif
 cmp 2,d2
 beq ia_x
 cmp 1,d2
 beq ia_home
 cmp 3,d2
 bne ia_stock
ia_home:
 mov 0x6023f3e0,a1                 /* stock row 0 is (0,0,0) */
 jmp ia_target_resume
ia_x:
 mov ia_x_target,a1
 jmp ia_target_resume
ia_stock:
 add 0x6023f3e0,a1
 jmp ia_target_resume
.balign 2
ia_x_target: .short 5,5,0

/* At 60168647 the stock packer has a valid slot destination in d2. Derive
 * its index from that pointer, not from a second read of the shared counter.
 * Timestamp is serialization time. The native triplet dates no ADC samples.
 */
.section .hook_ia_feedback,"ax"
 jmp ia_feedback_gate
.section .fb_runtime,"ax"
ia_feedback_gate:
 .ifdef OM3_IS_RETAIN_STAGE
 .ifdef OM3_IS_RANGE_OPTION
 mov (SEC_READY),d0
 btst 32,d0
 beq ia_feedback_back
 mov (ir_range_mode+0x40000000),d0
 cmp 1,d0
 bne 1f
 jmp ia_feedback
1:
 .endif
 jmp ir_feedback_gate
 .endif
 mov (SEC_READY),d0
 btst 32,d0
 beq ia_feedback_back
 jmp ia_feedback
ia_feedback_back:
 mov d3,a0
 movhu (2,a0),d0
 jmp ia_feedback_resume
.section .ext13,"ax"
ia_feedback:
 mov (it_armed+0x40000000),d0
 cmp 1,d0
 bne ia_feedback_skip
 add -40,sp
 mov d1,(28,sp)
 mov a1,(32,sp)
 mov mdr,d0
 mov d0,(36,sp)
 mov (12,a3),a0
 mov a0,d1
 add 18262,d1
 mov d2,d0
 sub d1,d0
 lsr 4,d0
 mov d0,(4,sp)
 mov d3,a0
 movhu (6,a0),d0
 exth d0
 mov d0,(8,sp)
 movhu (8,a0),d0
 exth d0
 mov d0,(12,sp)
 movhu (10,a0),d0
 exth d0
 mov d0,(16,sp)
 clr d0
 mov d0,(20,sp)
 mov d0,(24,sp)
 .ifdef OM3_IS_RANGE_OPTION
 mov (ir_range_mode+0x40000000),d0
 cmp 1,d0
 bne 1f
 mov sp,a0
 add 4,a0
 mov a3,d1
 call ir_watch,[d2,d3,a2,a3],24
1:
 .endif
 .ifdef OM3_IS_ACTIVE_RANGE
 mov sp,a0
 add 4,a0
 mov a3,d1
 call ir_watch,[d2,d3,a2,a3],24
 .endif
 mov sp,a0
 add 4,a0
 mov a3,d1
 mov 13,d0
 call it_tap,[d2,d3,a2,a3],24
 mov (36,sp),d0
 mov d0,mdr
 mov (32,sp),a1
 mov (28,sp),d1
 add 40,sp
ia_feedback_skip:
 jmp ia_feedback_back
