/* The producer publishes state last. Paths and expected length stay immutable
 * while the background worker changes the state word. */
.section .fb_runtime,"ax"
ir_raw_prefix: .asciz "A2_RAW "
ir_closed_text:
 mov ir_closed_slots+0x40000000,a3
 mov 1,d2
1:
 mov (a3),d3
 cmp 0,d3
 beq 2f
 LGS ir_raw_prefix
 mov d2,d0
 call lg_h,[],0
 LGS lg_sp
 mov d3,d0
 call lg_h,[],0
 LGS lg_sp
 mov (4,a3),d0
 call lg_h,[],0
 LGS lg_sp
 mov a3,a0
 add 8,a0
 call lg_s,[],0
 LGS lg_sp
 mov a3,a0
 add 40,a0
 call lg_s,[],0
 LGN
2:
 add 64,a3
 inc d2
 cmp 4,d2
 bne 1b
 ret [d2,d3,a2,a3],24
