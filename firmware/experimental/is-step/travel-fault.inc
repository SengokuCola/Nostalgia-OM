/* Input points to detail A, detail B and reason. Emit one fault per boot. */
.section .ext13,"ax"
a5_fault_note:
 mov (a5_fault_latched+0x40000000),d0
 cmp 0,d0
 bne .La5_note_done
 mov 1,d0
 mov d0,(a5_fault_latched+0x40000000)
 add -28,sp
 mov (ir_round+0x40000000),d0
 mov d0,(4,sp)
 mov (8,a0),d0
 mov d0,(8,sp)
 mov (ir_next_slot+0x40000000),d0
 mov d0,(12,sp)
 mov (ir_x+0x40000000),d0
 mov d0,(16,sp)
 mov (a0),d0
 mov d0,(20,sp)
 mov (4,a0),d0
 mov d0,(24,sp)
 mov sp,a0
 add 4,a0
 clr d1
 mov 14,d0
 call it_tap,[d2,d3,a2,a3],24
 add 28,sp
.La5_note_done:
 ret [d2,d3,a2,a3],24
