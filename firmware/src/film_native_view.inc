/* Called inside TH's normal frame. Keep the caller's request untouched.
 * The stock body consumes a stack-local copy before returning.
 * Supports 3 Rear LCD (`device_type == 1`) live-view geometries:
 *   1. `FB_SLOT != 0` (Film Box / Screen 2A): `574 x 430` inside `(298, 94)` brass gate
 *   2. `MF_CFG_THEME == 1` (Style 1 Leica):   `800 x 600` left-aligned at `(0, 0)` (leaves `100px` right tower)
 *   3. `MF_CFG_THEME == 2` (Style 2 Drums):   `768 x 576` framed at `(4, 12)` (leaves `126px` right drums)
 */
.section .fb_runtime,"ax"
.balign 4
fb_th_stats: .space 16
.set FB_TH_STATS,fb_th_stats+0x40000000
fb_inset_request:
 movhu (52,a0),d2
 movhu (54,a0),d3
 cmp 2,d2
 bcc 9f
 jmp fs_th_original
9:
 cmp 2,d3
 bcc 9f
 jmp fs_th_original
9:
 add -228,sp
 mov sp,a1
 inc4 a1
 mov 56,d0
1:
 mov (a0),d1
 mov d1,(a1)
 inc4 a0
 inc4 a1
 add -1,d0
 bne 1b

 /* Select target bounding box (max_w, max_h, sum_2x, sum_2y) */
 mov (FB_SLOT),d0
 cmp 0,d0
 bne fb_ir_gate
 mov (MF_CFG_THEME),d0
 cmp 1,d0
 beq fb_ir_leica
 cmp 2,d0
 beq fb_ir_drums
 jmp fb_ir_pass

fb_ir_gate:
 /* Film Gate: max 574 x 430, centered around (586, 309) -> sum_2x=1172, sum_2y=618 */
 mov 574,a2                          /* max_w */
 mov 430,a3                          /* max_h */
 bra fb_ir_fit

fb_ir_leica:
 /* Style 1 Leica Rear LCD: max 800 x 600 at (0, 0) -> sum_2x=800, sum_2y=600 */
 mov 800,a2
 mov 600,a3
 bra fb_ir_fit

fb_ir_drums:
 /* Style 2 Mechanical Drums Rear LCD: max 768 x 576 at (4, 12) -> sum_2x=776, sum_2y=600 */
 mov 768,a2
 mov 576,a3

fb_ir_fit:
 mov d3,d0
 mov a2,d1
 mulu d1,d0
 clr d1
 mov d1,mdr
 divu d2,d0                          /* d0 = src_h * max_w / src_w */
 mov a2,d1                           /* d1 = dst_w = max_w */
 cmp a3,d0
 bls 2f
 mov a3,d0                           /* dst_h = max_h */
 mulu d0,d2
 clr d1
 mov d1,mdr
 divu d3,d2
 mov d2,d1                           /* dst_w = src_w * max_h / src_h */
2:
 and -2,d0
 and -2,d1
 cmp 2,d0
 bcs fb_ir_pass
 cmp 2,d1
 bcs fb_ir_pass
 movhu d1,(56,sp)                    /* to_target.w */
 movhu d0,(58,sp)                    /* to_target.h */

 /* Compute sum_2x / sum_2y by active mode */
 mov (FB_SLOT),d3
 cmp 0,d3
 bne 21f
 mov (MF_CFG_THEME),d3
 cmp 1,d3
 beq 22f
 /* Drums: sum_2x = 776, sum_2y = 600 */
 mov 776,d2
 mov 600,d3
 bra 23f
21:
 /* Gate: sum_2x = 1172, sum_2y = 618 */
 mov 1172,d2
 mov 618,d3
 bra 23f
22:
 /* Leica: sum_2x = 800, sum_2y = 600 */
 mov 800,d2
 mov 600,d3
23:
 sub d1,d2
 lsr 1,d2
 and -2,d2
 movhu d2,(60,sp)                    /* to_coordinate.x */
 sub d0,d3
 lsr 1,d3
 movhu d3,(62,sp)                    /* to_coordinate.y */

 mov (FB_TH_STATS),d0
 inc d0
 mov d0,(FB_TH_STATS)
 mov (52,sp),d0
 mov d0,(FB_TH_STATS+4)
 mov (56,sp),d0
 mov d0,(FB_TH_STATS+8)
 mov (60,sp),d0
 mov d0,(FB_TH_STATS+12)
fb_ir_pass:
 mov sp,a0
 inc4 a0
 call fs_th_original,[d2,d3,a2,a3],76
 add 228,sp
 ret [d2,d3,a2,a3],76
