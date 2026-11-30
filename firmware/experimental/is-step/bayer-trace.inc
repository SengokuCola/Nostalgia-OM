/* OM-3 1.1. A successful iseq_pixshift_sr_comp lookup produced a nonzero
 * 16-bit Bayer source ID. At 608a94eb d0 is the 1-based slot, d1 is the
 * zero-extended ID and (a2) is the opaque key used by this native lookup.
 * The stock setter writes the ID at 62b2dd18 + 2*(slot-1). The observer
 * reads no image memory and acquires no ownership of the referenced frame. */
.section .hook_ia_bayer,"ax"
 jmp ia_bayer_gate
ia_bayer_back:
.section .fb_runtime,"ax"
ia_bayer_gate:
 mov d0,a0                        /* native setter overwrites a0 before use */
 mov (SEC_READY),d0
 btst 32,d0
 beq ia_bayer_replay
 jmp ia_bayer_select
ia_bayer_replay:
 mov a0,d0
 call ia_bayer_set,[d2,d3,a2],32
 jmp ia_bayer_back

.section .ext13,"ax"
ia_bayer_select:
 mov (it_armed+0x40000000),d0
 cmp 1,d0
 bne ia_bayer_skip
 mov a0,d0
 cmp 1,d0
 bcs ia_bayer_skip
 cmp 4,d0
 bhi ia_bayer_skip
 add -28,sp
 mov d0,(8,sp)
 mov d1,(12,sp)
 mov 1,d0                        /* source 1: native high-res slot setter */
 mov d0,(4,sp)
 clr d0
 mov d0,(16,sp)
 mov d0,(20,sp)
 mov d0,(24,sp)
 mov (a2),d1
 mov sp,a0
 add 4,a0
 mov 14,d0
 call it_tap,[d2,d3,a2,a3],24
 mov (8,sp),a0
 mov (12,sp),d1
 add 28,sp
ia_bayer_skip:
 jmp ia_bayer_replay
