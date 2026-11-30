/* OM-3 1.1 recorder. In rec_raw_pixshiftsr_make_image a successful
 * source-mode test would select a different output. The original cmp 0,d0 /
 * beq at 6055e47b..7d enters this branch to fill the .ORI address/length.
 * The recorder's take handle at ctx+100 is in the same namespace as the
 * input to the native ISEQ Bayer-ID lookup. It is an opaque integer. */
.section .hook_ia_ori,"ax"
 jmp ia_ori_gate
 nop

.section .fb_runtime,"ax"
ia_ori_gate:
 mov d0,a0                       /* the displaced second instruction replaces a0 */
 mov (SEC_READY),d0
 btst 32,d0
 beq ia_ori_replay
 jmp ia_ori_select
ia_ori_replay:
 mov a0,d0
 cmp 0,d0                        /* re-establish the original taken branch's flags */
 mov d3,(136,a2)
 mov (a3),a0
 jmp ia_ori_resume

.section .ext13,"ax"
ia_ori_select:
 mov (it_armed+0x40000000),d0
 cmp 1,d0
 bne ia_ori_skip
 add -20,sp
 mov a0,(4,sp)
 mov d1,(8,sp)
 mov a1,(12,sp)
 mov mdr,d0
 mov d0,(16,sp)
 mov (100,a2),d1                 /* copy the handle; never dereference it */
 mov ia_ori_payload,a0
 mov 14,d0
 call it_tap,[d2,d3,a2,a3],24
 mov (16,sp),d0
 mov d0,mdr
 mov (12,sp),a1
 mov (8,sp),d1
 mov (4,sp),a0
 add 20,sp
ia_ori_skip:
 jmp ia_ori_replay
.balign 4
ia_ori_payload: .long 2,0,0,0,0,0
