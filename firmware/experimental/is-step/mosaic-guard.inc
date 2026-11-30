/* The stock tripod caller submits seven #12 transitions at tag 0x390 and
 * a #9 home at 0x316. Its synchronous helper can re-submit the *old*
 * target after a controller error (0x60175b84). Inspect the actual parsed
 * reply before the original owner runs. Only substitute home for retries
 * from the same tagged HRS call while this diagnostic burst is aborting.
 * Transport results and the controller's original status are preserved.
 * d2 = opcode, d3 = submit/reply, a2 = descriptor, d1 = tag/status.
 */
im_observe:
 mov (a2),d0
 cmp 0x60176805,d0                  /* only the native synchronous owner */
 bne .Lim_return
 mov (ir_phase+0x40000000),d0
 cmp 12,d3
 beq .Lim_reply
 cmp 12,d2
 bne .Lim_home_submit
 cmp 0x390,d1
 bne .Lim_return
 cmp 4,d0
 beq .Lim_zero_target
 cmp 2,d0
 bne .Lim_return
 mov (ir_next_slot+0x40000000),d2
 mov (im_ack_slot+0x40000000),d1
 inc d1
 cmp d2,d1
 bne .Lim_bad_submit
 cmp 7,d2
 bhi .Lim_bad_submit
 mov (im_native_request+0x40000000),d0
 cmp 0,d0
 bne .Lim_bad_submit
 /* Verify the tuple before it is sent. Signed native row + pose bias. */
 .ifdef OM3_IS_TRAVEL_TEST
 movhu (16,a2),d0
 cmp 0,d0
 bne .Lim_bad_submit
 movhu (18,a2),d0
 cmp 0,d0
 bne .Lim_bad_submit
 .else
 asl 1,d2
 mov d2,d1
 asl 1,d2
 add d1,d2
 mov 0x6023f3e0,a3
 add d2,a3
 movhu (a3),d0
 mov (ir_x+0x40000000),d1
 add d1,d0
 exthu d0
 movhu (16,a2),d1
 cmp d0,d1
 bne .Lim_bad_submit
 movhu (4,a3),d0
 movhu (18,a2),d1
 cmp d0,d1
 bne .Lim_bad_submit
 .endif
 bra .Lim_track
.Lim_bad_submit:
 .ifdef OM3_IS_TRAVEL_TEST
 movhu (16,a2),d0
 exth d0
 movhu (18,a2),d1
 exth d1
 A5_NOTE 8,d0,d1
 .endif
 mov 4,d0
 mov d0,(ir_phase+0x40000000)
.Lim_zero_target:
 clr d0
 movhu d0,(16,a2)
 movhu d0,(18,a2)
.Lim_return:
 ret [d2,d3,a2,a3],24
.Lim_home_submit:
 cmp 9,d2
 bne .Lim_return
 cmp 0x316,d1
 bne .Lim_return
 cmp 5,d0
 bne .Lim_return
.Lim_track:
 mov a2,(im_native_request+0x40000000)
 bra .Lim_return
.Lim_reply:
 mov (im_native_request+0x40000000),a0
 cmp a0,a2
 bne .Lim_return
 clr d3
 mov d3,(im_native_request+0x40000000)
 exthu d1
 cmp 0,d1
 .ifdef OM3_IS_TRAVEL_TEST
 bne .Lim_a5_transport
 .else
 bne .Lim_fault
 .endif
 movbu (14,a2),d1
 cmp 0,d1
 .ifdef OM3_IS_TRAVEL_TEST
 bne .Lim_a5_status
 .else
 bne .Lim_fault
 .endif
 cmp 9,d2
 beq .Lim_home_ack
 cmp 2,d0
 bne .Lim_return
 mov (ir_next_slot+0x40000000),d0
 mov d0,(im_ack_slot+0x40000000)
 bra .Lim_return
.Lim_home_ack:
 cmp 5,d0
 bne .Lim_return
 mov (ir_round+0x40000000),d0
 inc d0
 mov d0,(ir_round+0x40000000)
 clr d0
 mov d0,(ir_phase+0x40000000)
 bra .Lim_return
 .ifdef OM3_IS_TRAVEL_TEST
.Lim_a5_status:
 mov d1,d3
 clr d1
 bra .Lim_a5_wire_fault
.Lim_a5_transport:
 mov 255,d3
.Lim_a5_wire_fault:
 cmp 9,d2
 beq .Lim_a5_home_fault
 A5_NOTE 9,d1,d3
 bra .Lim_a5_fault_done
.Lim_a5_home_fault:
 A5_NOTE 10,d1,d3
.Lim_a5_fault_done:
 .endif
.Lim_fault:
 mov 4,d1
 cmp 5,d0
 bne 1f
 mov 3,d1                         /* final home failed: series locked out */
1:
 mov d1,(ir_phase+0x40000000)
 bra .Lim_return
