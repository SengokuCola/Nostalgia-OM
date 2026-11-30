/* Normal stills. Callbacks only append to boot-local RAM when the existing
 * card logger is armed. The existing report worker handles all filesystem I/O. */
.section .ext13,"ax"
.ifdef OM3_IS_COMMAND_TRACE
.ifdef OM3_IS_RETAIN_STAGE
.ifdef OM3_IS_TRAVEL_TEST
.ifdef OM3_IS_CENTER_SHIFT
.set IT_CAP, 640
.else
.ifdef OM3_IS_SINGLE_SHOT
.set IT_CAP, 320
.else
.set IT_CAP, 224
.endif
.endif
.else
.set IT_CAP, 144
.endif
.else
.set IT_CAP, 72
.endif
.else
.set IT_CAP, 48
.endif
.set IT_BYTES, 40
.balign 4
it_armed: .long 0
it_count: .long 0
it_full:  .long 0
.ifdef OM3_IS_RETAIN_STAGE
.ifndef OM3_IS_SINGLE_SHOT
.section .fb_runtime,"ax"
.balign 4
.endif
.endif
it_rows:  .space IT_CAP * IT_BYTES
.section .ext13,"ax"

/* d0 = kind, d1 = opaque context, a0 = native data for kinds 7 and 9.
 * Time is when the CPU observes the event. START and CURRENT in the data
 * have no individual sensor clock stamps. Never issue an actuator command. */
it_tap:
 mov d0,d2
 .ifdef OM3_IS_TRAVEL_TEST
 cmp 13,d2
 bne 7f
 mov (a0),d0                       /* retain only the first slot's START values */
 cmp 0,d0
 beq 7f
 ret [d2,d3,a2,a3],24
7:
 .endif
 .ifdef OM3_IS_POSE_TRACE
 /* Retain capture boundaries and configured payloads; half-presses
  * do not consume slots. */
 cmp 3,d2
 beq 8f
 cmp 4,d2
 bne 1f
 .ifdef OM3_IS_SINGLE_SHOT
 mov (ir_phase+0x40000000),d0
 cmp 2,d0
 beq 2f
 cmp 4,d0
 bne 8f
2:
 mov (ir_round+0x40000000),d0
 inc d0
 .ifdef OM3_IS_CENTER_SHIFT
 mov 5,d1
 mov (s2_active_mode+0x40000000),a1
 cmp 1,a1
 bne 5f
 mov 4,d1
5:
 cmp d1,d0
 bcs 6f
 clr d0
 mov d0,(ie_active+0x40000000)
 mov d0,(s2_cur_x+0x40000000)
 mov d0,(s2_cur_y+0x40000000)
6:
 .endif
 mov d0,(ir_round+0x40000000)
 clr d0
 mov d0,(ir_phase+0x40000000)
 mov d0,(a5_fault_latched+0x40000000)
 .endif
 bra 8f
1:
 .ifdef OM3_IS_TRAVEL_DIAGNOSTICS
 cmp 15,d2
 beq 8f
 cmp 16,d2
 beq 8f
 .endif
 .ifdef OM3_IS_TRAVEL_ACK_TRACE
 cmp 17,d2
 beq 8f
 cmp 18,d2
 beq 8f
 .endif
 .ifdef OM3_IS_TRAVEL_STAGED
 cmp 19,d2
 beq 8f
 .endif
 .ifdef OM3_IS_CENTER_SHIFT
 cmp 20,d2
 beq 8f
 cmp 21,d2
 beq 8f
 cmp 22,d2
 beq 8f
 cmp 23,d2
 beq 8f
 cmp 24,d2
 beq 8f
 cmp 25,d2
 beq 8f
 .endif
 cmp 11,d2
 bcs 9f
 .ifdef OM3_IS_TRAVEL_TEST
 cmp 14,d2
 .else
 cmp 13,d2
 .endif
 bls 8f
9:
 ret [d2,d3,a2,a3],24
8:
 .endif
 mov (it_armed+0x40000000),d0
 cmp 1,d0
 beq 1f
 ret [d2,d3,a2,a3],24
1:
 mov (USCLK),d0
 add -16,sp
 mov d0,(8,sp)
 mov d1,(4,sp)
 mov a0,a3
 mov it_count+0x40000000,a2
 mov (a2),d0
 cmp IT_CAP,d0
 bcs 2f
 jmp it_drop
2:
 clr d0
 call LOCK,[d2],8
 mov d0,(12,sp)
 mov (a2),d3
 cmp IT_CAP,d3
 bcs 3f
 mov (12,sp),d0
 call UNLOCK,[d2],8
 jmp it_drop
3:
 mov d3,d0
 inc d0
 mov d0,(a2)
 mov (12,sp),d0
 call UNLOCK,[d2],8
 asl 3,d3
 mov d3,d0
 asl 2,d3
 add d0,d3
 mov it_rows+0x40000000,a2
 add d3,a2
 mov (8,sp),d0
 mov d0,(4,a2)
 mov (4,sp),d0
 mov d0,(8,a2)
 mov (lg_np),d0
 mov d0,(12,a2)
 .ifdef OM3_IS_COMMAND_TRACE
 cmp 11,d2
 beq it_command_words
 .ifdef OM3_IS_TRAVEL_ACK_TRACE
 cmp 17,d2
 beq it_command_words
 cmp 18,d2
 beq it_command_words
 .endif
 .ifdef OM3_IS_TRAVEL_STAGED
 cmp 19,d2
 beq it_command_words
 .endif
 .ifdef OM3_IS_CENTER_SHIFT
 cmp 20,d2
 beq it_command_words
 cmp 21,d2
 beq it_command_words
 cmp 22,d2
 beq it_command_words
 cmp 23,d2
 beq it_command_words
 cmp 24,d2
 beq it_command_words
 cmp 25,d2
 beq it_command_words
 .endif
 .ifdef OM3_IS_ACTIVE_STEP
 cmp 13,d2
 beq it_command_words
 cmp 14,d2
 beq it_command_words
 .endif
 cmp 12,d2
 bne 8f
