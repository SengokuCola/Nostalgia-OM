/* IS-R1, inside the native 8-slot tripod transaction. All offsets are in
 * command #12 units. +20 is the largest positive X in the stock table.
 * ir_pick is reached only after the stock index and diagnostic arm checks.
 * The v11 serializer runs for slot n before the lookup for n+1 on the A1
 * camera logs. Only that serializer can grant permission for the next row.
 */
.ifdef OM3_IS_RANGE_OPTION
.section .fb_runtime,"ax"
.else
.section .ext13,"ax"
.endif
ir_pick:
 cmp 0,d2
 beq .Lir_force_home
 mov (ir_state+0x40000000),d0
 cmp d2,d0
 bne .Lir_force_home
 mov d2,d0
 add 16,d0
 mov d0,(ir_state+0x40000000)
 add ir_targets,a1                  /* a1 already holds 6 * slot */
 jmp ia_target_resume
.Lir_force_home:
 clr d0
 mov d0,(ir_state+0x40000000)
 jmp ia_home

/* a0 points to {slot,Y,X1,X2,...}, d1 is the v11 serializer job. The state
 * word is written last when publishing a successful sample. 1..7 selects
 * the next permitted slot. 17..23 awaits that already dispatched slot.
 * State zero restricts all remaining slots to home until a new baseline.
 * A one-count tolerance on EACH axis is a test setting. A1 returned exactly
 * to its slot-0 reading on three independent tripod bursts. */
.macro IR_CHECK_AXIS sample, center
 mov (\sample,a3),d0
 mov (\center,a2),d1
 sub d1,d0
 sub d2,d0
 add 1,d0
 cmp 2,d0
 bhi .Lir_abort
.endm
ir_watch:
 mov a0,a3
 mov ir_state+0x40000000,a2
 mov (a3),d3
 cmp 0,d3
 beq .Lir_baseline
 cmp 7,d3
 bhi .Lir_abort
 mov (4,a2),d0
 cmp d1,d0
 bne .Lir_abort
 mov d3,d0
 add 16,d0
 mov (a2),d1
 cmp d1,d0
 bne .Lir_abort
 clr d2
 IR_CHECK_AXIS 4,8                  /* Y target is always zero */
 mov d3,d0
 add d0,d0
 mov d0,d1
 add d0,d0
 add d1,d0                         /* signed triplets occupy six bytes */
 mov ir_targets,a1
 add d0,a1
 movhu (a1),d2                     /* all requested X offsets are >= 0 */
 IR_CHECK_AXIS 8,12
 IR_CHECK_AXIS 12,16
 cmp 7,d3
 beq .Lir_abort                    /* close the burst after the last home */
 inc d3
 mov d3,(a2)
 ret [d2,d3,a2,a3],24
.Lir_baseline:
 clr d0
 mov d0,(a2)
 mov d1,(4,a2)
 /* On the three A1 runs the native absolute positions were about 12500.
  * Require positive, non-saturated int16 readings before arming a sweep. */
.irp off,4,8,12
 mov (\off,a3),d0
 add -1,d0
 cmp 32765,d0
 bhi .Lir_abort
 inc d0
 mov d0,(\off+4,a2)
.endr
 mov 1,d0
 mov d0,(a2)
 ret [d2,d3,a2,a3],24
.Lir_abort:
 clr d0
 mov d0,(a2)
 ret [d2,d3,a2,a3],24

.balign 2
ir_targets:
 .short  0, 0,0                   /* 0: native initial centre */
 .short  0, 0,0                   /* 1: command and verify centre */
 .short  5, 5,0
 .short 10,10,0
 .short 15,15,0
 .short 20,20,0
 .short  0, 0,0
 .short  0, 0,0                   /* repeat home before native cleanup */
.balign 4
ir_state:
 .long 0,0,0,0,0                  /* state, serializer job, initial Y,X1,X2 */
