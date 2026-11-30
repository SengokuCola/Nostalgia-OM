 /* Require the expected acknowledgement and positions, keyed by slot
  * order. The native packer can change its per-frame work object. */
 mov (im_ack_slot+0x40000000),d1
 cmp d0,d1
 beq .La5_slot_ack
 A5_NOTE 4,d0,d1
 jmp .La5_invalid
.La5_slot_ack:
 mov d3,a2
 mov ie_base+0x40000000,a1
 cmp 0,d0
 bne .La5_other_slot
 mov (ir_round+0x40000000),d1
 cmp 0,d1
 bne .La5_pose
 mov IE_NOMINAL,d0
 .irp axis,0,1,2
 movhu (6+2*\axis,a2),d1
 mov d1,d3
 sub d0,d3
 add IE_WINDOW,d3
 cmp 2*IE_WINDOW,d3
 bls 1f
 A5_NOTE 5+\axis,d0,d1
 jmp .La5_invalid
1:
 mov d1,(4*\axis,a1)
 .endr
 bra .La5_valid
.La5_pose:
 mov (ir_x+0x40000000),d2
 bra .La5_check
.La5_other_slot:
 clr d2
.La5_check:
 .irp axis,0,1,2
 mov (4*\axis,a1),d0
 .if \axis
 add d2,d0
 .endif
 movhu (6+2*\axis,a2),d1
 mov d1,d3
 sub d0,d3
 inc d3
 cmp 2,d3
 bls 2f
 A5_NOTE 5+\axis,d0,d1
 jmp .La5_invalid
2:
 .endr
.La5_valid:
 mov 1,d0
 ret [d2,d3,a2,a3],24
.La5_invalid:
 clr d0
 ret [d2,d3,a2,a3],24