it_command_words:
 mov a2,a1
 add 16,a1
 mov 6,d3
7:
 mov (a3),d0
 mov d0,(a1)
 add 4,a3
 add 4,a1
 add -1,d3
 bne 7b
 bra it_publish
8:
 .endif
 .ifdef OM3_IS_TRAVEL_DIAGNOSTICS
 cmp 15,d2
 beq it_pos_words
 cmp 16,d2
 beq it_pos_words
 .endif
 cmp 9,d2
 beq it_pos_words
 cmp 7,d2
 bne it_publish
 /* Stock v13's first halfword is unaligned. Read both formats bytewise. */
 add 0x45,a3
it_pos_words:
 mov a2,a1
 add 16,a1
 mov 6,d3
4:
 movbu (a3),d0
 movbu (1,a3),d1
 asl 8,d1
 or d1,d0
 exth d0
 mov d0,(a1)
 add 2,a3
 add 4,a1
 add -1,d3
 bne 4b
it_publish:
 mov d2,(a2)                       /* immutable after publication, uncached on both cores */
 add 16,sp
 ret [d2,d3,a2,a3],24
it_drop:
 mov 1,d0
 mov d0,(it_full+0x40000000)
 add 16,sp
 ret [d2,d3,a2,a3],24

it_header: .asciz "\r\nIS-TIMING v1: kind, descending us clock, context, EXIF count; 7/9 add two Y X1 X2 triplets (hex).\r\n"
it_prefix: .asciz "IT "
it_limit: .asciz "IT_FULL "
.ifdef OM3_IS_TRAVEL_TEST
.ifdef OM3_IS_TRAVEL_DIAGNOSTICS
.ifdef OM3_IS_TRAVEL_STAGED
it_travel_notice: .asciz "CADLOG shows up to 144 rows. A8RUN*.BIN has the complete per-boot journal.\r\n"
.else
.ifdef OM3_IS_TRAVEL_ACK_TRACE
it_travel_notice: .asciz "CADLOG shows up to 144 rows. A7RUN*.BIN has the complete per-boot journal.\r\n"
.else
it_travel_notice: .asciz "CADLOG shows up to 144 rows. A6RUN*.BIN has the complete per-boot journal.\r\n"
.endif
.endif
.else
it_travel_notice: .asciz "CADLOG shows up to 144 rows. A5RUN*.BIN has the complete per-boot journal.\r\n"
.endif
.endif
it_text:
 LGS it_header
 .ifdef OM3_IS_COMMAND_TRACE
 .ifdef OM3_IS_RANGE_OPTION
 mov (ir_range_mode+0x40000000),d0
 cmp 1,d0
 bne 9f
 LGS ir_range_header
 bra 8f
9:
 LGS ic_header
8:
 .else
 LGS ic_header
 .endif
 .endif
 .ifdef OM3_IS_TRAVEL_TEST
 LGS it_travel_notice
 .endif
 mov it_rows+0x40000000,a3
1:
 mov (a3),d0
 cmp 0,d0
 beq 4f
 mov 4,d3
 cmp 7,d0
 beq 2f
 .ifdef OM3_IS_TRAVEL_DIAGNOSTICS
 cmp 15,d0
 beq 2f
 cmp 16,d0
 beq 2f
 .endif
 .ifdef OM3_IS_TRAVEL_ACK_TRACE
 cmp 17,d0
 beq 2f
 cmp 18,d0
 beq 2f
 .endif
 .ifdef OM3_IS_TRAVEL_STAGED
 cmp 19,d0
 beq 2f
 .endif
 .ifdef OM3_IS_COMMAND_TRACE
 cmp 11,d0
 beq 2f
 .ifdef OM3_IS_ACTIVE_STEP
 cmp 13,d0
 beq 2f
 cmp 14,d0
 beq 2f
 .endif
 cmp 12,d0
 beq 2f
 .endif
 cmp 9,d0
 bne 3f
2:
 mov 10,d3
3:
 LGS it_prefix
 mov a3,a2
 clr d2
 call fs_diag_words,[d2,d3,a2,a3],24
4:
 add IT_BYTES,a3
 .ifdef OM3_IS_TRAVEL_TEST
 cmp it_rows+0x40000000+144*IT_BYTES,a3
 .else
 cmp it_rows+0x40000000+IT_CAP*IT_BYTES,a3
 .endif
 bne 1b
 LGS it_limit
 mov (it_full+0x40000000),d0
 call lg_h,[],0
 LGN
 .ifdef OM3_IS_RANGE_OPTION
 call ir_closed_text,[d2,d3,a2,a3],24
 .endif
 ret [d2,d3,a2,a3],24
