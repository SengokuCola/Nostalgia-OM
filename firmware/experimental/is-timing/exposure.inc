/* OM-3 1.1 normal HLS shooting callback publisher. Its inputs are the
 * shooting reactive (a0), CBS number (d0), and callback parameter (d1).
 * Timestamps here date software notifications, not a curtain or sensor edge.
 * No callback parameter or object address provides a unique shot identifier.
 *
 * Decoded stock image offset b09aad, mapped at 60b2aacd. First six bytes:
 * 42 0c 87 2e bc 00. The following add a0,d2 replaces the arithmetic flags.
 * Stock [number, name] records (decoded offsets) dcb78c/15 END_EXPOSE,
 * dcbb54/88 START_EXPOSE, dcbc0c/d2 START_SHOOTING_PICTURE, dcb82c/d3
 * END_SHOOTING_PICTURE. The lab's E147 SHOOT_POST port is 50b09aad.
 */
.section .hook_it_cbs,"ax"
 jmp it_cbs_entry
 nop

/* The original prologue overwrites d2 before reading it. Other CPUs can
 * publish callbacks before the diagnostics section has finished loading. */
.section .fb_runtime,"ax"
it_cbs_entry:
 mov (SEC_READY),d2
 btst 32,d2
 beq it_cbs_replay
 jmp it_cbs_select
it_cbs_replay:
 mov d0,(12,sp)
 mov d1,d3
 mov 188,d2
 jmp it_cbs_back

.section .ext13,"ax"
it_cbs_select:
 mov 3,d2
 cmp 0x88,d0
 beq it_cbs_record
 mov 4,d2
 cmp 0x15,d0
 beq it_cbs_record
 mov 5,d2
 cmp 0xd2,d0
 beq it_cbs_record
 mov 6,d2
 cmp 0xd3,d0
 beq it_cbs_record
 jmp it_cbs_replay
it_cbs_record:
 add -24,sp
 mov d0,(4,sp)
 mov d1,(8,sp)
 mov a0,(12,sp)
 mov a1,(16,sp)
 mov mdr,d0
 mov d0,(20,sp)
 mov d2,d0
 clr d1
 mov 0,a0
 call it_tap,[d2,d3,a2,a3],24
 mov (20,sp),d0
 mov d0,mdr
 mov (16,sp),a1
 mov (12,sp),a0
 mov (8,sp),d1
 mov (4,sp),d0
 add 24,sp
 jmp it_cbs_replay
