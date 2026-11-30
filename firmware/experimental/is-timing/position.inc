/* OM-3 1.1. This is the final call in the normal v13 BodyIS EXIF
 * serializer (0x60167eb2), after the position fields have been packed.
 * The timestamp dates the observation of a completed metadata record.
 * The firmware supplies no timestamps for its two position triplets.
 */
.section .hook_it_pos,"ax"
 call it_pos_gate,[],0             /* same frame and return PC as the stock call */

.section .fb_runtime,"ax"
it_pos_gate:
 mov (SEC_READY),d2
 btst 32,d2
 bne 1f
 jmp it_pos_write
1:
 jmp it_pos_record

.section .ext13,"ax"
it_pos_record:
 /* The caller returns with ret [d2,d3,a2,a3],48 immediately after the
  * displaced writer, so these four registers are scratch at this point.
  * Keep the arguments and volatile registers that survive the writer. */
 mov d0,d2
 mov d1,d3
 mov a0,a2
 mov a1,a3
 mov (28,sp),a0                    /* initialized once at 60167eb8: job+12 */
 add -8,sp
 mov mdr,d0
 mov d0,(4,sp)
 mov a0,d1
 sub 12,d1                         /* opaque serializer job, reusable across shots */
 mov (a0),a0                       /* stock null check at 60167eba */
 add 18250,a0                      /* stock blob base at 60167ec4 */
 movbu (a0),d0
 cmp 13,d0
 beq 1f
 mov d0,d1                         /* unknown schema: record only the version */
 mov 0,a0
 mov 8,d0
 bra 2f
1:
 mov 7,d0
2:
 call it_tap,[d2,d3,a2,a3],24
 mov (4,sp),d0
 mov d0,mdr
 add 8,sp
 mov a3,a1
 mov a2,a0
 mov d3,d1
 mov d2,d0
 jmp it_pos_write                  /* original low/high writes and retf to 6016858b */

/* Native BodyIS read-list completion. The stock submitter 60167998 sets
 * desc+8=list, +12=destination and +16=number of 16-bit results. It either
 * submits read opcode 44 (60167a17), or invokes the consumer directly
 * (60167a12). Only successful returns through the final transport callback
 * 6016d41c qualify. This observes the arrival of the list, after its last
 * chunk; the six registers need not have been sampled simultaneously.
 */
.section .hook_it_rx,"ax"
 jmp it_rx_gate
 nop

.ifdef OM3_IS_TRAVEL_DIAGNOSTICS
.section .hook_id_position_list,"ax"
 jmp it_diag_position_list
 nop

.section .fb_runtime,"ax"
it_diag_position_list:
 mov (SEC_READY),d0
 btst 32,d0
 beq .Lid_stock_list
 jmp it_diag_choose_list
.Lid_stock_list:
 mov 0x6023e36e,d0
 jmp it_diag_stock_store

.section .ext13,"ax"
/* Same native request, same backing buffer and one on-wire packet.
 * The 62-word path also uses this buffer. Keep the first twelve results
 * in place for the native v11 consumer. Never use the cached shortcut. */
it_diag_choose_list:
 mov (it_armed+0x40000000),d0
 cmp 1,d0
 bne .Lid_unqualified
 mov (ir_phase+0x40000000),d0
 cmp 2,d0
 beq .Lid_first_slot
 cmp 4,d0
 bne .Lid_unqualified
.Lid_first_slot:
 mov (ir_next_slot+0x40000000),d0
 cmp 0,d0
 bne .Lid_unqualified
 /* Rejected bursts retain ir_next_slot at zero. Only extend once even
  * if the stock sequencer continues exposing and querying after failure. */
 mov (a6_query_used+0x40000000),d0
 cmp 0,d0
 bne .Lid_unqualified
 movbu (20,a0),d0
 cmp 0,d0
 bne .Lid_unqualified
 mov 1,d0
 mov d0,(a6_query_used+0x40000000)
 mov it_diag_position_ids,d0
 mov d0,(0x629aefe8)
 mov 15,d0
 jmp it_diag_store_count
.Lid_unqualified:
 jmp .Lid_stock_list

it_diag_position_ids: .byte 0x12,0,1,0x26,0x27,0x28,9,10,11,12,13,14,0x29,0x2a,0x2b
.balign 2
.endif

.section .fb_runtime,"ax"
it_rx_gate:
 mov (SEC_READY),d1
 btst 32,d1
 beq it_rx_replay
 jmp it_rx_select
it_rx_replay:
 mov (4,a0),a2                    /* replaced stock instructions at 60167a27 */
 mov (12,a0),d1
 jmp it_rx_back

.section .ext13,"ax"
it_rx_select:
 mov (8,sp),d1                    /* calls return PC, after movm [a2] / add -4,sp */
 cmp 0x6016d41e,d1
 beq 2f
 cmp 0x5014c3fe,d1                 /* same instruction in the main ROM view */
 bne 1f
2:
 mov d0,d1
 exthu d1
 cmp 0,d1
 bne 1f
 cmp 0x629aefe0,a0
 bne 1f
 mov (8,a0),d1
 .ifdef OM3_IS_TRAVEL_DIAGNOSTICS
 cmp it_diag_position_ids,d1
 bne 3f
 jmp it_diag_rx_record
3:
 .endif
 cmp 0x6023e330,d1
 bne 1f
 movhu (16,a0),d1
 cmp 62,d1
 bne 1f
 mov (12,a0),a2
 cmp 0x629af102,a2
 bne 1f
 add -20,sp
 mov d0,(4,sp)
 mov a0,(8,sp)
 mov a1,(12,sp)
 mov mdr,d0
 mov d0,(16,sp)
 mov a0,d1
 mov a2,a0
 add 44,a0                        /* register IDs 26h..2Bh, in Y/X1/X2 order twice */
 mov 9,d0
 call it_tap,[d2,d3,a2,a3],24
 mov (16,sp),d0
 mov d0,mdr
 mov (12,sp),a1
 mov (8,sp),a0
 mov (4,sp),d0
 add 20,sp
1:
 jmp it_rx_replay

.ifdef OM3_IS_TRAVEL_DIAGNOSTICS
it_diag_rx_record:
 movhu (16,a0),d1
 cmp 15,d1
 bne .Lid_rx_done
 mov (12,a0),a2
 cmp 0x629af102,a2
 bne .Lid_rx_done
 add -32,sp
 mov d0,(4,sp)
 mov a0,(8,sp)
 mov a1,(12,sp)
 mov mdr,d0
 mov d0,(16,sp)
 .irp i,0,1,2
 movhu (6+2*\i,a2),d0
 movhu d0,(20+2*\i,sp)
 movhu (24+2*\i,a2),d0
 movhu d0,(26+2*\i,sp)
 .endr
 mov a0,d1
 mov sp,a0
 add 20,a0
 mov 15,d0
 call it_tap,[d2,d3,a2,a3],24
 /* The stock list already returned GET2 IDs 09h to 0Eh. Keep their
  * highest/lowest signed driver statistics as a separate observation. */
 mov (8,sp),d1
 mov a2,a0
 add 12,a0
 mov 16,d0
 call it_tap,[d2,d3,a2,a3],24
 mov (16,sp),d0
 mov d0,mdr
 mov (12,sp),a1
 mov (8,sp),a0
 mov (4,sp),d0
 add 32,sp
.Lid_rx_done:
 jmp it_rx_replay
.endif
