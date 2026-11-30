/* Read table-0 drive error IDs once after the tagged movement reply.
 * This is the live value seen by a separate stock request. It is not
 * the value latched by the controller's earlier comparison. */
.section .ext13,"ax"
.balign 4
a7_read_busy: .long 0
a7_read_request: .space 104
a7_read_values: .space 8
a7_read_context: .space 24           /* stage, target X, movement status, reserved */
.set A7RQ, a7_read_request+0x40000000
.set A7RV, a7_read_values+0x40000000
.set A7RC, a7_read_context+0x40000000
a7_read_ids: .byte 6,7,8
.balign 2

/* Called after the stock parser and only for the retained setup owner.
 * Never wait in the callback. Preserve the drive reply for the existing
 * ready or abort path even if the separate diagnostic request fails. */
a7_setup_read:
 add -24,sp
 mov d0,(4,sp)
 mov d1,(8,sp)
 mov a0,(12,sp)
 mov a1,(16,sp)
 mov mdr,d0
 mov d0,(20,sp)
 mov (4,sp),d0
 exthu d0
 cmp 0,d0
 bne .La7_setup_exit
 mov (ir_phase+0x40000000),d0
 cmp 1,d0
 bne .La7_setup_exit
 mov (a7_read_busy+0x40000000),d0
 cmp 0,d0
 bne .La7_setup_exit
 .ifndef OM3_IS_CENTER_SHIFT
 mov (it_count+0x40000000),d0
 cmp IT_CAP-2,d0
 bhi .La7_setup_exit
 .endif
 mov 1,d0
 mov d0,(a7_read_busy+0x40000000)
 mov (ir_round+0x40000000),d0
 mov d0,(A7RC)
 mov (ir_x+0x40000000),d0
 .ifdef OM3_IS_SINGLE_SHOT
 mov (ir_y+0x40000000),d1
 add d1,d0
 .endif
 mov d0,(A7RC+4)
 movbu (14,a0),d0
 mov d0,(A7RC+8)
 .ifdef OM3_IS_TRAVEL_STAGED
 mov a0,(a8_probe_owner+0x40000000)
 .endif
 mov A7RQ,a1
 mov a7_read_done,d0
 mov d0,(a1)
 mov a7_read_ids,d0
 mov d0,(8,a1)
 mov A7RV,d0
 mov d0,(12,a1)
 mov 3,d0
 movhu d0,(16,a1)
 mov A7RQ,d1
 mov A7RC,a0
 mov 17,d0
 call it_tap,[d2,d3,a2,a3],24
 mov A7RQ,a0
 call a7_native_read,[],4
 exthu d0
 cmp 0,d0
 beq .La7_setup_exit
 mov A7RQ,a0
 mov a7_read_done,a1
 calls (a1)                        /* same ABI as the native asynchronous consumer */
.La7_setup_exit:
 mov (20,sp),d0
 mov d0,mdr
 mov (16,sp),a1
 mov (12,sp),a0
 mov (8,sp),d1
 mov (4,sp),d0
 add 24,sp
 ret [d2,d3,a2,a3],24

a7_read_done:
 cmp A7RQ,a0
 bne .La7_read_return
 mov (a7_read_busy+0x40000000),d1
 cmp 1,d1
 bne .La7_read_return
 add -36,sp
 mov d0,(28,sp)
 exthu d0
 mov d0,(8,sp)                    /* transport status from the GET0 */
 mov mdr,d1
 mov d1,(32,sp)
 mov (A7RC),d1
 mov d1,(4,sp)
 mov (A7RC+4),d1
 mov d1,(12,sp)
 clr d1
 mov d1,(16,sp)
 mov d1,(20,sp)
 mov d1,(24,sp)
 cmp 0,d0
 bne .La7_publish
 mov A7RV,a1
 .irp i,0,1,2
 movhu (2*\i,a1),d1
 exth d1
 mov d1,(16+4*\i,sp)
 .endr
.La7_publish:
 mov A7RQ,d1
 mov sp,a0
 add 4,a0
 mov 18,d0
 call it_tap,[d2,d3,a2,a3],24
 .ifdef OM3_IS_TRAVEL_STAGED
 mov (8,sp),d0
 cmp 0,d0
 bne 1f
 mov (a8_probe_owner+0x40000000),d0
 mov d0,(a8_read_ok+0x40000000)
1:
 .endif
 clr d1
 mov d1,(a7_read_busy+0x40000000)
 mov (32,sp),d1
 mov d1,mdr
 mov (28,sp),d0
 add 36,sp
.La7_read_return:
 rets
