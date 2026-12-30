/* Still-photo WB in the film selection path. Slot +34..37 is the reversible
 * encoding of LOOKS +59..62. No writes to movie WB or the stock shift grids. */
.balign 4
fw_saved: .long 0
fw_body_mode: .long 0
fw_body_k: .long 0
fw_body_cwb: .long 0
fw_enter: .long 0

/* Resolve either the individual picture mode or the COLOR family, as ex_live does. */
fw_color:
 mov 111,d0
 call sget,[],4
 cmp 11,d0
 beq 1f
 call fl_k,[],0
 ret [d2,d3,a2,a3],20
1:
 mov 63153,d0
 clr d1
 mov 0,a0
 call getter,[d2,d3],12
 extbu d0
 add -1,d0
 cmp 4,d0
 bcs 2f
 mov -1,d0
2:
 ret [d2,d3,a2,a3],20

/* Keep one stock snapshot across A -> B -> ... -> Off, including both
 * Kelvin settings so opening the native Custom WB screen stays consistent. */
fw_snapshot:
 mov (fw_saved),d0
 cmp 0,d0
 bne 9f
 mov 1578,d0
 call sget,[],4
 mov d0,(fw_body_mode)
 mov 107,d0
 call sget,[],4
 mov d0,(fw_body_k)
 mov 1632,d0
 call sget,[],4
 mov d0,(fw_body_cwb)
 mov 1,d0
 mov d0,(fw_saved)
9:
 ret [d2,d3,a2,a3],20

/* d0 COLOR, d1 look, a2 P, a0/a1 setting manager arguments. */
fw_select:
 mov a0,(4,sp)
 mov a1,(8,sp)
 mov d0,d3
 cmp 0,d1
 bne 1f
 call fw_restore,[d2,d3,a2,a3],28
 ret [d2,d3,a2,a3],32
1:
 call fw_snapshot,[d2,d3,a2,a3],20
 asl 6,d3
 add 66,d3
 mov a2,a0
 add d3,a0
 movbu (2,a0),d0
 extb d0
 movbu (3,a0),d1
 extb d1
 mov 11,d2
 mul d2,d1
 add d1,d0
 clr d2
 cmp 13,d0
 bcc 2f                           /* invalid code -> Auto */
 mov d0,d1
 asl2 d1
 mov d1,d2
 add d1,d1
 add d2,d1
 mov 0x615d1944,a1
 add d1,a1
 mov (a1),d2
2:
 mov d2,(12,sp)
 cmp 9,d2
 bne 3f
 movbu (a0),d0
 extb d0
 movbu (1,a0),d1
 extb d1
 mov 11,d2
 mul d2,d1
 add d1,d0
 add 60,d0
 cmp 120,d0
 bhi 9f
 mov 100,d1
 mul d1,d0
 add 2000,d0
 mov d0,d3
 mov d3,d1
 mov 1632,d0
 mov (4,sp),a0
 mov (8,sp),a1
 call manager,[d2,d3,a2,a3],68
 mov d3,d1
 mov 107,d0
 mov (4,sp),a0
 mov (8,sp),a1
 call manager,[d2,d3,a2,a3],68
3:
 mov 1578,d0
 mov (12,sp),d1
 mov (4,sp),a0
 mov (8,sp),a1
 call manager,[d2,d3,a2,a3],68
9:
 ret [d2,d3,a2,a3],32

fw_restore:
 mov (fw_saved),d0
 cmp 0,d0
 beq 9f
 cmp 0,a0
 beq 9f
 mov a0,(4,sp)
 mov a1,(8,sp)
 clr d0
 mov d0,(fw_saved)
 mov 1632,d0
 mov (fw_body_cwb),d1
 call manager,[d2,d3,a2,a3],68
 mov 107,d0
 mov (fw_body_k),d1
 mov (4,sp),a0
 mov (8,sp),a1
 call manager,[d2,d3,a2,a3],68
 mov 1578,d0
 mov (fw_body_mode),d1
 mov (4,sp),a0
 mov (8,sp),a1
 call manager,[d2,d3,a2,a3],68
9:
 ret [d2,d3,a2,a3],28

/* New bank: apply WB only when it actually replaced the displayed film. */
fw_new:
 mov d0,d2
 call fw_color,[d2,d3,a2,a3],20
 cmp 4,d0
 bcc 9f
 mov 1,d1
 asl d0,d1
 and d2,d1
 beq 9f
 mov a2,a1
 add d0,a1
 movbu (LIDX,a1),d1
 cmp 0,d1
 beq 9f
 mov (rc_in),a0
 cmp 0,a0
 beq 9f
 mov 0,a1
 call fw_select,[d2,d3,a2,a3],32
9:
 ret [d2,d3,a2,a3],20
